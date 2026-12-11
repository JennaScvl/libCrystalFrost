// Part of libcrystalfrost (LGPL 2.1). Translated from Firestorm's indra/llcharacter/llkeyframewalkmotion.cpp/.h
// (LLKeyframeWalkMotion, LLWalkAdjustMotion, LLFlyAdjustMotion), with the same arithmetic and order of operations.
//
// Animation data: "Walk Speed" (F32*, pointing at LLWalkAdjustMotion::mAnimSpeed) as a
// System.Runtime.CompilerServices.StrongBox<float> owned by the walk-adjust motion; "Down Foot" (removed only).

using System.Runtime.CompilerServices;

namespace CrystalFrost.Runtime.Character
{
    /// <summary>
    /// llkeyframewalkmotion.h LLKeyframeWalkMotion: a keyframe walk cycle whose playback rate follows "Walk Speed".
    /// CF-DEVIATION: Firestorm's subclass keeps its own mCharacter next to LLKeyframeMotion's; here the inherited
    /// one (the same pointer).
    /// </summary>
    public class LLKeyframeWalkMotion : LLKeyframeMotion
    {
        public const float MIN_REQUIRED_PIXEL_AREA_WALK_ADJUST = 20f;
        public const float MIN_REQUIRED_PIXEL_AREA_FLY_ADJUST = 20f;

        // llkeyframewalkmotion.cpp constants
        internal const float MAX_WALK_PLAYBACK_SPEED = 8f;        // max m/s for which we adjust walk cycle speed
        internal const float MIN_WALK_SPEED = 0.1f;               // minimum speed at which we use velocity for down foot detection
        internal const float TIME_EPSILON = 0.001f;               // minumum frame time
        internal const float MAX_TIME_DELTA = 2f;                 // max two seconds a frame for calculating interpolation
        internal static float SPEED_ADJUST_MAX_SEC = 2f;          // maximum adjustment to walk animation playback speed for a second
        internal static float ANIM_SPEED_MAX = 1.5f;              // absolute upper limit on animation speed
        internal const float MAX_ROLL = 0.6f;
        internal const float SPEED_ADJUST_TIME_CONSTANT = 0.1f;   // time constant for speed adjustment interpolation

        public float mCyclePhase;
        public float mRealTimeLast;
        public float mAdjTimeLast;
        public int mDownFoot;

        public LLKeyframeWalkMotion(LLUUID id) : base(id)
        {
            mCharacter = null;
            mCyclePhase = 0.0f;
            mRealTimeLast = 0.0f;
            mAdjTimeLast = 0.0f;
            mDownFoot = 0;
        }

        public static new LLMotion create(LLUUID id) => new LLKeyframeWalkMotion(id);

        public override LLMotionInitStatus onInitialize(LLCharacter character)
        {
            mCharacter = character;

            return base.onInitialize(character);
        }

        protected internal override bool onActivate()
        {
            mRealTimeLast = 0.0f;
            mAdjTimeLast = 0.0f;

            return base.onActivate();
        }

        public override void onDeactivate()
        {
            mCharacter.removeAnimationData("Down Foot");
            base.onDeactivate();
        }

        public override bool onUpdate(float time, byte[] joint_mask)
        {
            // compute time since last update
            float deltaTime = time - mRealTimeLast;

            float speed = (mCharacter.getAnimationData("Walk Speed") is StrongBox<float> speed_ptr) ? speed_ptr.Value : 1f;

            // adjust the passage of time accordingly
            float adjusted_time = mAdjTimeLast + (deltaTime * speed);

            // save time for next update
            mRealTimeLast = time;
            mAdjTimeLast = adjusted_time;

            // handle wrap around
            if (adjusted_time < 0.0f)
            {
                adjusted_time = getDuration() + (adjusted_time % getDuration());
            }

            // let the base class update the cycle
            return base.onUpdate(adjusted_time, joint_mask);
        }
    }

    /// <summary>
    /// llkeyframewalkmotion.h LLWalkAdjustMotion: derives the walk playback rate ("Walk Speed") from the avatar's
    /// velocity and the planted foot's drift, so the feet do not slide.
    /// </summary>
    public class LLWalkAdjustMotion : LLMotion
    {
        public LLCharacter mCharacter;
        public LLJoint mLeftAnkleJoint;
        public LLJoint mRightAnkleJoint;
        public readonly LLJointState mPelvisState;
        public LLJoint mPelvisJoint;
        public LLVector3d mLastLeftFootGlobalPos;
        public LLVector3d mLastRightFootGlobalPos;
        public float mLastTime;
        public float mAdjustedSpeed;
        /// <summary>mAnimSpeed; the "Walk Speed" animation data points at it (CF-DEVIATION: a holder, see the file header).</summary>
        public readonly StrongBox<float> mAnimSpeed = new StrongBox<float>(0f);
        public float mRelativeDir;
        public LLVector3 mPelvisOffset;
        public float mAnkleOffset;

        public LLWalkAdjustMotion(LLUUID id) : base(id)
        {
            mLastTime = 0f;
            mAnimSpeed.Value = 0f;
            mAdjustedSpeed = 0f;
            mRelativeDir = 0f;
            mAnkleOffset = 0f;
            mName = "walk_adjust";
            mPelvisState = new LLJointState();
        }

        public static LLMotion create(LLUUID id) => new LLWalkAdjustMotion(id);

        public override LLJoint.JointPriority getPriority() => LLJoint.JointPriority.HIGH_PRIORITY;
        public override bool getLoop() => true;
        public override float getDuration() => 0f;
        public override float getEaseInDuration() => 0f;
        public override float getEaseOutDuration() => 0f;
        public override float getMinPixelArea() => LLKeyframeWalkMotion.MIN_REQUIRED_PIXEL_AREA_WALK_ADJUST;
        public override LLMotionBlendType getBlendType() => LLMotionBlendType.ADDITIVE_BLEND;

        public override LLMotionInitStatus onInitialize(LLCharacter character)
        {
            mCharacter = character;
            mLeftAnkleJoint = mCharacter.getJoint("mAnkleLeft");
            mRightAnkleJoint = mCharacter.getJoint("mAnkleRight");

            mPelvisJoint = mCharacter.getJoint("mPelvis");
            mPelvisState.setJoint(mPelvisJoint);
            if (mPelvisJoint == null)
            {
                LLCharacterLog.warn(getName() + ": Can't get pelvis joint.");
                return LLMotionInitStatus.STATUS_FAILURE;
            }

            mPelvisState.setUsage(LLJointState.POS);
            addJointState(mPelvisState);

            return LLMotionInitStatus.STATUS_SUCCESS;
        }

        protected internal override bool onActivate()
        {
            mAnimSpeed.Value = 0f;
            mAdjustedSpeed = 0f;
            mRelativeDir = 1f;
            mPelvisState.setPosition(LLVector3.zero);
            // store ankle positions for next frame
            mLastLeftFootGlobalPos = mCharacter.getPosGlobalFromAgent(mLeftAnkleJoint.getWorldPosition());
            mLastLeftFootGlobalPos.Z = 0.0;

            mLastRightFootGlobalPos = mCharacter.getPosGlobalFromAgent(mRightAnkleJoint.getWorldPosition());
            mLastRightFootGlobalPos.Z = 0.0;

            float leftAnkleOffset = (mLeftAnkleJoint.getWorldPosition() - mCharacter.getCharacterPosition()).magVec();
            float rightAnkleOffset = (mRightAnkleJoint.getWorldPosition() - mCharacter.getCharacterPosition()).magVec();
            mAnkleOffset = LLMathConst.llmax(leftAnkleOffset, rightAnkleOffset);

            return true;
        }

        public override bool onUpdate(float time, byte[] joint_mask)
        {
            // delta_time is guaranteed to be non zero
            float delta_time = LLMathConst.llclamp(time - mLastTime, LLKeyframeWalkMotion.TIME_EPSILON, LLKeyframeWalkMotion.MAX_TIME_DELTA);
            mLastTime = time;

            // find the avatar motion vector in the XY plane
            LLVector3 avatar_velocity = mCharacter.getCharacterVelocity() * mCharacter.getTimeDilation();
            avatar_velocity.Z = 0f;

            float speed = LLMathConst.llclamp(avatar_velocity.magVec(), 0f, LLKeyframeWalkMotion.MAX_WALK_PLAYBACK_SPEED);

            // grab avatar->world transforms
            LLQuaternion avatar_to_world_rot = mCharacter.getRootJoint().getWorldRotation();

            LLQuaternion world_to_avatar_rot = ~avatar_to_world_rot; // conjugate()

            LLVector3 foot_slip_vector;

            LLSmoothInterpolation smooth = mCharacter.getSmoothInterpolation();

            // find foot drift along velocity vector
            if (speed > LLKeyframeWalkMotion.MIN_WALK_SPEED)
            {   // walking/running

                // calculate world-space foot drift
                // use global coordinates to seamlessly handle region crossings
                LLVector3d leftFootGlobalPosition = mCharacter.getPosGlobalFromAgent(mLeftAnkleJoint.getWorldPosition());
                leftFootGlobalPosition.Z = 0.0;
                var leftFootDelta = new LLVector3(leftFootGlobalPosition - mLastLeftFootGlobalPos);
                mLastLeftFootGlobalPos = leftFootGlobalPosition;

                LLVector3d rightFootGlobalPosition = mCharacter.getPosGlobalFromAgent(mRightAnkleJoint.getWorldPosition());
                rightFootGlobalPosition.Z = 0.0;
                var rightFootDelta = new LLVector3(rightFootGlobalPosition - mLastRightFootGlobalPos);
                mLastRightFootGlobalPos = rightFootGlobalPosition;

                // get foot drift along avatar direction of motion
                float left_foot_slip_amt = LLVector3.Dot(leftFootDelta, avatar_velocity);
                float right_foot_slip_amt = LLVector3.Dot(rightFootDelta, avatar_velocity);

                // if right foot is pushing back faster than left foot...
                if (right_foot_slip_amt < left_foot_slip_amt)
                {   //...use it to calculate optimal animation speed
                    foot_slip_vector = rightFootDelta;
                }
                else
                {   // otherwise use the left foot
                    foot_slip_vector = leftFootDelta;
                }

                // CF-CUT(MISC): the commented-out mPelvisOffset drift compensation (dead code in Firestorm too).

                LLVector3 avatar_movement_dir = avatar_velocity;
                avatar_movement_dir.normalize();

                // planted foot speed is avatar velocity - foot slip amount along avatar movement direction
                float foot_speed = speed - ((LLVector3.Dot(foot_slip_vector, avatar_movement_dir)) / delta_time);
                // <FS:CR> Prevent slow walking animation bug
                if (foot_speed < 0.0f) foot_speed = 0.0f;
                // </FS:CR>

                // multiply animation playback rate so that foot speed matches avatar speed
                float min_speed_multiplier = LLMathConst.clamp_rescale(speed, 0f, 1f, 0f, 0.1f);
                float desired_speed_multiplier = LLMathConst.llclamp(speed / foot_speed, min_speed_multiplier, LLKeyframeWalkMotion.ANIM_SPEED_MAX);

                // blend towards new speed adjustment value
                float new_speed_adjust = smooth.lerp(mAdjustedSpeed, desired_speed_multiplier, LLKeyframeWalkMotion.SPEED_ADJUST_TIME_CONSTANT);

                // limit that rate at which the speed adjustment changes
                float speedDelta = LLMathConst.llclamp(new_speed_adjust - mAdjustedSpeed,
                                                       -LLKeyframeWalkMotion.SPEED_ADJUST_MAX_SEC * delta_time,
                                                       LLKeyframeWalkMotion.SPEED_ADJUST_MAX_SEC * delta_time);
                mAdjustedSpeed += speedDelta;

                // modulate speed by dot products of facing and velocity
                // so that if we are moving sideways, we slow down the animation
                // and if we're moving backward, we walk backward
                // do this at the end to be more responsive to direction changes instead of in the above speed calculations
                float directional_factor = (avatar_movement_dir * world_to_avatar_rot).X;

                mAnimSpeed.Value = mAdjustedSpeed * directional_factor;
            }
            else
            {   // standing/turning

                // damp out speed adjustment to 0
                mAnimSpeed.Value = smooth.lerp(mAnimSpeed.Value, 1f, 0.2f);
            }

            // broadcast walk speed change
            mCharacter.setAnimationData("Walk Speed", mAnimSpeed);

            // set position
            // need to update *some* joint to keep this animation active
            mPelvisState.setPosition(mPelvisOffset);

            return true;
        }

        public override void onDeactivate()
        {
            mCharacter.removeAnimationData("Walk Speed");
        }
    }

    /// <summary>llkeyframewalkmotion.h LLFlyAdjustMotion: banks the pelvis into turns while flying fast.</summary>
    public class LLFlyAdjustMotion : LLMotion
    {
        public LLCharacter mCharacter;
        public readonly LLJointState mPelvisState;
        public float mRoll;

        public LLFlyAdjustMotion(LLUUID id) : base(id)
        {
            mRoll = 0f;
            mName = "fly_adjust";

            mPelvisState = new LLJointState();
        }

        public static LLMotion create(LLUUID id) => new LLFlyAdjustMotion(id);

        public override void onDeactivate() { }
        public override LLJoint.JointPriority getPriority() => LLJoint.JointPriority.HIGHER_PRIORITY;
        public override bool getLoop() => true;
        public override float getDuration() => 0f;
        public override float getEaseInDuration() => 0f;
        public override float getEaseOutDuration() => 0f;
        public override float getMinPixelArea() => LLKeyframeWalkMotion.MIN_REQUIRED_PIXEL_AREA_FLY_ADJUST;
        public override LLMotionBlendType getBlendType() => LLMotionBlendType.ADDITIVE_BLEND;

        public override LLMotionInitStatus onInitialize(LLCharacter character)
        {
            mCharacter = character;

            LLJoint pelvisJoint = mCharacter.getJoint("mPelvis");
            mPelvisState.setJoint(pelvisJoint);
            if (pelvisJoint == null)
            {
                LLCharacterLog.warn(getName() + ": Can't get pelvis joint.");
                return LLMotionInitStatus.STATUS_FAILURE;
            }

            mPelvisState.setUsage(LLJointState.POS | LLJointState.ROT);
            addJointState(mPelvisState);

            return LLMotionInitStatus.STATUS_SUCCESS;
        }

        protected internal override bool onActivate()
        {
            mPelvisState.setPosition(LLVector3.zero);
            mPelvisState.setRotation(LLQuaternion.DEFAULT);
            mRoll = 0f;
            return true;
        }

        public override bool onUpdate(float time, byte[] joint_mask)
        {
            LLVector3 ang_vel = mCharacter.getCharacterAngularVelocity() * mCharacter.getTimeDilation();
            float speed = mCharacter.getCharacterVelocity().magVec();

            float roll_factor = LLMathConst.clamp_rescale(speed, 7f, 15f, 0f, -LLKeyframeWalkMotion.MAX_ROLL);
            float target_roll = LLMathConst.llclamp(ang_vel.Z, -4f, 4f) * roll_factor;

            // roll is critically damped interpolation between current roll and angular velocity-derived target roll
            // (F32Milliseconds(100.f): a time constant of 0.1 s)
            mRoll = mCharacter.getSmoothInterpolation().lerp(mRoll, target_roll, 0.1f);

            LLQuaternion roll = LLQuaternion.AngleAxis(mRoll, new LLVector3(0f, 0f, 1f));
            mPelvisState.setRotation(roll);

            return true;
        }
    }
}
