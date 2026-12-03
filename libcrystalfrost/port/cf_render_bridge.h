/*
 * libcrystalfrost - render bridge: where the ported Firestorm pipeline hands
 * drawables to the Unity renderer.
 *
 * In Firestorm, LLPipeline turns LLDrawables into GL draw calls. In
 * libcrystalfrost the LLPipeline seam (port/seams/pipeline.cpp) keeps
 * Firestorm's queues and per-frame order and calls this bridge at the
 * points where Firestorm would touch the GPU. The default bridge does
 * nothing; the session installs cf::RenderEmitter (client/cf_render_emit.cpp),
 * which turns these calls into the C API's renderer events.
 *
 * All calls happen on the network thread (llcommon's main thread).
 *
 * This library is derived from the Firestorm viewer and is licensed under
 * the GNU Lesser General Public License, version 2.1.
 */
#pragma once

#include "stdtypes.h"   // U32

class LLCharacter;
class LLDrawable;
class LLJoint;
class LLVertexBuffer;
class LLSpatialGroup;
class LLQuaternion;
class LLUUID;
class LLVector3;
class LLVector3d;
class LLVector4a;
class LLViewerJointAttachment;
class LLViewerObject;
class LLVOAvatar;

namespace cf
{
    namespace render
    {
        class Bridge
        {
        public:
            virtual ~Bridge() = default;

            virtual void onDrawableCreated(LLDrawable* drawable) {}

            virtual void onDrawableGeometry(LLDrawable* drawable) {}

            virtual void onDrawableMoved(LLDrawable* drawable) {}

            virtual void onDrawableActiveChanged(LLDrawable* drawable) {}

            virtual void onDrawableTextured(LLDrawable* drawable) {}

            virtual void onDrawableRemoved(LLDrawable* drawable) {}

            //----------------------------------------------------------------------------------------------
            //----------------------------------------------------------------------------------------------

            virtual U32 newOcclusionQuery() { return 0; }
            virtual void releaseOcclusionQuery(U32 query) {}

            virtual void issueOcclusionQuery(U32 query, const LLVector4a& center, const LLVector4a& half_size,
                                             bool depth_clamp) {}

            virtual bool occlusionResult(U32 query, bool& visible, U32& frames_waited) { frames_waited = 0; return false; }

            virtual bool isOccludedByRenderer(LLDrawable* drawable) { return false; }

            //----------------------------------------------------------------------------------------------
            //----------------------------------------------------------------------------------------------

            virtual void onAvatarSkeleton(LLVOAvatar* avatar) {}

            virtual void onJointOverridesChanged(LLVOAvatar* avatar) {}

            virtual void onAttached(LLVOAvatar* avatar, LLViewerObject* object, LLViewerJointAttachment* attachment_point,
                                    LLJoint* parent_joint, const LLVector3& local_pos, const LLQuaternion& local_rot) {}

            virtual void onDetached(LLViewerObject* object, LLViewerJointAttachment* attachment_point) {}

            virtual void onAttachmentVisibility(LLViewerObject* object, LLViewerJointAttachment* attachment_point, bool visible) {}

            //----------------------------------------------------------------------------------------------
            //----------------------------------------------------------------------------------------------

            virtual void onVertexBufferDestroyed(const LLVertexBuffer* buffer) {}

            virtual void onSpatialGroupRebuilt(LLSpatialGroup* group, bool mesh_only) {}

            virtual void onSpatialGroupDestroyed(LLSpatialGroup* group) {}

            virtual void onSpatialGroupDrawsCleared(LLSpatialGroup* group) {}

            //----------------------------------------------------------------------------------------------
            //----------------------------------------------------------------------------------------------

            enum MotionOp { MOTION_START = 1, MOTION_STOP = 2, MOTION_STOP_IMMEDIATE = 3 };

            virtual void onMotionCommand(LLVOAvatar* avatar, const LLUUID& id, S32 op, F32 start_offset) {}

            virtual void onMotionsFlush(LLVOAvatar* avatar) {}

            virtual void onGroundUnderPelvis(LLVOAvatar* avatar, const LLVector3d& ground, const LLVector3& normal) {}

            virtual bool ownsVisualParams(const LLCharacter* character) { return false; }
        };

        class MotionScope
        {
        public:
            MotionScope();
            ~MotionScope();
            MotionScope(const MotionScope&) = delete;
            MotionScope& operator=(const MotionScope&) = delete;
        };
        bool inMotionScope();

        Bridge& bridge();

        void setBridge(Bridge* bridge);
    }
}
