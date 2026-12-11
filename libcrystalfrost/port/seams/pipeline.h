/**
 * libcrystalfrost seam standing in for newview/pipeline.h (LLPipeline, gPipeline).
 *
 * Firestorm's LLPipeline queues drawables for creation, movement, texture
 * and geometry rebuilds, then culls and renders them with GL. In
 * libcrystalfrost the pipeline is the hand-off to Unity: this seam keeps
 * Firestorm's queues and the code that drains them (bodies copied from
 * pipeline.cpp, see seams/pipeline.cpp), and calls cf::render::Bridge where
 * Firestorm would build vertex buffers or draw. The only cull is Firestorm's
 * object-cache cull (updateCull: each region's LLVOCachePartition against the
 * camera) plus a per-drawable frustum test standing in for the render
 * spatial partition cull; there is no draw pool and no GL.
 *
 * Per-frame order (Firestorm; the full idle() order is in seams/llappviewer.h):
 *   LLAppViewer::idle():  gObjectList.update(gAgent)          (idleUpdate of active objects)
 *                         LLWorld::updateRegions(0.001f)      (VO cache: kill invisible / create visible objects)
 *                         gPipeline.updateMove()              (retextured list, moved list, VO-cache octree balance)
 *                         gObjectList.updateApparentAngles(gAgent)
 *   display():            gPipeline.update(max_dtime)         == createObjects(), processPartitionQ(), updateGeom()
 *                         LLDrawable::incrementVisible()      (llviewerdisplay.cpp:896; advances the octree frame)
 *                         LLViewerCamera::sCurCameraID = LLViewerCamera::CAMERA_WORLD;
 *                         gPipeline.updateCull(camera)        (llviewerdisplay.cpp:913; the VO-cache cull)
 *                         gPipeline.stateSort(camera)         (llviewerdisplay.cpp:1014; the LOD pass; ends in postSort() ->
 *                                                              rebuildPriorityGroups(): gMeshRepo.notifyLoadedMeshes(),
 *                                                              then the volume rebuilds that reach Unity)
 * The session frame loop (client/cf_session.cpp, Impl::idle() and Impl::display()) makes these calls in this order.
 *
 * This library is derived from the Firestorm viewer and is licensed under
 * the GNU Lesser General Public License, version 2.1.
 */
#ifndef LL_PIPELINE_H
#define LL_PIPELINE_H

#include "lldrawable.h"
#include "llviewerobject.h"
#include "llrender.h"       // LLRender::eTexIndex (llrender header only; no GL)
#include "lldrawpool.h"     // LLRenderPass::PASS_* (the render pass types)
#include "llreflectionmapmanager.h"

// llspatialpartition.h (included by the real pipeline.h), verbatim: which octree occlusion
// states a new child group inherits (LLOcclusionCullingGroup ctor in llvieweroctree.cpp).
// CF-CUT(GL): the rest of llspatialpartition.h (LLSpatialGroup/Partition, draw info).
#define SG_STATE_INHERIT_MASK (OCCLUDED)

class LLCamera;
class LLCullResult;
class LLSpatialGroup;
class LLSpatialPartition;
class LLSpatialBridge;
class LLTextureEntry;
class LLViewerObject;
class LLViewerTexture;

// pipeline.cpp: true for the frame in which the agent's region origin shifted (process_agent_movement_complete
// sets it, display() clears it after the frame); LLDrawable::updateDistance() skips that frame.
// libcrystalfrost: the session's display() clears it at the end of each frame, as display() does.
extern bool gShiftFrame;

class LLPipeline
{
public:
    LLPipeline();
    ~LLPipeline();

    void init();        // libcrystalfrost: reads the cached settings and marks the pipeline initialized
    void cleanup();

    // libcrystalfrost: one display-frame of geometry work, in Firestorm's order
    // (llviewerdisplay.cpp "Update Geom": createObjects, processPartitionQ, updateGeom).
    void update(F32 max_dtime);

    // Object related methods
    // Firestorm marks drawables visible from the spatial partition cull; drawable visibility drives damped
    // motion (LLDrawable::updateXform), avatar visibility (LLVOAvatar::updateVisibility) and the LOD pass.
    // libcrystalfrost: called by updateCull()'s per-drawable frustum test (see seams/pipeline.cpp).
    void markVisible(LLDrawable *drawablep, LLCamera& camera);
    void markMoved(LLDrawable *drawablep, bool damped_motion = false);
    void markShift(LLDrawable *drawablep);
    void markTextured(LLDrawable *drawablep);
    void markRebuild(LLDrawable *drawablep, LLDrawable::EDrawableFlags flag = LLDrawable::REBUILD_ALL);
    void markPartitionMove(LLDrawable* drawablep);

    //get the object between start and end that's closest to start.
    // CF-PORT-NEXT(WORLD-PICK): world picking needs Firestorm's spatial partitions; nothing is found in the world yet.
    LLViewerObject* lineSegmentIntersectInWorld(const LLVector4a& start, const LLVector4a& end,
                                                bool pick_transparent,
                                                bool pick_rigged,
                                                bool pick_unselectable,
                                                bool pick_reflection_probe,
                                                S32* face_hit,                          // return the face hit
                                                S32* gltf_node_hit = nullptr,           // return the gltf node that was hit
                                                S32* gltf_primitive_hit = nullptr,      // return the gltf primitive that was hit
                                                LLVector4a* intersection = NULL,         // return the intersection point
                                                LLVector2* tex_coord = NULL,            // return the texture coordinates of the intersection point
                                                LLVector4a* normal = NULL,               // return the surface normal at the intersection point
                                                LLVector4a* tangent = NULL             // return the surface tangent at the intersection point
        );

    // pipeline.cpp, the HUD partition's intersect (see seams/pipeline.cpp)
    LLViewerObject* lineSegmentIntersectInHUD(const LLVector4a& start, const LLVector4a& end,
                                              bool pick_transparent,
                                              S32* face_hit,                          // return the face hit
                                              LLVector4a* intersection = NULL,         // return the intersection point
                                              LLVector2* tex_coord = NULL,            // return the texture coordinates of the intersection point
                                              LLVector4a* normal = NULL,               // return the surface normal at the intersection point
                                              LLVector4a* tangent = NULL             // return the surface tangent at the intersection point
        );

    // Something about these textures has changed.  Dirty them.
    // CF-CUT(GL): dirtyPoolObjectTextures()

    // Firestorm's GL update queue (LLGLUpdate::sGLQ): markGLRebuild() queues an object once, updateGL() calls each
    // queued object's updateGL() once per frame (llviewerdisplay.cpp, right after updateGeom). LLVOAvatar uses it to
    // defer updateMeshTextures(). libcrystalfrost: LLGLUpdate is cut from LLViewerObject, so the queue holds objects.
    void        markGLRebuild(LLViewerObject* vobj);
    void        updateGL();

    void        allocDrawable(LLViewerObject *obj);
    void        unlinkDrawable(LLDrawable*);

    // Object related methods
    U32         addObject(LLViewerObject *obj);
    void        createObjects(F32 max_dtime);
    void        createObject(LLViewerObject* vobj);
    void        processPartitionQ();
    void        updateGeom(F32 max_dtime);
    bool        updateDrawableGeom(LLDrawable* drawable);
    void        updateMoveDampedAsync(LLDrawable* drawablep);
    void        updateMoveNormalAsync(LLDrawable* drawablep);
    void        updateMovedList(LLDrawable::drawable_vector_t& move_list);
    void        updateMove();
    void        shiftObjects(const LLVector3 &offset);


    // pipeline.cpp, verbatim: the render spatial partitions (batched geometry, LLVolumeGeometryManager).
    void        markRebuild(LLSpatialGroup* group);
    void        markMeshDirty(LLSpatialGroup* group);
    void        markOccluder(LLSpatialGroup* group);
    void        markNotCulled(LLSpatialGroup* group, LLCamera& camera);
    LLSpatialPartition* getSpatialPartition(LLViewerObject* vobj);
    static U32  getPoolTypeFromTE(const LLTextureEntry* te, LLViewerTexture* imagep);

    // pipeline.h, verbatim: the render flags the batching code reads (libcrystalfrost renders deferred, no shadows
    // or reflections in the library's own passes; these keep Firestorm's defaults for that mode).
    static bool sShadowRender;
    static bool sUseFarClip;
    static bool sReflectionRender;
    static bool sNoAlpha;
    static bool sAutoMaskAlphaDeferred;
    static bool sAutoMaskAlphaNonDeferred;
    static bool sRenderTextures;
    static bool sTextureBindTest;
    static bool sBakeSunlight;
    static bool sRenderDeferred;

    static LLRender::eTexIndex sRenderHighlightTextureChannel;     // pipeline.h, verbatim (getGeometryVolume reads it)
    static bool sRenderGlow;                    // llviewershadermgr.cpp: RenderGlow
    static bool sRenderHighlight;               // pipeline.cpp: renderhighlights
    static bool sRenderScriptedBeacons;         // scriptsbeacon
    static bool sRenderScriptedTouchBeacons;    // scripttouchbeacon
    static bool getRenderScriptedBeacons()      { return sRenderScriptedBeacons; }       // verbatim
    static bool getRenderScriptedTouchBeacons() { return sRenderScriptedTouchBeacons; }  // verbatim
    // pipeline.cpp: assertInitialized() && mShadersLoaded. libcrystalfrost: the renderer always has its shaders.
    bool shadersLoaded()                        { return assertInitialized(); }
    static F32  RenderAutoHideSurfaceAreaLimit;  // pipeline.cpp cached setting
    LLCullResult*  mMainCull;                    // pipeline.h: LLCullResult mMainCull
    static LLCullResult* sCull;     // pipeline.cpp: the camera's cull result (the render map is CF-CUT(GL))
    S32 mNumVisibleNodes = 0;

    // Firestorm's updateCull(LLCamera&, LLCullResult&, bool): the object cache cull (each region's VO-cache
    // octree, LLVOCachePartition::cull), then the render cull, which libcrystalfrost approximates with a frustum
    // test per drawable (see seams/pipeline.cpp). The camera is LLViewerCamera::getInstance(), sCurCameraID
    // CAMERA_WORLD.
    void        updateCull(LLCamera& camera);
    void        grabReferences(LLCullResult& result);      // verbatim
    void        doOcclusion(LLCamera& camera);

    // Firestorm's stateSort(LLCamera&, LLCullResult&): the per-frame LOD pass over what updateCull() marked
    // visible; see seams/pipeline.cpp for how LLSpatialGroup::changeLOD() is approximated. Ends in postSort().
    void        stateSort(LLCamera& camera);
    void        stateSort(LLSpatialGroup* group, LLCamera& camera);
    void        stateSort(LLSpatialBridge* bridge, LLCamera& camera, bool fov_changed = false);
    void        stateSort(LLDrawable* drawablep, LLCamera& camera);
    void        postSort(LLCamera& camera);
    void        rebuildPriorityGroups();

    static F32  calcPixelArea(LLVector3 center, LLVector3 size, LLCamera &camera);   // verbatim
    static F32  calcPixelArea(const LLVector4a& center, const LLVector4a& size, LLCamera &camera);   // verbatim

    void        setLight(LLDrawable *drawablep, bool is_light);                       // verbatim

    bool        assertInitialized() const   { const bool is_init = isInit(); if (!is_init) assertInitializedDoError(); return is_init; };
    bool        isInit() const              { return mInitialized; };
    void        assertInitializedDoError() const;

    // Render type enum. Pool types keep Firestorm's LLDrawPool::POOL_* values;
    // CF-CUT(GL): RENDER_TYPE_PASS_* (render passes) are not ported, so the object
    // types (RENDER_TYPE_HUD...) are numbered from 128 instead of LLRenderPass::NUM_RENDER_TYPES.
    enum LLRenderTypeMask
    {
        // Following are pool types (some are also object types)
        RENDER_TYPE_SKY                         = 1,    // LLDrawPool::POOL_SKY
        RENDER_TYPE_WATEREXCLUSION              = 2,    // LLDrawPool::POOL_WATEREXCLUSION
        RENDER_TYPE_WL_SKY                      = 3,    // LLDrawPool::POOL_WL_SKY
        RENDER_TYPE_SIMPLE                      = 4,    // LLDrawPool::POOL_SIMPLE
        RENDER_TYPE_FULLBRIGHT                  = 5,    // LLDrawPool::POOL_FULLBRIGHT
        RENDER_TYPE_BUMP                        = 6,    // LLDrawPool::POOL_BUMP
        RENDER_TYPE_MATERIALS                   = 7,    // LLDrawPool::POOL_MATERIALS
        RENDER_TYPE_GLTF_PBR                    = 8,    // LLDrawPool::POOL_GLTF_PBR
        RENDER_TYPE_TERRAIN                     = 9,    // LLDrawPool::POOL_TERRAIN
        RENDER_TYPE_GRASS                       = 10,   // LLDrawPool::POOL_GRASS
        RENDER_TYPE_GLTF_PBR_ALPHA_MASK         = 11,   // LLDrawPool::POOL_GLTF_PBR_ALPHA_MASK
        RENDER_TYPE_TREE                        = 12,   // LLDrawPool::POOL_TREE
        RENDER_TYPE_ALPHA_MASK                  = 13,   // LLDrawPool::POOL_ALPHA_MASK
        RENDER_TYPE_FULLBRIGHT_ALPHA_MASK       = 14,   // LLDrawPool::POOL_FULLBRIGHT_ALPHA_MASK
        RENDER_TYPE_AVATAR                      = 15,   // LLDrawPool::POOL_AVATAR
        RENDER_TYPE_CONTROL_AV                  = 16,   // LLDrawPool::POOL_CONTROL_AV, Animesh
        RENDER_TYPE_GLOW                        = 17,   // LLDrawPool::POOL_GLOW
        RENDER_TYPE_ALPHA_PRE_WATER             = 18,   // LLDrawPool::POOL_ALPHA_PRE_WATER
        RENDER_TYPE_VOIDWATER                   = 19,   // LLDrawPool::POOL_VOIDWATER
        RENDER_TYPE_WATER                       = 20,   // LLDrawPool::POOL_WATER
        RENDER_TYPE_ALPHA_POST_WATER            = 21,   // LLDrawPool::POOL_ALPHA_POST_WATER
        RENDER_TYPE_ALPHA                       = 22,   // LLDrawPool::POOL_ALPHA
        // pipeline.h: the render passes (= LLRenderPass::PASS_*); the batching code names these.
        RENDER_TYPE_PASS_ALPHA                       = LLRenderPass::PASS_ALPHA,
        RENDER_TYPE_PASS_GLTF_PBR                    = LLRenderPass::PASS_GLTF_PBR,
        RENDER_TYPE_PASS_GLTF_PBR_RIGGED             = LLRenderPass::PASS_GLTF_PBR_RIGGED,
        RENDER_TYPE_PASS_GLTF_PBR_ALPHA_MASK         = LLRenderPass::PASS_GLTF_PBR_ALPHA_MASK,
        RENDER_TYPE_PASS_GLTF_PBR_ALPHA_MASK_RIGGED  = LLRenderPass::PASS_GLTF_PBR_ALPHA_MASK_RIGGED,
        // Following are object types (only used in drawable mRenderType)
        RENDER_TYPE_HUD = 128,
        RENDER_TYPE_VOLUME,
        RENDER_TYPE_PARTICLES,
        RENDER_TYPE_CLOUDS,
        RENDER_TYPE_HUD_PARTICLES,
        NUM_RENDER_TYPES,
        END_RENDER_TYPES = NUM_RENDER_TYPES
    };

    // 0 - NoOcclusion. Always 0 here: there are no GL occlusion queries, so
    // LLOcclusionCullingGroup never issues or reads one.
    static S32  sUseOcclusion;

    // Cached settings (pipeline.cpp refreshCachedSettings), read from gSavedSettings in init().
    static bool RenderDelayCreation;
    static bool FreezeTime;
    static bool WindLightUseAtmosShaders;
    // pipeline.h, verbatim: the render type mask (every type on: Firestorm's default, setAllRenderTypes())
    bool hasRenderType(const U32 type) const;
    static void toggleRenderType(U32 type);
    bool                    mRenderTypeEnabled[NUM_RENDER_TYPES];
    static void toggleRenderTypeControl(U32 type);  // pipeline.cpp, verbatim (FSAllowEEPWaterDerender: LLEnvironment)
    static bool hasRenderTypeControl(U32 type);     // pipeline.cpp, verbatim
    static bool toggleRenderTypeControlNegated(S32 type);   // pipeline.cpp, verbatim (View > Hide Particles)
    static bool sRenderParticles;   // <FS:LO> flag to hold correct, user selected, status of particles
    bool canUseWindLightShaders() const { return true; }   // pipeline.cpp, verbatim
    void addTrianglesDrawn(S32 index_count) { }          // CF-CUT(STATS) (pipeline.cpp: the triangle counter)

    // pipeline.h, verbatim (the bit LLAtmospherics::updateFog() tests). LLPipeline::init() turns every debug feature
    // on (mRenderDebugFeatureMask = 0xffffffff) and nothing here turns one off.
    enum LLRenderDebugFeatureMask
    {
        RENDER_DEBUG_FEATURE_FOG = 0x0020,
    };
    bool hasRenderDebugFeatureMask(const U32 mask) const { return true; }

    // pipeline.cpp init(): RenderReflectionsEnabled (the feature is available: the renderer always reflects). The
    // sky's ambient follows it (LLSettingsVOSky::applySpecial()).
    static bool sReflectionProbesEnabled;
    // pipeline.h, verbatim: RenderReflectionProbeLevel, cached (<FS:Beq/> [FIRE-35070])
    static S32 sReflectionProbeLevel;
    // pipeline.cpp refreshCachedSettings(): the reflection probe settings (the rest are read in init())
    static void refreshCachedSettings();
    // pipeline.h, verbatim: Firestorm's reflection probes (port/llreflectionmapmanager: the renderer captures them)
    LLReflectionMapManager mReflectionMapManager;
    // CF-CUT(MIRRORS): Firestorm's hero probes (mirrors) are not ported: never a mirror pass, no mirror plane
    // (llheroprobemanager.h's members, verbatim types).
    struct HeroProbeManagerSeam
    {
        bool isMirrorPass() const { return false; }
        LLVector3 mMirrorPosition;
        LLVector3 mMirrorNormal;
    };
    HeroProbeManagerSeam mHeroProbeManager;

    static bool sShowHUDAttachments;
    static bool             sPickAvatar;        // pipeline.h, verbatim (the world pick's avatar pass)        // pipeline.h, verbatim (View > Show HUD Attachments)   // CF-CUT(GL): true (the renderer always draws the atmosphere)

    static S32  sCompiles;          // pipeline.cpp; LLVOVolume::updateGeometry() counts compiles
    static bool sDynamicLOD;        // RenderDynamicLOD, read in init()
    static bool sImpostorRender;    // always false: CF-CUT(GL) no impostor render pass (generateImpostor)
    static F32  sVolumeSAFrame;     // ZK LBG: volume surface area rebuilt this frame, reset in postSort()

    bool                    mInitialized;

protected:
    // Firestorm's queues (pipeline.h)
    LLDrawable::drawable_list_t     mBuildQ1; // priority
    LLDrawable::drawable_vector_t   mMovedList;
    LLDrawable::drawable_vector_t   mMovedBridge;      // CF-CUT(GL): spatial bridges never exist; kept so updateGeom() is verbatim
    LLDrawable::drawable_vector_t   mShiftList;
    LLDrawable::drawable_set_t      mRetexturedList;
    LLDrawable::drawable_vector_t   mPartitionQ;       // drawables that need to update their spatial partition radius
    LLViewerObject::vobj_list_t     mCreateQ;

    LLDrawable::drawable_set_t      mLights;            // Firestorm: all lights (setLight())

public:
    // pipeline.h, verbatim: the lights near the camera (calcNearbyLights()), closest first
    struct Light
    {
        Light(LLDrawable* ptr, F32 d, F32 f = 0.0f)
            : drawable(ptr),
              dist(d),
              fade(f)
        {}
        LLPointer<LLDrawable> drawable;
        F32 dist;
        F32 fade;
        struct compare
        {
            bool operator()(const Light& a, const Light& b) const
            {
                if ( a.dist < b.dist )
                    return true;
                else if ( a.dist > b.dist )
                    return false;
                else
                    return a.drawable < b.drawable;
            }
        };
    };
    typedef std::set< Light, Light::compare > light_set_t;

    light_set_t                     mNearbyLights; // lights near camera
    static bool                     sRenderAttachedLights;      // RenderAttachedLights
    static bool                     sRenderAttachedParticles;   // RenderAttachedParticles (llviewerpartsim.cpp)
    static bool                     sRenderingHUDs;             // CF-CUT(GL): never true (the renderer draws the HUD)
    static bool                     sRenderTransparentWater;    // RenderTransparentWater (the water patches' grid, the water draw)
    static void updateRenderTransparentWater();                 // pipeline.cpp, verbatim
    void calcNearbyLights(LLCamera& camera);                    // pipeline.cpp, verbatim

    // pipeline.h, verbatim: the two projectors that cast shadows. renderDeferredLighting() picks the targets
    // (setupSpotLight()); the shadow pass (generateSunShadow()) fades the shadowed ones over to them.
    LLPointer<LLDrawable>           mShadowSpotLight[2];
    F32                             mSpotLightFade[2] = { 1.f, 1.f };   // LLPipeline::LLPipeline(): 1
    LLPointer<LLDrawable>           mTargetShadowSpotLight[2];
protected:

    // pipeline.h, verbatim: spatial groups queued for a geometry rebuild (markRebuild(LLSpatialGroup*)); the last
    // frame's are kept for a frame (mGroupSaveQ1).
    std::vector<LLPointer<LLSpatialGroup> > mGroupQ1;
    std::vector<LLPointer<LLSpatialGroup> > mGroupSaveQ1;
    bool                            mGroupQ1Locked;

    // pipeline.h, verbatim: spatial groups to rebuild (markRebuild(LLSpatialGroup*)) and to rebuild in place.
    std::vector<LLPointer<LLSpatialGroup> > mMeshDirtyGroup;

    // libcrystalfrost: LLGLUpdate::sGLQ stand-in (see markGLRebuild()), in push order, plus membership (LLGLUpdate::mInQ).
    std::list<LLPointer<LLViewerObject> > mGLQ;
    std::unordered_set<LLViewerObject*> mGLQSet;
};

extern LLPipeline gPipeline;
extern bool gCubeSnapshot;    // pipeline.h, verbatim (llviewerdisplay.cpp; never true here)

#endif // LL_PIPELINE_H
