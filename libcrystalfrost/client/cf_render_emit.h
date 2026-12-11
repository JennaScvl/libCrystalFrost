/*
 * libcrystalfrost - the render bridge (cf::render::Bridge, port/cf_render_bridge.h)
 * that turns the ported Firestorm object layer's drawables into the C API's
 * object, attachment, avatar and geometry events.
 *
 * The ported pipeline (port/seams/pipeline.cpp, lldrawable.cpp, llvovolume.cpp,
 * llvoavatar.cpp, llviewerjointattachment.cpp) calls the hooks where Firestorm
 * would build or move GL geometry. The emitter only records what changed
 * (drawables to refresh, avatars whose appearance may have changed); flush(),
 * once per display frame after LLPipeline::stateSort(), reads the ported
 * objects and pushes the events in the order the renderer expects:
 *   CF_EVENT_SKIN / CF_EVENT_GEOMETRY (before first use), CF_EVENT_OBJECTS_UPDATED,
 *   CF_EVENT_AVATARS_UPDATED, CF_EVENT_AVATAR_APPEARANCE, CF_EVENT_ATTACHMENTS_UPDATED,
 *   CF_EVENT_ATTACHMENTS_REMOVED, CF_EVENT_AVATARS_REMOVED, CF_EVENT_OBJECTS_REMOVED,
 *   CF_EVENT_GEOMETRY_RELEASED.
 *
 * What Firestorm does on the GPU side is done here: packing LLVolume faces into
 * shared geometry (raw texture coordinates, planar mapping projected, tangents
 * for normal-mapped faces, skin weights and the bind shape for rigged meshes),
 * and classifying each face (LLPipeline::getPoolTypeFromTE, LLFace::canRenderAsMask,
 * the legacy material's alpha mode, bakes on mesh).
 *
 * Network thread only.
 *
 * This library is derived from the Firestorm viewer and is licensed under
 * the GNU Lesser General Public License, version 2.1.
 */
#pragma once

#include <map>
#include <memory>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <vector>

#include "cf_animation_emit.h"
#include "cf_render_bridge.h"
#include "libcrystalfrost.h"

#include "llpointer.h"
#include "lluuid.h"

class LLDrawable;
class LLSpatialGroup;
class LLVertexBuffer;
class LLMeshSkinInfo;
class LLVolume;
class LLVOAvatar;
class LLVOVolume;

namespace cf
{
    // Motion (CF_EVENT_FRAME): the world-axis angular velocity (rad/s) that turned `from` into `to` over dt seconds;
    // both Unity quaternions (to = d * from). Zero for dt <= 0 or > 0.25 s.
    LLVector3 unityTurnRate(const LLQuaternion& from, const LLQuaternion& to, F64 dt);

    class Appearance;
    namespace textures
    {
        class Fetcher;
    }

    class RenderEmitter final : public render::Bridge
    {
    public:
        RenderEmitter();
        ~RenderEmitter() override;

        // `fetcher` supplies the face and bake textures handed to the renderer; `definitions` the
        // system avatar body definitions (morph order). Both must outlive the emitter.
        void init(textures::Fetcher* fetcher, const Appearance* definitions, const std::string& data_dir);

        // cf::render::Bridge
        void onDrawableCreated(LLDrawable* drawable) override;
        void onDrawableGeometry(LLDrawable* drawable) override;
        void onDrawableMoved(LLDrawable* drawable) override;
        void onDrawableActiveChanged(LLDrawable* drawable) override;
        void onDrawableTextured(LLDrawable* drawable) override;
        void onDrawableRemoved(LLDrawable* drawable) override;
        void onAvatarSkeleton(LLVOAvatar* avatar) override;
        void onJointOverridesChanged(LLVOAvatar* avatar) override;
        void onAttached(LLVOAvatar* avatar, LLViewerObject* object, LLViewerJointAttachment* attachment_point,
                        LLJoint* parent_joint, const LLVector3& local_pos, const LLQuaternion& local_rot) override;
        void onDetached(LLViewerObject* object, LLViewerJointAttachment* attachment_point) override;
        void onAttachmentVisibility(LLViewerObject* object, LLViewerJointAttachment* attachment_point, bool visible) override;

        U32  newOcclusionQuery() override;
        void releaseOcclusionQuery(U32 query) override;
        void issueOcclusionQuery(U32 query, const LLVector4a& center, const LLVector4a& half_size,
                                 bool depth_clamp) override;
        bool occlusionResult(U32 query, bool& visible, U32& frames_waited) override;
        bool isOccludedByRenderer(LLDrawable* drawable) override;

        // Batched geometry (CF_EVENT_BATCH_*): Firestorm's spatial groups.
        void onVertexBufferDestroyed(const LLVertexBuffer* buffer) override;
        void onSpatialGroupRebuilt(LLSpatialGroup* group, bool mesh_only) override;
        void onSpatialGroupDestroyed(LLSpatialGroup* group) override;
        void onSpatialGroupDrawsCleared(LLSpatialGroup* group) override;
        void releaseAllBatches();   // reset(): every batch group and buffer released, no matrix read

        // Renderer animation (cf_animation_emit.h): the motion hooks go to the animation emitter.
        void onMotionCommand(LLVOAvatar* avatar, const LLUUID& id, S32 op, F32 start_offset) override;
        void onMotionsFlush(LLVOAvatar* avatar) override;
        void onGroundUnderPelvis(LLVOAvatar* avatar, const LLVector3d& ground, const LLVector3& normal) override;
        bool ownsVisualParams(const LLCharacter* character) override;
        AnimationEmitter& animation() { return mAnimation; }

        // Network thread: one rendered frame's occlusion answers (cf_set_occlusion_results), and the objects the
        // renderer found hidden (cf_set_occluded_objects, the complete set).
        void applyOcclusionResults(const std::vector<cf_occlusion_result>& results);
        void setOccludedObjects(const std::vector<U32>& object_ids);

        // A texture finished decoding (its alpha is known): faces waiting for it are re-sent.
        void onTextureReady(const LLUUID& texture_id, bool alpha_changed);

        // Texture budget (cf_textures): each shown object's on-screen area from the camera now, as the virtual size of
        // the textures it holds (Firestorm's LLFace::getTextureVirtualSize, updated every frame there).
        void refreshTextureStats();

        // Motion (CF_EVENT_FRAME): the clock time of the frame being flushed (QueryPerformanceCounter seconds), for
        // the rates the library measures itself (avatar turning).
        void setFrameClock(F64 seconds) { mFrameClock = seconds; }

        // End of each display frame: refresh what changed and push the events.
        void flush();

        // The render-clock motion key of an object's linkset (cf_camera_object.motion_key): the batch matrix key of
        // its root drawable's world matrix when that root is active (as emitMotion() keys CF_EVENT_OBJECT_MOTION),
        // a shown avatar's avatar_id, else 0.
        U64 motionKey(LLViewerObject* object) const;

        // Logout, after every object is gone: forget everything (geometry keys and skins start over).
        void reset();

        // The agent moved into another region (a teleport or a crossing; process_agent_movement_complete, after
        // gObjectList.shiftObjects(shift), SL axes): CF_EVENT_ORIGIN_SHIFT at this frame's flush(), before its records, and the
        // per-object records whose agent-space matrices moved without a move hook are sent again.
        void onOriginShift(const LLVector3& shift, U64 agent_region, bool teleport);

        // cf_debug_dump_attachments(): every avatar's attachments from the ported classes, as warnings.
        void dumpAttachments();

    private:
        struct Item;
        struct ShapeKey;
        struct Shape;
        struct Geometry;
        struct Skin;
        struct Outputs;

        Item*  find(LLDrawable* drawable);
        Item&  itemFor(LLDrawable* drawable);
        void   markDirty(LLDrawable* drawable, bool with_children);
        void   markLinksetDirty(LLViewerObject* object);
        void   hide(Item& item);
        void   releaseTextures(Item& item);
        void   releaseBakes(Item& item);

        void   refreshVolume(Item& item, Outputs& out);
        void   refreshBatchedAttachment(Item& item, Outputs& out, LLVOVolume* vobj, LLViewerObject* root,
                                        const Item& avatar_item, S32 point);
        void   refreshAvatar(Item& item, std::vector<U8>& avatars);
        bool   buildAppearance(LLVOAvatar* avatar, Item& item, std::vector<U8>& payload);
        bool   prepareDynamics(LLVOAvatar* avatar, Item& item);
        void   syncDynamics(LLVOAvatar* avatar, Item& item);
        bool   buildMotions(LLVOAvatar* avatar, Item& item, std::vector<U8>& payload);
        U32    animationKey(const LLUUID& id);
        std::vector<AnimationEmitter::Shown> shownAvatars() const;   // renderer animation: the avatars the renderer has

        Geometry* acquireGeometry(LLVolume* volume, const LLMeshSkinInfo* skin, const std::vector<F32>& mapping,
                                  bool tangents);
        void      releaseGeometry(U64 key);
        void      emitGeometry(const Geometry& geometry);
        const Skin* skinFor(const LLMeshSkinInfo* info);
        void      sendSkin(const Skin* skin);
        void      waitFor(const LLUUID& texture_id, LLDrawable* drawable);

        void   dumpObject(LLViewerObject* object, bool root, const std::string& indent);

        // Batched geometry (see the .cpp, "Batched geometry").
        struct BatchGroup;
        struct BatchMatrix;
        struct SkinSpan;
        struct FlexBuffer;
        static bool isBatched(LLSpatialGroup* group);
        void   flushBatches();
        void   emitBatchGroup(LLSpatialGroup* group, BatchGroup& batch);
        void   emitBatchBuffer(const LLVertexBuffer* buffer, U64 id, const std::vector<cf_batch_range>& ranges,
                               const std::vector<std::vector<U32>>& shadow_runs, const std::vector<SkinSpan>& skins,
                               const FlexBuffer* flex, const std::vector<cf_batch_range>& bump_ranges);
        void   collectFlex(LLSpatialGroup* group, const std::vector<const LLVertexBuffer*>& buffers,
                           std::vector<FlexBuffer>& out);
        void   releaseBatchRefs(LLSpatialGroup* group, BatchGroup& batch);
        void   emitBatchMatrices();
        void   emitBatchVisible();

        // Render-clock motion (CF_EVENT_OBJECT_MOTION, CF_EVENT_AVATAR_ROOTS, CF_EVENT_MOTION_REGIONS): the state
        // the renderer runs Firestorm's per-frame motion from, sent when it changes.
        void   emitMotion();
        std::unordered_map<U64, cf_object_motion>       mMotionSent;      // by key: the record last sent
        std::unordered_map<U64, cf_avatar_root>         mAvatarRootSent;  // by avatar id: the record last sent
        std::vector<U8>                                 mMotionRegionsSent;
        cf_origin_shift                                 mOriginShift{};          // onOriginShift(), sent at flush()
        bool                                            mOriginShiftPending = false;

        AnimationEmitter                                mAnimation;     // renderer animation, after the rest of flush()

        textures::Fetcher*                              mFetcher = nullptr;
        const Appearance*                               mDefinitions = nullptr;
        std::string                                     mDataDir;

        std::unordered_map<LLDrawable*, std::unique_ptr<Item>> mItems;
        std::vector<LLDrawable*>                        mDirty;
        std::map<LLUUID, std::vector<LLDrawable*>>      mWaitingTextures;

        std::map<ShapeKey, std::unique_ptr<Shape>>      mShapes;
        std::map<std::vector<U64>, std::unique_ptr<Geometry>> mGeometries;   // by GeometryKey (see .cpp)
        std::unordered_map<U64, Geometry*>              mGeometryByKey;
        std::map<const LLMeshSkinInfo*, std::unique_ptr<Skin>> mSkins;

        std::vector<U32>                                mRemovedObjects;
        std::vector<U32>                                mRemovedAttachments;
        std::vector<U32>                                mRemovedAvatars;
        std::vector<U64>                                mReleasedGeometry;

        U64                                             mNextGeometryKey = 1;
        U64                                             mNextShapeId = 1;
        U64                                             mNextSkinKey = 1;
        U32                                             mNextObjectId = 1;
        std::vector<cf_object_key_entry>                mNewObjectKeys;     // ids handed out since the last flush
        void assignObjectId(Item& item);
        F64                                             mFrameClock = 0.0;      // setFrameClock()
        F64                                             mLastAppearancePoll = 0.0;
        std::map<LLUUID, U32>                           mAnimationKeys;      // CF_EVENT_ANIMATION sent

        struct OcclusionQuery
        {
            U32  issuedFrame = 0;       // renderer frame (mRendererFrame) when issued
            bool answered = false;
            bool visible = true;
        };
        std::unordered_map<U32, OcclusionQuery>         mOcclusionQueries;
        std::vector<U8>                                 mPendingOcclusionQueries;  // cf_occlusion_query, this frame
        S32                                             mPendingOcclusionCount = 0;
        U32                                             mNextOcclusionQuery = 1;
        U32                                             mRendererFrame = 0;
        std::unordered_set<U32>                         mOccludedObjects;
        U32                                             mNextAnimationKey = 1;
        std::vector<U8>                                 mLastHud;           // the last CF_EVENT_HUD payload sent

        // Batched geometry
        std::unordered_map<LLSpatialGroup*, std::unique_ptr<BatchGroup>> mBatchGroups;
        std::unordered_map<const LLVertexBuffer*, U64>  mBatchBufferIds;    // buffers the renderer has
        std::unordered_map<const void*, std::unique_ptr<BatchMatrix>> mBatchMatrices; // model and texture matrices in use
        std::map<LLUUID, std::unordered_set<LLSpatialGroup*>> mBatchTextureGroups;     // texture -> groups drawing it
        std::vector<U64>                                mReleasedBatchBuffers;
        std::vector<U32>                                mReleasedBatchGroups;
        std::vector<U32>                                mLastBatchVisible;
        U32                                             mNextBatchGroupId = 1;
        U64                                             mNextBatchBufferId = 1;
    };
}
