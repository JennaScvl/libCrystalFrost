// Part of libcrystalfrost (LGPL 2.1). The weight logic of an avatar's visual parameters, translated from Firestorm with the

using System;

namespace CrystalFrost.Runtime.Character
{
    public abstract class LLVisualParam
    {
        protected float mCurWeight;          // current weight
        protected float mLastWeight;
        protected float mTargetWeight;       // interpolation target
        protected bool mIsAnimating;         // this value has been given an interpolation target
        protected bool mIsDummy;             // this is used to prevent dummy visual params from animating
        protected int mID;
        protected readonly LLVisualParamTableInfo mInfo;
        protected readonly LLAvatarVisualParams mAvatar;

        protected LLVisualParam(LLVisualParamTableInfo info, LLAvatarVisualParams avatar)
        {
            mCurWeight = 0f;
            mLastWeight = 0f;
            mTargetWeight = 0f;
            mIsAnimating = false;
            mIsDummy = false;
            mInfo = info;
            mID = info.mID;
            mAvatar = avatar;
        }

        internal void setInfo() => setWeight(getDefaultWeight(), false);

        public LLVisualParamTableInfo getInfo() => mInfo;
        public int getID() => mID;
        public string getName() => mInfo.mName;
        public float getMinWeight() => mInfo.mMinWeight;
        public float getMaxWeight() => mInfo.mMaxWeight;
        public float getDefaultWeight() => mInfo.mDefaultWeight;
        public EVisualParamGroup getGroup() => mInfo.mGroup;
        public LLCharacter.ESex getSex() => mInfo.mSex;
        public float getWeight() => mIsAnimating ? mTargetWeight : mCurWeight;
        public float getCurrentWeight() => mCurWeight;
        public float getLastWeight() => mLastWeight;
        public bool isAnimating() => mIsAnimating;
        public bool isTweakable() =>
            (getGroup() == EVisualParamGroup.VISUAL_PARAM_GROUP_TWEAKABLE) ||
            (getGroup() == EVisualParamGroup.VISUAL_PARAM_GROUP_TWEAKABLE_NO_TRANSMIT);
        public virtual void setAnimating(bool is_animating) => mIsAnimating = is_animating && !mIsDummy;
        public bool getAnimating() => mIsAnimating;

        public virtual void setWeight(float weight, bool upload_bake)
        {
            if (mIsAnimating)
            {
                //RN: allow overshoot
                mCurWeight = weight;
            }
            else if (mInfo != null)
            {
                mCurWeight = LLMathConst.llclamp(weight, mInfo.mMinWeight, mInfo.mMaxWeight);
            }
            else
            {
                mCurWeight = weight;
            }
        }

        public abstract void apply(LLCharacter.ESex avatar_sex);

        internal void setWeightFromAppearance(float weight) => mCurWeight = weight;

        internal void setLastWeight(float weight) => mLastWeight = weight;
    }

    public sealed class LLOtherVisualParam : LLVisualParam
    {
        public LLOtherVisualParam(LLVisualParamTableInfo info, LLAvatarVisualParams avatar) : base(info, avatar)
        {
        }

        public override void apply(LLCharacter.ESex avatar_sex)
        {
        }
    }

    public struct LLDrivenEntry
    {
        public LLVisualParam mParam;
        public LLDrivenEntryInfo mInfo;

        public LLDrivenEntry(LLVisualParam param, LLDrivenEntryInfo info)
        {
            mParam = param;
            mInfo = info;
        }
    }

    public sealed class LLDriverParam : LLVisualParam
    {
        private LLDrivenEntry[] mDriven = Array.Empty<LLDrivenEntry>();

        public LLDriverParam(LLVisualParamTableInfo info, LLAvatarVisualParams avatar) : base(info, avatar)
        {
        }

        internal void linkDrivenParams(LLVisualParam[] table_params)
        {
            LLDrivenEntryInfo[] infos = mInfo.mDrivenInfoList;
            mDriven = new LLDrivenEntry[infos.Length];
            for (int i = 0; i < infos.Length; i++)
            {
                mDriven[i] = new LLDrivenEntry(table_params[infos[i].mDrivenIndex], infos[i]);
            }
        }

        public int getDrivenParamsCount() => mDriven.Length;

        public LLVisualParam getDrivenParam(int index) =>
            (0 > index || index >= mDriven.Length) ? null : mDriven[index].mParam;

        public override void apply(LLCharacter.ESex avatar_sex)
        {
        }

        public override void setWeight(float weight, bool upload_bake)
        {
            float min_weight = getMinWeight();
            float max_weight = getMaxWeight();
            if (mIsAnimating)
            {
                // allow overshoot when animating
                mCurWeight = weight;
            }
            else
            {
                mCurWeight = LLMathConst.llclamp(weight, min_weight, max_weight);
            }

            //  driven    ________
            //  ^        /|       |\       ^
            //  |       / |       | \      |
            //  |      /  |       |  \     |
            //  |     /   |       |   \    |
            //  |    /    |       |    \   |
            //-------|----|-------|----|-------> driver
            //  | min1   max1    max2  min2

            for (int i = 0; i < mDriven.Length; i++)
            {
                LLDrivenEntry drivenp = mDriven[i];
                LLDrivenEntryInfo info = drivenp.mInfo;

                float driven_weight = 0f;
                float driven_min = drivenp.mParam.getMinWeight();
                float driven_max = drivenp.mParam.getMaxWeight();

                if (mIsAnimating)
                {
                    // driven param doesn't interpolate (textures, for example)
                    if (!drivenp.mParam.getAnimating())
                    {
                        continue;
                    }
                    if (mCurWeight < info.mMin1)
                    {
                        if (info.mMin1 == min_weight)
                        {
                            if (info.mMin1 == info.mMax1)
                            {
                                driven_weight = driven_max;
                            }
                            else
                            {
                                //up slope extrapolation
                                float t = (mCurWeight - info.mMin1) / (info.mMax1 - info.mMin1);
                                driven_weight = driven_min + t * (driven_max - driven_min);
                            }
                        }
                        else
                        {
                            driven_weight = driven_min;
                        }

                        setDrivenWeight(drivenp, driven_weight, upload_bake);
                        continue;
                    }
                    else if (mCurWeight > info.mMin2)
                    {
                        if (info.mMin2 == max_weight)
                        {
                            if (info.mMin2 == info.mMax2)
                            {
                                driven_weight = driven_max;
                            }
                            else
                            {
                                //down slope extrapolation
                                float t = (mCurWeight - info.mMax2) / (info.mMin2 - info.mMax2);
                                driven_weight = driven_max + t * (driven_min - driven_max);
                            }
                        }
                        else
                        {
                            driven_weight = driven_min;
                        }

                        setDrivenWeight(drivenp, driven_weight, upload_bake);
                        continue;
                    }
                }

                driven_weight = getDrivenWeight(drivenp, mCurWeight);
                setDrivenWeight(drivenp, driven_weight, upload_bake);
            }
        }

        public float getDrivenWeight(LLDrivenEntry driven, float input_weight)
        {
            float min_weight = getMinWeight();
            float max_weight = getMaxWeight();
            LLDrivenEntryInfo info = driven.mInfo;

            float driven_weight = 0f;
            float driven_min = driven.mParam.getMinWeight();
            float driven_max = driven.mParam.getMaxWeight();

            if (input_weight <= info.mMin1)
            {
                if (info.mMin1 == info.mMax1 &&
                    info.mMin1 <= min_weight)
                {
                    driven_weight = driven_max;
                }
                else
                {
                    driven_weight = driven_min;
                }
            }
            else if (input_weight <= info.mMax1)
            {
                float t = (input_weight - info.mMin1) / (info.mMax1 - info.mMin1);
                driven_weight = driven_min + t * (driven_max - driven_min);
            }
            else if (input_weight <= info.mMax2)
            {
                driven_weight = driven_max;
            }
            else if (input_weight <= info.mMin2)
            {
                float t = (input_weight - info.mMax2) / (info.mMin2 - info.mMax2);
                driven_weight = driven_max + t * (driven_min - driven_max);
            }
            else
            {
                if (info.mMax2 >= max_weight)
                {
                    driven_weight = driven_max;
                }
                else
                {
                    driven_weight = driven_min;
                }
            }

            return driven_weight;
        }

        private void setDrivenWeight(LLDrivenEntry driven, float driven_weight, bool upload_bake)
        {
            driven.mParam.setWeight(driven_weight, upload_bake);
        }
    }

    public sealed class LLPolyMorphTarget : LLVisualParam
    {
        public LLPolyMorphTarget(LLVisualParamTableInfo info, LLAvatarVisualParams avatar) : base(info, avatar)
        {
        }

        public override void apply(LLCharacter.ESex avatar_sex)
        {
            // Check for NaN condition
            if (float.IsNaN(mCurWeight))
            {
                mCurWeight = 0f;
            }
            if (float.IsNaN(mLastWeight))
            {
                mLastWeight = mCurWeight + .001f;
            }

            // perform differential update of morph
            float delta_weight = ((getSex() & avatar_sex) != 0) ? (mCurWeight - mLastWeight) : (getDefaultWeight() - mLastWeight);
            // store last weight
            mLastWeight += delta_weight;

            if (delta_weight != 0f)
            {
                mAvatar.onMorphApplied(this);
            }
        }
    }

    public sealed class LLPolySkeletalDistortion : LLVisualParam
    {
        public LLPolySkeletalDistortion(LLVisualParamTableInfo info, LLAvatarVisualParams avatar) : base(info, avatar)
        {
        }

        public override void apply(LLCharacter.ESex avatar_sex)
        {
            float effective_weight = ((getSex() & avatar_sex) != 0) ? mCurWeight : getDefaultWeight();

            bool changed = mLastWeight != effective_weight;

            if (mLastWeight != effective_weight && !mIsAnimating)
            {
                mAvatar.bumpSkeletonSerialNum();
            }
            mLastWeight = effective_weight;

            if (changed)
            {
                mAvatar.onSkeletalApplied(this);
            }
        }
    }
}
