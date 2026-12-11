// Part of libcrystalfrost (LGPL 2.1). Translated from Firestorm's indra/llcharacter/llheadrotmotion.cpp/.h
// (LLHeadRotMotion, LLEyeMotion), with the same arithmetic and order of operations.
//
// Animation data read: "LookAtPoint" (LLVector3*: the look-at target relative to the head, set by
// LLHUDEffectLookAt) as a System.Runtime.CompilerServices.StrongBox<LLVector3>; absent = no target.

using System.Runtime.CompilerServices;

namespace CrystalFrost.Runtime.Character
{
    /// <summary>llheadrotmotion.h LLHeadRotMotion: turns torso, neck and head towards "LookAtPoint".</summary>
    public class LLHeadRotMotion : LLMotion
    {
        public const float MIN_REQUIRED_PIXEL_AREA_HEAD_ROT = 500f;

        private const float TORSO_LAG = 0.35f;    // torso rotation factor
        private const float NECK_LAG = 0.5f;      // neck rotation factor
        private const float HEAD_LOOKAT_LAG_HALF_LIFE = 0.15f;      // half-life of lookat targeting for head
        private const float TORSO_LOOKAT_LAG_HALF_LIFE = 0.27f;     // half-life of lookat targeting for torso
        private const float HEAD_ROTATION_CONSTRAINT = LLMathConst.F_PI_BY_TWO * 0.8f;  // limit angle for head rotation
        private const float MIN_HEAD_LOOKAT_DISTANCE = 0.3f;  // minimum distance from head before we turn to look at it

        public LLCharacter mCharacter;
        public LLJoint mTorsoJoint;
        public LLJoint mHeadJoint;
        public LLJoint mRootJoint;
        public LLJoint mPelvisJoint;

        // joint states to be animated
        public readonly LLJointState mTorsoState;
        public readonly LLJointState mNeckState;
        public readonly LLJointState mHeadState;

        public LLQuaternion mLastHeadRot = LLQuaternion.DEFAULT;

        public LLHeadRotMotion(LLUUID id) : base(id)
        {
            mCharacter = null;
            mTorsoJoint = null;
            mHeadJoint = null;
            mName = "head_rot";

            mTorsoState = new LLJointState();
            mNeckState = new LLJointState();
            mHeadState = new LLJointState();
        }

        public static LLMotion create(LLUUID id) => new LLHeadRotMotion(id);

        public override bool getLoop() => true;
        public override float getDuration() => 0.0f;
        public override float getEaseInDuration() => 1f;
        public override float getEaseOutDuration() => 1f;
        public override float getMinPixelArea() => MIN_REQUIRED_PIXEL_AREA_HEAD_ROT;
        public override LLJoint.JointPriority getPriority() => LLJoint.JointPriority.MEDIUM_PRIORITY;
        public override LLMotionBlendType getBlendType() => LLMotionBlendType.NORMAL_BLEND;

        public override LLMotionInitStatus onInitialize(LLCharacter character)
        {
            if (character == null)
            {
                return LLMotionInitStatus.STATUS_FAILURE;
            }
            mCharacter = character;

            mPelvisJoint = character.getJoint("mPelvis");
            if (mPelvisJoint == null)
            {
                LLCharacterLog.info(getName() + ": Can't get pelvis joint.");
                return LLMotionInitStatus.STATUS_FAILURE;
            }

            mRootJoint = character.getJoint("mRoot");
            if (mRootJoint == null)
            {
                LLCharacterLog.info(getName() + ": Can't get root joint.");
                return LLMotionInitStatus.STATUS_FAILURE;
            }

            mTorsoJoint = character.getJoint("mTorso");
            if (mTorsoJoint == null)
            {
                LLCharacterLog.info(getName() + ": Can't get torso joint.");
                return LLMotionInitStatus.STATUS_FAILURE;
            }

            mHeadJoint = character.getJoint("mHead");
            if (mHeadJoint == null)
            {
                LLCharacterLog.info(getName() + ": Can't get head joint.");
                return LLMotionInitStatus.STATUS_FAILURE;
            }

            mTorsoState.setJoint(character.getJoint("mTorso"));
            if (mTorsoState.getJoint() == null)
            {
                LLCharacterLog.info(getName() + ": Can't get torso joint.");
                return LLMotionInitStatus.STATUS_FAILURE;
            }

            mNeckState.setJoint(character.getJoint("mNeck"));
            if (mNeckState.getJoint() == null)
            {
                LLCharacterLog.info(getName() + ": Can't get neck joint.");
                return LLMotionInitStatus.STATUS_FAILURE;
            }

            mHeadState.setJoint(character.getJoint("mHead"));
            if (mHeadState.getJoint() == null)
            {
                LLCharacterLog.info(getName() + ": Can't get head joint.");
                return LLMotionInitStatus.STATUS_FAILURE;
            }

            mTorsoState.setUsage(LLJointState.ROT);
            mNeckState.setUsage(LLJointState.ROT);
            mHeadState.setUsage(LLJointState.ROT);

            addJointState(mTorsoState);
            addJointState(mNeckState);
            addJointState(mHeadState);

            mLastHeadRot.loadIdentity();

            return LLMotionInitStatus.STATUS_SUCCESS;
        }

        protected internal override bool onActivate() => true;

        public override bool onUpdate(float time, byte[] joint_mask)
        {
            LLQuaternion targetHeadRotWorld;
            LLQuaternion currentRootRotWorld = mRootJoint.getWorldRotation();
            LLQuaternion currentInvRootRotWorld = ~currentRootRotWorld;

            LLSmoothInterpolation smooth = mCharacter.getSmoothInterpolation();
            float head_slerp_amt = smooth.getInterpolant(HEAD_LOOKAT_LAG_HALF_LIFE);
            float torso_slerp_amt = smooth.getInterpolant(TORSO_LOOKAT_LAG_HALF_LIFE);

            if (mCharacter.getAnimationData("LookAtPoint") is StrongBox<LLVector3> targetPos)
            {
                LLVector3 headLookAt = targetPos.Value;

                float lookatDistance = headLookAt.normVec();

                if (lookatDistance < MIN_HEAD_LOOKAT_DISTANCE)
                {
                    targetHeadRotWorld = mPelvisJoint.getWorldRotation();
                }
                else
                {
                    LLVector3 root_up = new LLVector3(0f, 0f, 1f) * currentRootRotWorld;
                    LLVector3 left = LLVector3.Cross(root_up, headLookAt);
                    // if look_at has zero length, fail
                    // if look_at and skyward are parallel, fail
                    //
                    // Test both of these conditions with a cross product.

                    if (left.magVecSquared() < 0.15f)
                    {
                        LLVector3 root_at = new LLVector3(1f, 0f, 0f) * currentRootRotWorld;
                        root_at.Z = 0f;
                        root_at.normVec();

                        headLookAt = LLVector3.lerp(headLookAt, root_at, 0.4f);
                        headLookAt.normVec();

                        left = LLVector3.Cross(root_up, headLookAt);
                    }

                    // Make sure look_at and skyward and not parallel
                    // and neither are zero length
                    LLVector3 up = LLVector3.Cross(headLookAt, left);

                    targetHeadRotWorld = LLQuaternion.FromAxes(headLookAt, left, up);
                }
            }
            else
            {
                targetHeadRotWorld = currentRootRotWorld;
            }

            LLQuaternion head_rot_local = targetHeadRotWorld * currentInvRootRotWorld;
            head_rot_local = LLMotionMath.constrain(head_rot_local, HEAD_ROTATION_CONSTRAINT);

            // set final torso rotation
            // Set torso target rotation such that it lags behind the head rotation
            // by a fixed amount.
            LLQuaternion torso_rot_local = LLQuaternion.nlerp(TORSO_LAG, LLQuaternion.DEFAULT, head_rot_local);
            mTorsoState.setRotation(LLQuaternion.nlerp(torso_slerp_amt, mTorsoState.getRotation(), torso_rot_local));

            head_rot_local = LLQuaternion.nlerp(head_slerp_amt, mLastHeadRot, head_rot_local);
            mLastHeadRot = head_rot_local;

            // Set the head rotation.
            if (mNeckState.getJoint() != null && mNeckState.getJoint().getParent() != null)
            {
                LLQuaternion torsoRotLocal = mNeckState.getJoint().getParent().getWorldRotation() * currentInvRootRotWorld;
                head_rot_local = head_rot_local * ~torsoRotLocal;
                mNeckState.setRotation(LLQuaternion.nlerp(NECK_LAG, LLQuaternion.DEFAULT, head_rot_local));
                mHeadState.setRotation(LLQuaternion.nlerp(1f - NECK_LAG, LLQuaternion.DEFAULT, head_rot_local));
            }

            return true;
        }

        public override void onDeactivate()
        {
        }
    }

    /// <summary>
    /// llheadrotmotion.h LLEyeMotion: eye targeting ("LookAtPoint"), jitter, look-away and blinking (the
    /// "Blink_Left" / "Blink_Right" visual params, through the host).
    /// </summary>
    public class LLEyeMotion : LLMotion
    {
        public const float MIN_REQUIRED_PIXEL_AREA_EYE = 25000f;

        private const float EYE_JITTER_MIN_TIME = 0.3f; // min amount of time between eye "jitter" motions
        private const float EYE_JITTER_MAX_TIME = 2.5f; // max amount of time between eye "jitter" motions
        private const float EYE_JITTER_MAX_YAW = 0.08f; // max yaw of eye jitter motion
        private const float EYE_JITTER_MAX_PITCH = 0.015f; // max pitch of eye jitter motion
        private const float EYE_LOOK_AWAY_MIN_TIME = 5f; // min amount of time between eye "look away" motions
        private const float EYE_LOOK_AWAY_MAX_TIME = 15f; // max amount of time between eye "look away" motions
        private const float EYE_LOOK_BACK_MIN_TIME = 1f; // min amount of time before looking back after looking away
        private const float EYE_LOOK_BACK_MAX_TIME = 5f; // max amount of time before looking back after looking away
        private const float EYE_LOOK_AWAY_MAX_YAW = 0.15f; // max yaw of eye look away motion
        private const float EYE_LOOK_AWAY_MAX_PITCH = 0.12f; // max pitch of look away motion
        private const float EYE_ROT_LIMIT_ANGLE = LLMathConst.F_PI_BY_TWO * 0.3f; //max angle in radians for eye rotation

        private const float EYE_BLINK_MIN_TIME = 0.5f; // minimum amount of time between blinks
        private const float EYE_BLINK_MAX_TIME = 8f; // maximum amount of time between blinks
        private const float EYE_BLINK_CLOSE_TIME = 0.03f; // how long the eye stays closed in a blink
        private const float EYE_BLINK_SPEED = 0.015f;     // seconds it takes for a eye open/close movement
        private const float EYE_BLINK_TIME_DELTA = 0.005f; // time between one eye starting a blink and the other following

        public LLCharacter mCharacter;
        public LLJoint mHeadJoint;
        public readonly LLJointState mLeftEyeState;
        public readonly LLJointState mRightEyeState;
        public readonly LLJointState mAltLeftEyeState;
        public readonly LLJointState mAltRightEyeState;

        public readonly LLFrameTimer mEyeJitterTimer = new LLFrameTimer();
        public float mEyeJitterTime;
        public float mEyeJitterYaw;
        public float mEyeJitterPitch;
        public float mEyeLookAwayTime;
        public float mEyeLookAwayYaw;
        public float mEyeLookAwayPitch;

        // eye blinking
        public readonly LLFrameTimer mEyeBlinkTimer = new LLFrameTimer();
        public float mEyeBlinkTime;
        public bool mEyesClosed;

        public LLEyeMotion(LLUUID id) : base(id)
        {
            mCharacter = null;
            mEyeJitterTime = 0f;
            mEyeJitterYaw = 0f;
            mEyeJitterPitch = 0f;

            mEyeLookAwayTime = 0f;
            mEyeLookAwayYaw = 0f;
            mEyeLookAwayPitch = 0f;

            mEyeBlinkTime = 0f;
            mEyesClosed = false;

            mHeadJoint = null;

            mName = "eye_rot";

            mLeftEyeState = new LLJointState();
            mAltLeftEyeState = new LLJointState();

            mRightEyeState = new LLJointState();
            mAltRightEyeState = new LLJointState();
        }

        public static LLMotion create(LLUUID id) => new LLEyeMotion(id);

        public override bool getLoop() => true;
        public override float getDuration() => 0.0f;
        public override float getEaseInDuration() => 0.5f;
        public override float getEaseOutDuration() => 0.5f;
        public override float getMinPixelArea() => MIN_REQUIRED_PIXEL_AREA_EYE;
        public override LLJoint.JointPriority getPriority() => LLJoint.JointPriority.MEDIUM_PRIORITY;
        public override LLMotionBlendType getBlendType() => LLMotionBlendType.NORMAL_BLEND;

        public override LLMotionInitStatus onInitialize(LLCharacter character)
        {
            mCharacter = character;

            // CF-DEVIATION: Firestorm's LLFrameTimers start at construction (global frame clock); these start here.
            mEyeJitterTimer.start(character.getHost());
            mEyeBlinkTimer.start(character.getHost());

            mHeadJoint = character.getJoint("mHead");
            if (mHeadJoint == null)
            {
                LLCharacterLog.info(getName() + ": Can't get head joint.");
                return LLMotionInitStatus.STATUS_FAILURE;
            }

            mLeftEyeState.setJoint(character.getJoint("mEyeLeft"));
            if (mLeftEyeState.getJoint() == null)
            {
                LLCharacterLog.info(getName() + ": Can't get left eyeball joint.");
                return LLMotionInitStatus.STATUS_FAILURE;
            }

            mAltLeftEyeState.setJoint(character.getJoint("mFaceEyeAltLeft"));
            if (mAltLeftEyeState.getJoint() == null)
            {
                LLCharacterLog.info(getName() + ": Can't get alt left eyeball joint.");
                return LLMotionInitStatus.STATUS_FAILURE;
            }

            mRightEyeState.setJoint(character.getJoint("mEyeRight"));
            if (mRightEyeState.getJoint() == null)
            {
                LLCharacterLog.info(getName() + ": Can't get right eyeball joint.");
                return LLMotionInitStatus.STATUS_FAILURE;
            }

            mAltRightEyeState.setJoint(character.getJoint("mFaceEyeAltRight"));
            if (mAltRightEyeState.getJoint() == null)
            {
                LLCharacterLog.info(getName() + ": Can't get alt right eyeball joint.");
                return LLMotionInitStatus.STATUS_FAILURE;
            }

            mLeftEyeState.setUsage(LLJointState.ROT);
            mAltLeftEyeState.setUsage(LLJointState.ROT);

            mRightEyeState.setUsage(LLJointState.ROT);
            mAltRightEyeState.setUsage(LLJointState.ROT);

            addJointState(mLeftEyeState);
            addJointState(mAltLeftEyeState);

            addJointState(mRightEyeState);
            addJointState(mAltRightEyeState);

            return LLMotionInitStatus.STATUS_SUCCESS;
        }

        protected internal override bool onActivate() => true;

        /// <summary>adjustEyeTarget(targetPos, left_eye_state, right_eye_state). targetPos null = no target.</summary>
        public void adjustEyeTarget(StrongBox<LLVector3> targetPos, LLJointState left_eye_state, LLJointState right_eye_state)
        {
            // Compute eye rotation.
            bool has_eye_target = false;
            LLQuaternion target_eye_rot;
            LLVector3 eye_look_at;
            float vergence;

            if (targetPos != null)
            {
                var skyward = new LLVector3(0f, 0f, 1f);
                LLVector3 left;
                LLVector3 up;

                eye_look_at = targetPos.Value;
                has_eye_target = true;
                float lookAtDistance = eye_look_at.normVec();

                left = LLVector3.Cross(skyward, eye_look_at);
                up = LLVector3.Cross(eye_look_at, left);

                target_eye_rot = LLQuaternion.FromAxes(eye_look_at, left, up);
                // convert target rotation to head-local coordinates
                target_eye_rot = target_eye_rot * ~mHeadJoint.getWorldRotation();
                // eliminate any Euler roll - we're lucky that roll is applied last.
                target_eye_rot.getEulerAngles(out float roll, out float pitch, out float yaw);
                target_eye_rot = LLMotionMath.setQuat(0.0f, pitch, yaw);
                // constrain target orientation to be in front of avatar's face
                target_eye_rot = LLMotionMath.constrain(target_eye_rot, EYE_ROT_LIMIT_ANGLE);

                // calculate vergence
                float interocular_dist = (left_eye_state.getJoint().getWorldPosition() - right_eye_state.getJoint().getWorldPosition()).magVec();
                vergence = -System.MathF.Atan2((interocular_dist / 2f), lookAtDistance);
                // <FS:ND> Guess we should take the return value of that llclamp...
                vergence = LLMathConst.llclamp(vergence, -LLMathConst.F_PI_BY_TWO, 0f);
                // </FS:ND>
            }
            else
            {
                target_eye_rot = LLQuaternion.DEFAULT;
                vergence = 0f;
            }

            //RN: subtract 4 degrees to account for foveal angular offset relative to pupil
            vergence += 4f * LLMathConst.DEG_TO_RAD;

            // calculate eye jitter
            LLQuaternion eye_jitter_rot;

            // vergence not too high...
            if (vergence > -0.05f)
            {
                //...go ahead and jitter
                eye_jitter_rot = LLMotionMath.setQuat(0f, mEyeJitterPitch + mEyeLookAwayPitch, mEyeJitterYaw + mEyeLookAwayYaw);
            }
            else
            {
                //...or don't
                eye_jitter_rot = LLQuaternion.DEFAULT;
            }

            // calculate vergence of eyes as an object gets closer to the avatar's head
            LLQuaternion vergence_quat;

            if (has_eye_target)
            {
                vergence_quat = LLQuaternion.AngleAxis(vergence, new LLVector3(0f, 0f, 1f));
            }
            else
            {
                vergence_quat = LLQuaternion.DEFAULT;
            }

            // calculate eye rotations
            LLQuaternion left_eye_rot = target_eye_rot;
            left_eye_rot = vergence_quat * eye_jitter_rot * left_eye_rot;

            LLQuaternion right_eye_rot = target_eye_rot;
            vergence_quat = LLMotionMath.transQuat(vergence_quat);
            right_eye_rot = vergence_quat * eye_jitter_rot * right_eye_rot;

            left_eye_state.setRotation(left_eye_rot);
            right_eye_state.setRotation(right_eye_rot);
        }

        public override bool onUpdate(float time, byte[] joint_mask)
        {
            //calculate jitter
            if (mEyeJitterTimer.getElapsedTimeF32() > mEyeJitterTime)
            {
                mEyeJitterTime = EYE_JITTER_MIN_TIME + LLMotionMath.ll_frand(EYE_JITTER_MAX_TIME - EYE_JITTER_MIN_TIME);
                mEyeJitterYaw = (LLMotionMath.ll_frand(2f) - 1f) * EYE_JITTER_MAX_YAW;
                mEyeJitterPitch = (LLMotionMath.ll_frand(2f) - 1f) * EYE_JITTER_MAX_PITCH;
                // make sure lookaway time count gets updated, because we're resetting the timer
                mEyeLookAwayTime -= LLMathConst.llmax(0f, mEyeJitterTimer.getElapsedTimeF32());
                mEyeJitterTimer.reset();
            }
            else if (mEyeJitterTimer.getElapsedTimeF32() > mEyeLookAwayTime)
            {
                if (LLMotionMath.ll_frand() > 0.1f)
                {
                    // blink while moving eyes some percentage of the time
                    mEyeBlinkTime = mEyeBlinkTimer.getElapsedTimeF32();
                }
                if (mEyeLookAwayYaw == 0f && mEyeLookAwayPitch == 0f)
                {
                    mEyeLookAwayYaw = (LLMotionMath.ll_frand(2f) - 1f) * EYE_LOOK_AWAY_MAX_YAW;
                    mEyeLookAwayPitch = (LLMotionMath.ll_frand(2f) - 1f) * EYE_LOOK_AWAY_MAX_PITCH;
                    mEyeLookAwayTime = EYE_LOOK_BACK_MIN_TIME + LLMotionMath.ll_frand(EYE_LOOK_BACK_MAX_TIME - EYE_LOOK_BACK_MIN_TIME);
                }
                else
                {
                    mEyeLookAwayYaw = 0f;
                    mEyeLookAwayPitch = 0f;
                    mEyeLookAwayTime = EYE_LOOK_AWAY_MIN_TIME + LLMotionMath.ll_frand(EYE_LOOK_AWAY_MAX_TIME - EYE_LOOK_AWAY_MIN_TIME);
                }
            }

            // do blinking
            if (!mEyesClosed && mEyeBlinkTimer.getElapsedTimeF32() >= mEyeBlinkTime)
            {
                float leftEyeBlinkMorph = mEyeBlinkTimer.getElapsedTimeF32() - mEyeBlinkTime;
                float rightEyeBlinkMorph = leftEyeBlinkMorph - EYE_BLINK_TIME_DELTA;

                leftEyeBlinkMorph = LLMathConst.llclamp(leftEyeBlinkMorph / EYE_BLINK_SPEED, 0f, 1f);
                rightEyeBlinkMorph = LLMathConst.llclamp(rightEyeBlinkMorph / EYE_BLINK_SPEED, 0f, 1f);
                mCharacter.setVisualParamWeight("Blink_Left", leftEyeBlinkMorph);
                mCharacter.setVisualParamWeight("Blink_Right", rightEyeBlinkMorph);
                mCharacter.updateVisualParams();

                if (rightEyeBlinkMorph == 1f)
                {
                    mEyesClosed = true;
                    mEyeBlinkTime = EYE_BLINK_CLOSE_TIME;
                    mEyeBlinkTimer.reset();
                }
            }
            else if (mEyesClosed)
            {
                if (mEyeBlinkTimer.getElapsedTimeF32() >= mEyeBlinkTime)
                {
                    float leftEyeBlinkMorph = mEyeBlinkTimer.getElapsedTimeF32() - mEyeBlinkTime;
                    float rightEyeBlinkMorph = leftEyeBlinkMorph - EYE_BLINK_TIME_DELTA;

                    leftEyeBlinkMorph = 1f - LLMathConst.llclamp(leftEyeBlinkMorph / EYE_BLINK_SPEED, 0f, 1f);
                    rightEyeBlinkMorph = 1f - LLMathConst.llclamp(rightEyeBlinkMorph / EYE_BLINK_SPEED, 0f, 1f);
                    mCharacter.setVisualParamWeight("Blink_Left", leftEyeBlinkMorph);
                    mCharacter.setVisualParamWeight("Blink_Right", rightEyeBlinkMorph);
                    mCharacter.updateVisualParams();

                    if (rightEyeBlinkMorph == 0f)
                    {
                        mEyesClosed = false;
                        mEyeBlinkTime = EYE_BLINK_MIN_TIME + LLMotionMath.ll_frand(EYE_BLINK_MAX_TIME - EYE_BLINK_MIN_TIME);
                        mEyeBlinkTimer.reset();
                    }
                }
            }

            var targetPos = mCharacter.getAnimationData("LookAtPoint") as StrongBox<LLVector3>;

            adjustEyeTarget(targetPos, mLeftEyeState, mRightEyeState);
            adjustEyeTarget(targetPos, mAltLeftEyeState, mAltRightEyeState);

            return true;
        }

        public override void onDeactivate()
        {
            LLJoint joint = mLeftEyeState.getJoint();
            if (joint != null)
            {
                joint.setRotation(LLQuaternion.DEFAULT);
            }

            joint = mAltLeftEyeState.getJoint();
            if (joint != null)
            {
                joint.setRotation(LLQuaternion.DEFAULT);
            }

            joint = mRightEyeState.getJoint();
            if (joint != null)
            {
                joint.setRotation(LLQuaternion.DEFAULT);
            }

            joint = mAltRightEyeState.getJoint();
            if (joint != null)
            {
                joint.setRotation(LLQuaternion.DEFAULT);
            }
        }
    }
}
