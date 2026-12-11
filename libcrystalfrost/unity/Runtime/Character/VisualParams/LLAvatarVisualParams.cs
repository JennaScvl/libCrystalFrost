// Part of libcrystalfrost (LGPL 2.1). One avatar's renderer visual parameters (libcrystalfrost.h "Renderer visual
// parameters"): the part of LLCharacter / LLAvatarAppearance / LLVOAvatar that holds an avatar's LLVisualParam
// instances (mVisualParamIndexMap / mVisualParamNameMap, get/setVisualParamWeight, updateVisualParams) and the joints
// their volume morphs and skeletal distortions move, built from the CF_EVENT_VISUAL_PARAMS table and fed by
// CF_EVENT_VISUAL_PARAM_WEIGHTS.
//
// Outputs (what the renderer draws instead of the library, once the avatar's weights arrived):
// - every table blend shape at its morph's applied weight (LLPolyMorphTarget's mLastWeight: the effective weight its
//   differential mesh update has reached; 1 = the full delta);
// - every owned joint at its resting value (the weights event) + for each table parameter, (applied weight - effective
//   resting weight) x its delta (scale, position), the sum Firestorm's differential LLPolyMorphTarget volume morphs and
//   LLPolySkeletalDistortion::apply accumulate on the joint. CF-DEVIATION: computed from that sum when a parameter
//   touching the joint is applied, instead of adding each difference to the joint's previous value (the same value
//   without the float drift; also what re-basing on a new resting value needs).
// Changes are collected until the renderer takes them (takeChanges); only values that differ from the last taken are
// reported, except that a weights event reports every output once.

using System;
using System.Collections.Generic;

namespace CrystalFrost.Runtime.Character
{
    /// <summary>A blend shape the renderer's visual parameters weight: body part, morph index, weight (1 = full delta).</summary>
    public struct LLVisualParamMorphOutput
    {
        public int Part;
        public int Morph;
        public float Weight;
    }

    /// <summary>An owned joint's local position and scale (SL axes; parent-relative position, LLJoint::getPosition).</summary>
    public struct LLVisualParamJointOutput
    {
        public int Joint;
        public LLVector3 Position;
        public LLVector3 Scale;
    }

    public sealed class LLAvatarVisualParams
    {
        private struct JointContribution
        {
            public int Param;            // table index
            public LLVector3 Scale;      // zero when not a scale delta
            public LLVector3 Position;   // zero when not a position delta
            public bool Skeletal;        // LLPolySkeletalDistortion (setScale / setPosition with attachment overrides)
        }

        private sealed class OwnedJoint
        {
            public int Number;
            public LLJoint Joint;                // the character's (null if its skeleton lacks it)
            public JointContribution[] Contributions = Array.Empty<JointContribution>();
            public bool RestKnown;
            public LLVector3 RestPosition;
            public LLVector3 RestScale = new LLVector3(1f, 1f, 1f);
            public uint RestFlags;               // CfCharacterJointFlags (attachment overrides)
            public LLVector3 Position;
            public LLVector3 Scale = new LLVector3(1f, 1f, 1f);
            public bool Recompute;
            public bool Dirty;                   // differs from the last taken
            public bool Reported;
            public LLVector3 ReportedPosition;
            public LLVector3 ReportedScale;
        }

        private readonly LLCharacter mCharacter;
        private readonly LLVisualParam[] mParams;            // table order (ascending id)
        private readonly float[] mRestWeight;                // the weights event's raw weights
        private readonly float[] mRestEffective;             // ... effective under the event's sex
        private readonly OwnedJoint[] mJoints;               // table.mOwnedJoints order
        private readonly Dictionary<int, int> mJointSlot = new Dictionary<int, int>();
        private readonly int[][] mParamJoints;               // per param: its owned joint slots
        private readonly int[] mMorphSlotStart;              // per param: its first blend shape slot
        private readonly LLVisualParamBlendShape[] mMorphSlots;
        private readonly int[] mMorphSlotParam;              // per blend shape slot: its param's table index
        private readonly float[] mMorphReported;
        private readonly bool[] mMorphDirty;
        private readonly List<int> mDirtyMorphs = new List<int>();
        private readonly List<int> mDirtyJoints = new List<int>();
        private uint mLastSkeletonSerialNum;

        /// <summary>The table these parameters were built from.</summary>
        public LLVisualParamTable Table { get; }

        /// <summary>CF_EVENT_VISUAL_PARAM_WEIGHTS arrived: the renderer owns the outputs (they are reported).</summary>
        public bool HasWeights { get; private set; }

        /// <summary>LLCharacter::mSex as the weights event gave it.</summary>
        public LLCharacter.ESex Sex { get; private set; } = LLCharacter.ESex.SEX_FEMALE;

        /// <summary>Changes are waiting for <see cref="takeChanges"/>.</summary>
        public bool HasChanges => mDirtyMorphs.Count > 0 || mDirtyJoints.Count > 0;

        public LLAvatarVisualParams(LLVisualParamTable table, LLCharacter character)
        {
            Table = table ?? throw new ArgumentNullException(nameof(table));
            mCharacter = character;
            int count = table.mParams.Length;

            // LLAvatarAppearance::loadAvatar: one parameter per table entry (setInfo: its default weight), then the
            // drivers' links (linkDrivenParams).
            mParams = new LLVisualParam[count];
            for (int i = 0; i < count; i++)
            {
                LLVisualParamTableInfo info = table.mParams[i];
                LLVisualParam param;
                switch (info.mType)
                {
                    case Renderer.CfVisualParamType.Driver: param = new LLDriverParam(info, this); break;
                    case Renderer.CfVisualParamType.Morph: param = new LLPolyMorphTarget(info, this); break;
                    case Renderer.CfVisualParamType.Skeletal: param = new LLPolySkeletalDistortion(info, this); break;
                    default: param = new LLOtherVisualParam(info, this); break;
                }
                param.setInfo();
                mParams[i] = param;
            }
            for (int i = 0; i < count; i++)
            {
                (mParams[i] as LLDriverParam)?.linkDrivenParams(mParams);
            }
            mRestWeight = new float[count];
            mRestEffective = new float[count];
            for (int i = 0; i < count; i++)
            {
                mRestWeight[i] = mParams[i].getWeight();
                mRestEffective[i] = mRestWeight[i];
            }

            // blend shape slots
            mMorphSlotStart = new int[count];
            mMorphSlots = new LLVisualParamBlendShape[table.mBlendShapeCount];
            mMorphSlotParam = new int[table.mBlendShapeCount];
            int slot = 0;
            for (int i = 0; i < count; i++)
            {
                mMorphSlotStart[i] = slot;
                foreach (LLVisualParamBlendShape shape in table.mParams[i].mBlendShapes)
                {
                    mMorphSlotParam[slot] = i;
                    mMorphSlots[slot++] = shape;
                }
            }
            mMorphReported = new float[mMorphSlots.Length];
            mMorphDirty = new bool[mMorphSlots.Length];

            // owned joints and what moves them
            mJoints = new OwnedJoint[table.mOwnedJoints.Length];
            for (int j = 0; j < mJoints.Length; j++)
            {
                int number = table.mOwnedJoints[j];
                LLJoint joint = character?.getJoint(number);
                mJoints[j] = new OwnedJoint { Number = number, Joint = joint };
                if (joint != null)
                {
                    mJoints[j].RestPosition = joint.getPosition();
                    mJoints[j].RestScale = joint.getScale();
                    mJoints[j].Position = mJoints[j].RestPosition;
                    mJoints[j].Scale = mJoints[j].RestScale;
                }
                mJointSlot[number] = j;
            }
            var contributions = new List<JointContribution>[mJoints.Length];
            mParamJoints = new int[count][];
            var slots = new List<int>();
            for (int i = 0; i < count; i++)
            {
                slots.Clear();
                LLVisualParamTableInfo info = table.mParams[i];
                addContributions(i, info.mVolumeInfoList, false, contributions, slots);
                addContributions(i, info.mJointDeltas, true, contributions, slots);
                mParamJoints[i] = slots.ToArray();
            }
            for (int j = 0; j < mJoints.Length; j++)
            {
                if (contributions[j] != null)
                {
                    mJoints[j].Contributions = contributions[j].ToArray();
                }
            }
            mLastSkeletonSerialNum = character != null ? character.getSkeletonSerialNum() : 0;
        }

        private void addContributions(int param, LLVisualParamJointDelta[] deltas, bool skeletal,
                                      List<JointContribution>[] contributions, List<int> slots)
        {
            foreach (LLVisualParamJointDelta delta in deltas)
            {
                if (!mJointSlot.TryGetValue(delta.mJoint, out int j))
                {
                    continue;
                }
                (contributions[j] ??= new List<JointContribution>()).Add(new JointContribution
                {
                    Param = param,
                    Scale = delta.hasScale ? delta.mScale : LLVector3.zero,
                    Position = delta.hasPosition ? delta.mPos : LLVector3.zero,
                    Skeletal = skeletal,
                });
                if (!slots.Contains(j))
                {
                    slots.Add(j);
                }
            }
        }

        // ---- LLCharacter's visual parameter map ------------------------------------------------------------------

        public int getParamCount() => mParams.Length;

        /// <summary>The parameter at a table index.</summary>
        public LLVisualParam getParamAt(int index) => index >= 0 && index < mParams.Length ? mParams[index] : null;

        /// <summary>getVisualParam(S32 id): mVisualParamIndexMap.find(id), null if none.</summary>
        public LLVisualParam getVisualParam(int id) => getParamAt(Table.indexOf(id));

        /// <summary>getVisualParam(const char* name): the lower-cased name in mVisualParamNameMap, null if none.</summary>
        public LLVisualParam getVisualParam(string name) => getParamAt(Table.indexOf(name));

        // ---- CF_EVENT_VISUAL_PARAM_WEIGHTS ----------------------------------------------------------------------

        /// <summary>
        /// The avatar's resting weights and owned joints as the library's appearance has them. The first one (joining)
        /// sets every parameter to its weight with its last applied weight the effective resting weight, and the joints
        /// to their resting values (Firestorm's state at that moment, so its differential apply continues from there).
        /// Later ones set the appearance's parameters (not group 1, which the renderer's motions own; the library holds
        /// those at rest) and re-base the owned joints on the new resting values. Then, as the appearance path of
        /// LLVOAvatar does, updateVisualParams().
        /// </summary>
        /// <param name="joints">(joint number, position, scale, flags) per owned joint the event lists.</param>
        public void applyWeights(LLCharacter.ESex sex, float[] weights, IReadOnlyList<(int joint, LLVector3 position, LLVector3 scale, uint flags)> joints)
        {
            if (weights == null || weights.Length != mParams.Length)
            {
                throw new ArgumentException("one weight per table parameter", nameof(weights));
            }
            bool joining = !HasWeights;
            Sex = sex;
            mCharacter?.setSex(sex);

            for (int i = 0; i < mParams.Length; i++)
            {
                LLVisualParam param = mParams[i];
                float weight = weights[i];
                if (joining || param.getGroup() != EVisualParamGroup.VISUAL_PARAM_GROUP_ANIMATABLE)
                {
                    param.setWeightFromAppearance(weight);
                }
                mRestWeight[i] = weight;
                mRestEffective[i] = ((param.getSex() & sex) != 0) ? weight : param.getDefaultWeight();
                if (joining)
                {
                    param.setLastWeight(mRestEffective[i]);
                }
            }

            if (joints != null)
            {
                for (int k = 0; k < joints.Count; k++)
                {
                    if (!mJointSlot.TryGetValue(joints[k].joint, out int j))
                    {
                        continue;
                    }
                    OwnedJoint joint = mJoints[j];
                    joint.RestKnown = true;
                    joint.RestPosition = joints[k].position;
                    joint.RestScale = joints[k].scale;
                    joint.RestFlags = joints[k].flags;
                }
            }
            for (int j = 0; j < mJoints.Length; j++)
            {
                if (!mJoints[j].RestKnown && mJoints[j].Joint != null && joining)
                {
                    // not in the event: the skeleton record's value
                    mJoints[j].RestPosition = mJoints[j].Joint.getPosition();
                    mJoints[j].RestScale = mJoints[j].Joint.getScale();
                }
                mJoints[j].Recompute = true;
            }
            HasWeights = true;

            // Every output is reported again (not only what changed): the renderer may have drawn the library's values for
            // them in between (an avatar that left and joined again, the mode turned off and on).
            for (int s = 0; s < mMorphSlots.Length; s++)
            {
                markMorphSlot(s, force: true);
            }
            recomputeJoints(force: true);

            updateVisualParams();
        }

        /// <summary>The effective resting weight of a table parameter (as of the last weights event).</summary>
        public float getRestEffectiveWeight(int index) => mRestEffective[index];

        /// <summary>A table parameter's raw resting weight (the last weights event's).</summary>
        public float getRestWeight(int index) => mRestWeight[index];

        // ---- LLVOAvatar::updateVisualParams ----------------------------------------------------------------------

        /// <summary>
        /// LLVOAvatar::updateVisualParams(): LLCharacter::updateVisualParams() (apply every parameter whose effective
        /// weight changed), then, if the skeleton serial number moved, mRoot->updateWorldMatrixChildren().
        /// CF-DEVIATION: the sex is the library's (the weights event), not re-derived from the "male" parameter here (it
        /// is not a table parameter). CF-CUT(LIBRARY): computeBodySize, dirtyMesh, updateHeadOffset.
        /// </summary>
        public void updateVisualParams()
        {
            LLCharacter.ESex sex = Sex;
            // LLCharacter::updateVisualParams
            for (int i = 0; i < mParams.Length; i++)
            {
                LLVisualParam param = mParams[i];
                if (param.isAnimating())
                {
                    continue;
                }
                // only apply parameters whose effective weight has changed
                float effective_weight = ((param.getSex() & sex) != 0) ? param.getWeight() : param.getDefaultWeight();
                if (effective_weight != param.getLastWeight())
                {
                    param.apply(sex);
                }
            }
            recomputeJoints(force: false);

            if (mCharacter != null && mLastSkeletonSerialNum != mCharacter.getSkeletonSerialNum())
            {
                mLastSkeletonSerialNum = mCharacter.getSkeletonSerialNum();
                mCharacter.getRootJoint()?.updateWorldMatrixChildren();
            }
        }

        /// <summary>
        /// LLVOAvatar::applyAllVisualParams(avatar_sex): every parameter applies (animating or not), as the appearance
        /// animation does each frame (API 71: the appearance editor's self preview).
        /// </summary>
        public void applyAllVisualParams(LLCharacter.ESex avatar_sex)
        {
            foreach (LLVisualParam param in mParams)
            {
                param.apply(avatar_sex);
            }
            recomputeJoints(force: false);
        }

        /// <summary>
        /// LLCharacter::setSex, for the appearance editor's self preview (LLVOAvatar::updateVisualParams derives it from
        /// the "male" parameter there; API 71).
        /// </summary>
        public void setSex(LLCharacter.ESex sex)
        {
            Sex = sex;
            mCharacter?.setSex(sex);
        }

        internal void onMorphApplied(LLPolyMorphTarget param)
        {
            int index = param.getInfo().mIndex;
            int start = mMorphSlotStart[index];
            int end = start + param.getInfo().mBlendShapes.Length;
            for (int s = start; s < end; s++)
            {
                markMorphSlot(s, force: false);
            }
            foreach (int j in mParamJoints[index])
            {
                mJoints[j].Recompute = true;
            }
        }

        internal void onSkeletalApplied(LLPolySkeletalDistortion param)
        {
            foreach (int j in mParamJoints[param.getInfo().mIndex])
            {
                mJoints[j].Recompute = true;
            }
        }

        internal void bumpSkeletonSerialNum()
        {
            if (mCharacter != null)
            {
                mCharacter.setSkeletonSerialNum(mCharacter.getSkeletonSerialNum() + 1);
            }
        }

        private int paramOfMorphSlot(int slot) => mMorphSlotParam[slot];

        private void markMorphSlot(int slot, bool force)
        {
            if (!HasWeights || mMorphDirty[slot])
            {
                return;
            }
            if (!force && mParams[paramOfMorphSlot(slot)].getLastWeight() == mMorphReported[slot])
            {
                return;
            }
            mMorphDirty[slot] = true;
            mDirtyMorphs.Add(slot);
        }

        /// <summary>
        /// Every joint a parameter touched: resting value + sum over its parameters of (applied - effective resting) x
        /// delta, in table order (LLPolyMorphTarget::apply's volume morphs: scale and position; LLPolySkeletalDistortion::
        /// apply: scale, and the offset where the bone has one). A skeletal distortion's setScale / setPosition honour
        /// attachment overrides (allow_attachment_pos_overrides): with the joint's override flag its delta does not move
        /// that component. The result goes to the character's joint (as Firestorm sets it on the LLJoint).
        /// </summary>
        private void recomputeJoints(bool force)
        {
            for (int j = 0; j < mJoints.Length; j++)
            {
                OwnedJoint joint = mJoints[j];
                if (!joint.Recompute)
                {
                    continue;
                }
                joint.Recompute = false;
                bool pos_override = (joint.RestFlags & Renderer.CfCharacterJointFlags.PositionOverride) != 0;
                bool scale_override = (joint.RestFlags & Renderer.CfCharacterJointFlags.ScaleOverride) != 0;
                LLVector3 position = joint.RestPosition;
                LLVector3 scale = joint.RestScale;
                foreach (JointContribution c in joint.Contributions)
                {
                    float delta = mParams[c.Param].getLastWeight() - mRestEffective[c.Param];
                    if (delta == 0f)
                    {
                        continue;
                    }
                    if (!(c.Skeletal && scale_override))
                    {
                        scale = scale + c.Scale * delta;
                    }
                    if (!(c.Skeletal && pos_override))
                    {
                        position = position + c.Position * delta;
                    }
                }
                joint.Position = position;
                joint.Scale = scale;
                if (joint.Joint != null)
                {
                    joint.Joint.setScale(scale);
                    joint.Joint.setPosition(position);
                }
                if (!HasWeights || joint.Dirty)
                {
                    continue;
                }
                if (force || !joint.Reported || joint.ReportedPosition != position || joint.ReportedScale != scale)
                {
                    joint.Dirty = true;
                    mDirtyJoints.Add(j);
                }
            }
        }

        // ---- outputs ------------------------------------------------------------------------------------------------

        /// <summary>
        /// The changed outputs since the last call, appended to the lists (each blend shape / joint at most once, at
        /// its current value), then forgotten.
        /// </summary>
        public void takeChanges(List<LLVisualParamMorphOutput> morphs, List<LLVisualParamJointOutput> joints)
        {
            foreach (int slot in mDirtyMorphs)
            {
                mMorphDirty[slot] = false;
                float weight = mParams[paramOfMorphSlot(slot)].getLastWeight();
                mMorphReported[slot] = weight;
                morphs?.Add(new LLVisualParamMorphOutput { Part = mMorphSlots[slot].mPart, Morph = mMorphSlots[slot].mMorph, Weight = weight });
            }
            mDirtyMorphs.Clear();
            foreach (int j in mDirtyJoints)
            {
                OwnedJoint joint = mJoints[j];
                joint.Dirty = false;
                joint.Reported = true;
                joint.ReportedPosition = joint.Position;
                joint.ReportedScale = joint.Scale;
                joints?.Add(new LLVisualParamJointOutput { Joint = joint.Number, Position = joint.Position, Scale = joint.Scale });
            }
            mDirtyJoints.Clear();
        }

        /// <summary>
        /// Every output at its current value (whether or not it changed), e.g. to override an appearance's resting
        /// values for these blend shapes and joints. Empty until the weights arrived.
        /// </summary>
        public void getAllOutputs(List<LLVisualParamMorphOutput> morphs, List<LLVisualParamJointOutput> joints)
        {
            if (!HasWeights)
            {
                return;
            }
            if (morphs != null)
            {
                for (int i = 0; i < mParams.Length; i++)
                {
                    int start = mMorphSlotStart[i];
                    int end = start + Table.mParams[i].mBlendShapes.Length;
                    for (int s = start; s < end; s++)
                    {
                        morphs.Add(new LLVisualParamMorphOutput { Part = mMorphSlots[s].mPart, Morph = mMorphSlots[s].mMorph, Weight = mParams[i].getLastWeight() });
                    }
                }
            }
            if (joints != null)
            {
                foreach (OwnedJoint joint in mJoints)
                {
                    joints.Add(new LLVisualParamJointOutput { Joint = joint.Number, Position = joint.Position, Scale = joint.Scale });
                }
            }
        }

        /// <summary>Whether a joint number is one of the table's owned joints.</summary>
        public bool ownsJoint(int joint_num) => mJointSlot.ContainsKey(joint_num);

        /// <summary>
        /// Puts the owned joints back on the character at their current values (after something else, such as an
        /// CF_EVENT_CHARACTER_SKELETON record with their resting values, wrote them).
        /// </summary>
        public void restoreOwnedJoints()
        {
            foreach (OwnedJoint joint in mJoints)
            {
                if (joint.Joint != null && HasWeights)
                {
                    joint.Joint.setScale(joint.Scale);
                    joint.Joint.setPosition(joint.Position);
                }
            }
        }

        /// <summary>
        /// CF_EVENT_CHARACTER_SKELETON before the weights arrived: the owned joints' resting values follow the record
        /// (until the weights event gives them).
        /// </summary>
        public void takeRestFromSkeleton()
        {
            if (HasWeights)
            {
                return;
            }
            foreach (OwnedJoint joint in mJoints)
            {
                if (joint.Joint != null)
                {
                    joint.RestPosition = joint.Joint.getPosition();
                    joint.RestScale = joint.Joint.getScale();
                    joint.Position = joint.RestPosition;
                    joint.Scale = joint.RestScale;
                }
            }
        }
    }
}
