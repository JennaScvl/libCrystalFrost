// Part of libcrystalfrost (LGPL 2.1). Translated from the private LLVOAvatar support classes in Firestorm's
// indra/newview/llvoavatar.cpp (LLBodyNoiseMotion, LLBreatheMotionRot, LLPelvisFixMotion) and their constants, with
// the same arithmetic and order of operations.

namespace CrystalFrost.Runtime.Character
{
    /// <summary>llvoavatar.cpp constants of the support motions.</summary>
    public static class LLAvatarMotionConsts
    {
        public const float TORSO_NOISE_AMOUNT = 1.0f;  // Amount of deviation from up-axis, in degrees
        public const float TORSO_NOISE_SPEED = 0.2f;   // Time scale factor on torso noise.

        public const float BREATHE_ROT_MOTION_STRENGTH = 0.05f;

        public const int MIN_REQUIRED_PIXEL_AREA_BODY_NOISE = 10000;
        public const int MIN_REQUIRED_PIXEL_AREA_BREATHE = 10000;
        public const int MIN_REQUIRED_PIXEL_AREA_PELVIS_FIX = 40;
    }

    /// <summary>llvoavatar.cpp LLBodyNoiseMotion: a slow Perlin-noise sway of the torso (additive).</summary>
    public class LLBodyNoiseMotion : LLMotion
    {
        private readonly LLJointState mTorsoState;

        public LLBodyNoiseMotion(LLUUID id) : base(id)
        {
            mName = "body_noise";
            mTorsoState = new LLJointState();
        }

        public static LLMotion create(LLUUID id) => new LLBodyNoiseMotion(id);

        public override bool getLoop() => true;
        public override float getDuration() => 0.0f;
        public override float getEaseInDuration() => 0.0f;
        public override float getEaseOutDuration() => 0.0f;
        public override LLJoint.JointPriority getPriority() => LLJoint.JointPriority.HIGH_PRIORITY;
        public override LLMotionBlendType getBlendType() => LLMotionBlendType.ADDITIVE_BLEND;
        public override float getMinPixelArea() => LLAvatarMotionConsts.MIN_REQUIRED_PIXEL_AREA_BODY_NOISE;

        public override LLMotionInitStatus onInitialize(LLCharacter character)
        {
            if (!mTorsoState.setJoint(character.getJoint("mTorso")))
            {
                return LLMotionInitStatus.STATUS_FAILURE;
            }

            mTorsoState.setUsage(LLJointState.ROT);

            addJointState(mTorsoState);
            return LLMotionInitStatus.STATUS_SUCCESS;
        }

        protected internal override bool onActivate() => true;

        public override bool onUpdate(float time, byte[] joint_mask)
        {
            // F32 nx[2] = { time*TORSO_NOISE_SPEED, 0 }, ny[2] = { 0, time*TORSO_NOISE_SPEED }
            float noiseX = LLNoise.noise2(time * LLAvatarMotionConsts.TORSO_NOISE_SPEED, 0.0f);
            float noiseY = LLNoise.noise2(0.0f, time * LLAvatarMotionConsts.TORSO_NOISE_SPEED);

            float rx = LLAvatarMotionConsts.TORSO_NOISE_AMOUNT * LLMathConst.DEG_TO_RAD * noiseX / 0.42f;
            float ry = LLAvatarMotionConsts.TORSO_NOISE_AMOUNT * LLMathConst.DEG_TO_RAD * noiseY / 0.42f;
            LLQuaternion tQn = LLMotionMath.setQuat(rx, ry, 0.0f);
            mTorsoState.setRotation(tQn);

            return true;
        }

        public override void onDeactivate() { }

        // test/diagnostic access
        public LLJointState getTorsoState() => mTorsoState;
    }

    /// <summary>llvoavatar.cpp LLBreatheMotionRot: a sinusoidal chest pitch.</summary>
    public class LLBreatheMotionRot : LLMotion
    {
        private readonly LLJointState mChestState;
        protected float mBreatheRate;
        protected LLCharacter mCharacter;

        public LLBreatheMotionRot(LLUUID id) : base(id)
        {
            mBreatheRate = 1f;
            mCharacter = null;
            mName = "breathe_rot";
            mChestState = new LLJointState();
        }

        public static LLMotion create(LLUUID id) => new LLBreatheMotionRot(id);

        public override bool getLoop() => true;
        public override float getDuration() => 0.0f;
        public override float getEaseInDuration() => 0.0f;
        public override float getEaseOutDuration() => 0.0f;
        public override LLJoint.JointPriority getPriority() => LLJoint.JointPriority.MEDIUM_PRIORITY;
        public override LLMotionBlendType getBlendType() => LLMotionBlendType.NORMAL_BLEND;
        public override float getMinPixelArea() => LLAvatarMotionConsts.MIN_REQUIRED_PIXEL_AREA_BREATHE;

        public override LLMotionInitStatus onInitialize(LLCharacter character)
        {
            mCharacter = character;
            bool success = true;

            if (!mChestState.setJoint(character.getJoint("mChest")))
            {
                success = false;
            }

            if (success)
            {
                mChestState.setUsage(LLJointState.ROT);
                addJointState(mChestState);
            }

            if (success)
            {
                return LLMotionInitStatus.STATUS_SUCCESS;
            }
            else
            {
                return LLMotionInitStatus.STATUS_FAILURE;
            }
        }

        protected internal override bool onActivate() => true;

        public override bool onUpdate(float time, byte[] joint_mask)
        {
            mBreatheRate = 1f;

            float breathe_amt = (System.MathF.Sin(mBreatheRate * time) * LLAvatarMotionConsts.BREATHE_ROT_MOTION_STRENGTH);

            mChestState.setRotation(LLQuaternion.AngleAxis(breathe_amt, new LLVector3(0f, 1f, 0f)));

            return true;
        }

        public override void onDeactivate() { }

        // test/diagnostic access
        public LLJointState getChestState() => mChestState;
    }

    /// <summary>llvoavatar.cpp LLPelvisFixMotion: a low-priority zero pelvis offset (keeps the pelvis position defined).</summary>
    public class LLPelvisFixMotion : LLMotion
    {
        private readonly LLJointState mPelvisState;
        protected LLCharacter mCharacter;

        public LLPelvisFixMotion(LLUUID id) : base(id)
        {
            mCharacter = null;
            mName = "pelvis_fix";

            mPelvisState = new LLJointState();
        }

        public static LLMotion create(LLUUID id) => new LLPelvisFixMotion(id);

        public override bool getLoop() => true;
        public override float getDuration() => 0.0f;
        public override float getEaseInDuration() => 0.5f;
        public override float getEaseOutDuration() => 0.5f;
        public override LLJoint.JointPriority getPriority() => LLJoint.JointPriority.LOW_PRIORITY;
        public override LLMotionBlendType getBlendType() => LLMotionBlendType.NORMAL_BLEND;
        public override float getMinPixelArea() => LLAvatarMotionConsts.MIN_REQUIRED_PIXEL_AREA_PELVIS_FIX;

        public override LLMotionInitStatus onInitialize(LLCharacter character)
        {
            mCharacter = character;

            if (!mPelvisState.setJoint(character.getJoint("mPelvis")))
            {
                return LLMotionInitStatus.STATUS_FAILURE;
            }

            mPelvisState.setUsage(LLJointState.POS);

            addJointState(mPelvisState);
            return LLMotionInitStatus.STATUS_SUCCESS;
        }

        protected internal override bool onActivate() => true;

        public override bool onUpdate(float time, byte[] joint_mask)
        {
            mPelvisState.setPosition(LLVector3.zero);

            return true;
        }

        public override void onDeactivate() { }
    }
}
