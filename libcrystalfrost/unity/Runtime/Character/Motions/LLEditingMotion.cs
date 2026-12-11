// Part of libcrystalfrost (LGPL 2.1). Translated from Firestorm's indra/llcharacter/lleditingmotion.cpp/.h, with the
// same arithmetic and order of operations.
//
// Animation data read: "PointAtPoint" (LLVector3*: the point-at target relative to the character position, set by
// LLHUDEffectPointAt) as a System.Runtime.CompilerServices.StrongBox<LLVector3>.
// Animation data written: "Hand Pose" (StrongBox<LLHandMotion.eHandPose>), "Hand Pose Priority"
// (StrongBox<LLJoint.JointPriority>), the same holder types LLKeyframeMotion writes.

using System.Runtime.CompilerServices;

namespace CrystalFrost.Runtime.Character
{
    /// <summary>lleditingmotion.h LLEditingMotion: the left arm reaches towards "PointAtPoint" (IK).</summary>
    public class LLEditingMotion : LLMotion
    {
        public const float EDITING_EASEIN_DURATION = 0.0f;
        public const float EDITING_EASEOUT_DURATION = 0.5f;
        public const LLJoint.JointPriority EDITING_PRIORITY = LLJoint.JointPriority.HIGH_PRIORITY;
        public const float MIN_REQUIRED_PIXEL_AREA_EDITING = 500f;

        public static readonly LLQuaternion EDIT_MOTION_WRIST_ROTATION =
            LLQuaternion.AngleAxis(LLMathConst.F_PI_BY_TWO * 0.7f, new LLVector3(1.0f, 0.0f, 0.0f)); // unused, as in Firestorm
        private const float TARGET_LAG_HALF_LIFE = 0.1f;     // half-life of IK targeting

        /// <summary>
        /// sHandPose / sHandPosePriority (S32 statics pointed to by the animation data). CF-DEVIATION: typed holders
        /// shared by every instance, as the statics are.
        /// </summary>
        public static readonly StrongBox<LLHandMotion.eHandPose> sHandPose =
            new StrongBox<LLHandMotion.eHandPose>(LLHandMotion.eHandPose.HAND_POSE_RELAXED_R);
        public static readonly StrongBox<LLJoint.JointPriority> sHandPosePriority =
            new StrongBox<LLJoint.JointPriority>((LLJoint.JointPriority)3);

        // joint states to be animated
        public readonly LLJoint mParentJoint = new LLJoint();
        public readonly LLJoint mShoulderJoint = new LLJoint();
        public readonly LLJoint mElbowJoint = new LLJoint();
        public readonly LLJoint mWristJoint = new LLJoint();
        public readonly LLJoint mTarget = new LLJoint();
        public readonly LLJointSolverRP3 mIKSolver = new LLJointSolverRP3();

        public LLCharacter mCharacter;
        public LLVector3 mWristOffset;

        public readonly LLJointState mParentState;
        public readonly LLJointState mShoulderState;
        public readonly LLJointState mElbowState;
        public readonly LLJointState mWristState;
        public readonly LLJointState mTorsoState;

        public LLVector3 mLastSelectPt;

        public LLEditingMotion(LLUUID id) : base(id)
        {
            mCharacter = null;

            // create kinematic chain
            mParentJoint.addChild(mShoulderJoint);
            mShoulderJoint.addChild(mElbowJoint);
            mElbowJoint.addChild(mWristJoint);

            mName = "editing";

            mParentState = new LLJointState();
            mShoulderState = new LLJointState();
            mElbowState = new LLJointState();
            mWristState = new LLJointState();
            mTorsoState = new LLJointState();
        }

        public static LLMotion create(LLUUID id) => new LLEditingMotion(id);

        public override bool getLoop() => true;
        public override float getDuration() => 0.0f;
        public override float getEaseInDuration() => EDITING_EASEIN_DURATION;
        public override float getEaseOutDuration() => EDITING_EASEOUT_DURATION;
        public override LLJoint.JointPriority getPriority() => EDITING_PRIORITY;
        public override LLMotionBlendType getBlendType() => LLMotionBlendType.NORMAL_BLEND;
        public override float getMinPixelArea() => MIN_REQUIRED_PIXEL_AREA_EDITING;

        public override LLMotionInitStatus onInitialize(LLCharacter character)
        {
            // save character for future use
            mCharacter = character;

            // make sure character skeleton is copacetic
            if (mCharacter.getJoint("mShoulderLeft") == null ||
                mCharacter.getJoint("mElbowLeft") == null ||
                mCharacter.getJoint("mWristLeft") == null)
            {
                LLCharacterLog.warn("Invalid skeleton for editing motion!");
                return LLMotionInitStatus.STATUS_FAILURE;
            }

            // get the shoulder, elbow, wrist joints from the character
            mParentState.setJoint(mCharacter.getJoint("mShoulderLeft").getParent());
            mShoulderState.setJoint(mCharacter.getJoint("mShoulderLeft"));
            mElbowState.setJoint(mCharacter.getJoint("mElbowLeft"));
            mWristState.setJoint(mCharacter.getJoint("mWristLeft"));
            mTorsoState.setJoint(mCharacter.getJoint("mTorso"));

            if (mParentState.getJoint() == null)
            {
                LLCharacterLog.info(getName() + ": Can't get parent joint.");
                return LLMotionInitStatus.STATUS_FAILURE;
            }

            mWristOffset = new LLVector3(0.0f, 0.2f, 0.0f);

            // add joint states to the pose
            mShoulderState.setUsage(LLJointState.ROT);
            mElbowState.setUsage(LLJointState.ROT);
            mTorsoState.setUsage(LLJointState.ROT);
            mWristState.setUsage(LLJointState.ROT);
            addJointState(mShoulderState);
            addJointState(mElbowState);
            addJointState(mTorsoState);
            addJointState(mWristState);

            // propagate joint positions to kinematic chain
            // SL-315
            mParentJoint.setPosition(mParentState.getJoint().getWorldPosition());
            mShoulderJoint.setPosition(mShoulderState.getJoint().getPosition());
            mElbowJoint.setPosition(mElbowState.getJoint().getPosition());
            mWristJoint.setPosition(mWristState.getJoint().getPosition() + mWristOffset);

            // propagate current joint rotations to kinematic chain
            mParentJoint.setRotation(mParentState.getJoint().getWorldRotation());
            mShoulderJoint.setRotation(mShoulderState.getJoint().getRotation());
            mElbowJoint.setRotation(mElbowState.getJoint().getRotation());

            // connect the ikSolver to the chain
            mIKSolver.setPoleVector(new LLVector3(-1.0f, 1.0f, 0.0f));
            // specifying the elbow's axis will prevent bad IK for the more
            // singular configurations, but the axis is limb-specific -- Leviathan
            mIKSolver.setBAxis(new LLVector3(-0.682683f, 0.0f, -0.730714f));
            mIKSolver.setupJoints(mShoulderJoint, mElbowJoint, mWristJoint, mTarget);

            return LLMotionInitStatus.STATUS_SUCCESS;
        }

        protected internal override bool onActivate()
        {
            // propagate joint positions to kinematic chain
            // SL-315
            mParentJoint.setPosition(mParentState.getJoint().getWorldPosition());
            mShoulderJoint.setPosition(mShoulderState.getJoint().getPosition());
            mElbowJoint.setPosition(mElbowState.getJoint().getPosition());
            mWristJoint.setPosition(mWristState.getJoint().getPosition() + mWristOffset);

            // propagate current joint rotations to kinematic chain
            mParentJoint.setRotation(mParentState.getJoint().getWorldRotation());
            mShoulderJoint.setRotation(mShoulderState.getJoint().getRotation());
            mElbowJoint.setRotation(mElbowState.getJoint().getRotation());

            return true;
        }

        public override bool onUpdate(float time, byte[] joint_mask)
        {
            LLVector3 focus_pt;
            var pointAtPt = mCharacter.getAnimationData("PointAtPoint") as StrongBox<LLVector3>;

            bool result = true;

            if (pointAtPt == null)
            {
                focus_pt = mLastSelectPt;
                result = false;
            }
            else
            {
                focus_pt = pointAtPt.Value;
                mLastSelectPt = focus_pt;
            }

            focus_pt = focus_pt + mCharacter.getCharacterPosition();

            // propagate joint positions to kinematic chain
            // SL-315
            mParentJoint.setPosition(mParentState.getJoint().getWorldPosition());
            mShoulderJoint.setPosition(mShoulderState.getJoint().getPosition());
            mElbowJoint.setPosition(mElbowState.getJoint().getPosition());
            mWristJoint.setPosition(mWristState.getJoint().getPosition() + mWristOffset);

            // propagate current joint rotations to kinematic chain
            mParentJoint.setRotation(mParentState.getJoint().getWorldRotation());
            mShoulderJoint.setRotation(mShoulderState.getJoint().getRotation());
            mElbowJoint.setRotation(mElbowState.getJoint().getRotation());

            // update target position from character
            LLVector3 target = focus_pt - mParentJoint.getPosition();
            float target_dist = target.normVec();

            var edit_plane_normal = new LLVector3(1f / LLMathConst.F_SQRT2, 1f / LLMathConst.F_SQRT2, 0f);
            edit_plane_normal.normVec();

            edit_plane_normal.rotVec(mTorsoState.getJoint().getWorldRotation());

            float dot = LLVector3.Dot(edit_plane_normal, target);

            if (dot < 0f)
            {
                target = target + (edit_plane_normal * (dot * 2f));
                target.Z += LLMathConst.clamp_rescale(dot, 0f, -1f, 0f, 5f);
                target.normVec();
            }

            target = target * target_dist;
            if (!target.isFinite())
            {
                // Don't error out here, set a fail-safe target vector
                LLCharacterLog.warn("Non finite target in editing motion with target distance of " + target_dist +
                                    " and focus point " + focus_pt);
                target.setVec(1f, 1f, 1f);
            }

            // SL-315
            mTarget.setPosition(target + mParentJoint.getPosition());

            // update the ikSolver
            if (!mTarget.getPosition().isExactlyZero())
            {
                LLQuaternion shoulderRot = mShoulderJoint.getRotation();
                LLQuaternion elbowRot = mElbowJoint.getRotation();
                mIKSolver.solve();

                // use blending...
                float slerp_amt = mCharacter.getSmoothInterpolation().getInterpolant(TARGET_LAG_HALF_LIFE);
                shoulderRot = LLQuaternion.slerp(slerp_amt, mShoulderJoint.getRotation(), shoulderRot);
                elbowRot = LLQuaternion.slerp(slerp_amt, mElbowJoint.getRotation(), elbowRot);

                // now put blended values back into joints
                mShoulderState.setRotation(shoulderRot);
                mElbowState.setRotation(elbowRot);
                mWristState.setRotation(LLQuaternion.DEFAULT);
            }

            mCharacter.setAnimationData("Hand Pose", sHandPose);
            mCharacter.setAnimationData("Hand Pose Priority", sHandPosePriority);
            return result;
        }

        public override void onDeactivate()
        {
        }
    }
}
