// Part of libcrystalfrost (LGPL 2.1). Translated from Firestorm's indra/newview/llemote.cpp/.h, with the same
// arithmetic and order of operations.
//
// Visual params (through the host, see ILLVisualParamInfo): the param named like the motion (its mName, from
// gAnimLibrary, e.g. "express_smile") and "Express_Closed_Mouth".

namespace CrystalFrost.Runtime.Character
{
    /// <summary>llemote.h LLEmote: drives a facial expression morph by the motion's blend weight.</summary>
    public class LLEmote : LLMotion
    {
        public const float MIN_REQUIRED_PIXEL_AREA_EMOTE = 2000f;
        public const float EMOTE_MORPH_FADEIN_TIME = 0.3f;
        public const float EMOTE_MORPH_IN_TIME = 1.1f;
        public const float EMOTE_MORPH_FADEOUT_TIME = 1.4f;

        protected LLCharacter mCharacter;
        protected ILLVisualParamInfo mParam;

        public LLEmote(LLUUID id) : base(id)
        {
            mCharacter = null;

            //RN: flag face joint as highest priority for now, until we implement a proper animation track
            mJointSignature[0][LLJointConst.LL_FACE_JOINT_NUM] = 0xff;
            mJointSignature[1][LLJointConst.LL_FACE_JOINT_NUM] = 0xff;
            mJointSignature[2][LLJointConst.LL_FACE_JOINT_NUM] = 0xff;
        }

        public static LLMotion create(LLUUID id) => new LLEmote(id);

        public override bool getLoop() => false;
        public override float getDuration() => EMOTE_MORPH_FADEIN_TIME + EMOTE_MORPH_IN_TIME + EMOTE_MORPH_FADEOUT_TIME;
        public override float getEaseInDuration() => EMOTE_MORPH_FADEIN_TIME;
        public override float getEaseOutDuration() => EMOTE_MORPH_FADEOUT_TIME;
        public override float getMinPixelArea() => MIN_REQUIRED_PIXEL_AREA_EMOTE;
        public override LLJoint.JointPriority getPriority() => LLJoint.JointPriority.MEDIUM_PRIORITY;
        public override LLMotionBlendType getBlendType() => LLMotionBlendType.NORMAL_BLEND;
        public override bool canDeprecate() => false;

        public override LLMotionInitStatus onInitialize(LLCharacter character)
        {
            mCharacter = character;
            return LLMotionInitStatus.STATUS_SUCCESS;
        }

        protected internal override bool onActivate()
        {
            // <FS:ND> mCharacter being 0 might be one of the reasons for FIRE-10737
            if (mCharacter == null)
            {
                return true;
            }
            // </FS:ND>

            ILLVisualParamInfo default_param = mCharacter.getVisualParam("Express_Closed_Mouth");
            if (default_param != null)
            {
                // <FS:Ansariel> [Legacy Bake]
                mCharacter.setVisualParamWeight(default_param, default_param.getMaxWeight(), false);
            }

            mParam = mCharacter.getVisualParam(mName);
            if (mParam != null)
            {
                // <FS:Ansariel> [Legacy Bake]
                mCharacter.setVisualParamWeight(mParam, 0f, false);
                mCharacter.updateVisualParams();
            }

            return true;
        }

        public override bool onUpdate(float time, byte[] joint_mask)
        {
            if (mParam != null)
            {
                float weight = mParam.getMinWeight() + mPose.getWeight() * (mParam.getMaxWeight() - mParam.getMinWeight());
                // <FS:Ansariel> [Legacy Bake]
                mCharacter.setVisualParamWeight(mParam, weight, false);

                // <FS:ND> mCharacter being 0 might be one of the reasons for FIRE-11529
                if (mCharacter == null)
                {
                    return true;
                }
                // </FS:ND>

                // Cross fade against the default parameter
                ILLVisualParamInfo default_param = mCharacter.getVisualParam("Express_Closed_Mouth");
                if (default_param != null)
                {
                    float default_param_weight = default_param.getMinWeight() +
                        (1f - mPose.getWeight()) * (default_param.getMaxWeight() - default_param.getMinWeight());

                    // <FS:Ansariel> [Legacy Bake]
                    mCharacter.setVisualParamWeight(default_param, default_param_weight, false);
                }

                mCharacter.updateVisualParams();
            }

            return true;
        }

        public override void onDeactivate()
        {
            if (mParam != null)
            {
                // <FS:Ansariel> [Legacy Bake]
                mCharacter.setVisualParamWeight(mParam, mParam.getDefaultWeight(), false);
            }

            ILLVisualParamInfo default_param = mCharacter.getVisualParam("Express_Closed_Mouth");
            if (default_param != null)
            {
                // <FS:Ansariel> [Legacy Bake]
                mCharacter.setVisualParamWeight(default_param, default_param.getMaxWeight(), false);
            }

            mCharacter.updateVisualParams();
        }
    }
}
