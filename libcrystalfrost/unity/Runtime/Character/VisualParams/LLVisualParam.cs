// Part of libcrystalfrost (LGPL 2.1). The weight logic of an avatar's visual parameters, translated from Firestorm with the
// same arithmetic and order of operations:
//   indra/llcharacter/llvisualparam.cpp           LLVisualParam (setWeight, the "is animating" overshoot rule)
//   indra/llappearance/llviewervisualparam.cpp    LLViewerVisualParam (nothing of its own here)
//   indra/llappearance/lldriverparam.cpp          LLDriverParam (setWeight driving LLDrivenEntry ranges, getDrivenWeight)
//   indra/llappearance/llpolymorph.cpp            LLPolyMorphTarget::apply (its differential weight; volume morphs)
//   indra/llappearance/llpolyskeletaldistortion.cpp  LLPolySkeletalDistortion::apply
//
// What the renderer draws from them (see LLAvatarVisualParams): a morph's blend shapes at its applied weight
// (mLastWeight, LLPolyMorphTarget::apply's differential mesh update reaches exactly that weight), and each owned joint
// at its resting value plus every parameter's (applied - resting) weight times its delta.
//
// setAnimationTarget / animate / stopAnimating: only appearance changes animate a parameter (no motion calls them); the
// appearance editor's self preview (Appearance/LLAvatarAppearanceSelf.cs, API 71) does, as LLVOAvatarSelf does.
// The wearable copies (LLWearable::createVisualParams' cloneParam / linkDrivenParams) are cloneParam() and
// linkDrivenParams(mapper, only_cross_params) below; LLVOAvatarSelf::setParamWeight's cross-wearable writes are in
// LLAvatarAppearanceSelf. LLDriverParam::setDrivenWeight's "use_self" branch is not kept: it needs mWearablep, which
// Firestorm's cloneParam copies from the avatar's parameter (NULL), so it never runs for a wearable's copy either.
// CF-CUT(LIBRARY): the mesh vertex / normal / texture coordinate work of
// LLPolyMorphTarget::apply and its masks (mNumMorphMasksPending), and the texture layer parameters' re-bakes.

using System;

namespace CrystalFrost.Runtime.Character
{
    /// <summary>llvisualparam.h LLVisualParam: one avatar's instance of a table parameter.</summary>
    public abstract class LLVisualParam
    {
        protected float mCurWeight;          // current weight
        protected float mLastWeight;         // last weight applied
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

        /// <summary>
        /// setInfo(info): every subclass's setInfo ends with setWeight(getDefaultWeight(), false) (the driver's driven
        /// list is linked afterwards, so a driver drives nothing then).
        /// </summary>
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
        public void setIsDummy(bool is_dummy) => mIsDummy = is_dummy;
        /// <summary>LLViewerVisualParam::getCrossWearable().</summary>
        public bool getCrossWearable() => mInfo.getCrossWearable();
        /// <summary>LLViewerVisualParam::getWearableType() (-1: none).</summary>
        public int getWearableType() => mInfo.mWearableType;
        public float getTargetWeight() => mTargetWeight;

        /// <summary>
        /// cloneParam(wearable): a copy (Firestorm's copy constructors: the info, the weights, a driver's driven list,
        /// which LLWearable::createVisualParams then resets and links to the wearable's own copies).
        /// </summary>
        public virtual LLVisualParam cloneParam() => (LLVisualParam)MemberwiseClone();

        /// <summary>llvisualparam.cpp LLVisualParam::setAnimationTarget(target_value, upload_bake).</summary>
        public virtual void setAnimationTarget(float target_value, bool upload_bake)
        {
            // don't animate dummy parameters
            if (mIsDummy)
            {
                setWeight(target_value, upload_bake);
                mTargetWeight = mCurWeight;
                return;
            }

            if (mInfo != null)
            {
                if (isTweakable())
                {
                    mTargetWeight = LLMathConst.llclamp(target_value, mInfo.mMinWeight, mInfo.mMaxWeight);
                }
            }
            else
            {
                mTargetWeight = target_value;
            }
            mIsAnimating = true;
            // (mNext: one parameter here)
        }

        /// <summary>LLVisualParam::animate(delta, upload_bake).</summary>
        public virtual void animate(float delta, bool upload_bake)
        {
            if (mIsAnimating)
            {
                float new_weight = ((mTargetWeight - mCurWeight) * delta) + mCurWeight;
                setWeight(new_weight, upload_bake);
            }
        }

        /// <summary>LLVisualParam::stopAnimating(upload_bake).</summary>
        public virtual void stopAnimating(bool upload_bake)
        {
            if (mIsAnimating && isTweakable())
            {
                mIsAnimating = false;
                setWeight(mTargetWeight, upload_bake);
            }
        }

        /// <summary>LLVisualParam::linkDrivenParams: nothing to do for non-driver parameters.</summary>
        public virtual bool linkDrivenParams(Func<int, LLVisualParam> mapper, bool only_cross_params) => true;

        /// <summary>LLVisualParam::resetDrivenParams: nothing to do for non-driver parameters.</summary>
        public virtual void resetDrivenParams()
        {
        }

        /// <summary>
        /// setWeight(weight, upload_bake): clamped to [min, max] unless animating (overshoot allowed). CF-DEVIATION: no
        /// mNext chain: the instances Firestorm chains per mesh are one parameter here (its blend shapes list them).
        /// </summary>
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

        /// <summary>apply(avatar_sex): bring the parameter's effect to its effective weight.</summary>
        public abstract void apply(LLCharacter.ESex avatar_sex);

        /// <summary>
        /// The library's appearance set this weight (CF_EVENT_VISUAL_PARAM_WEIGHTS: LLVisualParam::getWeight() after
        /// its own setWeight calls): taken as is.
        /// </summary>
        internal void setWeightFromAppearance(float weight) => mCurWeight = weight;

        /// <summary>Joining: the last applied weight is the effective resting weight (what the library applied).</summary>
        internal void setLastWeight(float weight) => mLastWeight = weight;
    }

    /// <summary>A parameter with no renderer output (colour / alpha texture layer parameters).</summary>
    public sealed class LLOtherVisualParam : LLVisualParam
    {
        public LLOtherVisualParam(LLVisualParamTableInfo info, LLAvatarVisualParams avatar) : base(info, avatar)
        {
        }

        /// <summary>
        /// lltexlayerparams.cpp LLTexLayerParamColor / LLTexLayerParamAlpha::setAnimationTarget: set value first then
        /// set interpolating flag to ignore further updates (the texture layer parameters do not interpolate).
        /// </summary>
        public override void setAnimationTarget(float target_value, bool upload_bake)
        {
            // do not animate dummy parameters
            if (mIsDummy)
            {
                setWeight(target_value, upload_bake);
                return;
            }
            mTargetWeight = target_value;
            setWeight(target_value, upload_bake);
            mIsAnimating = true;
        }

        /// <summary>LLTexLayerParamColor / LLTexLayerParamAlpha::animate: only mNext (one parameter here): nothing.</summary>
        public override void animate(float delta, bool upload_bake)
        {
        }

        /// <summary>CF-CUT(LIBRARY): LLTexLayerParam*::apply (texture re-bakes).</summary>
        public override void apply(LLCharacter.ESex avatar_sex)
        {
        }
    }

    /// <summary>lldriverparam.h LLDrivenEntry.</summary>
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

    /// <summary>lldriverparam.h LLDriverParam: a parameter that sets other parameters through ramps.</summary>
    public sealed class LLDriverParam : LLVisualParam
    {
        private LLDrivenEntry[] mDriven = Array.Empty<LLDrivenEntry>();

        public LLDriverParam(LLVisualParamTableInfo info, LLAvatarVisualParams avatar) : base(info, avatar)
        {
        }

        /// <summary>linkDrivenParams(mapper, false): every table driven entry exists (in mDrivenInfoList order).</summary>
        internal void linkDrivenParams(LLVisualParam[] table_params)
        {
            LLDrivenEntryInfo[] infos = mInfo.mDrivenInfoList;
            mDriven = new LLDrivenEntry[infos.Length];
            for (int i = 0; i < infos.Length; i++)
            {
                mDriven[i] = new LLDrivenEntry(table_params[infos[i].mDrivenIndex], infos[i]);
            }
        }

        public override LLVisualParam cloneParam()
        {
            var copy = (LLDriverParam)MemberwiseClone();
            copy.mDriven = (LLDrivenEntry[])mDriven.Clone();
            return copy;
        }

        /// <summary>
        /// lldriverparam.cpp LLDriverParam::linkDrivenParams(mapper, only_cross_params): link each driven id the mapper
        /// knows (only cross-wearable ones if asked), keeping existing links; false if one was not linked.
        /// </summary>
        public override bool linkDrivenParams(Func<int, LLVisualParam> mapper, bool only_cross_params)
        {
            bool success = true;
            var driven = new System.Collections.Generic.List<LLDrivenEntry>(mDriven);
            foreach (LLDrivenEntryInfo driven_info in mInfo.mDrivenInfoList)
            {
                int driven_id = driven_info.mDrivenID;

                // check for already existing links. Do not overwrite.
                bool found = false;
                foreach (LLDrivenEntry entry in driven)
                {
                    if (entry.mInfo.mDrivenID == driven_id)
                    {
                        found = true;
                    }
                }

                if (!found)
                {
                    LLVisualParam param = mapper(driven_id);
                    bool push = param != null && (!only_cross_params || param.getCrossWearable());
                    if (push)
                    {
                        driven.Add(new LLDrivenEntry(param, driven_info));
                    }
                    else
                    {
                        success = false;
                    }
                }
            }
            mDriven = driven.ToArray();
            return success;
        }

        /// <summary>LLDriverParam::resetDrivenParams.</summary>
        public override void resetDrivenParams() => mDriven = Array.Empty<LLDrivenEntry>();

        /// <summary>LLDriverParam::setAnimationTarget(target_value, upload_bake).</summary>
        public override void setAnimationTarget(float target_value, bool upload_bake)
        {
            base.setAnimationTarget(target_value, upload_bake);

            foreach (LLDrivenEntry driven in mDriven)
            {
                float driven_weight = getDrivenWeight(driven, mTargetWeight);

                // this isn't normally necessary, as driver params handle interpolation of their driven params
                // but texture params need to know to assume their final value at beginning of interpolation
                driven.mParam.setAnimationTarget(driven_weight, upload_bake);
            }
        }

        /// <summary>LLDriverParam::stopAnimating(upload_bake).</summary>
        public override void stopAnimating(bool upload_bake)
        {
            base.stopAnimating(upload_bake);

            foreach (LLDrivenEntry driven in mDriven)
            {
                driven.mParam.setAnimating(false);
            }
        }

        /// <summary>
        /// LLDriverParam::updateCrossDrivenParams(driven_type): a wearable of driven_type was added: the driver's top
        /// wearable sets its own weight again so the new wearable's cross-wearable copies get the driven values.
        /// </summary>
        public void updateCrossDrivenParams(int driven_type, Func<int, Appearance.LLWearable> top_wearable)
        {
            bool needs_update = (getWearableType() == driven_type);

            // if the driver has a driven entry for the passed-in wearable type, we need to refresh the value
            foreach (LLDrivenEntry driven in mDriven)
            {
                if (driven.mParam != null && driven.mParam.getCrossWearable() && driven.mParam.getWearableType() == driven_type)
                {
                    needs_update = true;
                }
            }

            if (needs_update)
            {
                int driver_type = getWearableType();

                // If we've gotten here, we've added a new wearable of type "type"
                // Thus this wearable needs to get updates from the driver wearable.
                // The call to setVisualParamWeight seems redundant, but is necessary
                // as the number of driven wearables has changed since the last update. -Nyx
                Appearance.LLWearable wearable = top_wearable(driver_type);
                if (wearable != null)
                {
                    wearable.setVisualParamWeight(mID, wearable.getVisualParamWeight(mID), false);
                }
            }
        }

        public int getDrivenParamsCount() => mDriven.Length;

        public LLVisualParam getDrivenParam(int index) =>
            (0 > index || index >= mDriven.Length) ? null : mDriven[index].mParam;

        /// <summary>apply is called separately for each driven param.</summary>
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

        /// <summary>getDrivenWeight(driven, input_weight): the driven weight on the entry's ramp.</summary>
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

        /// <summary>
        /// setDrivenWeight(driven, driven_weight, upload_bake): driven->mParam->setWeight. CF-CUT(LIBRARY): the
        /// wearable branch (mWearablep is null for an avatar's own parameters).
        /// </summary>
        private void setDrivenWeight(LLDrivenEntry driven, float driven_weight, bool upload_bake)
        {
            driven.mParam.setWeight(driven_weight, upload_bake);
        }
    }

    /// <summary>
    /// llpolymorph.h LLPolyMorphTarget: a morph (blend shapes on the body meshes) with volume morphs on collision volumes.
    /// </summary>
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
                // the mesh: its blend shapes are drawn at mLastWeight; now apply volume changes (the owned joints)
                mAvatar.onMorphApplied(this);
            }
        }
    }

    /// <summary>llpolyskeletaldistortion.h LLPolySkeletalDistortion: bone scale / offset deltas.</summary>
    public sealed class LLPolySkeletalDistortion : LLVisualParam
    {
        public LLPolySkeletalDistortion(LLVisualParamTableInfo info, LLAvatarVisualParams avatar) : base(info, avatar)
        {
        }

        public override void apply(LLCharacter.ESex avatar_sex)
        {
            float effective_weight = ((getSex() & avatar_sex) != 0) ? mCurWeight : getDefaultWeight();

            bool changed = mLastWeight != effective_weight;

            // mJointScales / mJointOffsets: the joints follow mLastWeight (LLAvatarVisualParams)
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
