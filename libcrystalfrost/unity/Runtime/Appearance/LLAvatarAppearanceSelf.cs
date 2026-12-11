// Part of libcrystalfrost (LGPL 2.1). The appearance editor's self preview: the parts of LLAvatarAppearance /
// LLVOAvatar / LLVOAvatarSelf (indra/llappearance/llavatarappearance.cpp, indra/newview/llvoavatar.cpp,
// llvoavatarself.cpp) the wearable edit path runs on gAgentAvatarp: setVisualParamWeight / setParamWeight (cross-wearable
// values go to every wearable of the type), updateVisualParams (sex from the "male" parameter),
// writeWearablesToAvatar, and the appearance animation (startAppearanceAnimation, calcMorphAmount,
// idleUpdateAppearanceAnimation). The visual parameters are an LLAvatarVisualParams over the library's FULL table
// (every avatar_lad.xml parameter) with no character: its outputs (blend shape weights, collision volume / skeletal
// joint positions and scales, SL axes) are what the renderer draws on the agent's avatar while the library holds them
// (cf_wearable_bridge.h "Preview hold").
//
// CF-CUT(LIBRARY): the texture layer sets (setLocalTextureTE only reports the image: LocalTexturesChanged), the server
// appearance message, computeBodySize / dirtyMesh. The preview starts from the library's weights and joints (the
// self_params event), as a joining avatar does.

using System;
using System.Collections.Generic;
using System.Diagnostics;
using CrystalFrost.Runtime.Character;

namespace CrystalFrost.Runtime.Appearance
{
    public sealed class LLAvatarAppearanceSelf
    {
        /// <summary>llvoavatar.cpp APPEARANCE_MORPH_TIME.</summary>
        public const float APPEARANCE_MORPH_TIME = 0.65f;

        private readonly LLAvatarVisualParams mParams;
        private readonly LLAvatarAppearanceDictionary mDictionary;
        private readonly Dictionary<int, int> mSkeletonIndex = new Dictionary<int, int>();   // joint number -> skeleton index
        private readonly HashSet<long> mExcludedMorphs = new HashSet<long>();
        private readonly HashSet<int> mExcludedJoints = new HashSet<int>();
        private readonly List<LLVisualParamMorphOutput> mMorphScratch = new List<LLVisualParamMorphOutput>();
        private readonly List<LLVisualParamJointOutput> mJointScratch = new List<LLVisualParamJointOutput>();

        private bool mAppearanceAnimating;
        private readonly Stopwatch mAppearanceMorphTimer = new Stopwatch();
        private float mLastAppearanceBlendTime;

        /// <summary>gAgentWearables' wearable data (the library's worn list, mirrored).</summary>
        public LLWearableData Wearables { get; }

        /// <summary>
        /// LLVOAvatarSelf::setLocalTextureTE(te, image, index): a wearable wrote a local texture's image to the avatar
        /// (te, image id, wearable index). The library composites it; the editor may show it.
        /// </summary>
        public event Action<int, LLUUID, int> LocalTexturesChanged;

        public LLAvatarAppearanceSelf(LLVisualParamTable full_table, LLAvatarAppearanceDictionary dictionary)
        {
            mParams = new LLAvatarVisualParams(full_table, null);
            mDictionary = dictionary;
            Wearables = new LLWearableData();
            Wearables.setAvatarAppearance(this);
        }

        public LLVisualParamTable Table => mParams.Table;
        public LLAvatarVisualParams VisualParams => mParams;
        public LLAvatarAppearanceDictionary getDictionary() => mDictionary;
        public LLCharacter.ESex getSex() => mParams.Sex;
        public bool HasWeights => mParams.HasWeights;
        public bool isAppearanceAnimating() => mAppearanceAnimating;

        public int getParamCount() => mParams.getParamCount();
        public LLVisualParam getParamAt(int index) => mParams.getParamAt(index);
        public LLVisualParam getVisualParam(int id) => mParams.getVisualParam(id);
        public LLVisualParam getVisualParam(string name) => mParams.getVisualParam(name);

        /// <summary>LLCharacter::getVisualParamWeight(id): 0 if none.</summary>
        public float getVisualParamWeight(int id) => getVisualParam(id)?.getWeight() ?? 0f;

        // ---- the library's resting state (self_params) ----------------------------------------------------------

        /// <summary>
        /// The self_params event: the library's weights (table order), its sex and each owned joint's resting position /
        /// scale with its skeleton index.
        /// </summary>
        public void applySelfParams(LLCharacter.ESex sex, float[] weights, IReadOnlyList<(int joint, int skeleton_index, LLVector3 position, LLVector3 scale, uint flags)> joints)
        {
            var rest = new List<(int joint, LLVector3 position, LLVector3 scale, uint flags)>(joints.Count);
            mSkeletonIndex.Clear();
            foreach (var j in joints)
            {
                rest.Add((j.joint, j.position, j.scale, j.flags));
                mSkeletonIndex[j.joint] = j.skeleton_index;
            }
            mParams.applyWeights(sex, weights, rest);
        }

        /// <summary>The skeleton index of a character joint number (-1 if none).</summary>
        public int skeletonIndexOf(int joint_num) => mSkeletonIndex.TryGetValue(joint_num, out int index) ? index : -1;

        /// <summary>
        /// Outputs another visual parameter set owns for this avatar (the renderer animation's motion table): the preview
        /// leaves those blend shapes and joints alone.
        /// </summary>
        public void setExcludedOutputs(LLVisualParamTable other)
        {
            mExcludedMorphs.Clear();
            mExcludedJoints.Clear();
            if (other == null)
            {
                return;
            }
            foreach (LLVisualParamTableInfo info in other.mParams)
            {
                foreach (LLVisualParamBlendShape shape in info.mBlendShapes)
                {
                    mExcludedMorphs.Add(morphKey(shape.mPart, shape.mMorph));
                }
            }
            foreach (int joint in other.mOwnedJoints)
            {
                mExcludedJoints.Add(joint);
            }
        }

        private static long morphKey(int part, int morph) => ((long)part << 32) | (uint)morph;

        /// <summary>The changed outputs since the last call (less the excluded ones).</summary>
        public void takeChanges(List<LLVisualParamMorphOutput> morphs, List<LLVisualParamJointOutput> joints)
        {
            mMorphScratch.Clear();
            mJointScratch.Clear();
            mParams.takeChanges(mMorphScratch, mJointScratch);
            filter(morphs, joints);
        }

        /// <summary>Every output at its current value (less the excluded ones).</summary>
        public void getAllOutputs(List<LLVisualParamMorphOutput> morphs, List<LLVisualParamJointOutput> joints)
        {
            mMorphScratch.Clear();
            mJointScratch.Clear();
            mParams.getAllOutputs(mMorphScratch, mJointScratch);
            filter(morphs, joints);
        }

        private void filter(List<LLVisualParamMorphOutput> morphs, List<LLVisualParamJointOutput> joints)
        {
            foreach (LLVisualParamMorphOutput m in mMorphScratch)
            {
                if (!mExcludedMorphs.Contains(morphKey(m.Part, m.Morph)))
                {
                    morphs?.Add(m);
                }
            }
            foreach (LLVisualParamJointOutput j in mJointScratch)
            {
                if (!mExcludedJoints.Contains(j.Joint))
                {
                    joints?.Add(j);
                }
            }
        }

        // ---- LLVOAvatarSelf::setVisualParamWeight / setParamWeight -----------------------------------------------

        // <FS:Ansariel> [Legacy Bake]
        public bool setVisualParamWeight(int index, float weight, bool upload_bake)
        {
            LLVisualParam param = getVisualParam(index);
            // <FS:Ansariel> [Legacy Bake]
            return setParamWeight(param, weight, upload_bake);
        }

        // <FS:Ansariel> [Legacy Bake]
        public bool setVisualParamWeight(int index, int type, float weight, bool upload_bake)
        {
            LLVisualParam param = getVisualParam(index);
            if (param == null)
            {
                return false;
            }
            if (param.getWearableType() == type)
            {
                // <FS:Ansariel> [Legacy Bake]
                return setParamWeight(param, weight, upload_bake);
            }
            // setVisualParamWeight at the moment is only used in writeToAvatar.
            // The type is supposed to match since wearable is a subset of avatar by type.
            // LL_WARNS "Visual param index is not of type"
            return false;
        }

        // <FS:Ansariel> [Legacy Bake]
        public bool setParamWeight(LLVisualParam param, float weight, bool upload_bake)
        {
            if (param == null)
            {
                return false;
            }

            if (param.getCrossWearable())
            {
                var type = (LLWearableType.EType)param.getWearableType();
                int size = Wearables.getWearableCount(type);
                for (int count = 0; count < size; ++count)
                {
                    LLWearable wearable = Wearables.getWearable(type, count);
                    // <FS:Ansariel> [Legacy Bake]
                    wearable?.setVisualParamWeight(param.getID(), weight, upload_bake);
                }
            }

            // <FS:Ansariel> [Legacy Bake]
            // LLCharacter::setVisualParamWeight(param, weight, upload_bake)
            param.setWeight(weight, upload_bake);
            return true;
        }

        /// <summary>
        /// LLVOAvatarSelf::updateVisualParams -> LLVOAvatar::updateVisualParams: the sex from the "male" parameter, then
        /// LLCharacter::updateVisualParams (LLAvatarVisualParams.updateVisualParams).
        /// </summary>
        public void updateVisualParams()
        {
            LLCharacter.ESex avatar_sex = (getVisualParamWeight("male") > 0.5f) ? LLCharacter.ESex.SEX_MALE : LLCharacter.ESex.SEX_FEMALE;
            if (getSex() != avatar_sex)
            {
                // CF-CUT(LIBRARY): the sitting motion restart
                mParams.setSex(avatar_sex);
            }

            mParams.updateVisualParams();
        }

        private float getVisualParamWeight(string name) => getVisualParam(name)?.getWeight() ?? 0f;

        public void writeWearablesToAvatar()
        {
            for (int type = 0; type < (int)LLWearableType.EType.WT_COUNT; type++)
            {
                LLWearable wearable = Wearables.getTopWearable((LLWearableType.EType)type);
                wearable?.writeToAvatar(this);
            }
        }

        /// <summary>CF-DEVIATION: LLVOAvatarSelf::setLocalTextureTE reports the image (the library composites it).</summary>
        public void setLocalTextureTE(int te, LLUUID image_id, int index)
        {
            if (te >= mDictionary.TEX_NUM_INDICES)
            {
                return;
            }
            LocalTexturesChanged?.Invoke(te, image_id, index);
        }

        // ---- appearance animation ---------------------------------------------------------------------------------

        public void startAppearanceAnimation()
        {
            if (!mAppearanceAnimating)
            {
                mAppearanceAnimating = true;
                mAppearanceMorphTimer.Restart();
                mLastAppearanceBlendTime = 0f;
            }
        }

        private static float calc_bouncy_animation(float x) =>
            -(MathF.Cos(x * MathF.PI * 2.5f - MathF.PI / 2f)) * (0.4f + x * -0.1f) + x * 1.3f;

        public float calcMorphAmount()
        {
            float appearance_anim_time = (float)mAppearanceMorphTimer.Elapsed.TotalSeconds;
            float blend_frac = calc_bouncy_animation(appearance_anim_time / APPEARANCE_MORPH_TIME);
            float last_blend_frac = calc_bouncy_animation(mLastAppearanceBlendTime / APPEARANCE_MORPH_TIME);
            float morph_amt;

            if (last_blend_frac == 1f)
            {
                morph_amt = 1f;
            }
            else
            {
                morph_amt = (blend_frac - last_blend_frac) / (1f - last_blend_frac);
            }

            return morph_amt;
        }

        /// <summary>LLVOAvatarSelf::idleUpdateAppearanceAnimation (each frame).</summary>
        public void idleUpdateAppearanceAnimation()
        {
            if (!mAppearanceAnimating)
            {
                return;   // (LLAgentWearables::animateAllWearableParams's deltas only matter while animating)
            }
            // Animate all top-level wearable visual parameters
            // <FS:Ansariel> [Legacy Bake]
            animateAllWearableParams(calcMorphAmount(), false);

            // Apply wearable visual params to avatar
            writeWearablesToAvatar();

            //allow avatar to process updates
            idleUpdateAppearanceAnimationAvatar();
        }

        // LLAgentWearables::animateAllWearableParams(delta, upload_bake)
        private void animateAllWearableParams(float delta, bool upload_bake)
        {
            for (int type = 0; type < (int)LLWearableType.EType.WT_COUNT; type++)
            {
                for (int count = 0; count < Wearables.getWearableCount((LLWearableType.EType)type); count++)
                {
                    Wearables.getWearable((LLWearableType.EType)type, count)?.animateParams(delta, upload_bake);
                }
            }
        }

        // LLVOAvatar::idleUpdateAppearanceAnimation
        private void idleUpdateAppearanceAnimationAvatar()
        {
            // update morphing params
            if (mAppearanceAnimating)
            {
                LLCharacter.ESex avatar_sex = getSex();
                float appearance_anim_time = (float)mAppearanceMorphTimer.Elapsed.TotalSeconds;
                if (appearance_anim_time >= APPEARANCE_MORPH_TIME)
                {
                    mAppearanceAnimating = false;
                    for (int i = 0; i < getParamCount(); i++)
                    {
                        LLVisualParam param = getParamAt(i);
                        if (param.isTweakable())
                        {
                            // <FS:Ansariel> [Legacy Bake]
                            param.stopAnimating(false);
                        }
                    }
                    updateVisualParams();
                    // CF-CUT(LIBRARY): gAgent.sendAgentSetAppearance() (the library's own avatar sends it)
                }
                else
                {
                    // (self: no animateTweakableVisualParams)

                    // apply all params
                    mParams.applyAllVisualParams(avatar_sex);

                    mLastAppearanceBlendTime = appearance_anim_time;
                }
            }
        }
    }
}
