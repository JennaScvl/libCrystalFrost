// Part of libcrystalfrost (LGPL 2.1). One avatar's renderer visual parameters (libcrystalfrost.h "Renderer visual

using System;
using System.Collections.Generic;

namespace CrystalFrost.Runtime.Character
{
    public struct LLVisualParamMorphOutput
    {
        public int Part;
        public int Morph;
        public float Weight;
    }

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
            public int Param;
            public LLVector3 Scale;
            public LLVector3 Position;
            public bool Skeletal;
        }

        private sealed class OwnedJoint
        {
            public int Number;
            public LLJoint Joint;
            public JointContribution[] Contributions = Array.Empty<JointContribution>();
            public bool RestKnown;
            public LLVector3 RestPosition;
            public LLVector3 RestScale = new LLVector3(1f, 1f, 1f);
            public uint RestFlags;
            public LLVector3 Position;
            public LLVector3 Scale = new LLVector3(1f, 1f, 1f);
            public bool Recompute;
            public bool Dirty;
            public bool Reported;
            public LLVector3 ReportedPosition;
            public LLVector3 ReportedScale;
        }

        private readonly LLCharacter mCharacter;
        private readonly LLVisualParam[] mParams;
        private readonly float[] mRestWeight;
        private readonly float[] mRestEffective;
        private readonly OwnedJoint[] mJoints;
        private readonly Dictionary<int, int> mJointSlot = new Dictionary<int, int>();
        private readonly int[][] mParamJoints;
        private readonly int[] mMorphSlotStart;
        private readonly LLVisualParamBlendShape[] mMorphSlots;
        private readonly int[] mMorphSlotParam;
        private readonly float[] mMorphReported;
        private readonly bool[] mMorphDirty;
        private readonly List<int> mDirtyMorphs = new List<int>();
        private readonly List<int> mDirtyJoints = new List<int>();
        private uint mLastSkeletonSerialNum;

        public LLVisualParamTable Table { get; }

        public bool HasWeights { get; private set; }

        public LLCharacter.ESex Sex { get; private set; } = LLCharacter.ESex.SEX_FEMALE;

        public bool HasChanges => mDirtyMorphs.Count > 0 || mDirtyJoints.Count > 0;

        public LLAvatarVisualParams(LLVisualParamTable table, LLCharacter character)
        {
            Table = table ?? throw new ArgumentNullException(nameof(table));
            mCharacter = character;
            int count = table.mParams.Length;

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


        public int getParamCount() => mParams.Length;

        public LLVisualParam getParamAt(int index) => index >= 0 && index < mParams.Length ? mParams[index] : null;

        public LLVisualParam getVisualParam(int id) => getParamAt(Table.indexOf(id));

        public LLVisualParam getVisualParam(string name) => getParamAt(Table.indexOf(name));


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
                    mJoints[j].RestPosition = mJoints[j].Joint.getPosition();
                    mJoints[j].RestScale = mJoints[j].Joint.getScale();
                }
                mJoints[j].Recompute = true;
            }
            HasWeights = true;

            for (int s = 0; s < mMorphSlots.Length; s++)
            {
                markMorphSlot(s, force: true);
            }
            recomputeJoints(force: true);

            updateVisualParams();
        }

        public float getRestEffectiveWeight(int index) => mRestEffective[index];

        public float getRestWeight(int index) => mRestWeight[index];


        public void updateVisualParams()
        {
            LLCharacter.ESex sex = Sex;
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

        public bool ownsJoint(int joint_num) => mJointSlot.ContainsKey(joint_num);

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
