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
#include "llrender.h"
#include "lldrawpool.h"
#include "llreflectionmapmanager.h"

#define SG_STATE_INHERIT_MASK (OCCLUDED)

class LLCamera;
class LLCullResult;
class LLSpatialGroup;
class LLSpatialPartition;
class LLSpatialBridge;
class LLTextureEntry;
class LLViewerObject;
class LLViewerTexture;

extern bool gShiftFrame;

class LLPipeline
{
public:
    LLPipeline();
    ~LLPipeline();

    void init();
    void cleanup();

    void update(F32 max_dtime);

    // Object related methods
    void markVisible(LLDrawable *drawablep, LLCamera& camera);
    void markMoved(LLDrawable *drawablep, bool damped_motion = false);
    void markShift(LLDrawable *drawablep);
    void markTextured(LLDrawable *drawablep);
    void markRebuild(LLDrawable *drawablep, LLDrawable::EDrawableFlags flag = LLDrawable::REBUILD_ALL);
    void markPartitionMove(LLDrawable* drawablep);

    //get the object between start and end that's closest to start.
    LLViewerObject* lineSegmentIntersectInWorld(const LLVector4a& start, const LLVector4a& end,
                                                bool pick_transparent,
                                                bool pick_rigged,
                                                bool pick_unselectable,
                                                bool pick_reflection_probe,
                                                S32* face_hit,                          // return the face hit
                                                S32* gltf_node_hit = nullptr,
                                                S32* gltf_primitive_hit = nullptr,
                                                LLVector4a* intersection = NULL,         // return the intersection point
                                                LLVector2* tex_coord = NULL,            // return the texture coordinates of the intersection point
                                                LLVector4a* normal = NULL,               // return the surface normal at the intersection point
                                                LLVector4a* tangent = NULL             // return the surface tangent at the intersection point
        );

    LLViewerObject* lineSegmentIntersectInHUD(const LLVector4a& start, const LLVector4a& end,
                                              bool pick_transparent,
                                              S32* face_hit,                          // return the face hit
                                              LLVector4a* intersection = NULL,         // return the intersection point
                                              LLVector2* tex_coord = NULL,            // return the texture coordinates of the intersection point
                                              LLVector4a* normal = NULL,               // return the surface normal at the intersection point
                                              LLVector4a* tangent = NULL             // return the surface tangent at the intersection point
        );

    // Something about these textures has changed.  Dirty them.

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


    void        markRebuild(LLSpatialGroup* group);
    void        markMeshDirty(LLSpatialGroup* group);
    void        markOccluder(LLSpatialGroup* group);
    void        markNotCulled(LLSpatialGroup* group, LLCamera& camera);
    LLSpatialPartition* getSpatialPartition(LLViewerObject* vobj);
    static U32  getPoolTypeFromTE(const LLTextureEntry* te, LLViewerTexture* imagep);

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

    static LLRender::eTexIndex sRenderHighlightTextureChannel;
    static bool sRenderGlow;
    static bool sRenderHighlight;
    static bool sRenderScriptedBeacons;
    static bool sRenderScriptedTouchBeacons;
    static bool getRenderScriptedBeacons()      { return sRenderScriptedBeacons; }
    static bool getRenderScriptedTouchBeacons() { return sRenderScriptedTouchBeacons; }
    bool shadersLoaded()                        { return assertInitialized(); }
    static F32  RenderAutoHideSurfaceAreaLimit;
    LLCullResult*  mMainCull;
    static LLCullResult* sCull;
    S32 mNumVisibleNodes = 0;

    void        updateCull(LLCamera& camera);
    void        grabReferences(LLCullResult& result);
    void        doOcclusion(LLCamera& camera);

    void        stateSort(LLCamera& camera);
    void        stateSort(LLSpatialGroup* group, LLCamera& camera);
    void        stateSort(LLSpatialBridge* bridge, LLCamera& camera, bool fov_changed = false);
    void        stateSort(LLDrawable* drawablep, LLCamera& camera);
    void        postSort(LLCamera& camera);
    void        rebuildPriorityGroups();

    static F32  calcPixelArea(LLVector3 center, LLVector3 size, LLCamera &camera);
    static F32  calcPixelArea(const LLVector4a& center, const LLVector4a& size, LLCamera &camera);

    void        setLight(LLDrawable *drawablep, bool is_light);

    bool        assertInitialized() const   { const bool is_init = isInit(); if (!is_init) assertInitializedDoError(); return is_init; };
    bool        isInit() const              { return mInitialized; };
    void        assertInitializedDoError() const;

    enum LLRenderTypeMask
    {
        // Following are pool types (some are also object types)
        RENDER_TYPE_SKY                         = 1,
        RENDER_TYPE_WATEREXCLUSION              = 2,
        RENDER_TYPE_WL_SKY                      = 3,
        RENDER_TYPE_SIMPLE                      = 4,
        RENDER_TYPE_FULLBRIGHT                  = 5,
        RENDER_TYPE_BUMP                        = 6,
        RENDER_TYPE_MATERIALS                   = 7,
        RENDER_TYPE_GLTF_PBR                    = 8,
        RENDER_TYPE_TERRAIN                     = 9,
        RENDER_TYPE_GRASS                       = 10,
        RENDER_TYPE_GLTF_PBR_ALPHA_MASK         = 11,
        RENDER_TYPE_TREE                        = 12,
        RENDER_TYPE_ALPHA_MASK                  = 13,
        RENDER_TYPE_FULLBRIGHT_ALPHA_MASK       = 14,
        RENDER_TYPE_AVATAR                      = 15,
        RENDER_TYPE_CONTROL_AV                  = 16,
        RENDER_TYPE_GLOW                        = 17,
        RENDER_TYPE_ALPHA_PRE_WATER             = 18,
        RENDER_TYPE_VOIDWATER                   = 19,
        RENDER_TYPE_WATER                       = 20,
        RENDER_TYPE_ALPHA_POST_WATER            = 21,
        RENDER_TYPE_ALPHA                       = 22,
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

    static S32  sUseOcclusion;

    static bool RenderDelayCreation;
    static bool FreezeTime;
    static bool WindLightUseAtmosShaders;
    bool hasRenderType(const U32 type) const;
    static void toggleRenderType(U32 type);
    bool                    mRenderTypeEnabled[NUM_RENDER_TYPES];
    static void toggleRenderTypeControl(U32 type);
    static bool hasRenderTypeControl(U32 type);
    static bool toggleRenderTypeControlNegated(S32 type);
    static bool sRenderParticles;   // <FS:LO> flag to hold correct, user selected, status of particles
    bool canUseWindLightShaders() const { return true; }
    void addTrianglesDrawn(S32 index_count) { }

    enum LLRenderDebugFeatureMask
    {
        RENDER_DEBUG_FEATURE_FOG = 0x0020,
    };
    bool hasRenderDebugFeatureMask(const U32 mask) const { return true; }

    static bool sReflectionProbesEnabled;
    static S32 sReflectionProbeLevel;
    static void refreshCachedSettings();
    LLReflectionMapManager mReflectionMapManager;
    struct HeroProbeManagerSeam
    {
        bool isMirrorPass() const { return false; }
        LLVector3 mMirrorPosition;
        LLVector3 mMirrorNormal;
    };
    HeroProbeManagerSeam mHeroProbeManager;

    static bool sShowHUDAttachments;
    static bool             sPickAvatar;

    static S32  sCompiles;
    static bool sDynamicLOD;
    static bool sImpostorRender;
    static F32  sVolumeSAFrame;

    bool                    mInitialized;

protected:
    LLDrawable::drawable_list_t     mBuildQ1; // priority
    LLDrawable::drawable_vector_t   mMovedList;
    LLDrawable::drawable_vector_t   mMovedBridge;
    LLDrawable::drawable_vector_t   mShiftList;
    LLDrawable::drawable_set_t      mRetexturedList;
    LLDrawable::drawable_vector_t   mPartitionQ;       // drawables that need to update their spatial partition radius
    LLViewerObject::vobj_list_t     mCreateQ;

    LLDrawable::drawable_set_t      mLights;

public:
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
    static bool                     sRenderAttachedLights;
    static bool                     sRenderAttachedParticles;
    static bool                     sRenderingHUDs;
    static bool                     sRenderTransparentWater;
    static void updateRenderTransparentWater();
    void calcNearbyLights(LLCamera& camera);

    LLPointer<LLDrawable>           mShadowSpotLight[2];
    F32                             mSpotLightFade[2] = { 1.f, 1.f };
    LLPointer<LLDrawable>           mTargetShadowSpotLight[2];
protected:

    std::vector<LLPointer<LLSpatialGroup> > mGroupQ1;
    std::vector<LLPointer<LLSpatialGroup> > mGroupSaveQ1;
    bool                            mGroupQ1Locked;

    std::vector<LLPointer<LLSpatialGroup> > mMeshDirtyGroup;

    std::list<LLPointer<LLViewerObject> > mGLQ;
    std::unordered_set<LLViewerObject*> mGLQSet;
};

extern LLPipeline gPipeline;
extern bool gCubeSnapshot;

#endif
