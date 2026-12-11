// Part of libcrystalfrost (LGPL 2.1). Translated from Firestorm's indra/llcharacter/llkeyframefallmotion.cpp/.h, with
// the same arithmetic and order of operations.

namespace CrystalFrost.Runtime.Character
{
    /// <summary>
    /// llkeyframefallmotion.h LLKeyframeFallMotion: the landing (ANIM_AGENT_STANDUP) keyframe motion, its pelvis
    /// tilted to the ground normal and blended back upright, its ease-in from the fall speed.
    /// CF-DEVIATION: Firestorm's subclass keeps its own mCharacter next to LLKeyframeMotion's; here the inherited one.
    /// </summary>
    public class LLKeyframeFallMotion : LLKeyframeMotion
    {
        public float mVelocityZ;
        public LLJointState mPelvisState;
        // CF-DEVIATION: Firestorm's LLQuaternion default constructor is the identity; explicit here.
        public LLQuaternion mRotationToGroundNormal = LLQuaternion.DEFAULT;

        public LLKeyframeFallMotion(LLUUID id) : base(id)
        {
            mVelocityZ = 0f;
            mCharacter = null;
        }

        public static new LLMotion create(LLUUID id) => new LLKeyframeFallMotion(id);

        public override LLMotionInitStatus onInitialize(LLCharacter character)
        {
            // save character pointer for later use
            mCharacter = character;

            // load keyframe data, setup pose and joint states
            LLMotionInitStatus result = base.onInitialize(character);

            if (result != LLMotionInitStatus.STATUS_SUCCESS)
            {
                return result;
            }

            for (int jm = 0; jm < mJointMotionList.getNumJointMotions(); jm++)
            {
                if (mJointStates[jm].getJoint() == null)
                {
                    continue;
                }
                if (mJointStates[jm].getJoint().getName() == "mPelvis")
                {
                    mPelvisState = mJointStates[jm];
                }
            }

            return result;
        }

        protected internal override bool onActivate()
        {
            LLVector3 ground_pos;
            LLVector3 ground_normal;
            LLQuaternion inverse_pelvis_rot;
            var fwd_axis = new LLVector3(1f, 0f, 0f);

            mVelocityZ = -mCharacter.getCharacterVelocity().Z;
            mCharacter.getGround(mCharacter.getCharacterPosition(), out ground_pos, out ground_normal);
            ground_normal.normVec();

            inverse_pelvis_rot = mCharacter.getCharacterRotation();
            inverse_pelvis_rot = LLMotionMath.transQuat(inverse_pelvis_rot);

            // find ground normal in pelvis space
            ground_normal = ground_normal * inverse_pelvis_rot;

            // calculate new foward axis
            fwd_axis = fwd_axis - (ground_normal * (LLVector3.Dot(ground_normal, fwd_axis)));
            fwd_axis.normVec();
            mRotationToGroundNormal = LLQuaternion.FromAxes(fwd_axis, LLVector3.Cross(ground_normal, fwd_axis), ground_normal);

            return base.onActivate();
        }

        public override bool onUpdate(float activeTime, byte[] joint_mask)
        {
            bool result = base.onUpdate(activeTime, joint_mask);
            float slerp_amt = LLMathConst.clamp_rescale(activeTime / getDuration(), 0.5f, 0.75f, 0f, 1f);

            if (mPelvisState != null)
            {
                mPelvisState.setRotation(mPelvisState.getRotation() * LLQuaternion.slerp(slerp_amt, mRotationToGroundNormal, LLQuaternion.DEFAULT));
            }

            return result;
        }

        public override float getEaseInDuration()
        {
            if (mVelocityZ == 0f)
            {
                // we've already hit the ground
                return 0.4f;
            }

            return mCharacter.getPreferredPelvisHeight() / mVelocityZ;
        }
    }
}
