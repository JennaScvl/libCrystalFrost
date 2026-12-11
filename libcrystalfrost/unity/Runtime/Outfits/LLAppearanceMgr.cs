// Part of libcrystalfrost (LGPL 2.1). llappearancemgr.cpp, ported to C#: LLAppearanceMgr, the COF / outfit logic,
// run on Unity's main thread against the C# inventory mirror. What stays native (cf_outfit_bridge, API 72):
// LLAttachmentsMgr (ops attach / attach_items / detach / update_attachments), the server appearance coroutine (op
// server_appearance_update), LLGestureMgr (activate_gestures / deactivate_gestures), and the passive wearable store
// (set_worn, sent by LLAgentWearables).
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
    /// <summary>llinventoryfunctions LLFindWearablesEx.</summary>
    public sealed class LLFindWearablesEx : LLInventoryCollectFunctor
    {
        private readonly bool mIsWorn;
        private readonly bool mIncludeBodyParts;
        public LLFindWearablesEx(bool is_worn, bool include_body_parts) { mIsWorn = is_worn; mIncludeBodyParts = include_body_parts; }

        public override bool Invoke(LLViewerInventoryCategory cat, LLViewerInventoryItem vitem)
        {
            if (vitem == null) return false;
            // Skip non-wearables.
            if (!vitem.isWearableType() && vitem.getType() != LLAssetType.EType.AT_OBJECT && vitem.getType() != LLAssetType.EType.AT_GESTURE)
                return false;
            // Skip body parts if requested.
            if (!mIncludeBodyParts && vitem.getType() == LLAssetType.EType.AT_BODYPART) return false;
            // Skip broken links.
            if (vitem.getIsBrokenLink()) return false;
            return LLAppearanceMgr.get_is_item_worn(vitem.getUUID()) == mIsWorn;
        }
    }

    /// <summary>llappearancemgr.cpp LLFindBrokenLinks (a broken link in the COF).</summary>
    public sealed class LLFindBrokenLinks : LLInventoryCollectFunctor
    {
        public override bool Invoke(LLViewerInventoryCategory cat, LLViewerInventoryItem item) =>
            item != null && item.getIsBrokenLink();
    }

    /// <summary>llappearancemgr.cpp WearablesOrderComparator.</summary>
    public sealed class WearablesOrderComparator : IComparer<LLViewerInventoryItem>
    {
        private readonly int mControlSize;
        public WearablesOrderComparator(LLWearableType.EType type)
        {
            mControlSize = LLAppearanceMgr.build_order_string(type, 0).Length;
        }

        private bool less(LLViewerInventoryItem item1, LLViewerInventoryItem item2)
        {
            string desc1 = item1.getActualDescription() ?? string.Empty;
            string desc2 = item2.getActualDescription() ?? string.Empty;
            bool item1_valid = desc1.Length == mControlSize && desc1[0] == LLAppearanceMgr.ORDER_NUMBER_SEPARATOR;
            bool item2_valid = desc2.Length == mControlSize && desc2[0] == LLAppearanceMgr.ORDER_NUMBER_SEPARATOR;
            if (item1_valid && item2_valid) return string.CompareOrdinal(desc1, desc2) < 0;
            // we need to sink down invalid items: items with empty descriptions, items with "Broken link" descriptions,
            // items with ordering information but not for the associated wearables type
            if (!item1_valid && item2_valid) return false;
            if (item1_valid && !item2_valid) return true;
            return string.CompareOrdinal(item1.getName(), item2.getName()) < 0;
        }

        public int Compare(LLViewerInventoryItem a, LLViewerInventoryItem b)
        {
            if (ReferenceEquals(a, b)) return 0;
            if (less(a, b)) return -1;
            if (less(b, a)) return 1;
            return 0;
        }
    }

    public sealed class LLAppearanceMgr
    {
        private static readonly LLAppearanceMgr sInstance = new LLAppearanceMgr();
        public static LLAppearanceMgr instance() => sInstance;
        public static LLAppearanceMgr getInstance() => sInstance;

        public const char ORDER_NUMBER_SEPARATOR = '@';

        private bool mAttachmentInvLinkEnabled;
        private bool mOutfitIsDirty;
        private bool mIsInUpdateAppearanceFromCOF;
        private bool mOutfitLocked;
        private readonly LLTimer mUnlockOutfitTimer = new LLTimer();
        private bool mUnlockTimerRunning;
        private readonly HashSet<LLUUID> mDoomedTempAttachmentIDs = new HashSet<LLUUID>();

        /// <summary>The base outfit name changed (LLAppearanceMgr::updatePanelOutfitName).</summary>
        public event Action<string> PanelOutfitNameChanged;
        /// <summary>show_created_outfit: a new outfit folder (id, show_panel).</summary>
        public event Action<LLUUID, bool> OutfitCreated;

        internal void reset()
        {
            mAttachmentInvLinkEnabled = false;
            mOutfitIsDirty = false;
            mIsInUpdateAppearanceFromCOF = false;
            mOutfitLocked = false;
            mUnlockTimerRunning = false;
            mDoomedTempAttachmentIDs.Clear();
        }

        // ---- state -------------------------------------------------------------------------------------------------

        public LLUUID getCOF() => LLInventoryModel.gInventory.findCategoryUUIDForType(LLFolderType.EType.FT_CURRENT_OUTFIT);

        public int getCOFVersion()
        {
            LLViewerInventoryCategory cof = LLInventoryModel.gInventory.getCategory(getCOF());
            return cof != null ? cof.getVersion() : LLViewerInventoryCategory.VERSION_UNKNOWN;
        }

        public bool isOutfitDirty() => mOutfitIsDirty;
        public bool isOutfitLocked() => mOutfitLocked;
        public bool isInUpdateAppearanceFromCOF() => mIsInUpdateAppearanceFromCOF;
        public bool getAttachmentInvLinkEnable() => mAttachmentInvLinkEnabled;

        public void setOutfitDirty(bool isDirty)
        {
            mOutfitIsDirty = isDirty;
            OutfitService.PublishAppearanceState();
        }

        public void setOutfitLocked(bool locked)
        {
            if (mOutfitLocked == locked) return;
            mOutfitLocked = locked;
            if (locked)
            {
                mUnlockOutfitTimer.reset();
                mUnlockOutfitTimer.setTimerExpirySec(OutfitAgentState.getS32("OutfitOperationsTimeout", 180));
                mUnlockTimerRunning = true;
            }
            else
            {
                mUnlockTimerRunning = false;
            }
            LLOutfitObserver.instance().notifyOutfitLockChanged();
            OutfitService.PublishAppearanceState();
        }

        // LLOutfitUnLockTimer::tick
        internal void onIdle()
        {
            if (mUnlockTimerRunning && mUnlockOutfitTimer.hasExpired())
            {
                setOutfitLocked(false);
            }
        }

        public void setAttachmentInvLinkEnable(bool val)
        {
            mAttachmentInvLinkEnabled = val;
            OutfitService.PublishAppearanceState();
        }

        public bool getIsInCOF(LLUUID obj_id)
        {
            LLUUID cof = getCOF();
            if (obj_id == cof) return true;
            LLInventoryObject obj = LLInventoryModel.gInventory.getObject(obj_id);
            return obj != null && obj.getParentUUID() == cof;
        }

        public bool getIsProtectedCOFItem(LLUUID obj_id)
        {
            if (!getIsInCOF(obj_id)) return false;
            // If a non-link somehow ended up in COF, allow deletion.
            LLViewerInventoryItem item = LLInventoryModel.gInventory.getItem(obj_id);
            if (item != null && !item.getIsLinkType()) return false;
            // For now, don't allow direct deletion from the COF. Instead, force users to choose "Detach" or "Take Off".
            return true;
        }

        public bool isLinkedInCOF(LLUUID obj_id)
        {
            LLUUID target_id = LLInventoryModel.gInventory.getLinkedItemID(obj_id);
            var cats = new List<LLViewerInventoryCategory>();
            var items = new List<LLViewerInventoryItem>();
            LLInventoryModel.gInventory.getDirectDescendentsOf(getCOF(), cats, items, new LLLinkedItemIDMatches(target_id));
            return items.Count > 0;
        }

        public bool isLinkInCOF(LLUUID obj_id) => isLinkedInCOF(obj_id);

        /// <summary>llinventoryfunctions get_is_item_worn.</summary>
        public static bool get_is_item_worn(LLUUID id)
        {
            LLViewerInventoryItem item = LLInventoryModel.gInventory.getItem(id);
            if (item == null) return false;
            if (item.getIsLinkType() && LLInventoryModel.gInventory.getItem(item.getLinkedUUID()) == null) return false;

            switch (item.getType())
            {
                case LLAssetType.EType.AT_OBJECT:
                    if (OutfitAgentState.isAgentAvatarValid && AttachmentSnapshot.isWearingAttachment(item.getLinkedUUID())) return true;
                    break;
                case LLAssetType.EType.AT_BODYPART:
                case LLAssetType.EType.AT_CLOTHING:
                    if (LLAgentWearables.gAgentWearables.isWearingItem(item.getLinkedUUID())) return true;
                    break;
                case LLAssetType.EType.AT_GESTURE:
                    if (OutfitAgentState.isGestureActive(item.getLinkedUUID())) return true;
                    break;
            }
            return false;
        }

        public LLViewerInventoryItem getBaseOutfitLink()
        {
            LLInventoryModel.gInventory.getDirectDescendentsOf(getCOF(), out _, out List<LLViewerInventoryItem> items);
            if (items == null) return null;
            foreach (LLViewerInventoryItem item in items)
            {
                if (item != null && item.getActualType() == LLAssetType.EType.AT_LINK_FOLDER)
                {
                    LLViewerInventoryCategory cat = item.getLinkedCategory();
                    if (cat != null && cat.getPreferredType() == LLFolderType.EType.FT_OUTFIT) return item;
                }
            }
            return null;
        }

        public LLUUID getBaseOutfitUUID()
        {
            LLViewerInventoryItem link = getBaseOutfitLink();
            LLViewerInventoryCategory cat = link?.getLinkedCategory();
            return cat?.getUUID() ?? LLUUID.Null;
        }

        public bool getBaseOutfitName(out string name)
        {
            LLViewerInventoryItem link = getBaseOutfitLink();
            LLViewerInventoryCategory cat = link?.getLinkedCategory();
            name = cat?.getName() ?? string.Empty;
            return cat != null;
        }

        public void updatePanelOutfitName(string name) => PanelOutfitNameChanged?.Invoke(name);

        // ---- helpers -----------------------------------------------------------------------------------------------

        public static string build_order_string(LLWearableType.EType type, int i) =>
            ORDER_NUMBER_SEPARATOR + ((int)type * 100 + i).ToString();

        public static void getDescendentsOfAssetType(LLUUID category, List<LLViewerInventoryItem> items, LLAssetType.EType type)
        {
            var cats = new List<LLViewerInventoryCategory>();
            LLInventoryModel.gInventory.collectDescendentsIf(category, cats, items, false, new LLIsType(type));
        }

        public static void getUserDescendents(LLUUID category, List<LLViewerInventoryItem> wear_items,
                                              List<LLViewerInventoryItem> obj_items, List<LLViewerInventoryItem> gest_items)
        {
            getDescendentsOfAssetType(category, wear_items, LLAssetType.EType.AT_BODYPART);
            getDescendentsOfAssetType(category, wear_items, LLAssetType.EType.AT_CLOTHING);
            getDescendentsOfAssetType(category, obj_items, LLAssetType.EType.AT_OBJECT);
            getDescendentsOfAssetType(category, gest_items, LLAssetType.EType.AT_GESTURE);
        }

        private static List<LLViewerInventoryItem>[] divvyWearablesByType(List<LLViewerInventoryItem> items)
        {
            var by_type = new List<LLViewerInventoryItem>[(int)LLWearableType.EType.WT_COUNT];
            for (int i = 0; i < by_type.Length; i++) by_type[i] = new List<LLViewerInventoryItem>();
            foreach (LLViewerInventoryItem item in items)
            {
                int type = item.getWearableType();
                if (type < 0 || type >= by_type.Length)
                {
                    OutfitService.LogWarning("Invalid wearable type. Inventory type does not match wearable flag bitfield.");
                    continue;
                }
                by_type[type].Add(item);
            }
            return by_type;
        }

        // removeDuplicateItems: keeps the last of each linked item, in order
        public static void removeDuplicateItems(List<LLViewerInventoryItem> items)
        {
            var seen = new HashSet<LLUUID>();
            var tmp = new LinkedList<LLViewerInventoryItem>();
            for (int i = items.Count - 1; i >= 0; i--)
            {
                LLUUID id = items[i].getLinkedUUID();
                if (!seen.Add(id)) continue;
                tmp.AddFirst(items[i]);
            }
            items.Clear();
            items.AddRange(tmp);
        }

        public static void filterWearableItems(List<LLViewerInventoryItem> items, int max_per_type, int max_total)
        {
            // Restrict by max total items first.
            if (max_total > 0 && items.Count > max_total)
            {
                items.RemoveRange(max_total, items.Count - max_total);
            }

            if (max_per_type > 0)
            {
                // Divvy items into arrays by wearable type.
                List<LLViewerInventoryItem>[] by_type = divvyWearablesByType(items);

                // rebuild items list, retaining the last max_per_type of each array
                items.Clear();
                for (int i = 0; i < by_type.Length; i++)
                {
                    int size = by_type[i].Count;
                    if (size <= 0) continue;
                    int start_index = Math.Max(0, size - max_per_type);
                    for (int j = start_index; j < size; j++) items.Add(by_type[i][j]);
                }
            }
        }

        private static void findAllExcessOrDuplicateItems(LLUUID cat_id, LLAssetType.EType type, int max_per_type, int max_total,
                                                          List<LLViewerInventoryItem> items_to_kill)
        {
            var items = new List<LLViewerInventoryItem>();
            getDescendentsOfAssetType(cat_id, items, type);
            var curr_items = new List<LLViewerInventoryItem>(items);
            removeDuplicateItems(items);
            if (max_per_type > 0 || max_total > 0)
            {
                filterWearableItems(items, max_per_type, max_total);
            }
            var kept = new HashSet<LLViewerInventoryItem>(items);
            foreach (LLViewerInventoryItem item in curr_items)
            {
                if (!kept.Contains(item)) items_to_kill.Add(item);
            }
        }

        private static List<LLViewerInventoryItem> collectCOFLinksTo(LLUUID item_id)
        {
            var cats = new List<LLViewerInventoryCategory>();
            var items = new List<LLViewerInventoryItem>();
            LLInventoryModel.gInventory.collectDescendents(instance().getCOF(), cats, items, false);
            var result = new List<LLViewerInventoryItem>();
            foreach (LLViewerInventoryItem item in items)
            {
                if (item.getIsLinkType() && item.getLinkedUUID() == item_id) result.Add(item);
            }
            return result;
        }

        // ---- COF link edits ----------------------------------------------------------------------------------------

        public void addCOFItemLink(LLUUID item_id, LLInventoryCallback cb = null, string description = "")
        {
            LLViewerInventoryItem vitem = LLInventoryModel.gInventory.getItem(item_id);
            if (vitem == null)
            {
                OutfitService.LogWarning("Can't link to non-existent item " + item_id);
                return;
            }
            addCOFItemLink(vitem, cb, description);
        }

        public void addCOFItemLink(LLViewerInventoryItem vitem, LLInventoryCallback cb = null, string description = "")
        {
            using (new LLPtr(cb))
            {
                LLInventoryModel.gInventory.addChangedMask(LLInventoryObserver.LABEL, vitem.getLinkedUUID());

                // Check for duplicates.
                var cats = new List<LLViewerInventoryCategory>();
                var items = new List<LLViewerInventoryItem>();
                LLInventoryModel.gInventory.collectDescendents(getCOF(), cats, items, false);
                bool linked_already = false;
                foreach (LLViewerInventoryItem inv_item in items)
                {
                    // Are these links to the same object?
                    int wearable_type = inv_item.getWearableType();
                    bool is_body_part = wearable_type == (int)LLWearableType.EType.WT_SHAPE ||
                                        wearable_type == (int)LLWearableType.EType.WT_HAIR ||
                                        wearable_type == (int)LLWearableType.EType.WT_EYES ||
                                        wearable_type == (int)LLWearableType.EType.WT_SKIN;

                    if (inv_item.getLinkedUUID() == vitem.getLinkedUUID())
                    {
                        linked_already = true;
                    }
                    // Are these links to different items of the same body part type? If so, new item will replace old.
                    else if (vitem.isWearableType() && vitem.getWearableType() == wearable_type)
                    {
                        if (is_body_part && inv_item.getIsLinkType())
                        {
                            LLViewerInventoryOps.remove_inventory_item(inv_item.getUUID(), cb);
                        }
                        else if (!LLAgentWearables.gAgentWearables.canAddWearable((LLWearableType.EType)wearable_type))
                        {
                            // MULTI-WEARABLES: make this better. Now if we have the case where 2 layers of the same
                            // type are attempted, we remove the second one.
                            OutfitService.LogWarning("Unable to wear more than the maximum layers of this wearable type");
                        }
                    }
                }

                if (!linked_already)
                {
                    if (string.IsNullOrEmpty(description))
                    {
                        LLViewerInventoryOps.link_inventory_object(getCOF(), vitem.getLinkedUUID(), cb);
                    }
                    else
                    {
                        // copy_item->setDescription(description): the link, then its description
                        cb?.hold();
                        string desc = description;
                        var link_cb = new LLBoostFuncInventoryCallback(
                            new_id =>
                            {
                                if (new_id.notNull())
                                    LLViewerInventoryOps.update_inventory_item(new_id, JsonValue.Object().Set("desc", desc), cb);
                                else
                                    cb?.fire(new_id);
                            },
                            () => cb?.release());
                        LLViewerInventoryOps.link_inventory_object(getCOF(), vitem.getLinkedUUID(), link_cb);
                    }
                }
            }
        }

        public void removeCOFItemLinks(LLUUID item_id, LLInventoryCallback cb = null, bool immediate_delete = false)
        {
            using (new LLPtr(cb))
            {
                foreach (LLViewerInventoryItem item in collectCOFLinksTo(item_id))
                {
                    // [RLVa:KB] - Checked: 2013-02-12 (RLVa-1.4.8)
                    if (RlvOutfitLocks.isEnabled && !RlvOutfitLocks.rlvPredCanRemoveItem(item)) continue;
                    // [/RLVa:KB]
                    LLViewerInventoryOps.remove_inventory_item(item.getUUID(), cb);
                }
            }
        }

        public void removeCOFLinksOfType(LLWearableType.EType type, LLInventoryCallback cb = null)
        {
            using (new LLPtr(cb))
            {
                var cats = new List<LLViewerInventoryCategory>();
                var items = new List<LLViewerInventoryItem>();
                LLInventoryModel.gInventory.collectDescendentsIf(getCOF(), cats, items, false, new LLFindWearablesOfType((int)type));
                foreach (LLViewerInventoryItem item in items)
                {
                    if (item.getIsLinkType()) // we must operate on links only
                    {
                        // [RLVa:KB] - Checked: 2013-02-12 (RLVa-1.4.8)
                        if (RlvOutfitLocks.isEnabled && !RlvOutfitLocks.rlvPredCanRemoveItem(item)) continue;
                        // [/RLVa:KB]
                        LLViewerInventoryOps.remove_inventory_item(item.getUUID(), cb);
                    }
                }
            }
        }

        public void purgeBaseOutfitLink(LLUUID category, LLInventoryCallback cb = null)
        {
            using (new LLPtr(cb))
            {
                LLInventoryModel.gInventory.getDirectDescendentsOf(category, out _, out List<LLViewerInventoryItem> items);
                if (items == null) return;
                foreach (LLViewerInventoryItem item in items.ToArray())
                {
                    if (item.getActualType() != LLAssetType.EType.AT_LINK_FOLDER) continue;
                    LLViewerInventoryCategory catp = item.getLinkedCategory();
                    if (catp != null && catp.getPreferredType() == LLFolderType.EType.FT_OUTFIT)
                    {
                        LLViewerInventoryOps.remove_inventory_item(item.getUUID(), cb);
                    }
                }
            }
        }

        public void createBaseOutfitLink(LLUUID category, LLInventoryCallback link_waiter)
        {
            using (new LLPtr(link_waiter))
            {
                LLViewerInventoryCategory catp = LLInventoryModel.gInventory.getCategory(category);
                string new_outfit_name = string.Empty;

                purgeBaseOutfitLink(getCOF(), link_waiter);

                if (catp != null && catp.getPreferredType() == LLFolderType.EType.FT_OUTFIT)
                {
                    LLViewerInventoryOps.link_inventory_object(getCOF(), catp, link_waiter);
                    new_outfit_name = catp.getName();
                }

                updatePanelOutfitName(new_outfit_name);
            }
        }

        public void slamCategoryLinks(LLUUID src_id, LLUUID dst_id, bool include_folder_links, LLInventoryCallback cb)
        {
            using (new LLPtr(cb))
            {
                LLInventoryModel.gInventory.getDirectDescendentsOf(src_id, out List<LLViewerInventoryCategory> cats,
                                                                    out List<LLViewerInventoryItem> items);
                JsonValue contents = JsonValue.Array();
                if (items != null)
                {
                    foreach (LLViewerInventoryItem item in items)
                    {
                        switch (item.getActualType())
                        {
                            case LLAssetType.EType.AT_LINK:
                                contents.Add(JsonValue.Object().Set("name", item.getName())
                                    .Set("desc", item.getActualDescription() ?? string.Empty)
                                    .Set("linked_id", item.getLinkedUUID()).Set("type", (int)LLAssetType.EType.AT_LINK));
                                break;
                            case LLAssetType.EType.AT_LINK_FOLDER:
                            {
                                LLViewerInventoryCategory catp = item.getLinkedCategory();
                                if (catp != null && include_folder_links)
                                {
                                    contents.Add(JsonValue.Object().Set("name", item.getName())
                                        .Set("desc", item.getActualDescription() ?? string.Empty)
                                        .Set("linked_id", item.getLinkedUUID()).Set("type", (int)LLAssetType.EType.AT_LINK_FOLDER));
                                }
                                break;
                            }
                        }
                    }
                }
                LLViewerInventoryOps.slam_inventory_folder(dst_id, contents, cb);
            }
        }

        public void shallowCopyCategory(LLUUID src_id, LLUUID dst_id, LLInventoryCallback cb)
        {
            LLViewerInventoryCategory cat = LLInventoryModel.gInventory.getCategory(src_id);
            if (cat == null)
            {
                OutfitService.LogWarning("Asked to copy a non-existent category: " + src_id);
                using (new LLPtr(cb)) { }
                return;
            }
            LLUUID parent_id = dst_id.isNull() ? LLInventoryModel.gInventory.getRootFolderID() : dst_id;
            cb?.hold();
            LLInventoryModel.gInventory.createNewCategory(parent_id, LLFolderType.EType.FT_NONE, cat.getName(), new_id =>
            {
                instance().shallowCopyCategoryContents(src_id, new_id, cb);
                cb?.release();
                LLInventoryModel.gInventory.notifyObservers();
            }, LLUUID.Null);
        }

        public void shallowCopyCategoryContents(LLUUID src_id, LLUUID dst_id, LLInventoryCallback cb)
        {
            using (new LLPtr(cb))
            {
                LLInventoryModel.gInventory.getDirectDescendentsOf(src_id, out _, out List<LLViewerInventoryItem> items);
                if (items == null) return;
                var link_array = new List<LLInventoryObject>();
                foreach (LLViewerInventoryItem item in items)
                {
                    switch (item.getActualType())
                    {
                        case LLAssetType.EType.AT_LINK:
                            link_array.Add(item);
                            break;
                        case LLAssetType.EType.AT_LINK_FOLDER:
                        {
                            LLViewerInventoryCategory catp = item.getLinkedCategory();
                            // Skip copying outfit links.
                            if (catp != null && catp.getPreferredType() != LLFolderType.EType.FT_OUTFIT) link_array.Add(item);
                            break;
                        }
                        case LLAssetType.EType.AT_CLOTHING:
                        case LLAssetType.EType.AT_OBJECT:
                        case LLAssetType.EType.AT_BODYPART:
                        case LLAssetType.EType.AT_GESTURE:
                            LLViewerInventoryOps.copy_inventory_item(item.getPermissions().getOwner(), item.getUUID(), dst_id,
                                                                      item.getName(), cb);
                            break;
                        default:
                            // Ignore non-outfit asset types
                            break;
                    }
                }
                if (link_array.Count > 0)
                {
                    LLViewerInventoryOps.link_inventory_array(dst_id, link_array, cb);
                }
            }
        }

        // ---- ordering ----------------------------------------------------------------------------------------------

        private static void getWearableOrderingDescUpdates(List<LLViewerInventoryItem> wear_items, Dictionary<LLUUID, string> desc_map)
        {
            List<LLViewerInventoryItem>[] by_type = divvyWearablesByType(wear_items);
            for (int type = 0; type < by_type.Length; type++)
            {
                List<LLViewerInventoryItem> list = by_type[type];
                if (list.Count == 0) continue;
                list.Sort(new WearablesOrderComparator((LLWearableType.EType)type));
                for (int i = 0; i < list.Count; i++)
                {
                    LLViewerInventoryItem item = list[i];
                    string new_order_str = build_order_string((LLWearableType.EType)type, i);
                    if (new_order_str == item.getActualDescription()) continue;
                    desc_map[item.getUUID()] = new_order_str;
                }
            }
        }

        public bool validateClothingOrderingInfo(LLUUID cat_id = default)
        {
            // COF is processed if cat_id is not specified
            if (cat_id.isNull()) cat_id = getCOF();
            var wear_items = new List<LLViewerInventoryItem>();
            getDescendentsOfAssetType(cat_id, wear_items, LLAssetType.EType.AT_CLOTHING);
            var desc_map = new Dictionary<LLUUID, string>();
            getWearableOrderingDescUpdates(wear_items, desc_map);
            foreach (KeyValuePair<LLUUID, string> kv in desc_map)
            {
                LLViewerInventoryItem item = LLInventoryModel.gInventory.getItem(kv.Key);
                OutfitService.LogWarning("Order validation fails: " + kv.Key + " " + (item?.getName() ?? "") + " " + kv.Value);
            }
            return desc_map.Count == 0;
        }

        public void updateClothingOrderingInfo(LLUUID cat_id = default, LLInventoryCallback cb = null)
        {
            if (cat_id.isNull())
            {
                cat_id = getCOF();
                if (cb == null) cb = new LLUpdateAppearanceOnDestroy();
            }
            using (new LLPtr(cb))
            {
                // COF is processed if cat_id is not specified
                var wear_items = new List<LLViewerInventoryItem>();
                getDescendentsOfAssetType(cat_id, wear_items, LLAssetType.EType.AT_CLOTHING);

                var desc_map = new Dictionary<LLUUID, string>();
                getWearableOrderingDescUpdates(wear_items, desc_map);

                foreach (KeyValuePair<LLUUID, string> kv in desc_map)
                {
                    LLViewerInventoryOps.update_inventory_item(kv.Key, JsonValue.Object().Set("desc", kv.Value), cb);
                }
            }
        }

        /// <summary>LLAppearanceMgr::moveWearable.</summary>
        public bool moveWearable(LLViewerInventoryItem item, bool closer_to_body)
        {
            if (item == null || !item.isWearableType()) return false;
            if (item.getType() != LLAssetType.EType.AT_CLOTHING) return false;
            if (!LLInventoryModel.gInventory.isObjectDescendentOf(item.getUUID(), getCOF())) return false;

            var cats = new List<LLViewerInventoryCategory>();
            var items = new List<LLViewerInventoryItem>();
            LLInventoryModel.gInventory.collectDescendentsIf(getCOF(), cats, items, true, new LLFindWearablesOfType(item.getWearableType()));
            if (items.Count == 0) return false;

            // We assume that the items have valid descriptions.
            items.Sort(new WearablesOrderComparator((LLWearableType.EType)item.getWearableType()));

            if (closer_to_body && items[0] == item) return false;
            if (!closer_to_body && items[items.Count - 1] == item) return false;

            int it = items.IndexOf(item);
            if (it < 0) return false;

            //swapping descriptions
            it = closer_to_body ? it - 1 : it + 1;
            LLViewerInventoryItem swap_item = items[it];
            if (swap_item == null) return false;

            string tmp = swap_item.getActualDescription() ?? string.Empty;
            string mine = item.getActualDescription() ?? string.Empty;
            //items need to be updated on a dataserver
            LLViewerInventoryOps.update_inventory_item(swap_item.getUUID(), JsonValue.Object().Set("desc", mine), null);
            LLViewerInventoryOps.update_inventory_item(item.getUUID(), JsonValue.Object().Set("desc", tmp), null);

            //to cause appearance of the agent to be updated
            bool result = LLAgentWearables.gAgentWearables.moveWearable(item, closer_to_body);

            setOutfitDirty(true);

            LLInventoryModel.gInventory.notifyObservers();
            return result;
        }

        /// <summary>
        /// CF (FS reorder): the worn order of a clothing type is written into its COF links' descriptions.
        /// </summary>
        public void persistWearableOrder(LLWearableType.EType type)
        {
            LLAgentWearables aw = LLAgentWearables.gAgentWearables;
            int count = aw.getWearableCount(type);
            for (int i = 0; i < count; i++)
            {
                LLViewerWearable w = aw.getViewerWearable(type, i);
                if (w == null) continue;
                string order = build_order_string(type, i);
                foreach (LLViewerInventoryItem link in collectCOFLinksTo(w.getItemID()))
                {
                    if (link.getActualDescription() != order)
                    {
                        LLViewerInventoryOps.update_inventory_item(link.getUUID(), JsonValue.Object().Set("desc", order), null);
                    }
                }
            }
            aw.wearableTypeUpdated(type);
            setOutfitDirty(true);
            LLInventoryModel.gInventory.notifyObservers();
        }

        /// <summary>CF (FS reorder): one wearable to a layer index.</summary>
        public void reorderWearable(LLUUID item_id, int index)
        {
            LLViewerInventoryItem item = LLInventoryModel.gInventory.getLinkedItem(item_id);
            if (item == null || !item.isWearableType()) return;
            if (LLAgentWearables.gAgentWearables.moveWearableToIndex(item, index))
            {
                persistWearableOrder((LLWearableType.EType)item.getWearableType());
            }
        }

        /// <summary>CF (FS reorder): a clothing type's layers in the given order.</summary>
        public void reorderWearableGroup(LLWearableType.EType type, List<LLUUID> ids)
        {
            bool moved = false;
            for (int i = 0; i < ids.Count; i++)
            {
                LLViewerInventoryItem item = LLInventoryModel.gInventory.getLinkedItem(ids[i]);
                if (item == null || item.getWearableType() != (int)type) continue;
                moved |= LLAgentWearables.gAgentWearables.moveWearableToIndex(item, i);
            }
            if (moved) persistWearableOrder(type);
        }

        // ---- updateCOF ---------------------------------------------------------------------------------------------

        /// <summary>LLAppearanceMgr::updateCOF(category, append).</summary>
        public void updateCOF(LLUUID category, bool append = false)
        {
            LLViewerInventoryCategory pcat = LLInventoryModel.gInventory.getCategory(category);
            if (pcat == null)
            {
                OutfitService.LogWarning("no category found for id " + category);
                return;
            }

            var body_items_new = new List<LLViewerInventoryItem>();
            getDescendentsOfAssetType(category, body_items_new, LLAssetType.EType.AT_BODYPART);
            var wear_items_new = new List<LLViewerInventoryItem>();
            getDescendentsOfAssetType(category, wear_items_new, LLAssetType.EType.AT_CLOTHING);
            var obj_items_new = new List<LLViewerInventoryItem>();
            getDescendentsOfAssetType(category, obj_items_new, LLAssetType.EType.AT_OBJECT);
            var gest_items_new = new List<LLViewerInventoryItem>();
            getDescendentsOfAssetType(category, gest_items_new, LLAssetType.EType.AT_GESTURE);

            // [RLVa:KB] - Checked: RLVa-2.0.3: a wear of a folder is filtered by what RLVa lets us wear
            if (RlvOutfitLocks.isEnabled)
            {
                int wear_mask = append ? ERlvWearMask.RLV_WEAR_ADD : ERlvWearMask.RLV_WEAR_REPLACE;
                body_items_new.RemoveAll(i => RlvOutfitLocks.rlvPredCanNotWearItem(i, wear_mask));
                wear_items_new.RemoveAll(i => RlvOutfitLocks.rlvPredCanNotWearItem(i, wear_mask));
                obj_items_new.RemoveAll(i => RlvOutfitLocks.rlvPredCanNotWearItem(i, wear_mask));
                gest_items_new.RemoveAll(i => RlvOutfitLocks.rlvPredCanNotWearItem(i, wear_mask));
            }
            // [/RLVa:KB]

            updateCOF(body_items_new, wear_items_new, obj_items_new, gest_items_new, append, category, null);
        }

        /// <summary>LLAppearanceMgr::updateCOF(arrays) ([RLVa:KB] - Checked: RLVa-2.0.3).</summary>
        public void updateCOF(List<LLViewerInventoryItem> body_items_new, List<LLViewerInventoryItem> wear_items_new,
                              List<LLViewerInventoryItem> obj_items_new, List<LLViewerInventoryItem> gest_items_new,
                              bool append, LLUUID idOutfit, LLInventoryCallback link_waiter)
        {
            LLUUID current_outfit_id = getCOF();

            // Deactivate currently active gestures in the COF, if replacing outfit
            if (!append)
            {
                var gest_items_cof = new List<LLViewerInventoryItem>();
                getDescendentsOfAssetType(current_outfit_id, gest_items_cof, LLAssetType.EType.AT_GESTURE);
                var deactivate = new List<LLUUID>();
                foreach (LLViewerInventoryItem gest_item in gest_items_cof)
                {
                    if (OutfitAgentState.isGestureActive(gest_item.getLinkedUUID()) &&
                        (!RlvOutfitLocks.isEnabled || RlvOutfitLocks.rlvPredCanRemoveItem(gest_item)))
                    {
                        deactivate.Add(gest_item.getLinkedUUID());
                    }
                }
                if (deactivate.Count > 0)
                    OutfitNative.Op(OutfitNative.NewOp("deactivate_gestures").Set("item_ids", OutfitNative.Ids(deactivate)));
            }

            // Collect and filter descendents to determine new COF contents.

            // - Body parts: always include COF contents as a fallback in case any required parts are missing.
            // Preserve body parts from COF if appending.
            var body_items = new List<LLViewerInventoryItem>();
            getDescendentsOfAssetType(current_outfit_id, body_items, LLAssetType.EType.AT_BODYPART);
            // [RLVa:KB] - Checked: 2010-03-19 (RLVa-1.2.0): keep the locked body parts at the end (they win)
            if (RlvOutfitLocks.isEnabled)
            {
                body_items.AddRange(body_items_new);
                var locked = body_items.FindAll(i => !RlvOutfitLocks.rlvPredCanRemoveItem(i));
                body_items.AddRange(locked);
            }
            else
            {
                body_items.AddRange(body_items_new);
            }
            // [/RLVa:KB]
            // NOTE-RLVa: we don't actually want to favour the new body parts over the old ones
            removeDuplicateItems(body_items);
            filterWearableItems(body_items, 1, 0);

            // - Wearables: include COF contents only if appending.
            var wear_items = new List<LLViewerInventoryItem>();
            if (append)
            {
                getDescendentsOfAssetType(current_outfit_id, wear_items, LLAssetType.EType.AT_CLOTHING);
            }
            // [RLVa:KB] - Checked: 2010-03-19 (RLVa-1.2.0)
            else if (RlvOutfitLocks.isEnabled)
            {
                // Make sure that all currently locked clothing layers remain in COF when replacing
                var cof_wear = new List<LLViewerInventoryItem>();
                getDescendentsOfAssetType(current_outfit_id, cof_wear, LLAssetType.EType.AT_CLOTHING);
                wear_items.AddRange(cof_wear.FindAll(i => !RlvOutfitLocks.rlvPredCanRemoveItem(i)));
            }
            // [/RLVa:KB]
            wear_items.AddRange(wear_items_new);
            removeDuplicateItems(wear_items);
            filterWearableItems(wear_items, 0, LLAgentWearables.MAX_CLOTHING_LAYERS);

            // - Attachments: include COF contents only if appending.
            var obj_items = new List<LLViewerInventoryItem>();
            if (append)
            {
                getDescendentsOfAssetType(current_outfit_id, obj_items, LLAssetType.EType.AT_OBJECT);
            }
            // [RLVa:KB] - Checked: 2010-03-19 (RLVa-1.2.0)
            else if (RlvOutfitLocks.isEnabled)
            {
                // Make sure that all currently locked attachments remain in COF when replacing
                var cof_obj = new List<LLViewerInventoryItem>();
                getDescendentsOfAssetType(current_outfit_id, cof_obj, LLAssetType.EType.AT_OBJECT);
                obj_items.AddRange(cof_obj.FindAll(i => !RlvOutfitLocks.rlvPredCanRemoveItem(i)));
            }
            // [/RLVa:KB]
            obj_items.AddRange(obj_items_new);
            removeDuplicateItems(obj_items);

            // - Gestures: include COF contents only if appending.
            var gest_items = new List<LLViewerInventoryItem>();
            if (append)
            {
                getDescendentsOfAssetType(current_outfit_id, gest_items, LLAssetType.EType.AT_GESTURE);
            }
            // [RLVa:KB] - Checked: 2010-03-19 (RLVa-1.2.0)
            else if (RlvOutfitLocks.isEnabled)
            {
                var cof_gest = new List<LLViewerInventoryItem>();
                getDescendentsOfAssetType(current_outfit_id, cof_gest, LLAssetType.EType.AT_GESTURE);
                gest_items.AddRange(cof_gest.FindAll(i => !RlvOutfitLocks.rlvPredCanRemoveItem(i)));
            }
            // [/RLVa:KB]
            gest_items.AddRange(gest_items_new);
            removeDuplicateItems(gest_items);

            // Create links to new COF contents.
            var all_items = new List<LLViewerInventoryItem>();
            all_items.AddRange(body_items);
            all_items.AddRange(wear_items);
            all_items.AddRange(obj_items);
            all_items.AddRange(gest_items);

            // Find any wearables that need description set to enforce ordering.
            var desc_map = new Dictionary<LLUUID, string>();
            getWearableOrderingDescUpdates(wear_items, desc_map);

            // Will link all the above items.
            // link_waiter enforce flags are false because we've already fixed everything up in updateCOF().
            if (link_waiter == null) link_waiter = new LLUpdateAppearanceOnDestroy(false, false);
            using (new LLPtr(link_waiter))
            {
                JsonValue contents = JsonValue.Array();
                foreach (LLViewerInventoryItem item in all_items)
                {
                    string desc = desc_map.TryGetValue(item.getUUID(), out string d) ? d : (item.getActualDescription() ?? string.Empty);
                    contents.Add(JsonValue.Object().Set("name", item.getName()).Set("desc", desc)
                                          .Set("linked_id", item.getLinkedUUID()).Set("type", (int)LLAssetType.EType.AT_LINK));
                }
                LLUUID base_id = append ? getBaseOutfitUUID() : idOutfit;
                LLViewerInventoryCategory base_cat = LLInventoryModel.gInventory.getCategory(base_id);
                if (base_cat != null && base_cat.getPreferredType() == LLFolderType.EType.FT_OUTFIT)
                {
                    contents.Add(JsonValue.Object().Set("name", base_cat.getName()).Set("desc", string.Empty)
                                          .Set("linked_id", base_cat.getUUID()).Set("type", (int)LLAssetType.EType.AT_LINK_FOLDER));
                }
                LLViewerInventoryOps.slam_inventory_folder(getCOF(), contents, link_waiter);
            }
        }

        /// <summary>LLAppearanceMgr::enforceCOFItemRestrictions.</summary>
        public void enforceCOFItemRestrictions(LLInventoryCallback cb)
        {
            using (new LLPtr(cb))
            {
                var items_to_kill = new List<LLViewerInventoryItem>();
                findAllExcessOrDuplicateItems(getCOF(), LLAssetType.EType.AT_BODYPART, 1, 0, items_to_kill);
                findAllExcessOrDuplicateItems(getCOF(), LLAssetType.EType.AT_CLOTHING, 0, LLAgentWearables.MAX_CLOTHING_LAYERS, items_to_kill);
                findAllExcessOrDuplicateItems(getCOF(), LLAssetType.EType.AT_OBJECT, 0, 0, items_to_kill);
                findAllExcessOrDuplicateItems(getCOF(), LLAssetType.EType.AT_GESTURE, 0, 0, items_to_kill);
                foreach (LLViewerInventoryItem item in items_to_kill)
                {
                    LLViewerInventoryOps.remove_inventory_item(item.getUUID(), cb);
                }
            }
        }

        // ---- updateAppearanceFromCOF -------------------------------------------------------------------------------

        /// <summary>LLAppearanceMgr::updateAppearanceFromCOF.</summary>
        public void updateAppearanceFromCOF(bool enforce_item_restrictions = true, bool enforce_ordering = true, Action post_update_func = null)
        {
            if (mIsInUpdateAppearanceFromCOF)
            {
                OutfitService.LogWarning("Called updateAppearanceFromCOF inside updateAppearanceFromCOF, skipping");
                OutfitService.DropPost(post_update_func);
                return;
            }

            mIsInUpdateAppearanceFromCOF = true;
            OutfitService.PublishAppearanceState();
            try
            {
                updateAppearanceFromCOFInner(enforce_item_restrictions, enforce_ordering, post_update_func);
            }
            finally
            {
                mIsInUpdateAppearanceFromCOF = false;
                OutfitService.PublishAppearanceState();
            }
        }

        private void updateAppearanceFromCOFInner(bool enforce_item_restrictions, bool enforce_ordering, Action post_update_func)
        {
            LLUUID current_outfit_id = getCOF();

            if (enforce_item_restrictions)
            {
                // The point here is just to call updateAppearanceFromCOF() again after excessive items have been
                // removed from COF.
                enforceCOFItemRestrictions(new LLUpdateAppearanceOnDestroy(false, enforce_ordering, post_update_func));
                return;
            }

            if (enforce_ordering)
            {
                // checking integrity of the COF in terms of ordering of wearables, checking and updating links'
                // descriptions of wearables in the COF (before analyzed for "dirty" state)
                updateClothingOrderingInfo(LLUUID.Null, new LLUpdateAppearanceOnDestroy(false, false, post_update_func));
                return;
            }

            if (!validateClothingOrderingInfo())
            {
                OutfitService.LogWarning("Clothing ordering error");
            }

            // Fix broken links (LLBrokenLinkObserver): a regenerated link is waited for, then this runs again
            if (OutfitAgentState.hasPossiblyBrokenLinks)
            {
                var bcats = new List<LLViewerInventoryCategory>();
                var broken = new List<LLViewerInventoryItem>();
                LLInventoryModel.gInventory.collectDescendentsIf(current_outfit_id, bcats, broken, false, new LLFindBrokenLinks());
                if (broken.Count > 0)
                {
                    LLViewerInventoryItem item = broken[0];
                    LLInventoryModel.gInventory.addObserver(new LLBrokenLinkObserver(item.getUUID(), enforce_item_restrictions,
                                                                                    enforce_ordering, post_update_func));
                    LLViewerInventoryOps.fetch_item(item.getLinkedUUID(), true, null);
                    return;
                }
            }

            // update dirty flag to see if the state of the COF matches the saved outfit stored as a folder link
            updateIsDirty();

            // Send server request for appearance update
            if (OutfitAgentState.hasRegion && OutfitAgentState.centralBakeVersion != 0)
            {
                requestServerAppearanceUpdate();
            }

            var body_items = new List<LLViewerInventoryItem>();
            getDescendentsOfAssetType(current_outfit_id, body_items, LLAssetType.EType.AT_BODYPART);
            var wear_items = new List<LLViewerInventoryItem>();
            getDescendentsOfAssetType(current_outfit_id, wear_items, LLAssetType.EType.AT_CLOTHING);
            var obj_items = new List<LLViewerInventoryItem>();
            getDescendentsOfAssetType(current_outfit_id, obj_items, LLAssetType.EType.AT_OBJECT);
            var gest_items = new List<LLViewerInventoryItem>();
            getDescendentsOfAssetType(current_outfit_id, gest_items, LLAssetType.EType.AT_GESTURE);

            // Get rid of non-links in case somehow the COF was corrupted.
            body_items.RemoveAll(i => !i.getIsLinkType());
            wear_items.RemoveAll(i => !i.getIsLinkType());
            obj_items.RemoveAll(i => !i.getIsLinkType());
            gest_items.RemoveAll(i => !i.getIsLinkType());

            // Update attachments to match those requested (LLAttachmentsMgr's pending links,
            // findAttachmentsAddRemoveInfo, userRemoveMultipleAttachments, userAttachMultipleAttachments: the library's)
            if (OutfitAgentState.isAgentAvatarValid)
            {
                var obj_ids = new List<LLUUID>();
                foreach (LLViewerInventoryItem item in obj_items) obj_ids.Add(item.getUUID());
                OutfitNative.Op(OutfitNative.NewOp("update_attachments").Set("item_ids", OutfitNative.Ids(obj_ids)));
            }

            // Remove duplicate or excess wearables. Should normally be enforced at the UI level, but we can't count on
            // that.
            filterWearableItems(body_items, 1, 0);
            filterWearableItems(wear_items, 0, LLAgentWearables.MAX_CLOTHING_LAYERS);

            if (body_items.Count == 0)
            {
                OutfitService.LogWarning("No body parts in the COF");
            }

            var holder = new LLWearableHoldingPattern();
            holder.setGestItems(gest_items);

            // Note: can't do normal iteration, because if all the wearables can be resolved immediately, then the
            // callback will be called (and this object deleted) before the final getNextData().
            var all_items = new List<LLViewerInventoryItem>(wear_items);
            all_items.AddRange(body_items);
            foreach (LLViewerInventoryItem item in all_items)
            {
                LLViewerInventoryItem linked = item.getLinkedItem() ?? item;
                if (item.getIsBrokenLink() || LLInventoryModel.gInventory.getItem(item.getLinkedUUID()) == null)
                {
                    OutfitService.LogWarning("Attempt to wear a null item " + item.getUUID());
                    continue;
                }
                var found = new LLFoundData(item.getLinkedUUID(), linked.getAssetUUID(), linked.getName(), linked.getType(),
                    linked.isWearableType() ? (LLWearableType.EType)linked.getWearableType() : LLWearableType.EType.WT_INVALID);
                holder.getFoundList().AddFirst(found);
            }

            foreach (LLFoundData found in new List<LLFoundData>(holder.getFoundList()))
            {
                LLFoundData data = found;
                LLWearableList.instance().getAsset(data.mAssetID, data.mName, data.mAssetType,
                                                   wearable => holder.onWearableAssetFetch(wearable));
            }

            holder.resetTime(OutfitAgentState.getF32("MaxWearableWaitTime", 60f));
            if (!holder.pollFetchCompletion())
            {
                LLIdleCallbacks.doOnIdleRepeating(holder.pollFetchCompletion);
            }

            post_update_func?.Invoke();
        }

        /// <summary>LLAppearanceMgr::updateAgentWearables.</summary>
        public void updateAgentWearables(LLWearableHoldingPattern holder)
        {
            var items = new List<LLViewerInventoryItem>();
            var wearables = new List<LLViewerWearable>();

            // [RLVa:KB] RLV_BHVR_WEAR / take-off notifications: the library's (set_worn)

            // For each wearable type, find the wearables of that type.
            for (int i = 0; i < (int)LLWearableType.EType.WT_COUNT; i++)
            {
                foreach (LLFoundData data in holder.getFoundList())
                {
                    LLViewerWearable wearable = data.mWearable;
                    if (wearable != null && (int)wearable.getType() == i)
                    {
                        LLViewerInventoryItem item = LLInventoryModel.gInventory.getLinkedItem(data.mItemID);
                        if (item != null && item.getAssetUUID() == wearable.getAssetID())
                        {
                            items.Add(item);
                            wearables.Add(wearable);
                        }
                    }
                }
            }

            if (wearables.Count > 0)
            {
                LLAgentWearables.gAgentWearables.setWearableOutfit(items, wearables);
            }
        }

        // ---- wear / remove ------------------------------------------------------------------------------------------

        public void wearItemOnAvatar(LLUUID item_id_to_wear, bool do_update, bool replace = false, LLInventoryCallback cb = null)
        {
            wearItemsOnAvatar(new List<LLUUID> { item_id_to_wear }, do_update, replace, cb);
        }

        private static void wear_on_avatar_cb(LLUUID inv_item, bool do_replace)
        {
            if (inv_item.isNull()) return;
            LLViewerInventoryItem item = LLInventoryModel.gInventory.getItem(inv_item);
            if (item != null)
            {
                instance().wearItemOnAvatar(inv_item, true, do_replace);
            }
        }

        /// <summary>LLAppearanceMgr::wearItemsOnAvatar.</summary>
        public void wearItemsOnAvatar(List<LLUUID> item_ids_to_wear, bool do_update, bool replace, LLInventoryCallback cb)
        {
            using (new LLPtr(cb))
            {
                bool first = true;
                var items_to_link = new List<LLInventoryObject>();

                foreach (LLUUID item_id_to_wear in item_ids_to_wear)
                {
                    replace = first && replace;
                    first = false;

                    if (item_id_to_wear.isNull()) continue;

                    LLViewerInventoryItem item_to_wear = LLInventoryModel.gInventory.getItem(item_id_to_wear);
                    if (item_to_wear == null) continue;

                    if (LLInventoryModel.gInventory.isObjectDescendentOf(item_to_wear.getUUID(), LLInventoryModel.gInventory.getLibraryRootFolderID()))
                    {
                        bool do_replace = replace;
                        var copy_cb = new LLBoostFuncInventoryCallback(id => wear_on_avatar_cb(id, do_replace));
                        LLViewerInventoryOps.copy_inventory_item(item_to_wear.getPermissions().getOwner(), item_to_wear.getUUID(),
                                                                  LLUUID.Null, string.Empty, copy_cb);
                        continue;
                    }
                    else if (!LLInventoryModel.gInventory.isObjectDescendentOf(item_to_wear.getUUID(), LLInventoryModel.gInventory.getRootFolderID()))
                    {
                        continue; // not in library and not in agent's inventory
                    }
                    else if (LLInventoryModel.gInventory.isObjectDescendentOf(item_to_wear.getUUID(),
                                 LLInventoryModel.gInventory.findCategoryUUIDForType(LLFolderType.EType.FT_TRASH)))
                    {
                        OutfitService.Notify("CannotWearTrash");
                        continue;
                    }
                    else if (isLinkedInCOF(item_to_wear.getUUID())) // EXT-84911
                    {
                        continue;
                    }

                    // [RLVa:KB] - Checked: 2013-02-12 (RLVa-1.4.8)
                    if (RlvOutfitLocks.isEnabled &&
                        !RlvOutfitLocks.rlvPredCanWearItem(item_to_wear, replace ? ERlvWearMask.RLV_WEAR_REPLACE : ERlvWearMask.RLV_WEAR_ADD))
                    {
                        continue;
                    }
                    // [/RLVa:KB]

                    switch (item_to_wear.getType())
                    {
                        case LLAssetType.EType.AT_CLOTHING:
                        {
                            if (LLAgentWearables.gAgentWearables.areWearablesLoaded())
                            {
                                if (cb == null && do_update)
                                {
                                    cb = new LLUpdateAppearanceAndEditWearableOnDestroy(item_id_to_wear);
                                    cb.hold(); // released below with the scope's
                                    LLIdleCallbacks.doOnIdleOneTime(cb.release);
                                }
                                var type = (LLWearableType.EType)item_to_wear.getWearableType();
                                int wearable_count = LLAgentWearables.gAgentWearables.getWearableCount(type);
                                if ((replace && wearable_count != 0) || !LLAgentWearables.gAgentWearables.canAddWearable(type))
                                {
                                    LLUUID item_id = LLAgentWearables.gAgentWearables.getWearableItemID(type, wearable_count - 1);
                                    removeCOFItemLinks(item_id, cb);
                                }
                                items_to_link.Add(item_to_wear);
                            }
                            break;
                        }
                        case LLAssetType.EType.AT_BODYPART:
                        {
                            // Remove the existing wearables of the same type.
                            // Remove existing body parts anyway because we must not be able to wear e.g. two skins.
                            removeCOFLinksOfType((LLWearableType.EType)item_to_wear.getWearableType());
                            if (cb == null && do_update)
                            {
                                cb = new LLUpdateAppearanceAndEditWearableOnDestroy(item_id_to_wear);
                                cb.hold();
                                LLIdleCallbacks.doOnIdleOneTime(cb.release);
                            }
                            items_to_link.Add(item_to_wear);
                            break;
                        }
                        case LLAssetType.EType.AT_OBJECT:
                            rez_attachment(item_to_wear, 0, replace);
                            break;
                        default:
                            continue;
                    }
                }

                // Batch up COF link creation - more efficient if using AIS.
                if (items_to_link.Count > 0)
                {
                    LLViewerInventoryOps.link_inventory_array(getCOF(), items_to_link, cb);
                }
            }
        }

        /// <summary>
        /// llinventorybridge.cpp rez_attachment + confirm_attachment_rez: RLVa's point, the replace prompt, then
        /// LLAttachmentsMgr::addAttachmentRequest (the library's: op attach).
        /// </summary>
        public static void rez_attachment(LLViewerInventoryItem item, int attach_pt, bool replace)
        {
            if (item == null) return;
            LLUUID item_id = item.getLinkedUUID();

            // [RLVa:KB] - Checked: 2010-08-25 (RLVa-1.2.1)
            if (attach_pt == 0 && RlvOutfitLocks.isEnabled && !RlvOutfitLocks.deprecateExplicitPoint &&
                RlvOutfitLocks.hasLockedAttachmentPoint(ERlvLockMask.RLV_LOCK_ANY))
            {
                attach_pt = RlvOutfitLocks.getAttachPoint(item);
            }
            if (RlvOutfitLocks.isEnabled &&
                !RlvOutfitLocks.rlvPredCanWearItem(item, replace ? ERlvWearMask.RLV_WEAR_REPLACE : ERlvWearMask.RLV_WEAR_ADD))
            {
                return;
            }
            // [/RLVa:KB]

            // Check for duplicate request.
            if (OutfitAgentState.isAgentAvatarValid && AttachmentSnapshot.isWearingAttachment(item_id))
            {
                OutfitService.LogWarning("ATT duplicate attachment request, ignoring");
                return;
            }

            bool add = !replace;
            if (replace && attach_pt != 0)
            {
                bool occupied = AttachmentSnapshot.objectsAt(attach_pt).Count > 0;
                if (occupied)
                {
                    // [RLVa:KB] the occupied point may be locked
                    if (RlvOutfitLocks.isEnabled && RlvOutfitLocks.isLockedAttachmentPoint(attach_pt, ERlvLockMask.RLV_LOCK_REMOVE))
                    {
                        return;
                    }
                    OutfitService.Notify("ReplaceAttachment", option =>
                    {
                        if (option == 0) confirm_attachment_rez(item_id, attach_pt, false);
                    });
                    return;
                }
            }
            // [RLVa:KB] - Checked: 2010-08-07 (RLVa-1.2.0)
            if (add && attach_pt != 0 && RlvOutfitLocks.isEnabled && RlvOutfitLocks.isLockedAttachmentPoint(attach_pt, ERlvLockMask.RLV_LOCK_ADD))
            {
                return;
            }
            // [/RLVa:KB]
            confirm_attachment_rez(item_id, attach_pt, add);
        }

        private static void confirm_attachment_rez(LLUUID item_id, int attach_pt, bool add)
        {
            if (!OutfitAgentState.canAttachMoreObjects(1))
            {
                OutfitService.Notify("MaxAttachmentsOnOutfit", "MAX_ATTACHMENTS", OutfitAgentState.maxAttachments.ToString());
                return;
            }
            LLAttachmentsMgr.instance().addAttachmentRequest(item_id, attach_pt, add);
        }

        /// <summary>LLAppearanceMgr::removeItemsFromAvatar.</summary>
        public void removeItemsFromAvatar(List<LLUUID> ids_to_remove, Action post_update_func = null, bool immediate_delete = false)
        {
            if (ids_to_remove.Count == 0)
            {
                OutfitService.LogWarning("called with empty list, nothing to do");
                OutfitService.DropPost(post_update_func);
                return;
            }
            LLInventoryCallback cb = new LLUpdateAppearanceOnDestroy(true, true, post_update_func);
            using (new LLPtr(cb))
            {
                foreach (LLUUID id_to_remove in ids_to_remove)
                {
                    LLUUID linked_item_id = LLInventoryModel.gInventory.getLinkedItemID(id_to_remove);
                    LLViewerInventoryItem item = LLInventoryModel.gInventory.getItem(linked_item_id);
                    // [RLVa:KB] - Checked: 2013-02-12 (RLVa-1.4.8)
                    if (RlvOutfitLocks.isEnabled && item != null && !RlvOutfitLocks.rlvPredCanRemoveItem(item)) continue;
                    // [/RLVa:KB]
                    if (item != null && item.getType() == LLAssetType.EType.AT_BODYPART) continue;
                    removeCOFItemLinks(linked_item_id, cb, immediate_delete);
                    addDoomedTempAttachment(linked_item_id);
                }
            }
        }

        public void removeItemFromAvatar(LLUUID id_to_remove) =>
            removeItemsFromAvatar(new List<LLUUID> { id_to_remove });

        private void addDoomedTempAttachment(LLUUID id_to_remove)
        {
            AttachmentSnapshot.AttachedObject attachment = AttachmentSnapshot.findAttachmentByID(id_to_remove);
            if (attachment != null && attachment.Temp)
            {
                mDoomedTempAttachmentIDs.Add(attachment.ObjectID);
                OutfitService.PublishAppearanceState();
            }
        }

        public bool shouldRemoveTempAttachment(LLUUID item_id)
        {
            if (mDoomedTempAttachmentIDs.Remove(item_id))
            {
                OutfitService.PublishAppearanceState();
                return true;
            }
            return false;
        }

        internal IEnumerable<LLUUID> DoomedTempAttachments => mDoomedTempAttachmentIDs;

        public void removeAllClothesFromAvatar()
        {
            // Fetch worn clothes (i.e. the ones in COF).
            var clothing_items = new List<LLViewerInventoryItem>();
            getDescendentsOfAssetType(getCOF(), clothing_items, LLAssetType.EType.AT_CLOTHING);
            var item_ids = new List<LLUUID>();
            foreach (LLViewerInventoryItem item in clothing_items)
            {
                // [RLVa:KB] - Checked: 2010-05-14 (RLVa-1.2.0)
                if (RlvOutfitLocks.isEnabled && !RlvOutfitLocks.rlvPredCanRemoveItem(item)) continue;
                // [/RLVa:KB]
                item_ids.Add(item.getLinkedUUID());
            }
            // Take them off by removing from COF.
            removeItemsFromAvatar(item_ids);
        }

        public void removeAllAttachmentsFromAvatar()
        {
            if (!OutfitAgentState.isAgentAvatarValid) return;
            var ids_to_remove = new List<LLUUID>();
            foreach (AttachmentSnapshot.AttachedObject o in AttachmentSnapshot.Objects)
            {
                ids_to_remove.Add(o.ItemID);
            }
            removeItemsFromAvatar(ids_to_remove);
        }

        // ---- categories -----------------------------------------------------------------------------------------------

        public void wearInventoryCategory(LLViewerInventoryCategory category, bool copy, bool append)
        {
            if (category == null) return;

            LLAgentWearables.gAgentWearables.notifyLoadingStarted();
            // [SL:KB] - Patch: Appearance-Misc
            OutfitNative.Op(OutfitNative.NewOp("set_crossing_region").Set("value", false));

            LLUUID cat_id = category.getUUID();
            callAfterCategoryFetch(cat_id, () => wearCategoryFinal(cat_id, copy, append));
        }

        public void wearCategoryFinal(LLUUID cat_id, bool copy_items, bool append)
        {
            LLViewerInventoryCategory cat = LLInventoryModel.gInventory.getCategory(cat_id);

            // We now have an outfit ready to be copied to agent inventory. Do it, and wear that outfit normally.
            if (copy_items)
            {
                LLInventoryModel.gInventory.getDirectDescendentsOf(cat_id, out _, out List<LLViewerInventoryItem> items);
                string name = cat == null ? "New Outfit" : cat.getName();
                LLUUID pid = LLUUID.Null;
                if (items != null)
                {
                    foreach (LLViewerInventoryItem item in items)
                    {
                        if (item == null) continue;
                        pid = item.getInventoryType() == LLInventoryType.EType.IT_GESTURE
                            ? LLInventoryModel.gInventory.findCategoryUUIDForType(LLFolderType.EType.FT_GESTURE)
                            : LLInventoryModel.gInventory.findCategoryUUIDForType(LLFolderType.EType.FT_CLOTHING);
                        break;
                    }
                }
                if (pid.isNull()) pid = LLInventoryModel.gInventory.getRootFolderID();

                LLInventoryModel.gInventory.createNewCategory(pid, LLFolderType.EType.FT_NONE, name, new_cat_id =>
                {
                    LLInventoryModel.gInventory.getDirectDescendentsOf(cat_id, out _, out List<LLViewerInventoryItem> src);
                    // Create a CopyMgr that will copy items, manage its own destruction
                    new LLCallAfterInventoryCopyMgr(src != null ? new List<LLViewerInventoryItem>(src) : new List<LLViewerInventoryItem>(),
                        new_cat_id, "wear_inventory_category_callback",
                        () => instance().wearInventoryCategoryOnAvatar(LLInventoryModel.gInventory.getCategory(new_cat_id), append));
                    // BAP fixes a lag in display of created dir.
                    LLInventoryModel.gInventory.notifyObservers();
                }, LLUUID.Null);
            }
            else
            {
                // Wear the inventory category.
                instance().wearInventoryCategoryOnAvatar(cat, append);
            }
        }

        public void wearInventoryCategoryOnAvatar(LLViewerInventoryCategory category, bool append)
        {
            if (category == null) return;

            if (OutfitAgentState.cameraCustomizeAvatar)
            {
                // switching to outfit editor should automagically save any currently edited wearable
                OutfitService.RaiseShowEditOutfit();
            }

            updateCOF(category.getUUID(), append);
        }

        public void wearOutfitByName(string name)
        {
            var cat_array = new List<LLViewerInventoryCategory>();
            var item_array = new List<LLViewerInventoryItem>();
            var has_name = new LLNameCategoryCollector(name);
            LLInventoryModel.gInventory.collectDescendentsIf(LLInventoryModel.gInventory.getRootFolderID(), cat_array, item_array, false, has_name);

            bool copy_items = false;
            LLViewerInventoryCategory cat = null;
            if (cat_array.Count > 0)
            {
                // Just wear the first one that matches
                cat = cat_array[0];
            }
            else
            {
                LLInventoryModel.gInventory.collectDescendentsIf(LLInventoryModel.gInventory.getLibraryRootFolderID(), cat_array, item_array, false, has_name);
                if (cat_array.Count > 0)
                {
                    cat = cat_array[0];
                    copy_items = true;
                }
            }

            if (cat != null)
            {
                wearInventoryCategory(cat, copy_items, false);
            }
            else
            {
                OutfitService.LogWarning("Couldn't find outfit " + name + " in wearOutfitByName()");
            }
        }

        public void changeOutfit(bool proceed, LLUUID category, bool append)
        {
            if (!proceed) return;
            updateCOF(category, append);
        }

        public void replaceCurrentOutfit(LLUUID new_outfit)
        {
            LLViewerInventoryCategory cat = LLInventoryModel.gInventory.getCategory(new_outfit);
            wearInventoryCategoryOnAvatar(cat, false);
        }

        public void addCategoryToCurrentOutfit(LLUUID cat_id)
        {
            LLViewerInventoryCategory cat = LLInventoryModel.gInventory.getCategory(cat_id);
            wearInventoryCategoryOnAvatar(cat, true);
        }

        public void takeOffOutfit(LLUUID cat_id)
        {
            var cats = new List<LLViewerInventoryCategory>();
            var items = new List<LLViewerInventoryItem>();
            LLInventoryModel.gInventory.collectDescendentsIf(cat_id, cats, items, false, new LLFindWearablesEx(true, false));

            var uuids_to_remove = new List<LLUUID>();
            foreach (LLViewerInventoryItem item in items) uuids_to_remove.Add(item.getUUID());
            if (uuids_to_remove.Count > 0) removeItemsFromAvatar(uuids_to_remove);

            // deactivate all gestures in the outfit folder
            var gest_items = new List<LLViewerInventoryItem>();
            getDescendentsOfAssetType(cat_id, gest_items, LLAssetType.EType.AT_GESTURE);
            var deactivate = new List<LLUUID>();
            foreach (LLViewerInventoryItem gest_item in gest_items)
            {
                if (OutfitAgentState.isGestureActive(gest_item.getLinkedUUID())) deactivate.Add(gest_item.getLinkedUUID());
            }
            if (deactivate.Count > 0)
                OutfitNative.Op(OutfitNative.NewOp("deactivate_gestures").Set("item_ids", OutfitNative.Ids(deactivate)));
        }

        public void wearBaseOutfit()
        {
            LLUUID base_outfit_id = getBaseOutfitUUID();
            if (base_outfit_id.isNull()) return;
            updateCOF(base_outfit_id);
        }

        public bool updateBaseOutfit()
        {
            if (isOutfitLocked())
            {
                // don't allow modify locked outfit
                return false;
            }
            setOutfitLocked(true);
            LLAgentWearables.gAgentWearables.notifyLoadingStarted();

            LLUUID base_outfit_id = getBaseOutfitUUID();
            if (base_outfit_id.isNull()) return false;

            var dirty_state_updater = new LLBoostFuncInventoryCallback(null, update_base_outfit_after_ordering);
            //COF contains only links so we copy to the Base Outfit only links
            updateClothingOrderingInfo(LLUUID.Null, dirty_state_updater);
            return true;
        }

        private static void update_base_outfit_after_ordering()
        {
            LLAppearanceMgr app_mgr = instance();
            var dirty_state_updater = new LLBoostFuncInventoryCallback(null, () =>
            {
                app_mgr.updateIsDirty();
                LLAgentWearables.gAgentWearables.notifyLoadingFinished();
                app_mgr.setOutfitLocked(false);
            });
            //COF contains only links so we copy to the Base Outfit only links
            LLUUID base_outfit_id = app_mgr.getBaseOutfitUUID();
            app_mgr.slamCategoryLinks(app_mgr.getCOF(), base_outfit_id, false, dirty_state_updater);
        }

        public void makeNewOutfitLinks(string new_folder_name, bool show_panel = true)
        {
            if (!OutfitAgentState.isAgentAvatarValid) return;

            LLAgentWearables.gAgentWearables.notifyLoadingStarted();

            // First, make a folder in the My Outfits directory.
            LLUUID parent_id = LLInventoryModel.gInventory.findCategoryUUIDForType(LLFolderType.EType.FT_MY_OUTFITS);
            LLInventoryModel.gInventory.createNewCategory(parent_id, LLFolderType.EType.FT_OUTFIT, new_folder_name,
                folder_id => instance().onOutfitFolderCreated(folder_id, show_panel), LLUUID.Null);
        }

        public void onOutfitFolderCreated(LLUUID folder_id, bool show_panel)
        {
            var cb = new LLBoostFuncInventoryCallback(null, () => onOutfitFolderCreatedAndClothingOrdered(folder_id, show_panel));
            updateClothingOrderingInfo(LLUUID.Null, cb);
        }

        public void onOutfitFolderCreatedAndClothingOrdered(LLUUID folder_id, bool show_panel)
        {
            var cb = new LLBoostFuncInventoryCallback(null, () => show_created_outfit(folder_id, show_panel));
            slamCategoryLinks(getCOF(), folder_id, false, cb);
        }

        private static void show_created_outfit(LLUUID folder_id, bool show_panel)
        {
            if (OutfitService.IsExiting) return;
            instance().OutfitCreated?.Invoke(folder_id, show_panel);
            instance().updateIsDirty();
            LLAgentWearables.gAgentWearables.notifyLoadingFinished(); // New outfit is saved.
            instance().updatePanelOutfitName(string.Empty);

            // For SSB, need to update appearance after we add a base outfit link, since appearance version will change.
            instance().createBaseOutfitLink(folder_id, new LLUpdateAppearanceOnDestroy());
        }

        /// <summary>LLAppearanceMgr::renameOutfit: the panel asks for the name (OutfitService.Notification
        /// "RenameOutfit"), then calls renameOutfitTo.</summary>
        public void renameOutfit(LLUUID outfit_id)
        {
            LLViewerInventoryCategory cat = LLInventoryModel.gInventory.getCategory(outfit_id);
            if (cat == null) return;
            OutfitService.Notify("RenameOutfit", "NAME", cat.getName(), "cat_id", outfit_id.ToString());
        }

        /// <summary>onOutfitRename: rename_category with the corrected name.</summary>
        public void renameOutfitTo(LLUUID cat_id, string outfit_name)
        {
            outfit_name = (outfit_name ?? string.Empty).Trim();
            if (outfit_name.Length == 0) return;
            LLViewerInventoryOps.update_inventory_category(cat_id, JsonValue.Object().Set("name", outfit_name), null);
        }

        public void removeOutfitPhoto(LLUUID outfit_id)
        {
            var sub_cats = new List<LLViewerInventoryCategory>();
            var outfit_items = new List<LLViewerInventoryItem>();
            LLInventoryModel.gInventory.collectDescendents(outfit_id, sub_cats, outfit_items, false);
            foreach (LLViewerInventoryItem outfit_item in outfit_items)
            {
                LLViewerInventoryItem linked_item = outfit_item.getLinkedItem();
                if (linked_item != null)
                {
                    if (linked_item.getActualType() == LLAssetType.EType.AT_TEXTURE)
                        LLViewerInventoryOps.remove_inventory_item(outfit_item.getUUID(), null);
                }
                else if (outfit_item.getActualType() == LLAssetType.EType.AT_TEXTURE)
                {
                    LLViewerInventoryOps.remove_inventory_item(outfit_item.getUUID(), null);
                }
            }
        }

        /// <summary>LLAppearanceMgr::copyLibraryGestures (AIS copyLibraryCategory has no C# op yet).</summary>
        public void copyLibraryGestures()
        {
            OutfitService.LogWarning("copyLibraryGestures: the AIS library category copy is not ported (no op)");
        }

        public void onFirstFullyVisible()
        {
            // If this is the first time we've ever logged in, then copy default gestures from the library.
            if (OutfitAgentState.isFirstLogin)
            {
                copyLibraryGestures();
            }
        }

        // ---- dirty state --------------------------------------------------------------------------------------------

        public void updateIsDirty()
        {
            LLUUID cof = getCOF();
            LLUUID base_outfit = LLUUID.Null;

            // find base outfit link
            LLViewerInventoryItem base_outfit_item = getBaseOutfitLink();
            LLViewerInventoryCategory catp = null;
            if (base_outfit_item != null && base_outfit_item.getIsLinkType())
            {
                catp = base_outfit_item.getLinkedCategory();
            }
            if (catp != null && catp.getPreferredType() == LLFolderType.EType.FT_OUTFIT)
            {
                base_outfit = catp.getUUID();
            }

            // Set dirty to "false" if no base outfit found to disable "Save" and leave only "Save As" enabled in My
            // Outfits.
            bool dirty = false;

            if (base_outfit.notNull())
            {
                var collector = new LLIsValidItemLink();
                var cof_cats = new List<LLViewerInventoryCategory>();
                var cof_items = new List<LLViewerInventoryItem>();
                LLInventoryModel.gInventory.collectDescendentsIf(cof, cof_cats, cof_items, false, collector);

                var outfit_cats = new List<LLViewerInventoryCategory>();
                var outfit_items = new List<LLViewerInventoryItem>();
                LLInventoryModel.gInventory.collectDescendentsIf(base_outfit, outfit_cats, outfit_items, false, collector);

                if (outfit_items.Count != cof_items.Count)
                {
                    // Current outfit folder should have one more item than the outfit folder. this one item is the
                    // link back to the outfit folder itself.
                    dirty = true;
                }
                else
                {
                    //"dirty" - also means a difference in linked UUIDs and/or a difference in wearables order (links' descriptions)
                    Comparison<LLViewerInventoryItem> by_linked = (a, b) =>
                        string.CompareOrdinal(a.getLinkedUUID().ToString(), b.getLinkedUUID().ToString());
                    cof_items.Sort(by_linked);
                    outfit_items.Sort(by_linked);

                    for (int i = 0; i < cof_items.Count; ++i)
                    {
                        LLViewerInventoryItem item1 = cof_items[i];
                        LLViewerInventoryItem item2 = outfit_items[i];
                        if (item1.getLinkedUUID() != item2.getLinkedUUID() ||
                            item1.getName() != item2.getName() ||
                            item1.getActualDescription() != item2.getActualDescription())
                        {
                            dirty = true;
                            break;
                        }
                    }
                }
            }

            if (dirty != mOutfitIsDirty)
            {
                mOutfitIsDirty = dirty;
                OutfitService.PublishAppearanceState();
                OutfitService.RaiseOutfitDirtyChanged(dirty);
            }
        }

        // ---- attachments / server ------------------------------------------------------------------------------------

        public void registerAttachment(LLUUID item_id)
        {
            LLInventoryModel.gInventory.addChangedMask(LLInventoryObserver.LABEL, item_id);
            LLInventoryModel.gInventory.notifyObservers();
            // LLAttachmentsMgr::onAttachmentArrived: the library ran it
        }

        public void unregisterAttachment(LLUUID item_id)
        {
            LLInventoryModel.gInventory.addChangedMask(LLInventoryObserver.LABEL, item_id);
            // LLAttachmentsMgr::onDetachCompleted: the library ran it
            if (mAttachmentInvLinkEnabled && isLinkedInCOF(item_id))
            {
                removeCOFItemLinks(item_id);
            }
            LLInventoryModel.gInventory.notifyObservers();
        }

        /// <summary>LLAppearanceMgr::requestServerAppearanceUpdate (the coroutine is the library's).</summary>
        public void requestServerAppearanceUpdate()
        {
            OutfitNative.Op(OutfitNative.NewOp("server_appearance_update"));
        }

        /// <summary>syncCofVersionAndRefresh (the library's).</summary>
        public void syncCofVersionAndRefresh()
        {
            OutfitNative.Op(OutfitNative.NewOp("sync_cof_version"));
        }

        public static void edit_wearable_and_customize_avatar(LLUUID item_id)
        {
            // Start editing the item if previously requested.
            LLAgentWearables.gAgentWearables.editWearableIfRequested(item_id);
            if (OutfitAgentState.cameraCustomizeAvatar)
            {
                // If we're in appearance editing mode, the current tab may need to be refreshed
                OutfitService.RaiseShowDefaultSubpart();
            }
        }

        // ---- callAfterCategoryFetch ------------------------------------------------------------------------------------

        /// <summary>callAfterCategoryFetch: the folder's descendents (stage 1), then its unfinished items (stage 2).</summary>
        public static void callAfterCategoryFetch(LLUUID cat_id, Action cb)
        {
            var stage1 = new LLBoostFuncInventoryCallback(null, () => callAfterCategoryFetchStage2(cat_id, cb));
            using (new LLPtr(stage1))
            {
                LLViewerInventoryOps.fetch_descendents(cat_id, true, true, false, stage1);
            }
        }

        private static void callAfterCategoryFetchStage2(LLUUID cat_id, Action cb)
        {
            // We have the list of items in the folder, now fetch the items themselves.
            var cats = new List<LLViewerInventoryCategory>();
            var items = new List<LLViewerInventoryItem>();
            LLInventoryModel.gInventory.collectDescendents(cat_id, cats, items, false);
            var stage2 = new LLBoostFuncInventoryCallback(null, () => LLIdleCallbacks.doOnIdleOneTime(cb));
            using (new LLPtr(stage2))
            {
                foreach (LLViewerInventoryItem item in items)
                {
                    if (!item.isFinished()) LLViewerInventoryOps.fetch_item(item.getUUID(), false, stage2);
                }
            }
        }

        public static void callAfterCOFFetch(Action cb)
        {
            var fetch = new LLBoostFuncInventoryCallback(null, () => LLIdleCallbacks.doOnIdleOneTime(cb));
            using (new LLPtr(fetch))
            {
                LLViewerInventoryOps.fetch_cof(fetch);
            }
        }
    }
}
