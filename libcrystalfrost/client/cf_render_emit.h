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

        void init(textures::Fetcher* fetcher, const Appearance* definitions, const std::string& data_dir);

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

        void onVertexBufferDestroyed(const LLVertexBuffer* buffer) override;
        void onSpatialGroupRebuilt(LLSpatialGroup* group, bool mesh_only) override;
        void onSpatialGroupDestroyed(LLSpatialGroup* group) override;
        void onSpatialGroupDrawsCleared(LLSpatialGroup* group) override;
        void releaseAllBatches();

        void onMotionCommand(LLVOAvatar* avatar, const LLUUID& id, S32 op, F32 start_offset) override;
        void onMotionsFlush(LLVOAvatar* avatar) override;
        void onGroundUnderPelvis(LLVOAvatar* avatar, const LLVector3d& ground, const LLVector3& normal) override;
        bool ownsVisualParams(const LLCharacter* character) override;
        AnimationEmitter& animation() { return mAnimation; }

        void applyOcclusionResults(const std::vector<cf_occlusion_result>& results);
        void setOccludedObjects(const std::vector<U32>& object_ids);

        void onTextureReady(const LLUUID& texture_id, bool alpha_changed);

        void refreshTextureStats();

        void setFrameClock(F64 seconds) { mFrameClock = seconds; }

        void flush();

        U64 motionKey(LLViewerObject* object) const;

        void reset();

        void onOriginShift(const LLVector3& shift, U64 agent_region, bool teleport);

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
        std::vector<AnimationEmitter::Shown> shownAvatars() const;

        Geometry* acquireGeometry(LLVolume* volume, const LLMeshSkinInfo* skin, const std::vector<F32>& mapping,
                                  bool tangents);
        void      releaseGeometry(U64 key);
        void      emitGeometry(const Geometry& geometry);
        const Skin* skinFor(const LLMeshSkinInfo* info);
        void      sendSkin(const Skin* skin);
        void      waitFor(const LLUUID& texture_id, LLDrawable* drawable);

        void   dumpObject(LLViewerObject* object, bool root, const std::string& indent);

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

        void   emitMotion();
        std::unordered_map<U64, cf_object_motion>       mMotionSent;
        std::unordered_map<U64, cf_avatar_root>         mAvatarRootSent;
        std::vector<U8>                                 mMotionRegionsSent;
        cf_origin_shift                                 mOriginShift{};
        bool                                            mOriginShiftPending = false;

        AnimationEmitter                                mAnimation;

        textures::Fetcher*                              mFetcher = nullptr;
        const Appearance*                               mDefinitions = nullptr;
        std::string                                     mDataDir;

        std::unordered_map<LLDrawable*, std::unique_ptr<Item>> mItems;
        std::vector<LLDrawable*>                        mDirty;
        std::map<LLUUID, std::vector<LLDrawable*>>      mWaitingTextures;

        std::map<ShapeKey, std::unique_ptr<Shape>>      mShapes;
        std::map<std::vector<U64>, std::unique_ptr<Geometry>> mGeometries;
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
        std::vector<cf_object_key_entry>                mNewObjectKeys;
        void assignObjectId(Item& item);
        F64                                             mFrameClock = 0.0;
        F64                                             mLastAppearancePoll = 0.0;
        std::map<LLUUID, U32>                           mAnimationKeys;

        struct OcclusionQuery
        {
            U32  issuedFrame = 0;
            bool answered = false;
            bool visible = true;
        };
        std::unordered_map<U32, OcclusionQuery>         mOcclusionQueries;
        std::vector<U8>                                 mPendingOcclusionQueries;
        S32                                             mPendingOcclusionCount = 0;
        U32                                             mNextOcclusionQuery = 1;
        U32                                             mRendererFrame = 0;
        std::unordered_set<U32>                         mOccludedObjects;
        U32                                             mNextAnimationKey = 1;
        std::vector<U8>                                 mLastHud;

        std::unordered_map<LLSpatialGroup*, std::unique_ptr<BatchGroup>> mBatchGroups;
        std::unordered_map<const LLVertexBuffer*, U64>  mBatchBufferIds;
        std::unordered_map<const void*, std::unique_ptr<BatchMatrix>> mBatchMatrices;
        std::map<LLUUID, std::unordered_set<LLSpatialGroup*>> mBatchTextureGroups;
        std::vector<U64>                                mReleasedBatchBuffers;
        std::vector<U32>                                mReleasedBatchGroups;
        std::vector<U32>                                mLastBatchVisible;
        U32                                             mNextBatchGroupId = 1;
        U64                                             mNextBatchBufferId = 1;
    };
}
