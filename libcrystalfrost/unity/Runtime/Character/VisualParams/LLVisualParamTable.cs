// Part of libcrystalfrost (LGPL 2.1). The renderer's visual parameter definitions: CF_EVENT_VISUAL_PARAMS (libcrystalfrost.h
// "Renderer visual parameters") parsed into the info objects Firestorm builds from avatar_lad.xml (LLVisualParamInfo /
// LLViewerVisualParamInfo, LLDriverParamInfo with its LLDrivenEntryInfo list, LLPolyMorphTargetInfo's volume morphs,
// LLPolySkeletalDistortionInfo's bone deltas as LLPolySkeletalDistortion::setInfo resolves them). Shared by every
// avatar, as Firestorm's infos are (one LLAvatarAppearance::sAvatarXmlInfo per process).

using System;
using System.Collections.Generic;
using System.Text;
using CrystalFrost.Runtime.Character.Renderer;

namespace CrystalFrost.Runtime.Character
{
    /// <summary>lldriverparam.h LLDrivenEntryInfo: one driven parameter of a driver and its ramp.</summary>
    public readonly struct LLDrivenEntryInfo
    {
        /// <summary>mDrivenID.</summary>
        public readonly int mDrivenID;
        /// <summary>The driven parameter's index in the table.</summary>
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

    /// <summary>
    /// A joint delta at weight 1 (SL axes): an LLPolyVolumeMorph (a collision volume's scale and position) or one entry
    /// of LLPolySkeletalDistortion's mJointScales / mJointOffsets.
    /// </summary>
    public readonly struct LLVisualParamJointDelta
    {
        /// <summary>The joint number (LLJoint::getJointNum(); collision volumes after the bones).</summary>
        public readonly int mJoint;
        /// <summary>CfVisualParamJointFlags: which of mScale / mPos is a delta.</summary>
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

    /// <summary>A blend shape a morph parameter weights: the body part (CF_EVENT_AVATAR_MESHES order) and morph index.</summary>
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

    /// <summary>
    /// One table parameter's definition (LLVisualParamInfo and the type-specific info). Implements the motions' read-only
    /// view (<see cref="ILLVisualParamInfo"/>); the weights live in each avatar's <see cref="LLVisualParam"/>.
    /// </summary>
    public sealed class LLVisualParamTableInfo : ILLVisualParamInfo
    {
        internal LLVisualParamTable mTable;

        /// <summary>The record's index in the table (= its index in CF_EVENT_VISUAL_PARAM_WEIGHTS).</summary>
        public int mIndex;
        public int mID;
        /// <summary>CfVisualParamType.</summary>
        public int mType;
        public EVisualParamGroup mGroup;
        /// <summary>CfVisualParamFlags.</summary>
        public uint mFlags;
        /// <summary>The avatar_lad.xml name as sent.</summary>
        public string mDisplayName;
        /// <summary>
        /// mName: LLVisualParamInfo::parseXml lower-cases the name (LLStringUtil::toLower), so getName() returns it
        /// lower-cased; LLCharacter's name map is keyed by it.
        /// </summary>
        public string mName;
        public float mMinWeight;
        public float mMaxWeight;
        public float mDefaultWeight;
        public LLCharacter.ESex mSex;
        /// <summary>LLDriverParamInfo::mDrivenInfoList (driver only).</summary>
        public LLDrivenEntryInfo[] mDrivenInfoList = Array.Empty<LLDrivenEntryInfo>();
        /// <summary>The blend shapes it weights (morph only: one per mesh section naming it).</summary>
        public LLVisualParamBlendShape[] mBlendShapes = Array.Empty<LLVisualParamBlendShape>();
        /// <summary>LLPolyMorphTargetInfo::mVolumeInfoList, resolved to joint numbers (morph only).</summary>
        public LLVisualParamJointDelta[] mVolumeInfoList = Array.Empty<LLVisualParamJointDelta>();
        /// <summary>LLPolySkeletalDistortion's mJointScales / mJointOffsets by joint (skeletal distortion only).</summary>
        public LLVisualParamJointDelta[] mJointDeltas = Array.Empty<LLVisualParamJointDelta>();

        public bool getCrossWearable() => (mFlags & CfVisualParamFlags.CrossWearable) != 0;

        // ---- LLViewerVisualParamInfo (API 71: the full table's wearable bridge "params" list; defaults otherwise) ----

        /// <summary>mWearableType (LLWearableType::EType; -1 none).</summary>
        public int mWearableType = -1;
        /// <summary>mEditGroup.</summary>
        public string mEditGroup = string.Empty;
        /// <summary>LLVisualParamInfo::mDisplayName / mMinName / mMaxName (the editor's slider labels).</summary>
        public string mLabel = string.Empty;
        public string mMinLabel = string.Empty;
        public string mMaxLabel = string.Empty;
        /// <summary>mEditGroupDisplayOrder (API 73).</summary>
        public float mEditGroupDisplayOrder;
        /// <summary>mCamDist / mCamAngle (degrees) / mCamElevation: LLVisualParamHint's camera (API 73).</summary>
        public float mCamDist, mCamAngle, mCamElevation;

        // ---- ILLVisualParamInfo -----------------------------------------------------------------------------------

        public int getID() => mID;
        public string getName() => mName;
        public float getMinWeight() => mMinWeight;
        public float getMaxWeight() => mMaxWeight;
        public float getDefaultWeight() => mDefaultWeight;
        public EVisualParamGroup getGroup() => mGroup;

        /// <summary>LLDriverParam::getDrivenParamsCount(): mDriven.size() (every table driven entry is linked).</summary>
        public int getDrivenParamsCount() => mType == CfVisualParamType.Driver ? mDrivenInfoList.Length : 0;

        /// <summary>LLDriverParam::getDrivenParam(index): null out of range.</summary>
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

    /// <summary>The parsed CF_EVENT_VISUAL_PARAMS table.</summary>
    public sealed class LLVisualParamTable
    {
        /// <summary>cf_visual_params.serial.</summary>
        public uint mSerial;
        /// <summary>Joint numbers below this are bones, the rest collision volumes.</summary>
        public int mBoneCount;
        /// <summary>Every parameter, ascending id (LLCharacter::mVisualParamIndexMap's order).</summary>
        public LLVisualParamTableInfo[] mParams = Array.Empty<LLVisualParamTableInfo>();
        /// <summary>The joints a table parameter moves (volume morphs, skeletal distortions), ascending joint number.</summary>
        public int[] mOwnedJoints = Array.Empty<int>();
        /// <summary>The number of blend shapes the table's morphs weight (every LLVisualParamBlendShape).</summary>
        public int mBlendShapeCount;

        private readonly Dictionary<int, int> mIndexByID = new Dictionary<int, int>();
        private readonly Dictionary<string, int> mIndexByName = new Dictionary<string, int>(StringComparer.Ordinal);
        private byte[] mPayload = Array.Empty<byte>();

        /// <summary>The table index of the parameter with this id, or -1.</summary>
        public int indexOf(int id) => mIndexByID.TryGetValue(id, out int index) ? index : -1;

        /// <summary>
        /// The table index of the parameter with this name, or -1. LLCharacter::getVisualParam(name): the name is
        /// lower-cased before the lookup (case-insensitive).
        /// </summary>
        public int indexOf(string name)
        {
            if (name == null)
            {
                return -1;
            }
            return mIndexByName.TryGetValue(name.ToLowerInvariant(), out int index) ? index : -1;
        }

        /// <summary>Whether this table came from exactly the same payload.</summary>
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

        /// <summary>Parses an CF_EVENT_VISUAL_PARAMS payload; null (and the reason) if it is malformed.</summary>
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

            // LLDriverParam::linkDrivenParams: every driven entry names a table parameter (by index and id)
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
