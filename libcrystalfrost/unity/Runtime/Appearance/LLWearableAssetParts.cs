// Part of libcrystalfrost (LGPL 2.1). The pieces of a wearable asset LLWearable::importStream / exportStream read and
// write through other classes, translated with their legacy text formats:
//   indra/llinventory/llpermissions.cpp   LLPermissions (init, fix, fixFairUse, fixOwnership, import/exportLegacyStream)
//   indra/llinventory/llsaleinfo.cpp      LLSaleInfo (lookup, import/exportLegacyStream)
//   indra/llappearance/lllocaltextureobject.cpp  LLLocalTextureObject (CF-CUT(LIBRARY): the image and its texture
//                                         layers: the composites are the library's)
//   indra/llappearance/llavatarappearancedefines.cpp  the texture dictionary (from the wearable bridge's param_table)
//   indra/llappearance/llavatarappearance.cpp         LLAvatarAppearance::teToColorParams

using System;
using System.Collections.Generic;
using System.Globalization;
using System.Text;

namespace CrystalFrost.Runtime.Appearance
{
    /// <summary>llpermissionsflags.h masks.</summary>
    public static class LLPermissionMask
    {
        public const uint PERM_NONE = 0;
        public const uint PERM_TRANSFER = 1u << 13;
        public const uint PERM_MODIFY = 1u << 14;
        public const uint PERM_COPY = 1u << 15;
        public const uint PERM_MOVE = 1u << 19;
        public const uint PERM_ALL = 0x7FFFFFFF;
    }

    /// <summary>
    /// A line reader with std::istream::getline's behaviour on the asset text (lines split at '\n'; a trailing '\r'
    /// stays, as it does in Firestorm, and sscanf's whitespace skips it).
    /// </summary>
    public sealed class LLLineReader
    {
        private readonly string mText;
        private int mPos;
        private bool mFailed;

        public LLLineReader(string text)
        {
            mText = text ?? string.Empty;
        }

        /// <summary>input_stream.good(): not at the end (a read past the end fails the stream).</summary>
        public bool good() => !mFailed && mPos < mText.Length;

        /// <summary>getline: the next line ("" past the end, and the stream fails).</summary>
        public string getline()
        {
            if (mPos >= mText.Length)
            {
                mFailed = true;
                return string.Empty;
            }
            int end = mText.IndexOf('\n', mPos);
            string line;
            if (end < 0)
            {
                line = mText.Substring(mPos);
                mPos = mText.Length;
            }
            else
            {
                line = mText.Substring(mPos, end - mPos);
                mPos = end + 1;
            }
            return line;
        }

        /// <summary>sscanf(" %s %s"): the first two whitespace-separated words ("" when missing).</summary>
        public static void twoWords(string line, out string keyword, out string value)
        {
            string[] words = line.Split(new[] { ' ', '\t', '\r', '\v', '\f' }, StringSplitOptions.RemoveEmptyEntries);
            keyword = words.Length > 0 ? words[0] : string.Empty;
            value = words.Length > 1 ? words[1] : string.Empty;
        }

        /// <summary>sscanf("%x").</summary>
        public static uint hex(string s)
        {
            uint.TryParse(s.StartsWith("0x", StringComparison.OrdinalIgnoreCase) ? s.Substring(2) : s,
                          NumberStyles.HexNumber, CultureInfo.InvariantCulture, out uint v);
            return v;
        }

        /// <summary>sscanf("%d"): the leading integer (0 if none).</summary>
        public static bool integer(string s, out int value)
        {
            int i = 0;
            while (i < s.Length && char.IsWhiteSpace(s[i])) i++;
            int start = i;
            if (i < s.Length && (s[i] == '-' || s[i] == '+')) i++;
            while (i < s.Length && char.IsDigit(s[i])) i++;
            return int.TryParse(s.Substring(start, i - start), NumberStyles.AllowLeadingSign, CultureInfo.InvariantCulture, out value);
        }
    }

    /// <summary>llpermissions.h LLPermissions (what the wearable asset carries).</summary>
    public sealed class LLPermissions
    {
        public LLUUID mCreator;
        public LLUUID mOwner;
        public LLUUID mLastOwner;
        public LLUUID mGroup;
        public uint mMaskBase = LLPermissionMask.PERM_ALL;
        public uint mMaskOwner = LLPermissionMask.PERM_ALL;
        public uint mMaskGroup = LLPermissionMask.PERM_ALL;
        public uint mMaskEveryone = LLPermissionMask.PERM_ALL;
        public uint mMaskNextOwner = LLPermissionMask.PERM_ALL;
        public bool mIsGroupOwned;

        public LLPermissions Clone() => (LLPermissions)MemberwiseClone();

        public void init(LLUUID creator, LLUUID owner, LLUUID last_owner, LLUUID group)
        {
            mCreator = creator;
            mOwner = owner;
            mLastOwner = last_owner;
            mGroup = group;

            mMaskBase = LLPermissionMask.PERM_ALL;
            mMaskOwner = LLPermissionMask.PERM_ALL;
            mMaskEveryone = LLPermissionMask.PERM_ALL;
            mMaskGroup = LLPermissionMask.PERM_ALL;
            mMaskNextOwner = LLPermissionMask.PERM_ALL;
            fixOwnership();
        }

        public void setMaskNext(uint mask) => mMaskNextOwner = mask;

        // only call this if you know what you're doing (llpermissions.cpp initMasks)
        public void initMasks(uint @base, uint owner, uint everyone, uint group, uint next)
        {
            mMaskBase = @base;
            mMaskOwner = owner;
            mMaskEveryone = everyone;
            mMaskGroup = group;
            mMaskNextOwner = next;
            fixFairUse();
            fix();
        }

        // llpermissions.cpp setOwnerAndGroup
        public bool setOwnerAndGroup(LLUUID agent, LLUUID owner, LLUUID group, bool is_atomic)
        {
            bool allowed = false;

            if (agent.isNull() || mOwner.isNull()
                || ((agent == mOwner) && ((owner == mOwner) || (mMaskOwner & LLPermissionMask.PERM_TRANSFER) != 0)))
            {
                // ...system can alway set owner
                // ...public objects can be claimed by anyone
                // ...otherwise, agent must own it and have transfer ability
                allowed = true;
            }

            if (allowed)
            {
                if (mLastOwner.isNull() || (!mOwner.isNull() && (owner != mLastOwner)))
                {
                    mLastOwner = mOwner;
                }
                if ((mOwner != owner)
                    || (mOwner.isNull() && owner.isNull() && (mGroup != group)))
                {
                    mMaskBase = mMaskNextOwner;
                    mOwner = owner;
                    // this is a selective use of fair use for atomic permissions.
                    if (is_atomic && (mMaskBase & LLPermissionMask.PERM_COPY) == 0)
                    {
                        mMaskBase |= LLPermissionMask.PERM_TRANSFER;
                    }
                }
                mGroup = group;
                fixOwnership();
                mMaskBase |= LLPermissionMask.PERM_MOVE;
                if (mMaskNextOwner != LLPermissionMask.PERM_NONE) mMaskNextOwner |= LLPermissionMask.PERM_MOVE;
                fix();
            }

            return allowed;
        }

        public void fix()
        {
            mMaskOwner &= mMaskBase;
            mMaskGroup &= mMaskOwner;
            // next owner uses base, since you may want to sell locked objects.
            mMaskNextOwner &= mMaskBase;
            mMaskEveryone &= mMaskOwner;
            mMaskEveryone &= ~LLPermissionMask.PERM_MODIFY;
            if ((mMaskBase & LLPermissionMask.PERM_TRANSFER) == 0 && !mIsGroupOwned)
            {
                mMaskGroup &= ~LLPermissionMask.PERM_COPY;
                mMaskEveryone &= ~LLPermissionMask.PERM_COPY;
            }
        }

        // Correct for fair use - you can never take away the right to move
        // stuff you own, and you can never take away the right to transfer
        // something you cannot otherwise copy.
        public void fixFairUse()
        {
            mMaskBase |= LLPermissionMask.PERM_MOVE;
            if ((mMaskBase & LLPermissionMask.PERM_COPY) == 0)
            {
                mMaskBase |= LLPermissionMask.PERM_TRANSFER;
            }
            // (mask next owner == PERM_NONE) iff mask base is no transfer
            if (mMaskNextOwner != LLPermissionMask.PERM_NONE)
            {
                mMaskNextOwner |= LLPermissionMask.PERM_MOVE;
            }
        }

        public void fixOwnership()
        {
            mIsGroupOwned = mOwner.isNull() && mGroup.notNull();
        }

        public bool importLegacyStream(LLLineReader input_stream)
        {
            init(LLUUID.Null, LLUUID.Null, LLUUID.Null, LLUUID.Null);
            while (input_stream.good())
            {
                LLLineReader.twoWords(input_stream.getline(), out string keyword, out string valuestr);
                if (keyword == "{")
                {
                    continue;
                }
                if (keyword == "}")
                {
                    break;
                }
                else if (keyword == "creator_mask")
                {
                    // legacy support for "creator" masks
                    mMaskBase = LLLineReader.hex(valuestr);
                    fixFairUse();
                }
                else if (keyword == "base_mask")
                {
                    mMaskBase = LLLineReader.hex(valuestr);
                }
                else if (keyword == "owner_mask")
                {
                    mMaskOwner = LLLineReader.hex(valuestr);
                }
                else if (keyword == "group_mask")
                {
                    mMaskGroup = LLLineReader.hex(valuestr);
                }
                else if (keyword == "everyone_mask")
                {
                    mMaskEveryone = LLLineReader.hex(valuestr);
                }
                else if (keyword == "next_owner_mask")
                {
                    mMaskNextOwner = LLLineReader.hex(valuestr);
                }
                else if (keyword == "creator_id")
                {
                    LLUUID.TryParse(valuestr, out mCreator);
                }
                else if (keyword == "owner_id")
                {
                    LLUUID.TryParse(valuestr, out mOwner);
                }
                else if (keyword == "last_owner_id")
                {
                    LLUUID.TryParse(valuestr, out mLastOwner);
                }
                else if (keyword == "group_id")
                {
                    LLUUID.TryParse(valuestr, out mGroup);
                }
                else if (keyword == "group_owned")
                {
                    LLLineReader.integer(valuestr, out int mask);
                    mIsGroupOwned = mask != 0;
                }
                // else: LL_INFOS "unknown keyword in permissions import"
            }
            fix();
            return true;
        }

        public bool exportLegacyStream(StringBuilder output_stream)
        {
            output_stream.Append("\tpermissions 0\n");
            output_stream.Append("\t{\n");
            output_stream.Append("\t\tbase_mask\t").Append(mMaskBase.ToString("x8", CultureInfo.InvariantCulture)).Append('\n');
            output_stream.Append("\t\towner_mask\t").Append(mMaskOwner.ToString("x8", CultureInfo.InvariantCulture)).Append('\n');
            output_stream.Append("\t\tgroup_mask\t").Append(mMaskGroup.ToString("x8", CultureInfo.InvariantCulture)).Append('\n');
            output_stream.Append("\t\teveryone_mask\t").Append(mMaskEveryone.ToString("x8", CultureInfo.InvariantCulture)).Append('\n');
            output_stream.Append("\t\tnext_owner_mask\t").Append(mMaskNextOwner.ToString("x8", CultureInfo.InvariantCulture)).Append('\n');
            output_stream.Append("\t\tcreator_id\t").Append(mCreator.asString()).Append('\n');
            output_stream.Append("\t\towner_id\t").Append(mOwner.asString()).Append('\n');
            output_stream.Append("\t\tlast_owner_id\t").Append(mLastOwner.asString()).Append('\n');
            output_stream.Append("\t\tgroup_id\t").Append(mGroup.asString()).Append('\n');
            if (mIsGroupOwned)
            {
                output_stream.Append("\t\tgroup_owned\t1\n");
            }
            output_stream.Append("\t}\n");
            return true;
        }
    }

    /// <summary>llsaleinfo.h LLSaleInfo.</summary>
    public sealed class LLSaleInfo
    {
        public enum EForSale { FS_NOT = 0, FS_ORIGINAL = 1, FS_COPY = 2, FS_CONTENTS = 3, FS_COUNT = 4 }

        public const int DEFAULT_PRICE = 10;
        private static readonly string[] FOR_SALE_NAMES = { "not", "orig", "copy", "cntn" };

        public EForSale mSaleType = EForSale.FS_NOT;
        public int mSalePrice = DEFAULT_PRICE;

        public LLSaleInfo Clone() => (LLSaleInfo)MemberwiseClone();

        public static EForSale lookup(string name)
        {
            for (int i = 0; i < (int)EForSale.FS_COUNT; i++)
            {
                if (name == FOR_SALE_NAMES[i])
                {
                    // match
                    return (EForSale)i;
                }
            }
            return EForSale.FS_NOT;
        }

        public static string lookup(EForSale type) =>
            (type >= 0 && type < EForSale.FS_COUNT) ? FOR_SALE_NAMES[(int)type] : null;

        public bool exportLegacyStream(StringBuilder output_stream)
        {
            output_stream.Append("\tsale_info\t0\n\t{\n");
            output_stream.Append("\t\tsale_type\t").Append(lookup(mSaleType)).Append('\n');
            output_stream.Append("\t\tsale_price\t").Append(mSalePrice.ToString(CultureInfo.InvariantCulture)).Append('\n');
            output_stream.Append("\t}\n");
            return true;
        }

        public bool importLegacyStream(LLLineReader input_stream, out bool has_perm_mask, out uint perm_mask)
        {
            has_perm_mask = false;
            perm_mask = 0;
            bool success = true;
            while (success && input_stream.good())
            {
                LLLineReader.twoWords(input_stream.getline(), out string keyword, out string valuestr);
                if (keyword.Length == 0)
                {
                    continue;
                }
                if (keyword == "{")
                {
                    continue;
                }
                if (keyword == "}")
                {
                    break;
                }
                else if (keyword == "sale_type")
                {
                    mSaleType = lookup(valuestr);
                }
                else if (keyword == "sale_price")
                {
                    LLLineReader.integer(valuestr, out mSalePrice);
                    mSalePrice = Math.Max(mSalePrice, 0);
                }
                else if (keyword == "perm_mask")
                {
                    //LL_INFOS() << "found deprecated keyword perm_mask" << LL_ENDL;
                    has_perm_mask = true;
                    perm_mask = LLLineReader.hex(valuestr);
                }
                // else: LL_WARNS "unknown keyword in sale info import"
            }
            return success;
        }
    }

    /// <summary>
    /// lllocaltextureobject.h LLLocalTextureObject: a wearable's texture for one TEX index. CF-CUT(LIBRARY): mImage and
    /// mTexLayers (the library composites).
    /// </summary>
    public sealed class LLLocalTextureObject
    {
        /// <summary>llviewertexture.h MAX_DISCARD_LEVEL.</summary>
        public const int MAX_DISCARD_LEVEL = 5;

        private LLUUID mID;
        private bool mIsBakedReady;
        private int mDiscard;

        public LLLocalTextureObject()
        {
            mIsBakedReady = false;
            mDiscard = MAX_DISCARD_LEVEL + 1;
        }

        public LLLocalTextureObject(LLUUID id) : this()
        {
            mID = id;
        }

        public LLLocalTextureObject(LLLocalTextureObject lto)
        {
            mID = lto.mID;
            mIsBakedReady = lto.mIsBakedReady;
            mDiscard = lto.mDiscard;
        }

        public LLUUID getID() => mID;
        public int getDiscard() => mDiscard;
        public bool getBakedReady() => mIsBakedReady;
        public void setID(LLUUID new_id) => mID = new_id;
        public void setDiscard(int new_discard) => mDiscard = new_discard;
        public void setBakedReady(bool ready) => mIsBakedReady = ready;
    }

    /// <summary>
    /// llavatarappearancedefines LLAvatarAppearanceDictionary: its texture and baked texture entries, as the library's
    /// dictionary has them (the wearable bridge's param_table event).
    /// </summary>
    public sealed class LLAvatarAppearanceDictionary
    {
        public sealed class TextureEntry
        {
            public int mIndex;              // ETextureIndex
            public string mName;
            public LLWearableType.EType mWearableType;
            public bool mIsLocalTexture;
            public bool mIsBakedTexture;
            public int mBakedTextureIndex;
            /// <summary>LLViewerWearable::getDefaultTextureImageID (IMG_DEFAULT_AVATAR, or the setting's UUID).</summary>
            public LLUUID mDefaultImageID;
        }

        public sealed class BakedEntry
        {
            public int mIndex;              // EBakedTextureIndex
            public int mTextureIndex;
            public int[] mLocalTextures = Array.Empty<int>();
            public LLWearableType.EType[] mWearables = Array.Empty<LLWearableType.EType>();
        }

        private readonly Dictionary<int, TextureEntry> mTextures = new Dictionary<int, TextureEntry>();
        private readonly Dictionary<string, int> mTextureByName = new Dictionary<string, int>(StringComparer.Ordinal);

        /// <summary>TEX_NUM_INDICES.</summary>
        public int TEX_NUM_INDICES { get; private set; }
        public IReadOnlyList<BakedEntry> BakedTextures { get; }

        public LLAvatarAppearanceDictionary(IEnumerable<TextureEntry> textures, IReadOnlyList<BakedEntry> bakes)
        {
            foreach (TextureEntry entry in textures)
            {
                mTextures[entry.mIndex] = entry;
                mTextureByName[entry.mName] = entry.mIndex;
                TEX_NUM_INDICES = Math.Max(TEX_NUM_INDICES, entry.mIndex + 1);
            }
            BakedTextures = bakes ?? Array.Empty<BakedEntry>();
        }

        public TextureEntry getTexture(int index) => mTextures.TryGetValue(index, out TextureEntry entry) ? entry : null;

        /// <summary>getTEWearableType(index): WT_INVALID when not a wearable's.</summary>
        public LLWearableType.EType getTEWearableType(int index) =>
            mTextures.TryGetValue(index, out TextureEntry entry) ? entry.mWearableType : LLWearableType.EType.WT_INVALID;

        /// <summary>The ETextureIndex of a dictionary name ("upper_shirt"), -1 if none.</summary>
        public int indexOf(string name) => mTextureByName.TryGetValue(name, out int index) ? index : -1;

        /// <summary>
        /// LLAvatarAppearance::teToColorParams(te, param_name): the three colour parameter ids of a clothing texture
        /// (by the dictionary's names of Firestorm's TEX_* cases).
        /// </summary>
        public bool teToColorParams(int te, int[] param_name)
        {
            TextureEntry entry = getTexture(te);
            switch (entry?.mName)
            {
                case "upper_shirt":
                    param_name[0] = 803; //"shirt_red";
                    param_name[1] = 804; //"shirt_green";
                    param_name[2] = 805; //"shirt_blue";
                    break;
                case "lower_pants":
                    param_name[0] = 806; //"pants_red";
                    param_name[1] = 807; //"pants_green";
                    param_name[2] = 808; //"pants_blue";
                    break;
                case "lower_shoes":
                    param_name[0] = 812; //"shoes_red";
                    param_name[1] = 813; //"shoes_green";
                    param_name[2] = 817; //"shoes_blue";
                    break;
                case "lower_socks":
                    param_name[0] = 818; //"socks_red";
                    param_name[1] = 819; //"socks_green";
                    param_name[2] = 820; //"socks_blue";
                    break;
                case "upper_jacket":
                case "lower_jacket":
                    param_name[0] = 834; //"jacket_red";
                    param_name[1] = 835; //"jacket_green";
                    param_name[2] = 836; //"jacket_blue";
                    break;
                case "upper_gloves":
                    param_name[0] = 827; //"gloves_red";
                    param_name[1] = 829; //"gloves_green";
                    param_name[2] = 830; //"gloves_blue";
                    break;
                case "upper_undershirt":
                    param_name[0] = 821; //"undershirt_red";
                    param_name[1] = 822; //"undershirt_green";
                    param_name[2] = 823; //"undershirt_blue";
                    break;
                case "lower_underpants":
                    param_name[0] = 824; //"underpants_red";
                    param_name[1] = 825; //"underpants_green";
                    param_name[2] = 826; //"underpants_blue";
                    break;
                case "skirt":
                    param_name[0] = 921; //"skirt_red";
                    param_name[1] = 922; //"skirt_green";
                    param_name[2] = 923; //"skirt_blue";
                    break;
                case "head_tattoo":
                case "lower_tattoo":
                case "upper_tattoo":
                    param_name[0] = 1071; //"tattoo_red";
                    param_name[1] = 1072; //"tattoo_green";
                    param_name[2] = 1073; //"tattoo_blue";
                    break;
                case "head_universal_tattoo":
                case "upper_universal_tattoo":
                case "lower_universal_tattoo":
                case "skirt_tattoo":
                case "hair_tattoo":
                case "eyes_tattoo":
                case "leftarm_tattoo":
                case "leftleg_tattoo":
                case "aux1_tattoo":
                case "aux2_tattoo":
                case "aux3_tattoo":
                    param_name[0] = 1238; //"tattoo_universal_red";
                    param_name[1] = 1239; //"tattoo_universal_green";
                    param_name[2] = 1240; //"tattoo_universal_blue";
                    break;
                default:
                    return false;
            }
            return true;
        }
    }
}
