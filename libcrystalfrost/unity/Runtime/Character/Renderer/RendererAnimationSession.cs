// Part of libcrystalfrost (LGPL 2.1). Renderer animation (cf_set_animation_control(1)) in one place: one LLCharacter + its
// LLMotionController per avatar, fed from the library's records (CF_EVENT_MOTION_COMMANDS, CF_EVENT_CHARACTER_SKELETON,
// CF_EVENT_CHARACTER_STATE, CF_EVENT_ANIMATION_ASSET) and stepped every renderer frame in the order of the motion part
// of LLVOAvatar::updateCharacter (indra/newview/llvoavatar.cpp): computeNeedsUpdate gating (mUpdatePeriod, the
// impostor max interval), the hidden update for avatars that are skipped or not visible, mRoot's pose (here from the
// render-clock motion), updateMotions, then mRoot->updateWorldMatrixChildren(). The renderer draws each character's
// joints afterwards.
//
// The library keeps deciding which motions play; this applies its start / stop calls in order, each at the library
// time it happened, converted to the controller's clock.
//
// Renderer visual parameters (CF_EVENT_VISUAL_PARAMS / CF_EVENT_VISUAL_PARAM_WEIGHTS): each avatar's table parameters
// (RendererCharacterHost.VisualParams), which its procedural motions write; the renderer takes their outputs (blend
// shape weights, owned joints) with LLAvatarVisualParams.takeChanges after Step.

using System;
using System.Collections.Generic;
using CrystalFrost.Runtime.Motion;

namespace CrystalFrost.Runtime.Character.Renderer
{
    public sealed class RendererAnimationSession
    {
        /// <summary>LLVOAvatar::computeNeedsUpdate MAX_IMPOSTOR_INTERVAL.</summary>
        private const float MAX_IMPOSTOR_INTERVAL = 4.0f;

        /// <summary>
        /// The longest a command is carried from the library time it happened to the controller's clock. Past this the
        /// library or its event stream stalled, and starting a motion further along only skips it.
        /// </summary>
        public const float MaxCommandAge = 1.0f;

        /// <summary>
        /// Whether a command is applied as of the library frame it happened in (true) or when it arrives (false, the
        /// default). Firestorm starts and stops a motion in the frame that decides it, and eases it in or out from there.
        /// Here the renderer only hears of it a library tick and a drain later (40-150 ms); placing it back at the library's
        /// time would skip that much of the ease (a turn's ease in is often ~0.2 s), so the motion would appear half
        /// faded in and the one it replaces would drop just as abruptly. Taking effect on arrival keeps every ease whole,
        /// as Firestorm shows it, at the cost of starting that latency later. CF-DEVIATION: the timing offset only; joins
        /// keep their start_offset, so a motion joined mid-play stays in phase to within that latency.
        /// </summary>
        public static bool BackdateCommands = false;

        private readonly Func<double> mClock;
        private readonly Dictionary<ulong, RendererCharacterHost> mAvatars = new Dictionary<ulong, RendererCharacterHost>();
        private readonly List<RendererCharacterHost> mAvatarList = new List<RendererCharacterHost>();
        private readonly HashSet<LLUUID> mRequested = new HashSet<LLUUID>();
        private LLAvatarSkeletonInfo mSkeletonInfo;
        private LLVisualParamTable mVisualParamTable;
        private Dictionary<string, int> mJointNumbers = new Dictionary<string, int>();
        private bool mHasFrame;
        private uint mOwnFrameCount;

        /// <summary>The render-clock motion the hosts read avatar poses, regions and land from (may be null in tests).</summary>
        public MotionSimulation Motion { get; }

        /// <summary>LLFrameTimer::getElapsedSeconds() for the characters: the current renderer frame's time (cf_frame clock).</summary>
        public double FrameTime { get; private set; }

        /// <summary>LLFrameTimer::getFrameCount().</summary>
        public int FrameCount { get; private set; }

        /// <summary>LLSmoothInterpolation's statics, stepped once per renderer frame.</summary>
        public LLSmoothInterpolation Smooth { get; } = new LLSmoothInterpolation();

        /// <summary>gAssetStorage->getAssetData for the library: cf_request_animation_asset(uuid). Once per wait.</summary>
        public Action<LLUUID> RequestAsset;

        /// <summary>Warnings (malformed records).</summary>
        public Action<string> Warn;

        /// <param name="motion">The render-clock motion (avatar roots, regions, land); null without one.</param>
        /// <param name="clock">The cf_frame clock now (seconds): sampled once per <see cref="Step"/>.</param>
        public RendererAnimationSession(MotionSimulation motion, Func<double> clock)
        {
            Motion = motion;
            mClock = clock ?? throw new ArgumentNullException(nameof(clock));
        }

        public IReadOnlyList<RendererCharacterHost> Avatars => mAvatarList;

        public bool TryGetAvatar(ulong avatar_id, out RendererCharacterHost avatar) => mAvatars.TryGetValue(avatar_id, out avatar);

        public bool HasSkeletonDefinition => mSkeletonInfo != null;

        /// <summary>The CF_EVENT_VISUAL_PARAMS table (null until it arrived).</summary>
        public LLVisualParamTable VisualParamTable => mVisualParamTable;

        // ---- skeleton definition --------------------------------------------------------------------------------------

        /// <summary>avatar_skeleton.xml's bytes: the skeleton every character is built from (LLAvatarAppearance's sAvatarSkeletonInfo).</summary>
        public bool LoadSkeletonDefinition(byte[] avatar_skeleton_xml)
        {
            LLAvatarSkeletonInfo info = avatar_skeleton_xml != null ? LLAvatarSkeletonInfo.parseFile(avatar_skeleton_xml) : null;
            if (info == null)
            {
                return false;
            }
            mSkeletonInfo = info;
            mJointNumbers = info.buildJointNumbers();
            return true;
        }

        /// <summary>A joint's number (LLJoint::getJointNum()) by name or alias; -1 if the skeleton has no such joint.</summary>
        public int GetJointNumber(string name) =>
            name != null && mJointNumbers.TryGetValue(name, out int num) ? num : -1;

        // ---- avatars --------------------------------------------------------------------------------------------------

        private RendererCharacterHost getOrCreate(ulong avatar_id)
        {
            if (mAvatars.TryGetValue(avatar_id, out RendererCharacterHost avatar))
            {
                return avatar;
            }
            if (mSkeletonInfo == null)
            {
                return null;
            }
            if (!mHasFrame)
            {
                // the controller's mTimer starts at the current frame time (LLFrameTimer's constructor)
                FrameTime = mClock();
            }
            avatar = new RendererCharacterHost(this, avatar_id);
            LLCharacter character = avatar.Character;
            // LLVOAvatar::initInstance: buildCharacter (the skeleton), then registerMotion for every built-in motion
            character.buildSkeleton(mSkeletonInfo.mBoneInfoList, mSkeletonInfo.getNumBones(), mSkeletonInfo.getNumCollisionVolumes());
            LLMotionRegistrations.registerAvatarMotions(character);
            // LLAvatarAppearance::loadAvatar: the visual parameters (the table's)
            if (mVisualParamTable != null)
            {
                avatar.VisualParams = new LLAvatarVisualParams(mVisualParamTable, character);
            }
            mAvatars[avatar_id] = avatar;
            mAvatarList.Add(avatar);
            return avatar;
        }

        /// <summary>The avatar left (CF_EVENT_AVATARS_REMOVED): its character goes.</summary>
        public void RemoveAvatar(ulong avatar_id)
        {
            if (!mAvatars.TryGetValue(avatar_id, out RendererCharacterHost avatar))
            {
                return;
            }
            mAvatars.Remove(avatar_id);
            mAvatarList.Remove(avatar);
            destroy(avatar);
        }

        /// <summary>Every character goes (logout, or renderer animation turned off).</summary>
        public void Clear()
        {
            foreach (RendererCharacterHost avatar in mAvatarList)
            {
                destroy(avatar);
            }
            mAvatars.Clear();
            mAvatarList.Clear();
            mRequested.Clear();
        }

        private static void destroy(RendererCharacterHost avatar)
        {
            avatar.PauseRequest?.release();
            avatar.PauseRequest = null;
            avatar.Character.destroy();
        }

        // ---- library events -------------------------------------------------------------------------------------------

        /// <summary>
        /// CF_EVENT_MOTION_COMMANDS (int32 count + count x cf_motion_command), in order. Each command is applied as the
        /// controller would have at its `time` (libcrystalfrost.h "Times": t(a) = t_u - (A - a) / time_factor, the inverse
        /// of this): the controller's clock (mAnimTime) stands at the last stepped frame's time, so a command
        /// (that time - command time) x time factor earlier on the animation clock (0 while paused) starts that much
        /// further along (added to startMotion's start_offset) or begins its ease out that much earlier (the stop time).
        /// A join ("Joining mid-play": START at t_u with the elapsed time as start_offset, oldest first, STOP for one
        /// easing out) needs nothing else.
        /// </summary>
        public unsafe void OnMotionCommands(byte* data, int size)
        {
            if (data == null || size < 4)
            {
                return;
            }
            int count = *(int*)data;
            if (count < 0 || 4 + (long)count * CfMotionCommand.Size > size)
            {
                Warn?.Invoke($"Motion commands payload {size} bytes for {count} commands");
                return;
            }
            var commands = (CfMotionCommand*)(data + 4);
            for (int i = 0; i < count; i++)
            {
                CfMotionCommand* cmd = commands + i;
                RendererCharacterHost avatar = getOrCreate(cmd->AvatarId);
                if (avatar == null)
                {
                    continue;
                }
                applyCommand(avatar, RendererRecordRead.Uuid(cmd->Motion), cmd->Op, cmd->StartOffset, cmd->Time);
            }
        }

        private void applyCommand(RendererCharacterHost avatar, LLUUID motion_id, int op, float start_offset, double time)
        {
            LLCharacter character = avatar.Character;
            LLMotionController controller = character.getMotionController();
            float age = 0f;
            if (BackdateCommands && mHasFrame && time > 0.0)
            {
                age = (float)Math.Min(Math.Max(0.0, FrameTime - time), MaxCommandAge);
            }
            // the controller's clock runs at the time factor, and not at all while paused
            float anim_age = controller.isPaused() ? 0f : age * controller.getTimeFactor();

            switch (op)
            {
                case CfMotionOp.Start:
                    character.startMotion(motion_id, start_offset + anim_age);
                    break;

                case CfMotionOp.Stop:
                case CfMotionOp.StopImmediate:
                {
                    bool immediate = op == CfMotionOp.StopImmediate;
                    LLMotion motion = character.findMotion(motion_id);
                    bool was_running = motion != null && controller.isMotionActive(motion) && !motion.isStopped();
                    character.stopMotion(motion_id, immediate);
                    if (!immediate && was_running && anim_age > 0f && controller.isMotionActive(motion) && motion.isStopped())
                    {
                        // stopMotionInstance set mAnimTime; the library stopped it anim_age earlier
                        float stop_time = Math.Max(controller.getAnimTime() - anim_age, motion.getActivationTimestamp());
                        motion.setStopTime(stop_time);
                    }
                    break;
                }

                default:
                    Warn?.Invoke($"Unknown motion command op {op}");
                    break;
            }
        }

        /// <summary>
        /// CF_EVENT_CHARACTER_SKELETON (cf_character_skeleton + joint_count x cf_character_joint, bones then collision
        /// volumes by joint number): the joints as LLVOAvatar has them after its visual parameters, joint offsets and
        /// attachment overrides (the override flags need nothing here: the positions already include them). Later
        /// collision volume changes come through <see cref="SetJointPositionScale"/>. Bumps the skeleton serial number
        /// as LLPolySkeletalDistortion::apply does (keyframe constraints re-initialize).
        /// </summary>
        public unsafe void OnCharacterSkeleton(byte* data, int size)
        {
            if (data == null || size < CfCharacterSkeleton.Size)
            {
                return;
            }
            var header = (CfCharacterSkeleton*)data;
            if (header->JointCount < 0 || CfCharacterSkeleton.Size + (long)header->JointCount * CfCharacterJoint.Size > size)
            {
                Warn?.Invoke($"Character skeleton payload {size} bytes for {header->JointCount} joints");
                return;
            }
            RendererCharacterHost avatar = getOrCreate(header->AvatarId);
            if (avatar == null)
            {
                return;
            }
            LLCharacter character = avatar.Character;
            var joints = (CfCharacterJoint*)(data + CfCharacterSkeleton.Size);
            for (int i = 0; i < header->JointCount; i++)
            {
                CfCharacterJoint* rec = joints + i;
                LLJoint joint = character.getJoint(rec->JointNum);
                if (joint == null)
                {
                    continue;
                }
                joint.setPosition(RendererRecordRead.V3(rec->Position));
                joint.setScale(RendererRecordRead.V3(rec->Scale));
                joint.setDefaultPosition(RendererRecordRead.V3(rec->DefaultPosition));
            }
            avatar.SkeletonSerial = header->Serial;
            avatar.BodySize = RendererRecordRead.V3(header->BodySize);
            avatar.PelvisToFoot = header->PelvisToFoot;
            avatar.Hover = header->Hover;
            avatar.HasSkeleton = true;
            // The joints the renderer's visual parameters own come at rest here: they keep their own values (before the
            // weights arrived, the record's are their resting values).
            if (avatar.VisualParams != null)
            {
                if (avatar.VisualParams.HasWeights)
                {
                    avatar.VisualParams.restoreOwnedJoints();
                }
                else
                {
                    avatar.VisualParams.takeRestFromSkeleton();
                }
            }
            character.setSkeletonSerialNum(character.getSkeletonSerialNum() + 1);
        }

        /// <summary>
        /// CF_EVENT_CHARACTER_STATE (int32 count + count x cf_character_state): what the controller reads that only the
        /// library knows. The stride is taken from the payload (at least <see cref="CfCharacterState.Size"/>).
        /// </summary>
        public unsafe void OnCharacterState(byte* data, int size)
        {
            if (data == null || size < 4)
            {
                return;
            }
            int count = *(int*)data;
            if (count <= 0)
            {
                return;
            }
            long stride = (size - 4) / count;
            if (stride < CfCharacterState.Size || 4 + stride * count != size)
            {
                Warn?.Invoke($"Character state payload {size} bytes for {count} entries");
                return;
            }
            for (int i = 0; i < count; i++)
            {
                var rec = (CfCharacterState*)(data + 4 + stride * i);
                RendererCharacterHost avatar = getOrCreate(rec->AvatarId);
                if (avatar == null)
                {
                    continue;
                }
                applyState(avatar, rec);
            }
        }

        private static unsafe void applyState(RendererCharacterHost avatar, CfCharacterState* rec)
        {
            LLCharacter character = avatar.Character;
            avatar.HasState = true;
            avatar.StateFlags = rec->Flags;
            avatar.UpdatePeriod = Math.Max(1, rec->UpdatePeriod);
            avatar.LookAtGlobal = RendererRecordRead.V3d(rec->LookAtGlobal);
            avatar.PointAtGlobal = RendererRecordRead.V3d(rec->PointAtGlobal);
            avatar.PixelArea = rec->PixelArea;
            if (rec->TimeFactor > 0f && !float.IsInfinity(rec->TimeFactor))
            {
                avatar.TimeFactor = rec->TimeFactor;
                character.setAnimTimeFactor(rec->TimeFactor);
            }
            avatar.GroundNormal = RendererRecordRead.V3(rec->GroundNormal);
            avatar.GroundHeight = rec->GroundHeight;
            if (!float.IsNaN(rec->PhysicsLodFactor) && !float.IsInfinity(rec->PhysicsLodFactor))
            {
                avatar.PhysicsLODFactor = rec->PhysicsLodFactor;
            }

            // LLVOAvatarSelf: mMotionController.mIsSelf
            character.getMotionController().mIsSelf = avatar.Is(CfCharacterStateFlags.Self);

            // the library's controller is paused (requestPause held): hold one here too
            bool paused = avatar.Is(CfCharacterStateFlags.Paused);
            if (paused && avatar.PauseRequest == null)
            {
                avatar.PauseRequest = character.requestPause();
            }
            else if (!paused && avatar.PauseRequest != null)
            {
                avatar.PauseRequest.release();
                avatar.PauseRequest = null;
            }

            // LLHUDEffectLookAt / PointAt set or remove the animation data; the values follow every frame (Step)
            bool look_at = avatar.Is(CfCharacterStateFlags.LookAt);
            if (!look_at && avatar.LookAtSet)
            {
                character.removeAnimationData("LookAtPoint");
                avatar.LookAtSet = false;
            }
            bool point_at = avatar.Is(CfCharacterStateFlags.PointAt);
            if (!point_at && avatar.PointAtSet)
            {
                character.removeAnimationData("PointAtPoint");
                avatar.PointAtSet = false;
            }
        }

        /// <summary>CF_EVENT_ANIMATION_ASSET: an animation's raw .anim bytes (LLKeyframeMotion::onLoadComplete for whoever waits).</summary>
        public void OnAnimationAsset(LLUUID asset_id, byte[] data)
        {
            mRequested.Remove(asset_id);
            if (data == null || data.Length == 0)
            {
                LLAnimationAssetStore.supplyAssetFailure(asset_id);
                return;
            }
            LLAnimationAssetStore.supplyAsset(asset_id, data);
        }

        /// <summary>CF_EVENT_ANIMATION_ASSET with code 1: the fetch failed.</summary>
        public void OnAnimationAssetFailed(LLUUID asset_id)
        {
            mRequested.Remove(asset_id);
            LLAnimationAssetStore.supplyAssetFailure(asset_id);
        }

        /// <summary>
        /// A joint's position and scale changed outside the motion controller (the collision volumes avatar physics moves,
        /// CF_EVENT_AVATAR_MOTIONS' joint changes): as LLPolySkeletalDistortion::apply sets them, bumping the skeleton
        /// serial number.
        /// </summary>
        public void SetJointPositionScale(ulong avatar_id, int joint_num, LLVector3 position, LLVector3 scale)
        {
            if (!mAvatars.TryGetValue(avatar_id, out RendererCharacterHost avatar))
            {
                return;
            }
            LLJoint joint = avatar.Character.getJoint(joint_num);
            if (joint == null || (avatar.OwnsVisualParams && avatar.VisualParams.ownsJoint(joint_num)))
            {
                return;   // (the renderer's visual parameters move the joints they own)
            }
            joint.setPosition(position);
            joint.setScale(scale);
            avatar.Character.setSkeletonSerialNum(avatar.Character.getSkeletonSerialNum() + 1);
        }

        /// <summary>
        /// CF_EVENT_VISUAL_PARAMS (cf_visual_params + param_count records): the parameter table. Every avatar gets the
        /// table's parameters (at their default weights until its CF_EVENT_VISUAL_PARAM_WEIGHTS). The table is the same
        /// every time within a process; an identical re-send (each login) changes nothing.
        /// </summary>
        public unsafe void OnVisualParams(byte* data, int size)
        {
            if (mVisualParamTable != null && mVisualParamTable.samePayload(data, size))
            {
                return;
            }
            LLVisualParamTable table = LLVisualParamTable.parse(data, size, out string error);
            if (table == null)
            {
                Warn?.Invoke("Visual parameter table rejected: " + error);
                return;
            }
            if (mVisualParamTable != null)
            {
                Warn?.Invoke("Visual parameter table changed: avatars wait for new weights");
            }
            mVisualParamTable = table;
            foreach (RendererCharacterHost avatar in mAvatarList)
            {
                avatar.VisualParams = new LLAvatarVisualParams(table, avatar.Character);
            }
        }

        /// <summary>
        /// CF_EVENT_VISUAL_PARAM_WEIGHTS (cf_visual_param_weights + param_count floats + joint_count cf_character_joint):
        /// the avatar's resting weights, its sex and its owned joints' resting values (LLAvatarVisualParams.applyWeights).
        /// From the first one on, the renderer draws the avatar's table blend shapes and owned joints.
        /// </summary>
        public unsafe void OnVisualParamWeights(byte* data, int size)
        {
            if (data == null || size < CfVisualParamWeights.Size)
            {
                Warn?.Invoke($"Visual parameter weights payload {size} bytes");
                return;
            }
            var header = (CfVisualParamWeights*)data;
            if (header->ParamCount < 0 || header->JointCount < 0
                || CfVisualParamWeights.Size + (long)header->ParamCount * 4 + (long)header->JointCount * CfCharacterJoint.Size > size)
            {
                Warn?.Invoke($"Visual parameter weights payload {size} bytes for {header->ParamCount} weights, {header->JointCount} joints");
                return;
            }
            if (mVisualParamTable == null)
            {
                Warn?.Invoke("Visual parameter weights before the table");
                return;
            }
            if (header->TableSerial != mVisualParamTable.mSerial || header->ParamCount != mVisualParamTable.mParams.Length)
            {
                Warn?.Invoke($"Visual parameter weights for table {header->TableSerial} ({header->ParamCount} params), have {mVisualParamTable.mSerial} ({mVisualParamTable.mParams.Length})");
                return;
            }
            RendererCharacterHost avatar = getOrCreate(header->AvatarId);
            if (avatar == null || avatar.VisualParams == null)
            {
                return;
            }
            var weights = new float[header->ParamCount];
            var values = (float*)(data + CfVisualParamWeights.Size);
            for (int i = 0; i < weights.Length; i++)
            {
                weights[i] = values[i];
            }
            var joints = new List<(int joint, LLVector3 position, LLVector3 scale, uint flags)>(header->JointCount);
            var records = (CfCharacterJoint*)(data + CfVisualParamWeights.Size + (long)header->ParamCount * 4);
            for (int j = 0; j < header->JointCount; j++)
            {
                CfCharacterJoint* rec = records + j;
                joints.Add((rec->JointNum, RendererRecordRead.V3(rec->Position), RendererRecordRead.V3(rec->Scale), rec->Flags));
            }
            LLCharacter.ESex sex = header->Sex == (int)LLCharacter.ESex.SEX_MALE ? LLCharacter.ESex.SEX_MALE : LLCharacter.ESex.SEX_FEMALE;
            avatar.VisualParams.applyWeights(sex, weights, joints);
        }

        internal void requestAsset(LLUUID asset_id)
        {
            if (mRequested.Add(asset_id))
            {
                RequestAsset?.Invoke(asset_id);
            }
        }

        // ---- the frame ------------------------------------------------------------------------------------------------

        /// <summary>
        /// One renderer frame, after the render-clock motion's Step: every character's motion update in the order of
        /// LLVOAvatar::updateCharacter.
        /// </summary>
        public void Step()
        {
            double now = mClock();
            float delta = mHasFrame ? (float)Math.Max(0.0, now - FrameTime) : 0f;
            FrameTime = now;
            mHasFrame = true;
            FrameCount++;
            mOwnFrameCount++;
            // LLSmoothInterpolation::updateInterpolants(): once per frame, before the avatars
            Smooth.updateInterpolants(delta);

            foreach (RendererCharacterHost avatar in mAvatarList)
            {
                updateCharacter(avatar, now);
            }
        }

        // LLVOAvatar::updateCharacter: the motion part
        private void updateCharacter(RendererCharacterHost avatar, double now)
        {
            LLCharacter character = avatar.Character;
            avatar.PosedThisFrame = false;
            bool self = avatar.IsSelf;

            //--------------------------------------------------------------------
            // Early out if does not need update and not self
            //--------------------------------------------------------------------
            if (!computeNeedsUpdate(avatar, now) && !self)
            {
                character.updateMotions(LLCharacter.e_update_t.HIDDEN_UPDATE);
                return;
            }
            avatar.LastUpdateTime = now;

            // updateRootPositionAndRotation: mRoot's pose (the render-clock motion runs that part)
            LLJoint root = character.getRootJoint();
            if (root != null)
            {
                if (Motion != null && Motion.TryGetAvatarRoot(avatar.AvatarId, out LLVector3 root_pos, out LLQuaternion root_rot))
                {
                    root.setWorldPosition(root_pos);
                    root.setWorldRotation(root_rot);
                }
                else if (Motion != null && Motion.TryGetAvatarRender(avatar.AvatarId, out LLVector3 render_pos, out LLQuaternion render_rot))
                {
                    // an animated object's avatar (its root follows its volume, the library's)
                    root.setWorldPosition(render_pos);
                    root.setWorldRotation(render_rot);
                }
            }

            // LLHUDEffectLookAt / PointAt (LLHUDManager::updateEffects): their mTargetPos, read by the motions through
            // the animation data pointers
            updateAnimationData(avatar);

            // update animations
            bool visible = avatar.Is(CfCharacterStateFlags.Visible);
            if (!visible && !self) // NOTE: never do a "hidden update" for self avatar as it interrupts controller processing
            {
                character.updateMotions(LLCharacter.e_update_t.HIDDEN_UPDATE);
            }
            else
            {
                character.updateMotions(LLCharacter.e_update_t.NORMAL_UPDATE);
                avatar.PosedThisFrame = true;
                avatar.PoseSerial++;
            }

            // Update child joints as needed.
            root?.updateWorldMatrixChildren();
        }

        // LLVOAvatar::computeNeedsUpdate (the frame count is the render-clock motion's, so the root and the pose of an
        // impostored avatar update on the same frames; mID.mData[0] is the library's id byte for the avatar)
        private bool computeNeedsUpdate(RendererCharacterHost avatar, double now)
        {
            uint frame = mOwnFrameCount;
            uint id_byte = 0;
            if (Motion != null)
            {
                frame = Motion.FrameCount;
                if (Motion.TryGetAvatar(avatar.AvatarId, out MotionAvatar motion_avatar) && motion_avatar.HasData)
                {
                    id_byte = motion_avatar.Data.IdByte;
                }
            }
            uint period = (uint)Math.Max(1, avatar.UpdatePeriod);
            bool needs_update_by_frame_count = (frame + id_byte) % period == 0;
            bool needs_update_by_max_time = now - avatar.LastUpdateTime > MAX_IMPOSTOR_INTERVAL;
            return needs_update_by_frame_count || needs_update_by_max_time;
        }

        private void updateAnimationData(RendererCharacterHost avatar)
        {
            LLCharacter character = avatar.Character;
            if (avatar.Is(CfCharacterStateFlags.LookAt))
            {
                // LLHUDEffectLookAt::calcTargetPosition: mTargetPos -= source_avatar->mHeadp->getWorldPosition()
                LLJoint head = character.getJoint("mHead");
                LLVector3 target = avatar.getPosAgentFromGlobal(avatar.LookAtGlobal);
                LLVector3 value = head != null ? target - head.getWorldPosition() : target;
                if (!isFinite(value))
                {
                    if (avatar.LookAtSet)
                    {
                        character.removeAnimationData("LookAtPoint");
                        avatar.LookAtSet = false;
                    }
                }
                else
                {
                    avatar.LookAtPoint.Value = value;
                    if (!avatar.LookAtSet)
                    {
                        character.setAnimationData("LookAtPoint", avatar.LookAtPoint);
                        avatar.LookAtSet = true;
                    }
                }
            }
            if (avatar.Is(CfCharacterStateFlags.PointAt))
            {
                // LLHUDEffectPointAt::calcTargetPosition: mTargetPos -= mSourceObject->getRenderPosition()
                LLVector3 target = avatar.getPosAgentFromGlobal(avatar.PointAtGlobal);
                LLVector3 source;
                if (Motion == null || !Motion.TryGetAvatarRender(avatar.AvatarId, out source, out _))
                {
                    LLJoint root = character.getRootJoint();
                    source = root != null ? root.getWorldPosition() : LLVector3.zero;
                }
                avatar.PointAtPoint.Value = target - source;
                if (!avatar.PointAtSet)
                {
                    character.setAnimationData("PointAtPoint", avatar.PointAtPoint);
                    avatar.PointAtSet = true;
                }
            }
        }

        private static bool isFinite(LLVector3 v) =>
            !float.IsNaN(v.X) && !float.IsInfinity(v.X) && !float.IsNaN(v.Y) && !float.IsInfinity(v.Y) &&
            !float.IsNaN(v.Z) && !float.IsInfinity(v.Z);
    }
}
