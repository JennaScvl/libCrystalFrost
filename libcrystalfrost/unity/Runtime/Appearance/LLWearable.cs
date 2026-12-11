// Part of libcrystalfrost (LGPL 2.1). indra/llappearance/llwearable.{h,cpp} LLWearable and
// indra/newview/llviewerwearable.{h,cpp} LLViewerWearable: a wearable asset's name, description, permissions, sale info,
// type, visual parameter weights (working and saved) and local textures (working and saved), with the asset text
// format (importStream / exportStream, "LLWearable version 22"), dirty tracking, revert / save and writeToAvatar.
//
// The avatar here is the appearance editor's self preview (LLAvatarAppearanceSelf), Firestorm's gAgentAvatarp.
// CF-CUT(LIBRARY): texture fetching (LLGLTexture images on LLLocalTextureObject), texture layer cloning (createLayers'
// cloneTemplates: the library composites), LLOverrideBakedTextureUpdate, the sidepanel refreshes and the inventory
// observers (setUpdated, refreshName): the library's own LLViewerWearable does all of that; the editor mirrors its
// edits there by op (LLAppearanceService).
// CF-DEVIATION: LLViewerWearable::writeToAvatar's setLocalTextureTE calls become the avatar's LocalTexturesChanged
// event (the image is the library's), and saveNewAsset is LLAppearanceService's store op.

using System;
using System.Collections.Generic;
using System.Globalization;
using System.Text;
using CrystalFrost.Runtime.Character;

namespace CrystalFrost.Runtime.Appearance
{
    public class LLWearable
    {
        public enum EImportResult
        {
            FAILURE = 0,
            SUCCESS,
            BAD_HEADER,
        }

        /// <summary>Depends on the current state of the avatar_lad.xml (the library's param_table event sets it).</summary>
        protected static int sCurrentDefinitionVersion = 1;

        public static int getCurrentDefinitionVersion() => sCurrentDefinitionVersion;
        public static void setCurrentDefinitionVersion(int version) => sCurrentDefinitionVersion = version;

        protected int mDefinitionVersion;               // Depends on the state of the avatar_lad.xml when this asset was created.
        protected string mName = string.Empty;
        protected string mDescription = string.Empty;
        protected LLPermissions mPermissions = new LLPermissions();
        protected LLSaleInfo mSaleInfo = new LLSaleInfo();
        protected LLWearableType.EType mType = LLWearableType.EType.WT_INVALID;

        // id -> weight, sorted (std::map)
        protected readonly SortedDictionary<int, float> mSavedVisualParamMap = new SortedDictionary<int, float>();
        protected readonly SortedDictionary<int, LLVisualParam> mVisualParamIndexMap = new SortedDictionary<int, LLVisualParam>();
        protected readonly SortedDictionary<int, LLLocalTextureObject> mTEMap = new SortedDictionary<int, LLLocalTextureObject>();         // maps TE to LocalTextureObject
        protected readonly SortedDictionary<int, LLLocalTextureObject> mSavedTEMap = new SortedDictionary<int, LLLocalTextureObject>();    // last saved version of TEMap

        public LLWearableType.EType getType() => mType;
        public string getName() => mName;
        public void setName(string name) => mName = name ?? string.Empty;
        public string getDescription() => mDescription;
        public void setDescription(string desc) => mDescription = desc ?? string.Empty;
        public LLPermissions getPermissions() => mPermissions;
        public void setPermissions(LLPermissions p) => mPermissions = p.Clone();
        public LLSaleInfo getSaleInfo() => mSaleInfo;
        public void setSaleInfo(LLSaleInfo info) => mSaleInfo = info.Clone();
        public int getDefinitionVersion() => mDefinitionVersion;
        public void setDefinitionVersion(int new_version) => mDefinitionVersion = new_version;
        public string getTypeLabel() => LLWearableType.getTypeLabel(mType);
        public string getTypeName() => LLWearableType.getTypeName(mType);
        public int getAssetType() => LLWearableType.getAssetType(mType);

        /// <summary>exportStream as a string (the asset text).</summary>
        public string exportString()
        {
            var output_stream = new StringBuilder();
            return exportStream(output_stream) ? output_stream.ToString() : null;
        }

        public virtual bool exportStream(StringBuilder output_stream)
        {
            // header and version
            output_stream.Append("LLWearable version ").Append(mDefinitionVersion.ToString(CultureInfo.InvariantCulture)).Append('\n');
            // name
            output_stream.Append(mName).Append('\n');
            // description
            output_stream.Append(mDescription).Append('\n');

            // permissions
            if (!mPermissions.exportLegacyStream(output_stream))
            {
                return false;
            }

            // sale info
            if (!mSaleInfo.exportLegacyStream(output_stream))
            {
                return false;
            }

            // wearable type
            output_stream.Append("type ").Append(((int)getType()).ToString(CultureInfo.InvariantCulture)).Append('\n');

            // parameters
            output_stream.Append("parameters ").Append(mVisualParamIndexMap.Count.ToString(CultureInfo.InvariantCulture)).Append('\n');

            foreach (KeyValuePair<int, LLVisualParam> vp_pair in mVisualParamIndexMap)
            {
                int param_id = vp_pair.Key;
                float param_weight = vp_pair.Value.getWeight();
                output_stream.Append(param_id.ToString(CultureInfo.InvariantCulture)).Append(' ').Append(terse_F32_to_string(param_weight)).Append('\n');
            }

            // texture entries
            output_stream.Append("textures ").Append(mTEMap.Count.ToString(CultureInfo.InvariantCulture)).Append('\n');

            foreach (KeyValuePair<int, LLLocalTextureObject> te_pair in mTEMap)
            {
                int te = te_pair.Key;
                LLUUID image_id = te_pair.Value.getID();
                output_stream.Append(te.ToString(CultureInfo.InvariantCulture)).Append(' ').Append(image_id.asString()).Append('\n');
            }
            return true;
        }

        public void createVisualParams(LLAvatarAppearanceSelf avatarp)
        {
            for (int i = 0; i < avatarp.getParamCount(); i++)
            {
                LLVisualParam param = avatarp.getParamAt(i);
                if (param.getWearableType() == (int)mType)
                {
                    LLVisualParam clone_param = param.cloneParam();
                    addVisualParam(clone_param);
                }
            }

            // resync driver parameters to point to the newly cloned driven parameters
            foreach (LLVisualParam param in mVisualParamIndexMap.Values)
            {
                param.resetDrivenParams();
                if (!param.linkDrivenParams(getVisualParam, false))
                {
                    if (!param.linkDrivenParams(avatarp.getVisualParam, true))
                    {
                        // LL_DEBUGS "could not link driven params for wearable"
                        continue;
                    }
                }
            }
        }

        /// <summary>CF-CUT(LIBRARY): createLayers(te, avatarp) clones the layer set's templates (the library composites).</summary>
        protected void createLayers(int te, LLAvatarAppearanceSelf avatarp)
        {
        }

        public EImportResult importString(string text, LLAvatarAppearanceSelf avatarp) =>
            importStream(new LLLineReader(text), avatarp);

        public virtual EImportResult importStream(LLLineReader input_stream, LLAvatarAppearanceSelf avatarp)
        {
            // This data is being generated on the viewer.
            // Impose some sane limits on parameter and texture counts.
            const int MAX_WEARABLE_ASSET_TEXTURES = 100;
            const int MAX_WEARABLE_ASSET_PARAMETERS = 1000;

            if (avatarp == null)
            {
                return EImportResult.FAILURE;
            }

            // read header and version
            if (!getNextPopulatedLine(input_stream, out string buffer))
            {
                // LL_WARNS "Failed to read wearable asset input stream."
                return EImportResult.FAILURE;
            }
            if (!scanPrefixInt(buffer, "LLWearable version", false, out mDefinitionVersion))
            {
                return EImportResult.BAD_HEADER;
            }

            // Hack to allow wearables with definition version 24 to still load.
            // This should only affect lindens and NDA'd testers who have saved wearables in 2.0
            // the extra check for version == 24 can be removed before release, once internal testers
            // have loaded these wearables again. See hack pt 2 at bottom of function to ensure that
            // these wearables get re-saved with version definition 22.
            if (mDefinitionVersion > sCurrentDefinitionVersion && mDefinitionVersion != 24)
            {
                // LL_WARNS "Wearable asset has newer version than XML"
                return EImportResult.FAILURE;
            }

            // name may be empty
            if (!input_stream.good())
            {
                // LL_WARNS "Bad Wearable asset: early end of input stream while reading name"
                return EImportResult.FAILURE;
            }
            mName = input_stream.getline();

            // description may be empty
            if (!input_stream.good())
            {
                // LL_WARNS "Bad Wearable asset: early end of input stream while reading description"
                return EImportResult.FAILURE;
            }
            mDescription = input_stream.getline();

            // permissions may have extra empty lines before the correct line
            if (!getNextPopulatedLine(input_stream, out buffer))
            {
                return EImportResult.FAILURE;
            }
            if (!scanPrefixInt(buffer, "permissions", true, out int perm_version) || perm_version != 0)
            {
                // LL_WARNS "Bad Wearable asset: missing valid permissions"
                return EImportResult.FAILURE;
            }
            if (!mPermissions.importLegacyStream(input_stream))
            {
                return EImportResult.FAILURE;
            }

            // sale info
            if (!getNextPopulatedLine(input_stream, out buffer))
            {
                return EImportResult.FAILURE;
            }
            if (!scanPrefixInt(buffer, "sale_info", true, out int sale_info_version) || sale_info_version != 0)
            {
                // LL_WARNS "Bad Wearable asset: missing valid sale_info"
                return EImportResult.FAILURE;
            }
            // Sale info used to contain next owner perm. It is now in the
            // permissions. Thus, we read that out, and fix legacy
            // objects. It's possible this op would fail, but it should pick
            // up the vast majority of the tasks.
            if (!mSaleInfo.importLegacyStream(input_stream, out bool has_perm_mask, out uint perm_mask))
            {
                return EImportResult.FAILURE;
            }
            if (has_perm_mask)
            {
                // fair use fix.
                if ((perm_mask & LLPermissionMask.PERM_COPY) == 0)
                {
                    perm_mask |= LLPermissionMask.PERM_TRANSFER;
                }
                mPermissions.setMaskNext(perm_mask);
            }

            // wearable type
            if (!getNextPopulatedLine(input_stream, out buffer))
            {
                return EImportResult.FAILURE;
            }
            if (!scanPrefixInt(buffer, "type", false, out int type))
            {
                // LL_WARNS "Bad Wearable asset: bad type"
                return EImportResult.FAILURE;
            }
            if (0 <= type && type < (int)LLWearableType.EType.WT_COUNT)
            {
                setType((LLWearableType.EType)type, avatarp);
            }
            else
            {
                mType = LLWearableType.EType.WT_COUNT;
                // LL_WARNS "Bad Wearable asset: bad type #"
                return EImportResult.FAILURE;
            }

            // parameters header
            if (!getNextPopulatedLine(input_stream, out buffer))
            {
                return EImportResult.FAILURE;
            }
            if (!scanPrefixInt(buffer, "parameters", false, out int num_parameters))
            {
                // LL_WARNS "Bad Wearable asset: missing parameters block"
                return EImportResult.FAILURE;
            }
            if (num_parameters > MAX_WEARABLE_ASSET_PARAMETERS)
            {
                // LL_WARNS "Bad Wearable asset: too many parameters"
                return EImportResult.FAILURE;
            }
            // (num_parameters != mVisualParamIndexMap.size(): LL_WARNS "Wearable parameter mismatch")

            // parameters
            int i;
            for (i = 0; i < num_parameters; i++)
            {
                if (!getNextPopulatedLine(input_stream, out buffer))
                {
                    return EImportResult.FAILURE;
                }
                if (!scanIntFloat(buffer, out int param_id, out float param_weight))
                {
                    // LL_WARNS "Bad Wearable asset: bad parameter"
                    return EImportResult.FAILURE;
                }
                mSavedVisualParamMap[param_id] = param_weight;
            }

            // textures header
            if (!getNextPopulatedLine(input_stream, out buffer))
            {
                return EImportResult.FAILURE;
            }
            if (!scanPrefixInt(buffer, "textures", false, out int num_textures))
            {
                // LL_WARNS "Bad Wearable asset: missing textures block"
                return EImportResult.FAILURE;
            }
            if (num_textures > MAX_WEARABLE_ASSET_TEXTURES)
            {
                // LL_WARNS "Bad Wearable asset: too many textures"
                return EImportResult.FAILURE;
            }

            // textures
            for (i = 0; i < num_textures; i++)
            {
                if (!getNextPopulatedLine(input_stream, out buffer))
                {
                    return EImportResult.FAILURE;
                }
                LLLineReader.twoWords(buffer, out string te_word, out string uuid_buffer);
                if (!LLLineReader.integer(te_word, out int te) || uuid_buffer.Length == 0)
                {
                    // LL_WARNS "Bad Wearable asset: bad texture"
                    return EImportResult.FAILURE;
                }
                if (uuid_buffer.Length > 36)
                {
                    uuid_buffer = uuid_buffer.Substring(0, 36);   // "%36s"
                }

                if (te >= avatarp.getDictionary().TEX_NUM_INDICES) //createLayers() converts to ETextureIndex
                {
                    // LL_WARNS "Bad Wearable asset: bad texture index"
                    return EImportResult.FAILURE;
                }

                if (!LLUUID.TryParse(uuid_buffer, out LLUUID textureid))
                {
                    // LL_WARNS "Bad Wearable asset: bad texture uuid"
                    return EImportResult.FAILURE;
                }
                mTEMap[te] = new LLLocalTextureObject(textureid);
                mSavedTEMap[te] = new LLLocalTextureObject(textureid);
                createLayers(te, avatarp);
            }

            // copy all saved param values to working params
            revertValues();

            return EImportResult.SUCCESS;
        }

        /// <summary>getNextPopulatedLine: the next non-empty line; false at the end.</summary>
        protected static bool getNextPopulatedLine(LLLineReader input_stream, out string buffer)
        {
            buffer = string.Empty;
            if (!input_stream.good())
            {
                return false;
            }

            do
            {
                buffer = input_stream.getline();
            }
            while (input_stream.good() && buffer.Length == 0);

            return buffer.Length != 0;
        }

        // sscanf(buffer, "<prefix> %d") (a leading " " in the format skips leading whitespace).
        private static bool scanPrefixInt(string buffer, string prefix, bool skip_leading_ws, out int value)
        {
            value = 0;
            int pos = 0;
            if (skip_leading_ws)
            {
                while (pos < buffer.Length && char.IsWhiteSpace(buffer[pos])) pos++;
            }
            string[] words = prefix.Split(' ');
            for (int w = 0; w < words.Length; w++)
            {
                if (w > 0)
                {
                    while (pos < buffer.Length && char.IsWhiteSpace(buffer[pos])) pos++;
                }
                if (string.CompareOrdinal(buffer, pos, words[w], 0, words[w].Length) != 0)
                {
                    return false;
                }
                pos += words[w].Length;
            }
            return LLLineReader.integer(buffer.Substring(pos), out value);
        }

        // sscanf(buffer, "%d %f").
        private static bool scanIntFloat(string buffer, out int id, out float weight)
        {
            weight = 0f;
            LLLineReader.twoWords(buffer, out string first, out string second);
            if (!LLLineReader.integer(first, out id))
            {
                return false;
            }
            // %f takes the longest float prefix
            int end = 0;
            while (end < second.Length && "+-0123456789.eE".IndexOf(second[end]) >= 0) end++;
            while (end > 0 && !float.TryParse(second.Substring(0, end), NumberStyles.Float, CultureInfo.InvariantCulture, out weight)) end--;
            return end > 0;
        }

        public void setType(LLWearableType.EType type, LLAvatarAppearanceSelf avatarp)
        {
            mType = type;
            createVisualParams(avatarp);
        }

        public LLLocalTextureObject getLocalTextureObject(int index) =>
            mTEMap.TryGetValue(index, out LLLocalTextureObject lto) ? lto : null;

        public List<LLLocalTextureObject> getLocalTextureListSeq() => new List<LLLocalTextureObject>(mTEMap.Values);

        public void setLocalTextureObject(int index, LLLocalTextureObject lto)
        {
            mTEMap[index] = new LLLocalTextureObject(lto);
        }

        /// <summary>The local texture entries (TE -> object), sorted.</summary>
        public IReadOnlyDictionary<int, LLLocalTextureObject> getTEMap() => mTEMap;

        public virtual void revertValues()
        {
            // FIXME DRANO - this triggers changes to driven params on avatar, potentially clobbering baked appearance.

            //update saved settings so wearable is no longer dirty
            // One loop should be necessary here
            foreach (int id in new List<int>(mSavedVisualParamMap.Keys))
            {
                LLVisualParam param = getVisualParam(id);
                if (param != null)
                {
                    float value = mSavedVisualParamMap[id];
                    // <FS:Ansariel> [Legacy Bake]
                    setVisualParamWeight(id, value, true);
                    mSavedVisualParamMap[id] = param.getWeight();
                }
            }

            syncImages(mSavedTEMap, mTEMap);
        }

        public virtual void saveValues()
        {
            //update saved settings so wearable is no longer dirty
            mSavedVisualParamMap.Clear();
            foreach (KeyValuePair<int, LLVisualParam> vp_pair in mVisualParamIndexMap)
            {
                mSavedVisualParamMap[vp_pair.Key] = vp_pair.Value.getWeight();
            }

            // Deep copy of mTEMap (copies only those tes that are current, filling in defaults where needed)
            syncImages(mTEMap, mSavedTEMap);
        }

        /// <summary>The avatar's dictionary syncImages and the dirty checks walk (set by the avatar that made this).</summary>
        protected LLAvatarAppearanceDictionary mDictionary;

        protected void syncImages(SortedDictionary<int, LLLocalTextureObject> src, SortedDictionary<int, LLLocalTextureObject> dst)
        {
            if (mDictionary == null)
            {
                return;
            }
            // Deep copy of src (copies only those tes that are current, filling in defaults where needed)
            for (int te = 0; te < mDictionary.TEX_NUM_INDICES; te++)
            {
                if (mDictionary.getTEWearableType(te) == mType)
                {
                    LLUUID image_id;
                    src.TryGetValue(te, out LLLocalTextureObject lto);
                    if (lto != null)
                    {
                        // there's a Local Texture Object in the source image map. Use this to populate the values to store in the destination image map.
                        image_id = lto.getID();
                    }
                    else
                    {
                        // there is no Local Texture Object in the source image map. Get defaults values for populating the destination image map.
                        image_id = getDefaultTextureImageID(te);
                    }

                    if (dst.TryGetValue(te, out LLLocalTextureObject existing))
                    {
                        // there's already an entry in the destination map for the texture. Just update its values.
                        existing.setID(image_id);
                    }
                    else
                    {
                        // no entry found in the destination map, we need to create a new Local Texture Object
                        dst[te] = new LLLocalTextureObject(image_id);
                    }

                    if (lto != null)
                    {
                        // If we pulled values from a Local Texture Object in the source map, make sure the proper flags are set in the new (or updated) entry in the destination map.
                        dst[te].setBakedReady(lto.getBakedReady());
                        dst[te].setDiscard(lto.getDiscard());
                    }
                }
            }
        }

        public virtual LLUUID getDefaultTextureImageID(int index) => LLUUID.Null;

        protected void destroyTextures()
        {
            mTEMap.Clear();
            mSavedTEMap.Clear();
        }

        public void addVisualParam(LLVisualParam param)
        {
            param.setIsDummy(false);
            mVisualParamIndexMap[param.getID()] = param;
            mSavedVisualParamMap[param.getID()] = param.getDefaultWeight();
        }

        public void setVisualParamWeight(int param_index, float value, bool upload_bake)
        {
            if (mVisualParamIndexMap.TryGetValue(param_index, out LLVisualParam wearable_param))
            {
                // <FS:Ansariel> [Legacy Bake]
                wearable_param.setWeight(value, upload_bake);
            }
            // else: LL_WARNS "LLWearable::setVisualParam passed invalid parameter index"
        }

        public float getVisualParamWeight(int param_index)
        {
            if (mVisualParamIndexMap.TryGetValue(param_index, out LLVisualParam param))
            {
                return param.getWeight();
            }
            // LL_WARNS "LLWearable::getVisualParam passed invalid parameter index"
            return -1.0f;
        }

        public LLVisualParam getVisualParam(int index) =>
            mVisualParamIndexMap.TryGetValue(index, out LLVisualParam param) ? param : null;

        public void getVisualParams(List<LLVisualParam> list) => list.AddRange(mVisualParamIndexMap.Values);

        // <FS:Ansariel> [Legacy Bake]
        public void animateParams(float delta, bool upload_bake)
        {
            foreach (LLVisualParam param in mVisualParamIndexMap.Values)
            {
                // <FS:Ansariel> [Legacy Bake]
                param.animate(delta, upload_bake);
            }
        }

        /// <summary>getClothesColor(te): (r, g, b, 1) from the texture's colour parameters (LLColor4's default alpha).</summary>
        public float[] getClothesColor(int te)
        {
            var color = new float[] { 0f, 0f, 0f, 1f };
            var param_name = new int[3];
            if (mDictionary != null && mDictionary.teToColorParams(te, param_name))
            {
                for (int index = 0; index < 3; index++)
                {
                    color[index] = getVisualParamWeight(param_name[index]);
                }
            }
            return color;
        }

        // <FS:Ansariel> [Legacy Bake]
        public void setClothesColor(int te, float[] new_color, bool upload_bake)
        {
            var param_name = new int[3];
            if (mDictionary != null && mDictionary.teToColorParams(te, param_name))
            {
                for (int index = 0; index < 3; index++)
                {
                    // <FS:Ansariel> [Legacy Bake]
                    setVisualParamWeight(param_name[index], new_color[index], upload_bake);
                }
            }
        }

        public virtual void writeToAvatar(LLAvatarAppearanceSelf avatarp)
        {
            if (avatarp == null) return;

            // Pull params
            // Iterate over wearable's params first since they should be fewer than avatar params.
            // Wearables are cloned from avatar params by mType, so they should be always be a
            // subset of the avatar's params and a situation where mType param doesn't exist in
            // a wearable yet exist in the avatar should not happen.
            foreach (KeyValuePair<int, LLVisualParam> vp_pair in mVisualParamIndexMap)
            {
                LLVisualParam wearable_param = vp_pair.Value;

                // cross-wearable parameters are not authoritative, as they are driven by a different wearable. So don't copy the values to the
                // avatar object if cross wearable. Cross wearable params get their values from the avatar, they shouldn't write the other way.
                if (wearable_param.getCrossWearable())
                    continue;

                float weight = wearable_param.getWeight();
                // Silently fails if param was not found
                // <FS:Ansariel> [Legacy Bake]
                avatarp.setVisualParamWeight(vp_pair.Key, (int)mType, weight, false);
            }
        }

        /// <summary>terse_F32_to_string(f).</summary>
        public static string terse_F32_to_string(float f)
        {
            string r = ((double)f).ToString("F2", CultureInfo.InvariantCulture);
            int len = r.Length;

            // "1.20"  -> "1.2"
            // "24.00" -> "24."
            while (len > 0 && r[len - 1] == '0')
            {
                r = r.Substring(0, len - 1);
                len--;
            }
            if (r[len - 1] == '.')
            {
                // "24." -> "24"
                r = r.Substring(0, len - 1);
            }
            else if (r[0] == '-' && r[1] == '0')
            {
                // "-0.59" -> "-.59"
                r = r.Remove(1, 1);
            }
            else if (r[0] == '0')
            {
                // "0.59" -> ".59"
                r = r.Remove(0, 1);
            }
            return r;
        }
    }

    /// <summary>llviewerwearable.h LLViewerWearable.</summary>
    public sealed class LLViewerWearable : LLWearable
    {
        /// <summary>lldbstrings.h DB_INV_ITEM_NAME_STR_LEN / DB_INV_ITEM_DESC_STR_LEN.</summary>
        public const int DB_INV_ITEM_NAME_STR_LEN = 63;
        public const int DB_INV_ITEM_DESC_STR_LEN = 127;

        /// <summary>llviewertexture IMG_DEFAULT_AVATAR.</summary>
        public static readonly LLUUID IMG_DEFAULT_AVATAR = LLUUID.Parse("c228d1cf-4b5d-4ba8-84f4-899a0796aa97");

        private LLUUID mItemID;     // ID of the inventory item in the agent's inventory
        private LLUUID mAssetID;
        private LLUUID mTransactionID;
        private bool mVolatile;     // True when wearable is created from scratch, which is not yet saved in inventory

        /// <summary>LLViewerWearable(asset_id).</summary>
        public LLViewerWearable(LLUUID asset_id, LLAvatarAppearanceDictionary dictionary)
        {
            mAssetID = asset_id;
            mTransactionID = LLUUID.Null;
            mDictionary = dictionary;
        }

        public LLUUID getItemID() => mItemID;
        public LLUUID getAssetID() => mAssetID;
        public void setAssetID(LLUUID id) => mAssetID = id;
        public LLUUID getTransactionID() => mTransactionID;
        public void setTransactionID(LLUUID id) => mTransactionID = id;
        public bool getVolatile() => mVolatile;
        public void setVolatile(bool is_volatile) => mVolatile = is_volatile;
        public void setItemID(LLUUID item_id) => mItemID = item_id;

        public override EImportResult importStream(LLLineReader input_stream, LLAvatarAppearanceSelf avatarp)
        {
            // CF-CUT(LIBRARY): LLOverrideBakedTextureUpdate stop_bakes(false);
            EImportResult result = base.importStream(input_stream, avatarp);
            if (EImportResult.FAILURE == result) return result;
            if (EImportResult.BAD_HEADER == result)
            {
                // LL_WARNS "Bad Wearable asset header: " << mAssetID
                return result;
            }

            mName = truncate(mName, DB_INV_ITEM_NAME_STR_LEN);
            mDescription = truncate(mDescription, DB_INV_ITEM_DESC_STR_LEN);

            // CF-CUT(LIBRARY): fetching each TE's image
            return result;
        }

        /// <summary>LLStringUtil::truncate(string, count).</summary>
        private static string truncate(string s, int count) => s.Length > count ? s.Substring(0, count) : s;

        // Avatar parameter and texture definitions can change over time.
        // This function returns true if parameters or textures have been added or removed
        // since this wearable was created.
        public bool isOldVersion(LLAvatarAppearanceSelf avatarp)
        {
            if (avatarp == null) return false;

            if (sCurrentDefinitionVersion < mDefinitionVersion)
            {
                // LL_WARNS "Wearable asset has newer version than XML"
            }

            if (sCurrentDefinitionVersion != mDefinitionVersion)
            {
                return true;
            }

            int param_count = 0;
            for (int i = 0; i < avatarp.getParamCount(); i++)
            {
                LLVisualParam param = avatarp.getParamAt(i);
                if (param.getWearableType() == (int)mType && param.isTweakable())
                {
                    param_count++;
                    if (!mVisualParamIndexMap.ContainsKey(param.getID()))
                    {
                        return true;
                    }
                }
            }
            if (param_count != mVisualParamIndexMap.Count)
            {
                return true;
            }

            int te_count = 0;
            for (int te = 0; te < mDictionary.TEX_NUM_INDICES; te++)
            {
                if (mDictionary.getTEWearableType(te) == mType)
                {
                    te_count++;
                    if (!mTEMap.ContainsKey(te))
                    {
                        return true;
                    }
                }
            }
            if (te_count != mTEMap.Count)
            {
                return true;
            }

            return false;
        }

        // Avatar parameter and texture definitions can change over time.
        // * If parameters or textures have been REMOVED since the wearable was created,
        // they're just ignored, so we consider the wearable clean even though isOldVersion()
        // will return true.
        // * If parameters or textures have been ADDED since the wearable was created,
        // they are taken to have default values, so we consider the wearable clean
        // only if those values are the same as the defaults.
        public bool isDirty(LLAvatarAppearanceSelf avatarp)
        {
            if (avatarp == null) return false;

            for (int i = 0; i < avatarp.getParamCount(); i++)
            {
                LLVisualParam param = avatarp.getParamAt(i);
                if (param.getWearableType() == (int)mType
                    && param.isTweakable()
                    && !param.getCrossWearable())
                {
                    float current_weight = getVisualParamWeight(param.getID());
                    current_weight = LLMathConst.llclamp(current_weight, param.getMinWeight(), param.getMaxWeight());
                    float saved_weight = mSavedVisualParamMap.TryGetValue(param.getID(), out float saved) ? saved : param.getDefaultWeight();
                    saved_weight = LLMathConst.llclamp(saved_weight, param.getMinWeight(), param.getMaxWeight());

                    byte a = F32_to_U8(saved_weight, param.getMinWeight(), param.getMaxWeight());
                    byte b = F32_to_U8(current_weight, param.getMinWeight(), param.getMaxWeight());
                    if (a != b)
                    {
                        return true;
                    }
                }
            }

            for (int te = 0; te < mDictionary.TEX_NUM_INDICES; te++)
            {
                if (mDictionary.getTEWearableType(te) == mType)
                {
                    if (mTEMap.TryGetValue(te, out LLLocalTextureObject current))
                    {
                        LLUUID current_image_id = current.getID();
                        if (mSavedTEMap.TryGetValue(te, out LLLocalTextureObject saved_lto))
                        {
                            if (saved_lto.getID() != current_image_id)
                            {
                                // saved vs current images are different, wearable is dirty
                                return true;
                            }
                        }
                        else
                        {
                            // image found in current image list but not saved image list
                            return true;
                        }
                    }
                }
            }

            return false;
        }

        /// <summary>llmath.h F32_to_U8(val, lower, upper).</summary>
        public static byte F32_to_U8(float val, float lower, float upper)
        {
            val = LLMathConst.llclamp(val, lower, upper);
            // make sure that the value is positive and normalized to <0, 1>
            val -= lower;
            val /= (upper - lower);

            // return the U8
            return (byte)Math.Floor(val * 255f + 0.5f);
        }

        public void setParamsToDefaults(LLAvatarAppearanceSelf avatarp)
        {
            if (avatarp == null) return;

            for (int i = 0; i < avatarp.getParamCount(); i++)
            {
                LLVisualParam param = avatarp.getParamAt(i);
                if (param.getWearableType() == (int)mType && param.isTweakable())
                {
                    // <FS:Ansariel> [Legacy Bake]
                    setVisualParamWeight(param.getID(), param.getDefaultWeight(), false);
                }
            }
        }

        public void setTexturesToDefaults(LLAvatarAppearanceSelf avatarp)
        {
            for (int te = 0; te < mDictionary.TEX_NUM_INDICES; te++)
            {
                if (mDictionary.getTEWearableType(te) == mType)
                {
                    LLUUID id = getDefaultTextureImageID(te);
                    if (!mTEMap.TryGetValue(te, out LLLocalTextureObject lto))
                    {
                        mTEMap[te] = new LLLocalTextureObject(id);
                        createLayers(te, avatarp);
                    }
                    else
                    {
                        // Local Texture Object already created, just set image and UUID
                        lto.setID(id);
                    }
                }
            }
        }

        /// <summary>
        /// getDefaultTextureImageID(index): IMG_DEFAULT_AVATAR when the dictionary names no default image setting, else
        /// that setting's UUID (the library resolves the setting: the param_table event's default_id).
        /// </summary>
        public override LLUUID getDefaultTextureImageID(int index)
        {
            LLAvatarAppearanceDictionary.TextureEntry texture_dict = mDictionary?.getTexture(index);
            return texture_dict != null && texture_dict.mDefaultImageID.notNull() ? texture_dict.mDefaultImageID : IMG_DEFAULT_AVATAR;
        }

        // Updates the user's avatar's appearance
        public override void writeToAvatar(LLAvatarAppearanceSelf avatarp)
        {
            if (avatarp == null) return;

            LLCharacter.ESex old_sex = avatarp.getSex();

            base.writeToAvatar(avatarp);

            // Pull texture entries
            for (int te = 0; te < mDictionary.TEX_NUM_INDICES; te++)
            {
                if (mDictionary.getTEWearableType(te) == mType)
                {
                    LLUUID image_id = mTEMap.TryGetValue(te, out LLLocalTextureObject lto) ? lto.getID() : getDefaultTextureImageID(te);
                    // MULTI-WEARABLE: assume index 0 will be used when writing to avatar. TODO: eliminate the need for this.
                    avatarp.setLocalTextureTE(te, image_id, 0);
                }
            }

            LLCharacter.ESex new_sex = avatarp.getSex();
            if (old_sex != new_sex)
            {
                // CF-CUT(LIBRARY): viewer_avatar->updateSexDependentLayerSets(false) (the library's composites)
            }
        }

        // Updates the user's avatar's appearance, replacing this wearables' parameters and textures with default values.
        // <FS:Ansariel> [Legacy Bake]
        public static void removeFromAvatar(LLAvatarAppearanceSelf avatarp, LLWearableType.EType type, bool upload_bake)
        {
            if (avatarp == null) return;

            // You can't just remove body parts.
            if (type == LLWearableType.EType.WT_SHAPE ||
                type == LLWearableType.EType.WT_SKIN ||
                type == LLWearableType.EType.WT_HAIR ||
                type == LLWearableType.EType.WT_EYES)
            {
                return;
            }

            // Pull params
            for (int i = 0; i < avatarp.getParamCount(); i++)
            {
                LLVisualParam param = avatarp.getParamAt(i);
                if (param.getWearableType() == (int)type && param.isTweakable())
                {
                    // <FS:Ansariel> [Legacy Bake]
                    avatarp.setVisualParamWeight(param.getID(), param.getDefaultWeight(), upload_bake);
                }
            }

            // CF-CUT(UI): the appearance sidepanel's edit_outfit (Unity's editor)

            avatarp.updateVisualParams();
            // CF-CUT(LIBRARY): gAgentAvatarp->wearableUpdated(type, false) (the library's composites)
        }

        // Does not copy mAssetID.
        // Definition version is current: removes obsolete enties and creates default values for new ones.
        public void copyDataFrom(LLViewerWearable src, LLAvatarAppearanceSelf avatarp)
        {
            if (avatarp == null) return;

            mDefinitionVersion = sCurrentDefinitionVersion;

            mName = src.mName;
            mDescription = src.mDescription;
            mPermissions = src.mPermissions.Clone();
            mSaleInfo = src.mSaleInfo.Clone();

            setType(src.mType, avatarp);

            mSavedVisualParamMap.Clear();
            // Deep copy of mVisualParamMap (copies only those params that are current, filling in defaults where needed)
            for (int i = 0; i < avatarp.getParamCount(); i++)
            {
                LLVisualParam param = avatarp.getParamAt(i);
                if (param.getWearableType() == (int)mType)
                {
                    int id = param.getID();
                    float weight = src.getVisualParamWeight(id);
                    mSavedVisualParamMap[id] = weight;
                }
            }

            destroyTextures();
            // Deep copy of mTEMap (copies only those tes that are current, filling in defaults where needed)
            for (int te = 0; te < mDictionary.TEX_NUM_INDICES; te++)
            {
                if (mDictionary.getTEWearableType(te) == mType)
                {
                    LLLocalTextureObject src_lto = src.getLocalTextureObject(te);
                    if (src_lto != null)
                    {
                        LLUUID image_id = src_lto.getID();
                        mTEMap[te] = new LLLocalTextureObject(image_id);
                        mSavedTEMap[te] = new LLLocalTextureObject(image_id);
                        mTEMap[te].setBakedReady(src_lto.getBakedReady());
                        mTEMap[te].setDiscard(src_lto.getDiscard());
                    }
                    else
                    {
                        LLUUID image_id = getDefaultTextureImageID(te);
                        mTEMap[te] = new LLLocalTextureObject(image_id);
                        mSavedTEMap[te] = new LLLocalTextureObject(image_id);
                    }
                    createLayers(te, avatarp);
                }
            }

            // Probably reduntant, but ensure that the newly created wearable is not dirty by setting current value of params in new wearable
            // to be the same as the saved values (which were loaded from src at param->cloneParam(this))
            revertValuesWithoutUpdate();
        }

        /// <summary>revertValues: CF-CUT(UI) the sidepanel's updateScrollingPanelList (Unity's editor refreshes).</summary>
        public override void revertValues() => base.revertValues();

        public void revertValuesWithoutUpdate() => base.revertValues();

        /// <summary>saveValues: CF-CUT(UI) the sidepanel's updateScrollingPanelList (Unity's editor refreshes).</summary>
        public override void saveValues() => base.saveValues();
    }
}
