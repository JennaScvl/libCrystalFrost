// Part of libcrystalfrost (LGPL 2.1). The appearance editor's C# side of the API 71 wearable bridge
// (client/cf_wearable_bridge.h): the full visual parameter table and texture dictionary, the self preview
// (LLAvatarAppearanceSelf), the worn wearables (LLWearableData, filled from the library's LLAgentWearables via
// LLWearableList's fetches), and the editor's edits, which run Firestorm's edit path here first (so the preview shows
// them this frame) and are mirrored to the library's own wearables by op (its composites and saves follow them).
//
//   LLScrollingPanelParamBase::onSliderMoved     -> setParamWeight
//   LLPanelEditWearable::onTexturePickerCommit   -> setTexture
//   LLAgentWearables::revertWearable             -> revertWearable
//   LLViewerWearable::saveValues                 -> saveValues
//   LLAgentWearables::saveWearable               -> saveWearable
//   LLVOAvatarSelf::onCustomizeStart / End       -> beginEdit / endEdit (the library's preview hold)
//   LLWearableList::getAsset                     -> getAsset (fetch op)
//   LLViewerWearable::saveNewAsset               -> storeAsset (store op)
//
// Main thread only: Tick() each frame (polls the library, never waits on it; the slider ops of a frame go as one
// set_params per wearable).

using System;
using System.Collections.Generic;
using CrystalFrost.Runtime.Character;
using CrystalFrost.Runtime.Teleport;

namespace CrystalFrost.Runtime.Appearance
{
    public static class LLAppearanceService
    {
        /// <summary>llviewertexture IMG_DEFAULT.</summary>
        public static readonly LLUUID IMG_DEFAULT = LLUUID.Parse("d2114404-dd59-4a4d-8e6c-49359e91bbf0");

        /// <summary>One worn wearable as the library lists it (the worn event).</summary>
        public struct WornEntry
        {
            public LLWearableType.EType Type;
            public int Index;
            public LLUUID ItemID;
            public LLUUID AssetID;
            public string Name;
        }

        private static LLAvatarAppearanceSelf sSelf;
        private static bool sTableRequested;
        private static bool sHolding;
        private static int sNextRequest;
        private static readonly List<WornEntry> sWorn = new List<WornEntry>();
        // LLWearableList::mList: asset id -> wearable
        private static readonly Dictionary<LLUUID, LLViewerWearable> sWearableList = new Dictionary<LLUUID, LLViewerWearable>();
        private static readonly HashSet<LLUUID> sFetching = new HashSet<LLUUID>();
        private static readonly Dictionary<string, Action<bool, byte[]>> sAssetCallbacks = new Dictionary<string, Action<bool, byte[]>>();
        private static readonly Dictionary<string, Action<bool, LLUUID, LLUUID>> sStoreCallbacks = new Dictionary<string, Action<bool, LLUUID, LLUUID>>();
        // per (type, index): id -> weight, flushed once a frame
        private static readonly Dictionary<(int, int), Dictionary<int, float>> sPendingParams = new Dictionary<(int, int), Dictionary<int, float>>();

        /// <summary>The self preview (null until the param table arrived).</summary>
        public static LLAvatarAppearanceSelf Self => sSelf;

        /// <summary>Between beginEdit and endEdit: the preview draws the agent's visual parameters.</summary>
        public static bool IsHolding => sHolding && sSelf != null && sSelf.HasWeights;

        /// <summary>gAgentWearables (null until the param table arrived).</summary>
        public static LLWearableData Wearables => sSelf?.Wearables;

        /// <summary>The library's worn list (type, index order).</summary>
        public static IReadOnlyList<WornEntry> Worn => sWorn;

        /// <summary>The param table arrived (or failed: the string is the error).</summary>
        public static event Action<string> ParamTableReady;

        /// <summary>The worn wearables changed (LLWearableData rebuilt).</summary>
        public static event Action WearablesChanged;

        /// <summary>save_wearable finished: (type, index, ok, new asset id).</summary>
        public static event Action<LLWearableType.EType, int, bool, LLUUID> WearableSaved;

        /// <summary>
        /// A wearable wrote a local texture to the avatar (te, image id, wearable index): the editor's texture swatch.
        /// </summary>
        public static event Action<int, LLUUID, int> LocalTexturesChanged;

        /// <summary>Asks the library for the full parameter table (once; the editor calls it before showing).</summary>
        public static void requestParamTable()
        {
            if (sTableRequested)
            {
                return;
            }
            sTableRequested = true;
            WearableNative.Op(JsonValue.Object().Set("op", "param_table"));
        }

        /// <summary>LLVOAvatarSelf::onCustomizeStart: the library holds the agent's visual parameters for the preview.</summary>
        public static void beginEdit(bool disable_camera_switch = false)
        {
            sHolding = true;
            WearableNative.Op(JsonValue.Object().Set("op", "edit_begin").Set("disable_camera_switch", disable_camera_switch));
            // the preview starts from the library's current state
            WearableNative.Op(JsonValue.Object().Set("op", "self_params"));
        }

        /// <summary>LLVOAvatarSelf::onCustomizeEnd: the library's own values are drawn again.</summary>
        public static void endEdit(bool disable_camera_switch = false)
        {
            flushParams();
            sHolding = false;
            WearableNative.Op(JsonValue.Object().Set("op", "edit_end").Set("disable_camera_switch", disable_camera_switch));
        }

        /// <summary>
        /// LLPanelEditWearable::changeCamera's camera half (API 73, fire and forget): the library points its camera at
        /// the subpart (gMorphView's target joint / offsets, LLMorphView::updateCamera). Nothing waits on it.
        /// </summary>
        public static void morphCamera(string joint, LLVector3 target_offset, LLVector3 camera_offset)
        {
            JsonValue t = JsonValue.Array().Add(JsonValue.Number(target_offset.X)).Add(JsonValue.Number(target_offset.Y)).Add(JsonValue.Number(target_offset.Z));
            JsonValue c = JsonValue.Array().Add(JsonValue.Number(camera_offset.X)).Add(JsonValue.Number(camera_offset.Y)).Add(JsonValue.Number(camera_offset.Z));
            WearableNative.Op(JsonValue.Object().Set("op", "morph_camera").Set("joint", joint ?? "mHead").Set("target_offset", t).Set("camera_offset", c));
        }

        /// <summary>The wearable at (type, index) of the mirrored LLWearableData.</summary>
        public static LLViewerWearable getWearable(LLWearableType.EType type, int index) =>
            sSelf?.Wearables.getWearable(type, index) as LLViewerWearable;

        /// <summary>
        /// LLScrollingPanelParamBase::onSliderMoved: wearable->setVisualParamWeight(id, w, false),
        /// wearable->writeToAvatar(gAgentAvatarp), gAgentAvatarp->updateVisualParams(); then the library's wearable.
        /// </summary>
        public static void setParamWeight(LLWearableType.EType type, int index, int param_id, float weight)
        {
            LLViewerWearable wearable = getWearable(type, index);
            if (wearable == null)
            {
                return;
            }
            LLVisualParam param = wearable.getVisualParam(param_id);
            if (param == null)
            {
                return;
            }
            float current_weight = wearable.getVisualParamWeight(param_id);
            if (current_weight != weight)
            {
                wearable.setVisualParamWeight(param_id, weight, false);
                wearable.writeToAvatar(sSelf);
                sSelf.updateVisualParams();
            }
            var key = ((int)type, index);
            if (!sPendingParams.TryGetValue(key, out Dictionary<int, float> pending))
            {
                sPendingParams[key] = pending = new Dictionary<int, float>();
            }
            pending[param_id] = weight;
        }

        /// <summary>
        /// An animated weight change (LLVisualParam::setAnimationTarget on the wearable's parameter, then
        /// LLVOAvatar::startAppearanceAnimation): the preview interpolates it with Firestorm's bouncy blend over
        /// APPEARANCE_MORPH_TIME; the library gets the final weight.
        /// </summary>
        public static void setParamWeightAnimated(LLWearableType.EType type, int index, int param_id, float weight)
        {
            LLViewerWearable wearable = getWearable(type, index);
            LLVisualParam param = wearable?.getVisualParam(param_id);
            if (param == null)
            {
                return;
            }
            param.setAnimationTarget(weight, false);
            sSelf.startAppearanceAnimation();
            var key = ((int)type, index);
            if (!sPendingParams.TryGetValue(key, out Dictionary<int, float> pending))
            {
                sPendingParams[key] = pending = new Dictionary<int, float>();
            }
            pending[param_id] = weight;
        }

        /// <summary>
        /// LLPanelEditWearable::onTexturePickerCommit: the wearable's local texture (IMG_DEFAULT becomes
        /// IMG_DEFAULT_AVATAR), wearableUpdated, the avatar's texture; then the library's wearable (it recomposites).
        /// </summary>
        public static void setTexture(LLWearableType.EType type, int index, int te, LLUUID image_id)
        {
            LLViewerWearable wearable = getWearable(type, index);
            if (wearable == null)
            {
                return;
            }
            if (image_id == IMG_DEFAULT)
            {
                image_id = LLViewerWearable.IMG_DEFAULT_AVATAR;
            }
            LLLocalTextureObject lto = wearable.getLocalTextureObject(te);
            if (lto != null)
            {
                lto.setID(image_id);
            }
            else
            {
                wearable.setLocalTextureObject(te, new LLLocalTextureObject(image_id));
            }
            sSelf.Wearables.wearableUpdated(wearable, false);
            sSelf.setLocalTextureTE(te, image_id, index);
            flushParams();
            WearableNative.Op(JsonValue.Object().Set("op", "set_texture").Set("type", (int)type).Set("index", index)
                                         .Set("te", te).Set("id", image_id));
        }

        /// <summary>LLAgentWearables::revertWearable: the saved values back, on the preview and the library.</summary>
        public static void revertWearable(LLWearableType.EType type, int index)
        {
            LLViewerWearable wearable = getWearable(type, index);
            if (wearable != null)
            {
                wearable.revertValues();
                wearable.writeToAvatar(sSelf);
                sSelf.updateVisualParams();
            }
            sPendingParams.Remove(((int)type, index));
            flushParams();
            WearableNative.Op(JsonValue.Object().Set("op", "revert").Set("type", (int)type).Set("index", index));
        }

        /// <summary>LLViewerWearable::saveValues (no longer dirty), on both sides.</summary>
        public static void saveValues(LLWearableType.EType type, int index)
        {
            getWearable(type, index)?.saveValues();
            flushParams();
            WearableNative.Op(JsonValue.Object().Set("op", "save_values").Set("type", (int)type).Set("index", index));
        }

        /// <summary>
        /// LLAgentWearables::saveWearable(type, index, true, name): the library saves its (mirrored) wearable as a new
        /// asset and updates the inventory item; WearableSaved reports it.
        /// </summary>
        public static void saveWearable(LLWearableType.EType type, int index, string new_name = null)
        {
            flushParams();
            JsonValue op = JsonValue.Object().Set("op", "save_wearable").Set("type", (int)type).Set("index", index);
            if (!string.IsNullOrEmpty(new_name))
            {
                op.Set("name", new_name);
            }
            WearableNative.Op(op);
        }

        /// <summary>
        /// LLVisualParamHint::preRender / postRender: every visual output of the self preview with one parameter at the
        /// hint's weight (the parameter's last weight saved, the weight set, updateVisualParams, the outputs read, the
        /// weight restored, updateVisualParams). The outputs are the absolute values (not the changes); the avatar's
        /// own drawn state is untouched. False while the param table is missing.
        /// </summary>
        public static bool getHintOutputs(int param_id, float weight, List<LLVisualParamMorphOutput> morphs,
            List<LLVisualParamJointOutput> joints)
        {
            LLVisualParam param = sSelf?.getVisualParam(param_id);
            if (param == null)
            {
                return false;
            }
            float last_weight = param.getWeight();
            sSelf.setParamWeight(param, weight, false);
            sSelf.updateVisualParams();
            sSelf.getAllOutputs(morphs, joints);
            sSelf.setParamWeight(param, last_weight, false);
            sSelf.updateVisualParams();
            return true;
        }

        /// <summary>
        /// LLPanelEditWearable::saveChanges(force_save_as) (API 74): the library removes the COF link and runs
        /// LLAgentWearables::saveWearableAs (new item named <paramref name="new_name"/>, the link's description kept).
        /// </summary>
        public static void saveWearableAs(LLWearableType.EType type, int index, string new_name, string description)
        {
            flushParams();
            WearableNative.Op(JsonValue.Object().Set("op", "save_wearable_as").Set("type", (int)type).Set("index", index)
                .Set("name", new_name ?? "").Set("description", description ?? ""));
        }

        /// <summary>LLWearableList::getAsset: the asset's bytes (callback on the main thread; ok false on failure).</summary>
        public static void getAsset(LLUUID asset_id, int asset_type, Action<bool, byte[]> callback)
        {
            string request_id = "a" + (++sNextRequest);
            sAssetCallbacks[request_id] = callback;
            WearableNative.Op(JsonValue.Object().Set("op", "fetch").Set("request_id", request_id)
                                         .Set("asset_id", asset_id).Set("asset_type", asset_type));
        }

        /// <summary>
        /// LLViewerWearable::saveNewAsset's storeAssetData: a new asset (callback: ok, asset id, transaction id).
        /// </summary>
        public static void storeAsset(int asset_type, string text, Action<bool, LLUUID, LLUUID> callback) =>
            storeAsset(asset_type, text, LLUUID.Null, callback);

        /// <summary>storeAsset with the wearable's own transaction id (LLWearableList's new wearables).</summary>
        public static void storeAsset(int asset_type, string text, LLUUID transaction_id, Action<bool, LLUUID, LLUUID> callback)
        {
            string request_id = "s" + (++sNextRequest);
            sStoreCallbacks[request_id] = callback;
            JsonValue op = JsonValue.Object().Set("op", "store").Set("request_id", request_id)
                                    .Set("asset_type", asset_type).Set("text", text);
            if (transaction_id.notNull()) op.Set("transaction_id", transaction_id);
            WearableNative.Op(op);
        }

        /// <summary>The C# gAgentWearables changed its list (the preview follows; WearablesChanged).</summary>
        internal static void NotifyWearablesChanged() => WearablesChanged?.Invoke();

        /// <summary>
        /// The self preview's changes since the last call (Unity applies them to the agent's avatar while IsHolding).
        /// </summary>
        public static void takePreviewChanges(List<LLVisualParamMorphOutput> morphs, List<LLVisualParamJointOutput> joints)
        {
            if (IsHolding)
            {
                sSelf.takeChanges(morphs, joints);
            }
        }

        /// <summary>Every preview output (to override an appearance's resting values while IsHolding).</summary>
        public static void getPreviewOutputs(List<LLVisualParamMorphOutput> morphs, List<LLVisualParamJointOutput> joints)
        {
            if (IsHolding)
            {
                sSelf.getAllOutputs(morphs, joints);
            }
        }

        /// <summary>The skeleton index of a preview joint output (-1 if none).</summary>
        public static int skeletonIndexOf(int joint_num) => sSelf?.skeletonIndexOf(joint_num) ?? -1;

        /// <summary>Each frame, main thread: the library's events, the frame's slider ops, the appearance animation.</summary>
        public static void Tick()
        {
            string text;
            int budget = 64;
            while (budget-- > 0 && (text = WearableNative.Poll()) != null)
            {
                JsonValue ev = JsonValue.Parse(text);
                if (ev != null && ev.IsObject)
                {
                    handle(ev);
                }
            }
            flushParams();
            CrystalFrost.Runtime.Outfits.OutfitService.Tick();
            sSelf?.idleUpdateAppearanceAnimation();
        }

        private static void flushParams()
        {
            if (sPendingParams.Count == 0)
            {
                return;
            }
            foreach (KeyValuePair<(int, int), Dictionary<int, float>> entry in sPendingParams)
            {
                JsonValue list = JsonValue.Array();
                foreach (KeyValuePair<int, float> p in entry.Value)
                {
                    list.Add(JsonValue.Array().Add(JsonValue.Number(p.Key)).Add(JsonValue.Number(p.Value)));
                }
                WearableNative.Op(JsonValue.Object().Set("op", "set_params").Set("type", entry.Key.Item1)
                                             .Set("index", entry.Key.Item2).Set("params", list));
            }
            sPendingParams.Clear();
        }

        private static void handle(JsonValue ev)
        {
            switch (ev["ev"].AsString())
            {
                case "param_table": onParamTable(ev); break;
                case "self_params": onSelfParams(ev); break;
                case "worn": onWorn(ev); break;
                case "asset":
                {
                    string request_id = ev["request_id"].AsString();
                    if (sAssetCallbacks.TryGetValue(request_id, out Action<bool, byte[]> callback))
                    {
                        sAssetCallbacks.Remove(request_id);
                        callback?.Invoke(ev["ok"].AsBool(), ev["data"].AsBytes());
                    }
                    break;
                }
                case "stored":
                {
                    string request_id = ev["request_id"].AsString();
                    if (sStoreCallbacks.TryGetValue(request_id, out Action<bool, LLUUID, LLUUID> callback))
                    {
                        sStoreCallbacks.Remove(request_id);
                        callback?.Invoke(ev["ok"].AsBool(), ev["asset_id"].AsUUID(), ev["transaction_id"].AsUUID());
                    }
                    break;
                }
                case "saved": onSaved(ev); break;
                default: CrystalFrost.Runtime.Outfits.OutfitService.HandleEvent(ev); break;
            }
        }

        private static unsafe void onParamTable(JsonValue ev)
        {
            if (!ev["ok"].AsBool())
            {
                sTableRequested = false;     // asked again later
                ParamTableReady?.Invoke(ev["error"].AsString());
                return;
            }
            byte[] payload = ev["table"].AsBytes();
            LLVisualParamTable table;
            string error;
            fixed (byte* data = payload)
            {
                table = LLVisualParamTable.parse(data, payload.Length, out error);
            }
            if (table == null)
            {
                ParamTableReady?.Invoke(error ?? "bad param table");
                return;
            }

            // LLViewerVisualParamInfo's fields the table lacks
            foreach (JsonValue p in ev["params"].Items)
            {
                int index = table.indexOf(p["id"].AsInt());
                if (index < 0)
                {
                    continue;
                }
                LLVisualParamTableInfo info = table.mParams[index];
                info.mWearableType = p["wearable"].AsInt();
                info.mEditGroup = p["edit_group"].AsString();
                info.mLabel = p["label"].AsString();
                info.mMinLabel = p["label_min"].AsString();
                info.mMaxLabel = p["label_max"].AsString();
                info.mEditGroupDisplayOrder = (float)p["display_order"].AsDouble();
                info.mCamDist = (float)p["camera_distance"].AsDouble();
                info.mCamAngle = (float)p["camera_angle"].AsDouble();
                info.mCamElevation = (float)p["camera_elevation"].AsDouble();
            }

            var textures = new List<LLAvatarAppearanceDictionary.TextureEntry>();
            foreach (JsonValue t in ev["textures"].Items)
            {
                int wearable = t["wearable"].AsInt();
                textures.Add(new LLAvatarAppearanceDictionary.TextureEntry
                {
                    mIndex = t["index"].AsInt(),
                    mName = t["name"].AsString(),
                    mWearableType = wearable >= 0 && wearable < (int)LLWearableType.EType.WT_COUNT ? (LLWearableType.EType)wearable : LLWearableType.EType.WT_INVALID,
                    mIsLocalTexture = t["local"].AsBool(),
                    mIsBakedTexture = t["baked"].AsBool(),
                    mBakedTextureIndex = t["baked_index"].AsInt(),
                    mDefaultImageID = t["default_id"].AsUUID(),
                });
            }
            var bakes = new List<LLAvatarAppearanceDictionary.BakedEntry>();
            foreach (JsonValue b in ev["bakes"].Items)
            {
                var locals = new List<int>();
                foreach (JsonValue l in b["local_textures"].Items) locals.Add(l.AsInt());
                var wearables = new List<LLWearableType.EType>();
                foreach (JsonValue w in b["wearables"].Items) wearables.Add((LLWearableType.EType)w.AsInt());
                bakes.Add(new LLAvatarAppearanceDictionary.BakedEntry
                {
                    mIndex = b["index"].AsInt(),
                    mTextureIndex = b["texture"].AsInt(),
                    mLocalTextures = locals.ToArray(),
                    mWearables = wearables.ToArray(),
                });
            }

            LLWearable.setCurrentDefinitionVersion(ev["definition_version"].AsInt());
            sSelf = new LLAvatarAppearanceSelf(table, new LLAvatarAppearanceDictionary(textures, bakes));
            sSelf.LocalTexturesChanged += (te, id, index) => LocalTexturesChanged?.Invoke(te, id, index);
            sWearableList.Clear();
            sFetching.Clear();

            WearableNative.Op(JsonValue.Object().Set("op", "self_params"));
            // API 72: the C# gAgentWearables owns the worn list (the library's "worn" is its passive store's mirror)
            ParamTableReady?.Invoke(null);
            CrystalFrost.Runtime.Outfits.LLWearableList.instance().onParamTableReady();
        }

        private static void onSelfParams(JsonValue ev)
        {
            if (sSelf == null || !ev["ok"].AsBool())
            {
                return;
            }
            JsonValue list = ev["weights"];
            if (list.Count != sSelf.getParamCount())
            {
                return;   // another table (should not happen)
            }
            var weights = new float[list.Count];
            for (int i = 0; i < weights.Length; i++)
            {
                weights[i] = (float)list[i].AsDouble();
            }
            var joints = new List<(int, int, LLVector3, LLVector3, uint)>();
            foreach (JsonValue j in ev["joints"].Items)
            {
                if (j.Count < 9) continue;
                joints.Add((j[0].AsInt(), j[1].AsInt(),
                            new LLVector3((float)j[2].AsDouble(), (float)j[3].AsDouble(), (float)j[4].AsDouble()),
                            new LLVector3((float)j[5].AsDouble(), (float)j[6].AsDouble(), (float)j[7].AsDouble()),
                            j[8].AsUInt()));
            }
            sSelf.applySelfParams((LLCharacter.ESex)ev["sex"].AsInt(), weights, joints);
            // the worn wearables' edits are on top of the library's weights
            sSelf.writeWearablesToAvatar();
            sSelf.updateVisualParams();
        }

        private static void onWorn(JsonValue ev)
        {
            sWorn.Clear();
            foreach (JsonValue w in ev["wearables"].Items)
            {
                sWorn.Add(new WornEntry
                {
                    Type = (LLWearableType.EType)w["type"].AsInt(),
                    Index = w["index"].AsInt(),
                    ItemID = w["item_id"].AsUUID(),
                    AssetID = w["asset_id"].AsUUID(),
                    Name = w["name"].AsString(),
                });
            }
            // API 72: confirmation only; the C# LLAgentWearables owns the wearables (LLAppearanceService.Wearables)
        }

        private static void onSaved(JsonValue ev)
        {
            var type = (LLWearableType.EType)ev["type"].AsInt();
            int index = ev["index"].AsInt();
            bool ok = ev["ok"].AsBool();
            LLUUID asset_id = ev["asset_id"].AsUUID();
            LLViewerWearable wearable = getWearable(type, index);
            if (ok && wearable != null && asset_id.notNull())
            {
                // the library's saved wearable has a new asset: ours is that one now, clean
                wearable.setAssetID(asset_id);
                wearable.saveValues();
                sWearableList[asset_id] = wearable;
                CrystalFrost.Runtime.Outfits.LLWearableList.instance().onSaved(wearable, asset_id);
            }
            WearableSaved?.Invoke(type, index, ok, asset_id);
        }
    }
}
