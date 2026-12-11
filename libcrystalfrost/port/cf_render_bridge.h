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

            // LLPipeline::createObject(): the object got its drawable (createDrawable)
            // and was queued for a full rebuild.
            virtual void onDrawableCreated(LLDrawable* drawable) {}

            // The drawable's geometry is ready. The rebuild flags that were set
            // (LLDrawable::REBUILD_*) are still on the drawable.
            // - Non-volume drawables: LLPipeline::updateDrawableGeom(), after
            //   LLViewerObject::updateGeometry() finished (the drawable is BUILT).
            // - Volumes (drawable->getVOVolume()): later in the frame, from the
            //   LLVolumeGeometryManager::rebuildGeom() (its face-list loop)
            //   (LLPipeline::stateSort() -> postSort() -> rebuildPriorityGroups()),
            //   only once rebuildGeom()'s checks pass: a mesh's asset is loaded and its
            //   skin info is loaded or known to be absent. Read from the LLVOVolume:
            //   getVolume() (LLVolume at getLOD()), getRelativeXform() /
            //   getRelativeXformInvTrans(), the TEs (getTE(), materials), getSkinInfo()
            //   with the drawable's RIGGED state and getAvatar()/getControlAvatar(), and
            //   mTextureAnimp. REBUILD_ALL is cleared right after the call, as
            //   rebuildGeom() does.
            virtual void onDrawableGeometry(LLDrawable* drawable) {}

            // LLDrawable::updateXform(): mXform holds the new (possibly damped)
            // transform; root = agent space, child = parent-relative.
            virtual void onDrawableMoved(LLDrawable* drawable) {}

            // LLDrawable::makeActive()/makeStatic(): the ACTIVE state changed (children report their own).
            virtual void onDrawableActiveChanged(LLDrawable* drawable) {}

            // LLPipeline::updateMove(): drawable was on the retextured list.
            virtual void onDrawableTextured(LLDrawable* drawable) {}

            // LLPipeline::unlinkDrawable(): drawable is dead; drop anything held for it.
            virtual void onDrawableRemoved(LLDrawable* drawable) {}

            //----------------------------------------------------------------------------------------------
            // Occlusion (LLOcclusionCullingGroup). Firestorm draws each group's box against the depth buffer
            // in a GL occlusion query and reads the result back on a later frame; the renderer does that test.
            //----------------------------------------------------------------------------------------------

            // getNewOcclusionQueryObjectName() / releaseOcclusionQueryObjectName(): a query name (non-zero).
            virtual U32 newOcclusionQuery() { return 0; }
            virtual void releaseOcclusionQuery(U32 query) {}

            // doOcclusion(): test this box (agent space, centre and half size with Firestorm's fudge) against
            // the depth buffer. depth_clamp: water, never culled for being past the far plane.
            virtual void issueOcclusionQuery(U32 query, const LLVector4a& center, const LLVector4a& half_size,
                                             bool depth_clamp) {}

            // checkOcclusion(): true when the renderer answered (visible = any part of the box passed the depth
            // test). frames_waited: the renderer's frames since the query was issued (RenderOcclusionTimeout).
            virtual bool occlusionResult(U32 query, bool& visible, U32& frames_waited) { frames_waited = 0; return false; }

            // The render spatial partitions' occlusion (LLSpatialGroup::OCCLUDED), per drawable: the renderer
            // found the drawable inside the frustum and hidden behind what it drew.
            virtual bool isOccludedByRenderer(LLDrawable* drawable) { return false; }

            //----------------------------------------------------------------------------------------------
            // Avatars (LLVOAvatar, LLVOAvatarSelf, LLControlAvatar). The avatar object is an LLViewerObject
            // with a drawable like any other; these add the skeleton and attachments. Unity animates and
            // skins; the library decides attachment, joint overrides, visibility, LOD and visual params.
            //----------------------------------------------------------------------------------------------

            // The skeleton was (re)built or its joints moved/scaled: LLVOAvatar::buildCharacter(),
            // resetSkeleton(), and updateVisualParams() when the skeleton serial number changed (shape
            // sliders drive bone positions and scales through LLPolySkeletalDistortion).
            // Read the joints from LLAvatarAppearance: avatar->getRootJoint() (mRoot), the bones
            // avatar->getSkeletonJoint(i) for i < avatar->getSkeletonJointCount() (LLJoint::getName(),
            // getJointNum(), getParent(), getPosition(), getRotation(), getScale(), getWorldMatrix()),
            // the collision volumes, and the attachment points avatar->mAttachmentPoints (attachment id ->
            // LLViewerJointAttachment, itself an LLJoint parented to a bone, with its own position/rotation;
            // HUD points only exist for the agent's avatar, parented to "mScreen").
            virtual void onAvatarSkeleton(LLVOAvatar* avatar) {}

            // Joint position/scale overrides from rigged attachments changed (LLVOAvatar::
            // onActiveOverrideMeshesChanged(): an override mesh was added or removed, or all were cleared)
            // or the pelvis fixup changed (postPelvisSetRecalc()). LLJoint::getPosition()/getScale() already
            // include the active overrides; avatar->hasPelvisFixup(fixup) gives the pelvis offset that
            // getRenderPosition() adds; avatar->mActiveOverrideMeshes lists the meshes providing overrides.
            virtual void onJointOverridesChanged(LLVOAvatar* avatar) {}

            // LLViewerJointAttachment::setupDrawable(): object (an attachment's root prim, which has a drawable)
            // was attached to attachment_point, an LLJoint child of parent_joint (attachment_point->getParent()).
            // local_pos/local_rot are the object's transform relative to attachment_point, which is what the
            // drawable's mXform now holds (its xform parent is the attachment point's joint xform), so later
            // onDrawableMoved() calls for this drawable are attachment-point relative as well. Child prims keep
            // their usual parent-relative transforms. attachment_point->getIsHUDAttachment() marks HUDs.
            virtual void onAttached(LLVOAvatar* avatar, LLViewerObject* object, LLViewerJointAttachment* attachment_point,
                                    LLJoint* parent_joint, const LLVector3& local_pos, const LLQuaternion& local_rot) {}

            // LLViewerJointAttachment::removeObject(): object left attachment_point (the one onAttached() named;
            // the object is usually unparented from the avatar already, so no avatar is passed). Its drawable's
            // mXform is agent-space again (its current render position/rotation).
            virtual void onDetached(LLViewerObject* object, LLViewerJointAttachment* attachment_point) {}

            // LLViewerJointAttachment::setAttachmentVisibility(): show or hide an attached object (and its
            // linkset). Firestorm hides attachments by clearing their spatial bridge's render type. Callers:
            // LLVOAvatar::releaseMeshData()/restoreMeshData() (avatar invisible for a while / visible again),
            // LLVOAvatarSelf::updateAttachmentVisibility() (the agent's attachments in mouselook) and
            // removeObject() (forces the leaving object visible).
            virtual void onAttachmentVisibility(LLViewerObject* object, LLViewerJointAttachment* attachment_point, bool visible) {}

            //----------------------------------------------------------------------------------------------
            // Batched geometry (LLVolumeGeometryManager): spatial groups' vertex buffers (port/cf_llvertexbuffer.cpp,
            // llrender's LLVertexBuffer in CPU memory).
            //----------------------------------------------------------------------------------------------

            // ~LLVertexBuffer(): the buffer's memory is about to be freed (the last LLDrawInfo or group let go).
            virtual void onVertexBufferDestroyed(const LLVertexBuffer* buffer) {}

            // LLVolumeGeometryManager::rebuildGeom(): the group's draws (mDrawMap) and vertex buffers were rebuilt.
            // rebuildMesh(): its existing buffers were rewritten in place (mesh_only).
            virtual void onSpatialGroupRebuilt(LLSpatialGroup* group, bool mesh_only) {}

            // ~LLSpatialGroup(): the group is going away.
            virtual void onSpatialGroupDestroyed(LLSpatialGroup* group) {}

            // LLSpatialGroup::clearDrawMap() on a group that had draws: they (and maybe their buffers) are gone, and
            // a rebuild may never come (removeObject() of the last element, destroyGLState()).
            virtual void onSpatialGroupDrawsCleared(LLSpatialGroup* group) {}

            //----------------------------------------------------------------------------------------------
            // Renderer animation (cf_set_animation_control(1); "Renderer animation" in include/libcrystalfrost.h). The
            // renderer runs Firestorm's motion controller itself; the library reports what it tells its own.
            //----------------------------------------------------------------------------------------------

            // cf_motion_op values (op below)
            enum MotionOp { MOTION_START = 1, MOTION_STOP = 2, MOTION_STOP_IMMEDIATE = 3 };

            // LLVOAvatar::startMotion() / stopMotion(): the motion controller is about to get `id` (after
            // remapMotionID()); start_offset is startMotion's time_offset (0 for stops). Also resetSkeleton()'s
            // removeMotion(ANIM_AGENT_PHYSICS_MOTION) (as MOTION_STOP_IMMEDIATE). Calls made while a MotionScope is
            // open are the controller's own (inMotionScope()).
            virtual void onMotionCommand(LLVOAvatar* avatar, const LLUUID& id, S32 op, F32 start_offset) {}

            // LLVOAvatar::resetAnimations(): flushAllMotions() is about to restart every active motion (it calls the
            // motion controller directly, not LLVOAvatar::startMotion()).
            virtual void onMotionsFlush(LLVOAvatar* avatar) {}

            // LLVOAvatar::updateRootPositionAndRotation(): resolveHeightGlobal()'s ground under the pelvis (global)
            // and its normal.
            virtual void onGroundUnderPelvis(LLVOAvatar* avatar, const LLVector3d& ground, const LLVector3& normal) {}

            // Whether the renderer owns the visual parameters Firestorm's procedural motions write on this character
            // ("Renderer visual parameters" in include/libcrystalfrost.h): the library holds them at rest and does not
            // run avatar physics for it (LLPhysicsMotionController::onUpdate).
            virtual bool ownsVisualParams(const LLCharacter* character) { return false; }
        };

        // Renderer animation: while one is alive (network thread), the motion controller is running on its own
        // (LLCharacter::startMotion()/stopMotion(), updateMotions(), flushAllMotions()): what it starts or stops then
        // (an emote a keyframe motion names, the agent's AFK state when a motion ends) the renderer's controller
        // does itself.
        class MotionScope
        {
        public:
            MotionScope();
            ~MotionScope();
            MotionScope(const MotionScope&) = delete;
            MotionScope& operator=(const MotionScope&) = delete;
        };
        bool inMotionScope();

        // The installed bridge (a no-op Bridge until setBridge() is called).
        Bridge& bridge();

        // Install a bridge (nullptr restores the no-op one). Not owned.
        void setBridge(Bridge* bridge);
    }
}
