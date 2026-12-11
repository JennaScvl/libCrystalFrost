// Part of libcrystalfrost (LGPL 2.1). llagentwearables.cpp, ported to C#: gAgentWearables, the owner of the worn
// wearables (its LLWearableData is LLAppearanceService.Wearables, the self appearance's). Every decision runs here;
// where Firestorm applies a change to the avatar (setWearableOutfit's avatar part, removeWearableFinal's
// removeFromAvatar / queryWearableCache / updateServer) the library's passive store does it, told by op set_worn
// (client/cf_wearable_bridge.h). The library confirms with its "applied" event.
//
//   set_worn{serial, mode, wearables:[{type, index, item_id, asset_id}...], ...}
//     mode "outfit": LLAgentWearables::setWearableOutfit after the C# data changed: avatar_update says whether
//                    Firestorm's "updating agent avatar" part runs (mismatched != 0), initial says it is the first
//     mode "remove": removeWearableFinal(type, do_remove_all, index) after the C# data changed
//     mode "data"  : the list changed without an avatar update (moveWearable / moveWearableToIndex / swaps):
//                    updated_types lists the types whose wearableUpdated runs
//
// Kept native (passive store / network): saveWearable / saveWearableAs / revertWearable / saveAllWearables (the
// existing save_wearable / revert ops), sendAgentWearablesUpdate (op agent_wearables_update), sendAgentSetAppearance
// (op legacy_appearance), queryWearableCache, the texture hash code, createStandardWearables.
//
// This library is derived from the Firestorm viewer and is licensed under the GNU Lesser General Public License,
// version 2.1.

using System;
using System.Collections.Generic;
using CrystalFrost.Runtime.Appearance;
using CrystalFrost.Runtime.Inventory;
using CrystalFrost.Runtime.Teleport;

namespace CrystalFrost.Runtime.Outfits
{
    public sealed class LLAgentWearables
    {
        public static readonly LLAgentWearables gAgentWearables = new LLAgentWearables();

        public const int MAX_CLOTHING_LAYERS = LLWearableData.MAX_CLOTHING_LAYERS;

        private bool mWearablesLoaded;
        private static bool mInitialWearablesUpdateReceived;
        private static bool mInitialWearablesLoaded;
        private static bool mInitialAttachmentsRequested;
        private bool mCOFChangeInProgress;
        private readonly LLTimer mCOFChangeTimer = new LLTimer();
        private LLUUID mItemToEdit;
        private long mSetWornSerial;
        private readonly HashSet<LLUUID> mItemsAwaitingWearableUpdate = new HashSet<LLUUID>();

        /// <summary>mLoadingStartedSignal.</summary>
        public event Action LoadingStarted;
        /// <summary>mLoadedSignal.</summary>
        public event Action Loaded;
        /// <summary>mInitialWearablesLoadedSignal ([SL:KB] Appearance-InitialWearablesLoadedCallback).</summary>
        public event Action InitialWearablesLoaded;

        public void addLoadingStartedCallback(Action cb) => LoadingStarted += cb;
        public void addLoadedCallback(Action cb) => Loaded += cb;
        public void addInitialWearablesLoadedCallback(Action cb) => InitialWearablesLoaded += cb;

        /// <summary>The last set_worn serial the library confirmed ("applied").</summary>
        public long LastAppliedSerial { get; internal set; }

        // LLWearableData (the self appearance's; null until the parameter table arrived)
        private static LLWearableData Data => LLAppearanceService.Wearables;

        internal void resetForNextLogin()
        {
            mWearablesLoaded = false;
            mInitialWearablesUpdateReceived = false;
            mInitialWearablesLoaded = false;
            mInitialAttachmentsRequested = false;
            mCOFChangeInProgress = false;
            mItemToEdit = LLUUID.Null;
            mItemsAwaitingWearableUpdate.Clear();
            Data?.clearAll();
        }

        // ---- LLWearableData accessors -----------------------------------------------------------------------------

        public LLWearable getWearable(LLWearableType.EType type, int index) => Data?.getWearable(type, index);
        public LLViewerWearable getViewerWearable(LLWearableType.EType type, int index = 0) => getWearable(type, index) as LLViewerWearable;
        public int getWearableCount(LLWearableType.EType type) => Data?.getWearableCount(type) ?? 0;
        public int getWearableCount(int type) => getWearableCount((LLWearableType.EType)type);
        public bool canAddWearable(LLWearableType.EType type) => Data?.canAddWearable(type) ?? true;
        public int getClothingLayerCount() => Data?.getClothingLayerCount() ?? 0;
        public LLWearable getTopWearable(LLWearableType.EType type) => Data?.getTopWearable(type);
        public LLWearable getBottomWearable(LLWearableType.EType type) => Data?.getBottomWearable(type);

        public bool getWearableIndex(LLWearable wearable, out int index)
        {
            index = 0;
            return Data != null && Data.getWearableIndex(wearable, out index);
        }

        private void setWearable(LLWearableType.EType type, int index, LLWearable wearable) => Data?.setWearable(type, index, wearable);
        private void pushWearable(LLWearableType.EType type, LLWearable wearable, bool trigger_updated = true) => Data?.pushWearable(type, wearable, trigger_updated);
        private void eraseWearable(LLWearable wearable) => Data?.eraseWearable(wearable);
        private bool swapWearables(LLWearableType.EType type, int a, int b) => Data != null && Data.swapWearables(type, a, b);

        /// <summary>LLAgentWearables::isWearableModifiable(type, index).</summary>
        public bool isWearableModifiable(LLWearableType.EType type, int index)
        {
            LLUUID item_id = getWearableItemID(type, index);
            return item_id.notNull() && isWearableModifiable(item_id);
        }

        /// <summary>LLAgentWearables::isWearableModifiable(item_id).</summary>
        public bool isWearableModifiable(LLUUID item_id)
        {
            LLUUID linked_id = LLInventoryModel.gInventory.getLinkedItemID(item_id);
            if (linked_id.notNull())
            {
                LLViewerInventoryItem item = LLInventoryModel.gInventory.getItem(linked_id);
                if (item != null && item.allowModifyBy(LLInventoryModel.gInventory.getAgentID()))
                {
                    return true;
                }
            }
            return false;
        }

        /// <summary>LLAgentWearables::isWearableCopyable.</summary>
        public bool isWearableCopyable(LLWearableType.EType type, int index)
        {
            LLUUID item_id = getWearableItemID(type, index);
            if (!item_id.isNull())
            {
                LLViewerInventoryItem item = LLInventoryModel.gInventory.getItem(item_id);
                if (item != null && item.allowCopyBy(LLInventoryModel.gInventory.getAgentID()))
                {
                    return true;
                }
            }
            return false;
        }

        /// <summary>LLAgentWearables::getWearableInventoryItem.</summary>
        public LLViewerInventoryItem getWearableInventoryItem(LLWearableType.EType type, int index)
        {
            LLUUID item_id = getWearableItemID(type, index);
            return item_id.notNull() ? LLInventoryModel.gInventory.getItem(item_id) : null;
        }

        /// <summary>LLAgentWearables::getWearableIdxFromItem.</summary>
        public int getWearableIdxFromItem(LLViewerInventoryItem item)
        {
            if (item == null) return -1;
            if (!item.isWearableType()) return -1;

            var type = (LLWearableType.EType)item.getWearableType();
            int wearable_count = getWearableCount(type);
            if (0 == wearable_count) return -1;

            // Match by linked inventory item id so the correct copy is found when several worn wearables of this type
            // share the same asset.
            LLUUID item_id = LLInventoryModel.gInventory.getLinkedItemID(item.getUUID());
            for (int i = 0; i < wearable_count; ++i)
            {
                LLViewerWearable wearable = getViewerWearable(type, i);
                if (wearable == null) continue;
                if (wearable.getItemID() == item_id) return i;
            }

            // Fall back to asset id for items whose inventory id can't be resolved.
            LLUUID asset_id = item.getAssetUUID();
            for (int i = 0; i < wearable_count; ++i)
            {
                LLViewerWearable wearable = getViewerWearable(type, i);
                if (wearable == null) continue;
                if (wearable.getAssetID() == asset_id) return i;
            }
            return -1;
        }

        /// <summary>LLAgentWearables::getWearableFromItemID.</summary>
        public LLViewerWearable getWearableFromItemID(LLUUID item_id)
        {
            LLUUID base_item_id = LLInventoryModel.gInventory.getLinkedItemID(item_id);
            for (int i = 0; i < (int)LLWearableType.EType.WT_COUNT; i++)
            {
                for (int j = 0; j < getWearableCount(i); j++)
                {
                    LLViewerWearable curr_wearable = getViewerWearable((LLWearableType.EType)i, j);
                    if (curr_wearable != null && curr_wearable.getItemID() == base_item_id)
                    {
                        return curr_wearable;
                    }
                }
            }
            return null;
        }

        /// <summary>LLAgentWearables::getWearableFromAssetID.</summary>
        public LLViewerWearable getWearableFromAssetID(LLUUID asset_id)
        {
            for (int i = 0; i < (int)LLWearableType.EType.WT_COUNT; i++)
            {
                for (int j = 0; j < getWearableCount(i); j++)
                {
                    LLViewerWearable curr_wearable = getViewerWearable((LLWearableType.EType)i, j);
                    if (curr_wearable != null && curr_wearable.getAssetID() == asset_id)
                    {
                        return curr_wearable;
                    }
                }
            }
            return null;
        }

        /// <summary>LLAgentWearables::selfHasWearable.</summary>
        public static bool selfHasWearable(LLWearableType.EType type) => gAgentWearables.getWearableCount(type) > 0;

        /// <summary>LLAgentWearables::getWearableItemID.</summary>
        public LLUUID getWearableItemID(LLWearableType.EType type, int index)
        {
            LLViewerWearable wearable = getViewerWearable(type, index);
            return wearable?.getItemID() ?? LLUUID.Null;
        }

        /// <summary>LLAgentWearables::getWearableItemIDs (RLVa).</summary>
        public void getWearableItemIDs(List<LLUUID> idItems)
        {
            for (int t = 0; t < (int)LLWearableType.EType.WT_COUNT; t++)
            {
                getWearableItemIDs((LLWearableType.EType)t, idItems);
            }
        }

        public void getWearableItemIDs(LLWearableType.EType eType, List<LLUUID> idItems)
        {
            for (int i = 0; i < getWearableCount(eType); i++)
            {
                LLViewerWearable pWearable = getViewerWearable(eType, i);
                if (pWearable != null)
                {
                    idItems.Add(pWearable.getItemID());
                }
            }
        }

        /// <summary>LLAgentWearables::getWearableAssetID.</summary>
        public LLUUID getWearableAssetID(LLWearableType.EType type, int index)
        {
            LLViewerWearable wearable = getViewerWearable(type, index);
            return wearable?.getAssetID() ?? LLUUID.Null;
        }

        /// <summary>LLAgentWearables::isWearingItem.</summary>
        public bool isWearingItem(LLUUID item_id) => getWearableFromItemID(item_id) != null;

        /// <summary>LLAgentWearables::canMoveWearable.</summary>
        public bool canMoveWearable(LLUUID item_id, bool closer_to_body)
        {
            LLWearable wearable = getWearableFromItemID(item_id);
            if (wearable == null) return false;

            LLWearableType.EType wtype = wearable.getType();
            LLWearable marginal_wearable = closer_to_body ? getBottomWearable(wtype) : getTopWearable(wtype);
            if (marginal_wearable == null) return false;

            return wearable != marginal_wearable;
        }

        public bool areWearablesLoaded() => mWearablesLoaded;
        public bool areInitalWearablesLoaded() => mInitialWearablesLoaded;
        public bool areInitialAttachmentsRequested() => mInitialAttachmentsRequested;
        public bool changeInProgress() => mCOFChangeInProgress;
        public bool isCOFChangeInProgress() => mCOFChangeInProgress;
        public float getCOFChangeTime() => mCOFChangeTimer.getElapsedTimeF32();
        public bool itemUpdatePending(LLUUID item_id) => mItemsAwaitingWearableUpdate.Contains(item_id);
        public int itemUpdatePendingCount() => mItemsAwaitingWearableUpdate.Count;

        /// <summary>LLAgentWearables::canWearableBeRemoved.</summary>
        public bool canWearableBeRemoved(LLViewerWearable wearable)
        {
            if (wearable == null) return false;

            LLWearableType.EType type = wearable.getType();
            // Make sure the user always has at least one shape, skin, eyes, and hair type currently worn.
            return !(((type == LLWearableType.EType.WT_SHAPE) || (type == LLWearableType.EType.WT_SKIN) ||
                      (type == LLWearableType.EType.WT_HAIR) || (type == LLWearableType.EType.WT_EYES))
                     && (getWearableCount(type) <= 1));
        }

        // ---- the passive store ------------------------------------------------------------------------------------

        private JsonValue wornList()
        {
            JsonValue list = JsonValue.Array();
            for (int t = 0; t < (int)LLWearableType.EType.WT_COUNT; t++)
            {
                for (int i = 0; i < getWearableCount(t); i++)
                {
                    LLViewerWearable w = getViewerWearable((LLWearableType.EType)t, i);
                    if (w == null) continue;
                    list.Add(JsonValue.Object().Set("type", t).Set("index", i).Set("item_id", w.getItemID())
                                               .Set("asset_id", w.getAssetID()).Set("name", w.getName())
                                               .Set("asset_type", (int)LLWearableType.getAssetType((LLWearableType.EType)t)));
                }
            }
            return list;
        }

        // set_worn: the C# list (after any new wearable's store reported its asset id, so the library can load it)
        private void sendSetWorn(string mode, Action<JsonValue> fill)
        {
            long serial = ++mSetWornSerial;
            LLWearableList.instance().afterPendingStores(() =>
            {
                JsonValue op = OutfitNative.NewOp("set_worn").Set("serial", (double)serial).Set("mode", mode)
                                           .Set("wearables", wornList());
                fill?.Invoke(op);
                OutfitNative.Op(op);
            });
            LLAppearanceService.NotifyWearablesChanged();
            OutfitService.RaiseWornChanged();
        }

        // ---- decisions ---------------------------------------------------------------------------------------------

        /// <summary>LLAgentWearables::removeWearable.</summary>
        public void removeWearable(LLWearableType.EType type, bool do_remove_all, int index)
        {
            if (getWearableCount(type) == 0)
            {
                // no wearables to remove
                return;
            }

            if (do_remove_all)
            {
                removeWearableFinal(type, do_remove_all, index);
            }
            else
            {
                LLViewerWearable old_wearable = getViewerWearable(type, index);
                if (old_wearable != null)
                {
                    if (LLAppearanceService.Self != null && old_wearable.isDirty(LLAppearanceService.Self))
                    {
                        // Bring up view-modal dialog: Save changes? Yes, No, Cancel
                        OutfitService.Notify("WearableSave", response => onRemoveWearableDialog(response, type, index));
                        return;
                    }
                    removeWearableFinal(type, do_remove_all, index);
                }
            }
        }

        // LLAgentWearables::onRemoveWearableDialog: 0 Save, 1 Don't Save, 2 Cancel
        private void onRemoveWearableDialog(int option, LLWearableType.EType type, int index)
        {
            switch (option)
            {
                case 0: // "Save"
                    LLAppearanceService.saveWearable(type, index);
                    removeWearableFinal(type, false, index);
                    break;
                case 1: // "Don't Save"
                    removeWearableFinal(type, false, index);
                    break;
                default: // "Cancel"
                    break;
            }
        }

        // Called by removeWearable() and onRemoveWearableDialog() to actually do the removal.
        private void removeWearableFinal(LLWearableType.EType type, bool do_remove_all, int index)
        {
            removeWearableData(type, do_remove_all, index);
            // the avatar part (removeFromAvatar, queryWearableCache, updateServer) is the passive store's
            sendSetWorn("remove", op => op.Set("type", (int)type).Set("do_remove_all", do_remove_all).Set("index", index));
            LLInventoryModel.gInventory.notifyObservers();
        }

        // removeWearableFinal's data part (eraseWearable + the C# preview's removeFromAvatar)
        private void removeWearableData(LLWearableType.EType type, bool do_remove_all, int index)
        {
            if (do_remove_all)
            {
                int max_entry = getWearableCount(type) - 1;
                for (int i = max_entry; i >= 0; i--)
                {
                    LLViewerWearable old_wearable = getViewerWearable(type, i);
                    if (old_wearable != null)
                    {
                        eraseWearable(old_wearable);
                        LLViewerWearable.removeFromAvatar(LLAppearanceService.Self, type, true);
                    }
                }
            }
            else
            {
                LLViewerWearable old_wearable = getViewerWearable(type, index);
                if (old_wearable != null)
                {
                    eraseWearable(old_wearable);
                    LLViewerWearable.removeFromAvatar(LLAppearanceService.Self, type, true);
                }
            }
        }

        /// <summary>LLAgentWearables::setWearableOutfit. Assumes existing wearables are not dirty.</summary>
        public void setWearableOutfit(List<LLViewerInventoryItem> items, List<LLViewerWearable> wearables)
        {
            int count = wearables.Count;

            // Check for whether outfit already matches the one requested
            int matched = 0, mismatched = 0;
            int arr_size = (int)LLWearableType.EType.WT_COUNT;
            var type_counts = new int[arr_size];
            bool update_inventory = false;
            for (int i = 0; i < count; i++)
            {
                LLViewerWearable new_wearable = wearables[i];
                LLViewerInventoryItem new_item = items[i];

                LLWearableType.EType type = new_wearable.getType();
                // <FS:Beq> BOM fallback legacy opensim
                if (!OutfitAgentState.isInSecondLife && !OutfitAgentState.bakesOnMeshEnabled)
                {
                    if (type == LLWearableType.EType.WT_UNIVERSAL)
                    {
                        mismatched++;
                        continue;
                    }
                }
                // </FS:Beq>
                if (type < 0 || (int)type >= arr_size)
                {
                    OutfitService.LogWarning("invalid type " + type);
                    mismatched++;
                    continue;
                }
                int index = type_counts[(int)type];
                type_counts[(int)type]++;

                LLViewerWearable curr_wearable = getWearable(type, index) as LLViewerWearable;
                if (new_wearable == null || curr_wearable == null ||
                    new_wearable.getAssetID() != curr_wearable.getAssetID())
                {
                    mismatched++;
                    continue;
                }

                // Update only inventory in this case - ordering of wearables with the same asset id has no effect.
                // Updating wearables in this case causes the two-alphas error in MAINT-4158.
                if (curr_wearable.getName() != new_item.getName() ||
                    curr_wearable.getItemID() != new_item.getUUID())
                {
                    update_inventory = true;
                    continue;
                }
                // If we got here, everything matches.
                matched++;
            }
            for (int j = 0; j < arr_size; j++)
            {
                if (getWearableCount(j) != type_counts[j])
                {
                    mismatched++;
                }
            }
            if (mismatched == 0 && !update_inventory)
            {
                notifyLoadingFinished();
                return;
            }

            // updating inventory

            // This loop should remove all clothing, but not any body parts
            for (int j = 0; j < arr_size; j++)
            {
                if (LLWearableType.getAssetType((LLWearableType.EType)j) == LLAssetTypeValues.AT_CLOTHING)
                {
                    // removeWearable(type, true, 0): the data part here, the avatar part in the store's "outfit"
                    if (getWearableCount(j) != 0) removeWearableData((LLWearableType.EType)j, true, 0);
                }
            }

            var updated_types = new List<int>();
            for (int i = 0; i < count; i++)
            {
                LLViewerWearable new_wearable = wearables[i];
                LLViewerInventoryItem new_item = items[i];

                if (new_wearable != null)
                {
                    LLWearableType.EType type = new_wearable.getType();

                    LLUUID old_wearable_id = new_wearable.getItemID();
                    new_wearable.setName(new_item.getName());
                    new_wearable.setItemID(new_item.getUUID());

                    if (LLWearableType.getAssetType(type) == LLAssetTypeValues.AT_BODYPART)
                    {
                        // exactly one wearable per body part
                        setWearable(type, 0, new_wearable);
                        if (old_wearable_id.notNull())
                        {
                            // we changed id before setting wearable, update old item manually to complete the swap.
                            LLInventoryModel.gInventory.addChangedMask(LLInventoryObserver.LABEL, old_wearable_id);
                        }
                    }
                    else
                    {
                        pushWearable(type, new_wearable);
                    }

                    // wearableUpdated(new_wearable, removed = false): the library's avatar + refreshName
                    updated_types.Add((int)type);
                }
            }

            LLInventoryModel.gInventory.notifyObservers();

            bool avatar_update = mismatched != 0;
            bool initial = false;
            if (avatar_update)
            {
                // Start rendering & update the server
                mWearablesLoaded = true;

                // [SL:KB] - Patch: Appearance-InitialWearablesLoadedCallback
                if (!mInitialWearablesLoaded)
                {
                    mInitialWearablesLoaded = true;
                    initial = true;
                }
            }

            // the passive store: the library's own setWearable / pushWearable / wearableUpdated, and when the assets
            // changed the avatar part (setCompositeUpdatesEnabled, invalidateAll unless missing parts,
            // writeWearablesToAvatar, updateVisualParams, queryWearableCache, updateServer)
            JsonValue types = JsonValue.Array();
            foreach (int t in updated_types) types.Add(JsonValue.Number(t));
            sendSetWorn("outfit", op => op.Set("avatar_update", avatar_update).Set("initial", initial).Set("updated_types", types));

            if (!avatar_update)
            {
                // inventory updated, wearable assets not changed, bailing out
                notifyLoadingFinished();
                return;
            }

            if (initial)
            {
                InitialWearablesLoaded?.Invoke();
            }
            notifyLoadingFinished();

            // Copy wearable params to avatar / update the avatar based on the copied params (the C# preview; the
            // library's avatar does its own in set_worn)
            LLAvatarAppearanceSelf self = LLAppearanceService.Self;
            if (self != null && self.HasWeights)
            {
                self.writeWearablesToAvatar();
                self.updateVisualParams();
            }
        }

        /// <summary>
        /// LLAgentWearables::findAttachmentsAddRemoveInfo: given a desired set of attachments, find what objects need
        /// to be removed, and what additional inventory items need to be added.
        /// </summary>
        public static void findAttachmentsAddRemoveInfo(List<LLViewerInventoryItem> obj_item_array,
                                                        List<AttachmentSnapshot.AttachedObject> objects_to_remove,
                                                        List<AttachmentSnapshot.AttachedObject> objects_to_retain,
                                                        List<LLViewerInventoryItem> items_to_add)
        {
            // Possible cases:
            // already wearing but not in request set -> take off.
            // already wearing and in request set -> leave alone.
            // not wearing and in request set -> put on.

            if (!OutfitAgentState.isAgentAvatarValid) return;

            var requested_item_ids = new HashSet<LLUUID>();
            var current_item_ids = new HashSet<LLUUID>();
            foreach (LLViewerInventoryItem item in obj_item_array)
            {
                requested_item_ids.Add(item.getLinkedUUID());
            }

            // Build up list of objects to be removed and items currently attached.
            foreach (AttachmentSnapshot.AttachedObject objectp in AttachmentSnapshot.Objects)
            {
                LLUUID object_item_id = objectp.ItemID;

                bool remove_attachment = true;
                if (requested_item_ids.Contains(object_item_id))
                {
                    // Object currently worn, was requested to keep it
                    // Flag as currently worn so we won't have to add it again.
                    remove_attachment = false;
                }
                else if (objectp.Temp)
                {
                    // Check if we should keep this temp attachment
                    remove_attachment = LLAppearanceMgr.instance().shouldRemoveTempAttachment(objectp.ObjectID);
                }

                if (remove_attachment)
                {
                    objects_to_remove.Add(objectp);
                }
                else
                {
                    current_item_ids.Add(object_item_id);
                    objects_to_retain.Add(objectp);
                }
            }

            foreach (LLViewerInventoryItem item in obj_item_array)
            {
                LLUUID linked_id = item.getLinkedUUID();
                if (!current_item_ids.Contains(linked_id))
                {
                    // Requested attachment is not worn yet.
                    items_to_add.Add(item);
                }
            }
        }

        /// <summary>LLAgentWearables::getTempAttachments.</summary>
        public static List<AttachmentSnapshot.AttachedObject> getTempAttachments()
        {
            var temp_attachs = new List<AttachmentSnapshot.AttachedObject>();
            if (OutfitAgentState.isAgentAvatarValid)
            {
                foreach (AttachmentSnapshot.AttachedObject o in AttachmentSnapshot.Objects)
                {
                    if (o.Temp) temp_attachs.Add(o);
                }
            }
            return temp_attachs;
        }

        /// <summary>LLAgentWearables::userRemoveMultipleAttachments (ObjectDetach is the library's: op detach).</summary>
        public static void userRemoveMultipleAttachments(List<AttachmentSnapshot.AttachedObject> objects_to_remove)
        {
            if (!OutfitAgentState.isAgentAvatarValid) return;

            // [RLVa:KB] - Checked: 2010-03-04 (RLVa-1.2.0)
            if (RlvOutfitLocks.isEnabled && RlvOutfitLocks.hasLockedAttachmentPoint(ERlvLockMask.RLV_LOCK_REMOVE))
            {
                for (int i = 0; i < objects_to_remove.Count;)
                {
                    AttachmentSnapshot.AttachedObject pAttachObj = objects_to_remove[i];
                    if (RlvOutfitLocks.isLockedAttachment(pAttachObj))
                    {
                        objects_to_remove.RemoveAt(i);

                        // Fall-back code: re-add the attachment if it got removed from COF somehow
                        bool fInCOF = LLAppearanceMgr.instance().isLinkedInCOF(pAttachObj.ItemID);
                        if (!fInCOF)
                        {
                            LLAppearanceMgr.instance().registerAttachment(pAttachObj.ItemID);
                        }
                    }
                    else
                    {
                        ++i;
                    }
                }
            }
            // [/RLVa:KB]

            if (objects_to_remove.Count == 0)
                return;

            // ObjectDetach and LLAttachmentsMgr::onDetachRequested are the library's (op detach)
            var ids = new List<LLUUID>();
            foreach (AttachmentSnapshot.AttachedObject objectp in objects_to_remove) ids.Add(objectp.ItemID);
            OutfitNative.Op(OutfitNative.NewOp("detach").Set("item_ids", OutfitNative.Ids(ids)));
        }

        /// <summary>LLAgentWearables::userAttachMultipleAttachments.</summary>
        public static void userAttachMultipleAttachments(List<LLViewerInventoryItem> obj_item_array)
        {
            // LLAttachmentsMgr::addAttachmentRequest(item->getLinkedUUID(), 0, true) each: the library's (attach_items)
            var ids = new List<LLUUID>();
            foreach (LLViewerInventoryItem item in obj_item_array) ids.Add(item.getLinkedUUID());
            if (ids.Count > 0) OutfitNative.Op(OutfitNative.NewOp("attach_items").Set("item_ids", OutfitNative.Ids(ids)));

            // [RLVa:KB] - Checked: 2011-05-22 (RLVa-1.3.1)
            mInitialAttachmentsRequested = true;
            OutfitService.PublishAppearanceState();
        }

        /// <summary>LLAgentWearables::moveWearable.</summary>
        public bool moveWearable(LLViewerInventoryItem item, bool closer_to_body)
        {
            if (item == null) return false;
            if (!item.isWearableType()) return false;

            var type = (LLWearableType.EType)item.getWearableType();
            int wearable_count = getWearableCount(type);
            if (wearable_count < 2) return false;

            LLUUID asset_id = item.getAssetUUID();

            // nowhere to move if the wearable is already on any boundary (closest to the body/furthest from the body)
            if (closer_to_body)
            {
                if (getBottomWearable(type) is LLViewerWearable bottom_wearable && bottom_wearable.getAssetID() == asset_id)
                {
                    return false;
                }
            }
            else // !closer_to_body
            {
                if (getTopWearable(type) is LLViewerWearable top_wearable && top_wearable.getAssetID() == asset_id)
                {
                    return false;
                }
            }

            for (int i = 0; i < wearable_count; ++i)
            {
                LLViewerWearable wearable = getViewerWearable(type, i);
                if (wearable == null) continue;
                if (wearable.getAssetID() != asset_id) continue;

                // swapping wearables
                int swap_i = closer_to_body ? i - 1 : i + 1;
                bool swapped = swapWearables(type, i, swap_i);
                if (swapped) sendSetWorn("data", op => op.Set("updated_types", JsonValue.Array()));
                return swapped;
            }

            return false;
        }

        /// <summary>LLAgentWearables::moveWearableToIndex.</summary>
        public bool moveWearableToIndex(LLViewerInventoryItem item, int new_index)
        {
            if (item == null) return false;
            if (!item.isWearableType()) return false;

            var type = (LLWearableType.EType)item.getWearableType();
            int wearable_count = getWearableCount(type);
            if (wearable_count < 2) return false;

            if (new_index >= wearable_count) new_index = wearable_count - 1;

            int cur = getWearableIdxFromItem(item);
            if (cur < 0) return false;
            if (cur == new_index) return true; // already in place

            // step the wearable to its new slot one swap at a time
            int pos = cur;
            bool ok = true;
            while (ok && pos < new_index)
            {
                ok = swapWearables(type, pos, pos + 1);
                if (ok) ++pos;
            }
            while (ok && pos > new_index)
            {
                ok = swapWearables(type, pos, pos - 1);
                if (ok) --pos;
            }
            if (pos != cur)
            {
                sendSetWorn("data", op => op.Set("updated_types", JsonValue.Array()));
            }
            return ok;
        }

        /// <summary>LLAppearanceMgr::persistWearableOrder's gAgentAvatarp->wearableUpdated(type, false).</summary>
        internal void wearableTypeUpdated(LLWearableType.EType type)
        {
            sendSetWorn("data", op => op.Set("updated_types", JsonValue.Array().Add(JsonValue.Number((int)type))));
        }

        // ---- create / edit -----------------------------------------------------------------------------------------

        // set_default_permissions: the item's next owner / everyone / group masks from the Wearables defaults
        private static void set_default_permissions(LLViewerInventoryItem item)
        {
            LLPermissionsMirror perm = item.getPermissions();
            uint next = OutfitAgentState.wearablesNextOwnerPerms;
            uint everyone = OutfitAgentState.wearablesEveryonePerms;
            uint group = OutfitAgentState.wearablesGroupPerms;
            if (perm.getMaskNextOwner() != next || perm.getMaskEveryone() != everyone || perm.getMaskGroup() != group)
            {
                // item->setPermissions(perm); item->updateServer(false)
                LLViewerInventoryOps.update_inventory_item(item.getUUID(),
                    JsonValue.Object().Set("permissions", JsonValue.Object().Set("next_owner_mask", next)
                                                                             .Set("everyone_mask", everyone)
                                                                             .Set("group_mask", group)), null);
            }
        }

        // Callback to wear and start editing an item that has just been created.
        private static void wear_and_edit_cb(LLUUID inv_item)
        {
            if (inv_item.isNull()) return;

            LLViewerInventoryItem item = LLInventoryModel.gInventory.getItem(inv_item);
            if (item == null) return;

            set_default_permissions(item);

            // item was just created, update even if permissions did not changed
            LLInventoryModel.gInventory.addChangedMask(LLInventoryObserver.INTERNAL, inv_item);
            LLInventoryModel.gInventory.notifyObservers();

            // Request editing the item after it gets worn.
            gAgentWearables.requestEditingWearable(inv_item);

            // Wear it.
            LLAppearanceMgr.instance().wearItemOnAvatar(inv_item, true);
        }

        private static void wear_cb(LLUUID inv_item)
        {
            if (!inv_item.isNull())
            {
                LLViewerInventoryItem item = LLInventoryModel.gInventory.getItem(inv_item);
                if (item != null)
                {
                    set_default_permissions(item);
                    LLInventoryModel.gInventory.addChangedMask(LLInventoryObserver.INTERNAL, inv_item);
                    LLInventoryModel.gInventory.notifyObservers();
                }
            }
        }

        /// <summary>LLAgentWearables::createWearable (New Clothes / New Body Parts).</summary>
        public static bool createWearable(LLWearableType.EType type, bool wear = false, LLUUID parent_id = default,
                                          Action<LLUUID> created_cb = null)
        {
            if (type == LLWearableType.EType.WT_INVALID || (int)type == LLViewerInventoryItem.WT_NONE) return false;

            if (type == LLWearableType.EType.WT_UNIVERSAL && !OutfitAgentState.bakesOnMeshEnabled)
            {
                OutfitService.LogWarning("Can't create WT_UNIVERSAL type");
                return false;
            }

            LLViewerWearable wearable = LLWearableList.instance().createNewWearable(type);
            if (wearable == null)
            {
                // CF: the parameter table has not arrived yet (requested; the panels only offer this after it did)
                OutfitService.LogWarning("createWearable: the wearable parameter table is not loaded yet");
                return false;
            }
            var asset_type = (LLAssetType.EType)wearable.getAssetType();
            var cb = wear ? new LLBoostFuncInventoryCallback(wear_and_edit_cb) : new LLBoostFuncInventoryCallback(wear_cb);
            if (created_cb != null)
            {
                cb.addOnFireFunc(created_cb);
            }

            LLUUID folder_id;
            if (parent_id.notNull())
            {
                folder_id = parent_id;
            }
            else
            {
                // LLFolderType::assetTypeToFolderType (AT_CLOTHING / AT_BODYPART share their folder types' values)
                var folder_type = (LLFolderType.EType)(int)asset_type;
                folder_id = LLInventoryModel.gInventory.findCategoryUUIDForType(folder_type);
            }

            LLViewerInventoryOps.create_inventory_wearable(folder_id, wearable.getTransactionID(), wearable.getName(),
                wearable.getDescription(), asset_type, (int)wearable.getType(), OutfitAgentState.wearablesNextOwnerPerms, cb);
            return true;
        }

        /// <summary>LLAgentWearables::editWearable: true when the editor may open (the panel opens it).</summary>
        public static bool editWearable(LLUUID item_id)
        {
            LLViewerInventoryItem item = LLInventoryModel.gInventory.getLinkedItem(item_id);
            if (item == null)
            {
                OutfitService.LogWarning("Failed to get linked item");
                return false;
            }

            if (!item.isFinished())
            {
                OutfitService.LogWarning("Tried to edit wearable that isn't loaded");
                // Restart fetch or put item to the front
                LLViewerInventoryOps.fetch_item(item.getUUID(), true, null);
                return false;
            }

            LLViewerWearable wearable = gAgentWearables.getWearableFromItemID(item_id);
            if (wearable == null)
            {
                OutfitService.LogWarning("Cannot get wearable");
                return false;
            }

            if (!gAgentWearables.isWearableModifiable(item.getUUID()))
            {
                OutfitService.LogWarning("Cannot modify wearable");
                return false;
            }

            int shape_count = gAgentWearables.getWearableCount(LLWearableType.EType.WT_SHAPE);
            int hair_count = gAgentWearables.getWearableCount(LLWearableType.EType.WT_HAIR);
            int eye_count = gAgentWearables.getWearableCount(LLWearableType.EType.WT_EYES);
            int skin_count = gAgentWearables.getWearableCount(LLWearableType.EType.WT_SKIN);
            if (shape_count == 0 || hair_count == 0 || eye_count == 0 || skin_count == 0)
            {
                // Don't let user edit wearables if avatar is cloud due to missing parts.
                OutfitService.LogWarning("Cannot modify wearable. Avatar is cloud and missing parts.");
                return false;
            }

            // LLSidepanelAppearance::editWearable(wearable, ...): the panel's
            OutfitService.RaiseEditWearable(wearable, LLWearableType.getDisableCameraSwitch(wearable.getType()));
            return true;
        }

        /// <summary>Request editing the item after it gets worn.</summary>
        public void requestEditingWearable(LLUUID item_id)
        {
            mItemToEdit = LLInventoryModel.gInventory.getLinkedItemID(item_id);
        }

        /// <summary>Start editing the item if previously requested.</summary>
        public void editWearableIfRequested(LLUUID item_id)
        {
            if (mItemToEdit.notNull() && mItemToEdit == LLInventoryModel.gInventory.getLinkedItemID(item_id))
            {
                editWearable(item_id);
                mItemToEdit = LLUUID.Null;
            }
        }

        public void notifyLoadingStarted()
        {
            mCOFChangeInProgress = true;
            mCOFChangeTimer.reset();
            LoadingStarted?.Invoke();
        }

        public void notifyLoadingFinished()
        {
            mCOFChangeInProgress = false;
            Loaded?.Invoke();
        }

        // ---- OpenSim legacy: AgentWearablesUpdate ------------------------------------------------------------------

        /// <summary>
        /// LLAgentWearables::processAgentInitialWearablesUpdate, from the library's "agent_wearables_update" event
        /// (the message's AgentID and WearableData blocks; the library keeps gAgentQueryManager.mUpdateSerialNum and
        /// already ran LLViewerWearable::removeFromAvatar for null-asset types on its avatar).
        /// </summary>
        internal void processAgentInitialWearablesUpdate(JsonValue ev)
        {
            processAgentInitialWearablesUpdate(ev, ev.Has("is_self") ? ev["is_self"].AsBool() : true);
        }

        private void processAgentInitialWearablesUpdate(JsonValue ev, bool is_self)
        {
            // We should only receive this message a single time.
            if (mInitialWearablesUpdateReceived)
                return;

            // notify subscribers that wearables started loading. See EXT-7777
            notifyLoadingStarted();

            mInitialWearablesUpdateReceived = true;

            if (!OutfitAgentState.isAgentAvatarValid || !is_self)
                return;

            const int NUM_BODY_PARTS = 4;
            JsonValue blocks = ev["wearables"];
            if (blocks.Count < NUM_BODY_PARTS)
            {
                // Transitional state. Avatars should always have at least their body parts (hair, eyes, shape and skin).
                return;
            }

            // Get the UUID of the current outfit folder (will be created if it doesn't exist)
            LLUUID current_outfit_id = LLInventoryModel.gInventory.findCategoryUUIDForType(LLFolderType.EType.FT_CURRENT_OUTFIT);
            var outfit = new LLInitialWearablesFetch(current_outfit_id);

            mItemsAwaitingWearableUpdate.Clear();
            foreach (JsonValue b in blocks.Items)
            {
                int type_u8 = b["type"].AsInt();
                if (type_u8 >= (int)LLWearableType.EType.WT_COUNT)
                {
                    continue;
                }
                var type = (LLWearableType.EType)type_u8;
                LLUUID item_id = b["item_id"].AsUUID();
                LLUUID asset_id = b["asset_id"].AsUUID();
                if (asset_id.isNull())
                {
                    LLViewerWearable.removeFromAvatar(LLAppearanceService.Self, type, false);
                }
                else
                {
                    if (LLWearableType.getAssetType(type) == LLAssetTypeValues.AT_NONE)
                    {
                        continue;
                    }
                    outfit.add(new LLInitialWearablesFetch.InitialWearableData(type, item_id, asset_id));
                }
            }

            // Get the complete information on the items in the inventory and set up an observer that will trigger
            // when the complete information is fetched.
            outfit.startFetch();
            if (outfit.isFinished())
            {
                outfit.done();
            }
            else
            {
                LLInventoryModel.gInventory.addObserver(outfit);
            }
        }
    }
}
