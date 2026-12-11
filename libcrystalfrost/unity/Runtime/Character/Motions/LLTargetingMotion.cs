// Part of libcrystalfrost (LGPL 2.1). Translated from Firestorm's indra/llcharacter/lltargetingmotion.cpp/.h, with the
// same arithmetic and order of operations.
//
// Animation data read: "LookAtPoint" (StrongBox<LLVector3>, see LLHeadRotMotion).

using System.Runtime.CompilerServices;

namespace CrystalFrost.Runtime.Character
{
    /// <summary>lltargetingmotion.h LLTargetingMotion: turns the torso (additively) so the right hand aims at "LookAtPoint".</summary>
    public class LLTargetingMotion : LLMotion
    {
        public const float TARGETING_EASEIN_DURATION = 0.3f;
        public const float TARGETING_EASEOUT_DURATION = 0.5f;
        public const LLJoint.JointPriority TARGETING_PRIORITY = LLJoint.JointPriority.HIGH_PRIORITY;
        public const float MIN_REQUIRED_PIXEL_AREA_TARGETING = 1000f;

        private const float TORSO_TARGET_HALF_LIFE = 0.25f;

        public LLCharacter mCharacter;
        public readonly LLJointState mTorsoState;
        public LLJoint mPelvisJoint;
        public LLJoint mTorsoJoint;
        public LLJoint mRightHandJoint;

        public LLTargetingMotion(LLUUID id) : base(id)
        {
            mCharacter = null;
            mName = "targeting";

            mTorsoState = new LLJointState();
        }

        public static LLMotion create(LLUUID id) => new LLTargetingMotion(id);

        public override bool getLoop() => true;
        public override float getDuration() => 0.0f;
        public override float getEaseInDuration() => TARGETING_EASEIN_DURATION;
        public override float getEaseOutDuration() => TARGETING_EASEOUT_DURATION;
        public override LLJoint.JointPriority getPriority() => TARGETING_PRIORITY;
        public override LLMotionBlendType getBlendType() => LLMotionBlendType.ADDITIVE_BLEND;
        public override float getMinPixelArea() => MIN_REQUIRED_PIXEL_AREA_TARGETING;

        public override LLMotionInitStatus onInitialize(LLCharacter character)
        {
            // save character for future use
            mCharacter = character;

            mPelvisJoint = mCharacter.getJoint("mPelvis");
            mTorsoJoint = mCharacter.getJoint("mTorso");
            mRightHandJoint = mCharacter.getJoint("mWristRight");

            // make sure character skeleton is copacetic
            if (mPelvisJoint == null ||
                mTorsoJoint == null ||
                mRightHandJoint == null)
            {
                LLCharacterLog.warn("Invalid skeleton for targeting motion!");
                return LLMotionInitStatus.STATUS_FAILURE;
            }

            mTorsoState.setJoint(mTorsoJoint);

            // add joint states to the pose
            mTorsoState.setUsage(LLJointState.ROT);
            addJointState(mTorsoState);

            return LLMotionInitStatus.STATUS_SUCCESS;
        }

        protected internal override bool onActivate() => true;

        public override bool onUpdate(float time, byte[] joint_mask)
        {
            float slerp_amt = mCharacter.getSmoothInterpolation().getInterpolant(TORSO_TARGET_HALF_LIFE);

            LLVector3 target;

            bool result = true;

            if (!(mCharacter.getAnimationData("LookAtPoint") is StrongBox<LLVector3> lookAtPoint))
            {
                return true;
            }
            else
            {
                target = lookAtPoint.Value;
                target.normVec();
            }

            var skyward = new LLVector3(0f, 0f, 1f);
            LLVector3 left = LLVector3.Cross(skyward, target);
            left.normVec();
            LLVector3 up = LLVector3.Cross(target, left);
            up.normVec();
            LLQuaternion target_aim_rot = LLQuaternion.FromAxes(target, left, up);

            LLQuaternion cur_torso_rot = mTorsoJoint.getWorldRotation();

            LLVector3 right_hand_at = new LLVector3(0f, -1f, 0f) * mRightHandJoint.getWorldRotation();
            left = LLVector3.Cross(skyward, right_hand_at);
            left.normVec();
            up = LLVector3.Cross(right_hand_at, left);
            up.normVec();
            LLQuaternion right_hand_rot = LLQuaternion.FromAxes(right_hand_at, left, up);

            LLQuaternion new_torso_rot = (cur_torso_rot * ~right_hand_rot) * target_aim_rot;

            // find ideal additive rotation to make torso point in correct direction
            new_torso_rot = new_torso_rot * ~cur_torso_rot;

            // slerp from current additive rotation to ideal additive rotation
            new_torso_rot = LLQuaternion.nlerp(slerp_amt, mTorsoState.getRotation(), new_torso_rot);

            // constraint overall torso rotation
            LLQuaternion total_rot = new_torso_rot * mTorsoJoint.getRotation();
            total_rot = LLMotionMath.constrain(total_rot, LLMathConst.F_PI_BY_TWO * 0.8f);
            new_torso_rot = total_rot * ~mTorsoJoint.getRotation();

            mTorsoState.setRotation(new_torso_rot);

            return result;
        }

        public override void onDeactivate()
        {
        }
    }
}
