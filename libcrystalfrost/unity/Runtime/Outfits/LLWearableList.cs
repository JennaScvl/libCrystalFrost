// Part of libcrystalfrost (LGPL 2.1). llwearablelist.cpp, the C# side: the wearables C# owns (asset id ->
// LLViewerWearable), fetched through the API 71/72 wearable bridge's fetch op (LLAppearanceService.getAsset) and
// imported against the self appearance's parameter table (LLAppearanceService.Self).
//
// New wearables (createNewWearable / createCopy) are generated with a C# transaction id and stored through the store
// op with that transaction id; the asset id is LLTransactionID::makeAssetID(secure session id), which only the library
// can compute, so it arrives with the "stored" event. Until then the wearable is pending: getAsset requests made while
// a store is in flight wait for it (the asset may be the one being stored), and whenStored runs the code Firestorm runs
// with the asset id at once.
//
// This library is derived from the Firestorm viewer and is licensed under the GNU Lesser General Public License,
// version 2.1.

using System;
using System.Collections.Generic;
using CrystalFrost.Runtime.Appearance;
using CrystalFrost.Runtime.Inventory;

namespace CrystalFrost.Runtime.Outfits
{
    public sealed class LLWearableList
    {
        private static readonly LLWearableList sInstance = new LLWearableList();
        public static LLWearableList instance() => sInstance;

        private const int MAX_RETRIES = 3;

        // LLWearableList::mList
        private readonly Dictionary<LLUUID, LLViewerWearable> mList = new Dictionary<LLUUID, LLViewerWearable>();
        // new wearables whose store has not reported yet, and what waits on their asset id
        private readonly Dictionary<LLViewerWearable, List<Action<LLUUID>>> mPendingStores = new Dictionary<LLViewerWearable, List<Action<LLUUID>>>();
        // getAsset requests waiting for the parameter table or for the pending stores
        private readonly List<Action> mWaiting = new List<Action>();

        /// <summary>The wearable for an asset id, or null (get_if_there(mList, ...)).</summary>
        public LLViewerWearable find(LLUUID asset_id) => mList.TryGetValue(asset_id, out LLViewerWearable w) ? w : null;

        /// <summary>True while a new wearable's upload has not reported its asset id.</summary>
        public bool hasPendingStores => mPendingStores.Count > 0;

        internal void cleanup()
        {
            mList.Clear();
            mPendingStores.Clear();
            mWaiting.Clear();
        }

        /// <summary>
        /// LLWearableList::getAsset(assetID, wearable_name, avatarp, asset_type, asset_arrived_callback): the callback
        /// gets the wearable, or null on failure (always called, on Unity's main thread).
        /// </summary>
        public void getAsset(LLUUID assetID, string wearable_name, LLAssetType.EType asset_type, Action<LLViewerWearable> asset_arrived_callback)
        {
            LLViewerWearable instance = find(assetID);
            if (instance != null)
            {
                asset_arrived_callback?.Invoke(instance);
                return;
            }
            if (LLAppearanceService.Self == null || mPendingStores.Count > 0)
            {
                // the param table is not here yet (an import needs it), or a new wearable's store has not reported
                // its asset id (this may be it): ask again when both are done
                LLAppearanceService.requestParamTable();
                mWaiting.Add(() => getAsset(assetID, wearable_name, asset_type, asset_arrived_callback));
                return;
            }
            requestAsset(assetID, wearable_name, asset_type, asset_arrived_callback, 0);
        }

        private void requestAsset(LLUUID assetID, string name, LLAssetType.EType asset_type, Action<LLViewerWearable> cb, int retries)
        {
            LLAppearanceService.getAsset(assetID, (int)asset_type, (ok, bytes) =>
                processGetAssetReply(assetID, name, asset_type, cb, retries, ok, bytes));
        }

        // LLWearableList::processGetAssetReply
        private void processGetAssetReply(LLUUID uuid, string name, LLAssetType.EType asset_type, Action<LLViewerWearable> cb,
                                          int retries, bool ok, byte[] bytes)
        {
            // [SL:KB] - Patch: Appearance-Misc: another request may have loaded it meanwhile
            LLViewerWearable wearable = find(uuid);
            if (wearable != null)
            {
                cb?.Invoke(wearable);
                return;
            }

            LLAvatarAppearanceSelf avatarp = LLAppearanceService.Self;
            bool isNewWearable = false;
            if (avatarp == null)
            {
                OutfitService.LogWarning("Bad asset request: missing avatar pointer.");
            }
            else if (ok)
            {
                wearable = new LLViewerWearable(uuid, avatarp.getDictionary());
                LLWearable.EImportResult result = wearable.importString(Teleport.JsonValue.BytesToString(bytes), avatarp);
                if (LLWearable.EImportResult.SUCCESS != result)
                {
                    if (wearable.getType() == LLWearableType.EType.WT_COUNT)
                    {
                        isNewWearable = true;
                    }
                    wearable = null;
                }
            }
            else
            {
                OutfitService.LogWarning("Wearable download failed: " + uuid);
                // CF: the fetch op does not tell LL_ERR_ASSET_REQUEST_NOT_IN_DATABASE apart, so every failure retries
                if (retries < MAX_RETRIES)
                {
                    // Try again
                    requestAsset(uuid, name, asset_type, cb, retries + 1);
                    return;
                }
            }

            if (wearable != null) // success
            {
                mList[uuid] = wearable;
            }
            else
            {
                if (isNewWearable)
                    OutfitService.Notify("InvalidWearable");
                else
                    OutfitService.Notify(string.IsNullOrEmpty(name) ? "FailedToFindWearableUnnamed" : "FailedToFindWearable",
                                         "TYPE", asset_type.ToString(), "DESC", name ?? string.Empty);
            }
            // Always call callback; wearable will be NULL if we failed
            cb?.Invoke(wearable);
        }

        /// <summary>LLWearableList::createCopy.</summary>
        public LLViewerWearable createCopy(LLViewerWearable old_wearable, string new_name = null)
        {
            LLAvatarAppearanceSelf avatarp = LLAppearanceService.Self;
            if (avatarp == null || old_wearable == null) return null;

            LLViewerWearable wearable = generateNewWearable(avatarp);
            wearable.copyDataFrom(old_wearable, avatarp);

            LLPermissions perm = old_wearable.getPermissions().Clone();
            perm.setOwnerAndGroup(LLUUID.Null, LLInventoryModel.gInventory.getAgentID(), LLUUID.Null, true);
            wearable.setPermissions(perm);

            if (!string.IsNullOrEmpty(new_name)) wearable.setName(new_name);

            // Send to the dataserver
            saveNewAsset(wearable);

            return wearable;
        }

        /// <summary>LLWearableList::createNewWearable (null until the parameter table arrived).</summary>
        public LLViewerWearable createNewWearable(LLWearableType.EType type)
        {
            LLAvatarAppearanceSelf avatarp = LLAppearanceService.Self;
            if (avatarp == null) return null;

            LLViewerWearable wearable = generateNewWearable(avatarp);
            wearable.setType(type, avatarp);

            // LLWearableType has pre-translated getTypeLabel(), but it returns 'name', not 'New Name'.
            // CF-CUT(UI): LLTrans::getString() around the name (the untranslated key is the English name)
            string name = LLWearableType.getTypeDefaultNewName(wearable.getType());
            wearable.setName(name);

            LLUUID agent_id = LLInventoryModel.gInventory.getAgentID();
            var perm = new LLPermissions();
            perm.init(agent_id, agent_id, LLUUID.Null, LLUUID.Null);
            perm.initMasks(LLPermissionMask.PERM_ALL, LLPermissionMask.PERM_ALL, LLPermissionMask.PERM_NONE,
                           LLPermissionMask.PERM_NONE, LLPermissionMask.PERM_MOVE | LLPermissionMask.PERM_TRANSFER);
            wearable.setPermissions(perm);

            wearable.setDefinitionVersion(LLWearable.getCurrentDefinitionVersion());

            // Description and sale info have default values.
            wearable.setParamsToDefaults(avatarp);
            wearable.setTexturesToDefaults(avatarp);

            // mark all values (params & images) as saved
            wearable.saveValues();

            // Send to the dataserver
            saveNewAsset(wearable);

            return wearable;
        }

        // LLWearableList::generateNewWearable: a transaction id (the asset id follows from it on the library side)
        private LLViewerWearable generateNewWearable(LLAvatarAppearanceSelf avatarp)
        {
            LLUUID tid = LLUUID.Generate();
            var wearable = new LLViewerWearable(LLUUID.Null, avatarp.getDictionary());
            wearable.setTransactionID(tid);
            mPendingStores[wearable] = new List<Action<LLUUID>>();
            return wearable;
        }

        // LLViewerWearable::saveNewAsset: storeAssetData with the wearable's transaction id
        private void saveNewAsset(LLViewerWearable wearable)
        {
            string text = wearable.exportString();
            LLAppearanceService.storeAsset(wearable.getAssetType(), text, wearable.getTransactionID(), (ok, asset_id, tid) =>
            {
                List<Action<LLUUID>> hooks = null;
                if (mPendingStores.TryGetValue(wearable, out hooks))
                {
                    mPendingStores.Remove(wearable);
                }
                if (ok && asset_id.notNull())
                {
                    wearable.setAssetID(asset_id);
                    mList[asset_id] = wearable;
                }
                else
                {
                    // LLViewerWearable::onSaveNewAssetComplete: "NewWearableSaveFailed"-style failure
                    OutfitService.Notify("CannotSaveWearableOutOfSpace", "NAME", wearable.getName());
                }
                if (hooks != null)
                {
                    foreach (Action<LLUUID> hook in hooks)
                    {
                        try { hook(wearable.getAssetID()); }
                        catch (Exception e) { OutfitService.LogWarning("store hook: " + e); }
                    }
                }
                flushWaiting();
            });
        }

        /// <summary>
        /// Runs func with the wearable's asset id: at once for a wearable with one, else once its store reported
        /// (Null on a failed store).
        /// </summary>
        public void whenStored(LLViewerWearable wearable, Action<LLUUID> func)
        {
            if (wearable == null || func == null) return;
            if (mPendingStores.TryGetValue(wearable, out List<Action<LLUUID>> hooks))
            {
                hooks.Add(func);
            }
            else
            {
                func(wearable.getAssetID());
            }
        }

        /// <summary>Runs func once every pending store reported.</summary>
        public void afterPendingStores(Action func)
        {
            if (func == null) return;
            if (mPendingStores.Count == 0) func();
            else mWaiting.Add(func);
        }

        /// <summary>The parameter table arrived: the waiting requests run.</summary>
        internal void onParamTableReady() => flushWaiting();

        private void flushWaiting()
        {
            if (mPendingStores.Count > 0 || LLAppearanceService.Self == null || mWaiting.Count == 0) return;
            Action[] waiting = mWaiting.ToArray();
            mWaiting.Clear();
            foreach (Action a in waiting)
            {
                try { a(); }
                catch (Exception e) { OutfitService.LogWarning("wearable list: " + e); }
            }
        }

        /// <summary>A save made a new asset for a worn wearable (LLAppearanceService "saved").</summary>
        internal void onSaved(LLViewerWearable wearable, LLUUID asset_id)
        {
            if (wearable != null && asset_id.notNull()) mList[asset_id] = wearable;
        }
    }
}
