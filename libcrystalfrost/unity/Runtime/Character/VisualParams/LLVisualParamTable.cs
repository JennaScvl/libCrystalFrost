// Part of libcrystalfrost (LGPL 2.1). The renderer's visual parameter definitions: CF_EVENT_VISUAL_PARAMS (libcrystalfrost.h

using System;
using System.Collections.Generic;
using System.Text;
using CrystalFrost.Runtime.Character.Renderer;

namespace CrystalFrost.Runtime.Character
{
    public readonly struct LLDrivenEntryInfo
    {
        public readonly int mDrivenID;
        public readonly int mDrivenIndex;
        public readonly float mMin1;
        public readonly float mMax1;
        public readonly float mMax2;
        public readonly float mMin2;

        public LLDrivenEntryInfo(int id, int index, float min1, float max1, float max2, float min2)
        {
            mDrivenID = id;
            mDrivenIndex = index;
            mMin1 = min1;
            mMax1 = max1;
            mMax2 = max2;
            mMin2 = min2;
        }
    }

    public readonly struct LLVisualParamJointDelta
    {
        public readonly int mJoint;
        public readonly uint mFlags;
        public readonly LLVector3 mScale;
        public readonly LLVector3 mPos;

        public LLVisualParamJointDelta(int joint, uint flags, LLVector3 scale, LLVector3 pos)
        {
            mJoint = joint;
            mFlags = flags;
            mScale = scale;
            mPos = pos;
        }

        public bool hasScale => (mFlags & CfVisualParamJointFlags.Scale) != 0;
        public bool hasPosition => (mFlags & CfVisualParamJointFlags.Position) != 0;
    }

    public readonly struct LLVisualParamBlendShape
    {
        public readonly int mPart;
        public readonly int mMorph;

        public LLVisualParamBlendShape(int part, int morph)
        {
            mPart = part;
            mMorph = morph;
        }
    }

    public sealed class LLVisualParamTableInfo : ILLVisualParamInfo
    {
        internal LLVisualParamTable mTable;

        public int mIndex;
        public int mID;
        public int mType;
        public EVisualParamGroup mGroup;
        public uint mFlags;
        public string mDisplayName;
        public string mName;
        public float mMinWeight;
        public float mMaxWeight;
        public float mDefaultWeight;
        public LLCharacter.ESex mSex;
        public LLDrivenEntryInfo[] mDrivenInfoList = Array.Empty<LLDrivenEntryInfo>();
        public LLVisualParamBlendShape[] mBlendShapes = Array.Empty<LLVisualParamBlendShape>();
        public LLVisualParamJointDelta[] mVolumeInfoList = Array.Empty<LLVisualParamJointDelta>();
        public LLVisualParamJointDelta[] mJointDeltas = Array.Empty<LLVisualParamJointDelta>();

        public bool getCrossWearable() => (mFlags & CfVisualParamFlags.CrossWearable) != 0;


        public int getID() => mID;
        public string getName() => mName;
        public float getMinWeight() => mMinWeight;
        public float getMaxWeight() => mMaxWeight;
        public float getDefaultWeight() => mDefaultWeight;
        public EVisualParamGroup getGroup() => mGroup;

        public int getDrivenParamsCount() => mType == CfVisualParamType.Driver ? mDrivenInfoList.Length : 0;

        public ILLVisualParamInfo getDrivenParam(int index)
        {
            if (mType != CfVisualParamType.Driver || 0 > index || index >= mDrivenInfoList.Length)
            {
                return null;
            }
            return mTable.mParams[mDrivenInfoList[index].mDrivenIndex];
        }

        public override string ToString() => $"{mID} {mDisplayName}";
    }

    public sealed class LLVisualParamTable
    {
        public uint mSerial;
        public int mBoneCount;
        public LLVisualParamTableInfo[] mParams = Array.Empty<LLVisualParamTableInfo>();
        public int[] mOwnedJoints = Array.Empty<int>();
        public int mBlendShapeCount;

        private readonly Dictionary<int, int> mIndexByID = new Dictionary<int, int>();
        private readonly Dictionary<string, int> mIndexByName = new Dictionary<string, int>(StringComparer.Ordinal);
        private byte[] mPayload = Array.Empty<byte>();

        public int indexOf(int id) => mIndexByID.TryGetValue(id, out int index) ? index : -1;

        public int indexOf(string name)
        {
            if (name == null)
            {
                return -1;
            }
            return mIndexByName.TryGetValue(name.ToLowerInvariant(), out int index) ? index : -1;
        }

        public unsafe bool samePayload(byte* data, int size)
        {
            if (size != mPayload.Length)
            {
                return false;
            }
            for (int i = 0; i < size; i++)
            {
                if (mPayload[i] != data[i])
                {
                    return false;
                }
            }
            return true;
        }

        public static unsafe LLVisualParamTable parse(byte* data, int size, out string error)
        {
            error = null;
            if (data == null || size < CfVisualParams.Size)
            {
                error = $"visual parameter table payload {size} bytes";
                return null;
            }
            var header = (CfVisualParams*)data;
            if (header->ParamCount < 0 || header->BoneCount < 0)
            {
                error = $"visual parameter table: {header->ParamCount} params, {header->BoneCount} bones";
                return null;
            }

            var table = new LLVisualParamTable
            {
                mSerial = header->Serial,
                mBoneCount = header->BoneCount,
                mParams = new LLVisualParamTableInfo[header->ParamCount],
            };
            var raw_driven = new List<CfVisualParamDriven[]>(header->ParamCount);
            var owned = new SortedSet<int>();

            long pos = CfVisualParams.Size;
            for (int i = 0; i < header->ParamCount; i++)
            {
                if (pos + CfVisualParam.Size > size)
                {
                    error = $"visual parameter table truncated at param {i}";
                    return null;
                }
                var rec = (CfVisualParam*)(data + pos);
                pos += CfVisualParam.Size;
                if (rec->DrivenCount < 0 || rec->MorphCount < 0 || rec->VolumeCount < 0 || rec->JointCount < 0)
                {
                    error = $"visual parameter {rec->Id}: negative counts";
                    return null;
                }
                long arrays = (long)rec->DrivenCount * CfVisualParamDriven.Size + (long)rec->MorphCount * CfVisualParamMorph.Size
                            + ((long)rec->VolumeCount + rec->JointCount) * CfVisualParamJoint.Size;
                if (pos + arrays > size)
                {
                    error = $"visual parameter {rec->Id}: arrays past the payload";
                    return null;
                }

                var info = new LLVisualParamTableInfo
                {
                    mTable = table,
                    mIndex = i,
                    mID = rec->Id,
                    mType = rec->Type,
                    mGroup = rec->Group >= 0 && rec->Group < (int)EVisualParamGroup.NUM_VISUAL_PARAM_GROUPS
                        ? (EVisualParamGroup)rec->Group : EVisualParamGroup.VISUAL_PARAM_GROUP_TWEAKABLE,
                    mFlags = rec->Flags,
                    mDisplayName = fixedString(rec->Name, CfVisualParam.NameSize),
                    mMinWeight = rec->MinWeight,
                    mMaxWeight = rec->MaxWeight,
                    mDefaultWeight = rec->DefaultWeight,
                    mSex = rec->Sex >= 1 && rec->Sex <= 3 ? (LLCharacter.ESex)rec->Sex : LLCharacter.ESex.SEX_BOTH,
                };
                info.mName = info.mDisplayName.ToLowerInvariant();

                var driven = new CfVisualParamDriven[rec->DrivenCount];
                for (int d = 0; d < driven.Length; d++)
                {
                    driven[d] = ((CfVisualParamDriven*)(data + pos))[d];
                }
                pos += (long)rec->DrivenCount * CfVisualParamDriven.Size;
                raw_driven.Add(driven);

                var morphs = (CfVisualParamMorph*)(data + pos);
                info.mBlendShapes = new LLVisualParamBlendShape[rec->MorphCount];
                for (int m = 0; m < rec->MorphCount; m++)
                {
                    info.mBlendShapes[m] = new LLVisualParamBlendShape(morphs[m].Part, morphs[m].Morph);
                }
                table.mBlendShapeCount += rec->MorphCount;
                pos += (long)rec->MorphCount * CfVisualParamMorph.Size;

                info.mVolumeInfoList = readJoints((CfVisualParamJoint*)(data + pos), rec->VolumeCount, owned);
                pos += (long)rec->VolumeCount * CfVisualParamJoint.Size;
                info.mJointDeltas = readJoints((CfVisualParamJoint*)(data + pos), rec->JointCount, owned);
                pos += (long)rec->JointCount * CfVisualParamJoint.Size;

                if (table.mIndexByID.ContainsKey(info.mID))
                {
                    error = $"visual parameter {info.mID} twice";
                    return null;
                }
                table.mIndexByID[info.mID] = i;
                if (!table.mIndexByName.ContainsKey(info.mName))
                {
                    table.mIndexByName[info.mName] = i;
                }
                table.mParams[i] = info;
            }

            for (int i = 0; i < table.mParams.Length; i++)
            {
                CfVisualParamDriven[] driven = raw_driven[i];
                var list = new LLDrivenEntryInfo[driven.Length];
                for (int d = 0; d < driven.Length; d++)
                {
                    int index = driven[d].Index;
                    if (index < 0 || index >= table.mParams.Length || table.mParams[index].mID != driven[d].Id)
                    {
                        error = $"visual parameter {table.mParams[i].mID}: driven entry {driven[d].Id} (index {index}) not in the table";
                        return null;
                    }
                    list[d] = new LLDrivenEntryInfo(driven[d].Id, index, driven[d].Min1, driven[d].Max1, driven[d].Max2, driven[d].Min2);
                }
                table.mParams[i].mDrivenInfoList = list;
            }

            table.mOwnedJoints = new int[owned.Count];
            owned.CopyTo(table.mOwnedJoints);
            table.mPayload = new byte[size];
            for (int i = 0; i < size; i++)
            {
                table.mPayload[i] = data[i];
            }
            return table;
        }

        private static unsafe LLVisualParamJointDelta[] readJoints(CfVisualParamJoint* joints, int count, SortedSet<int> owned)
        {
            var list = new LLVisualParamJointDelta[count];
            for (int j = 0; j < count; j++)
            {
                CfVisualParamJoint* rec = joints + j;
                list[j] = new LLVisualParamJointDelta(rec->Joint, rec->Flags, RendererRecordRead.V3(rec->Scale), RendererRecordRead.V3(rec->Position));
                owned.Add(rec->Joint);
            }
            return list;
        }

        private static unsafe string fixedString(byte* bytes, int max)
        {
            int length = 0;
            while (length < max && bytes[length] != 0)
            {
                length++;
            }
            return Encoding.UTF8.GetString(bytes, length);
        }
    }
}
