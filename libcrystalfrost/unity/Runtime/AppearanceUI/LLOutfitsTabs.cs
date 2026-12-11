// Part of libcrystalfrost.
// This library is derived from the Firestorm viewer (newview/llpanelappearancetab.cpp, lloutfitslist.cpp,
// lloutfitgallery.cpp, llpanelwearing.cpp, llappearancemgr.cpp helpers) and is licensed under the GNU Lesser General
// Public License, version 2.1 (see LICENSE in the package root).
using System;
using System.Collections.Generic;
using CrystalFrost.Runtime.Appearance;
using CrystalFrost.Runtime.Inventory;
using CrystalFrost.Runtime.Outfits;
using CrystalFrost.Runtime.Teleport;
using CrystalFrost.Runtime.UI.Model;

namespace CrystalFrost.Runtime.AppearanceUI
{
    /// <summary>The free functions of llappearancemgr.cpp / llinventoryfunctions.cpp the appearance panels use.</summary>
    public static class LLAppearanceHelpers
    {
        private static LLInventoryModel Inv => LLInventoryModel.gInventory;

        /// <summary>LLAppearanceMgr::getCanRemoveOutfit: some worn, removable item of the outfit.</summary>
        public static bool getCanRemoveOutfit(LLUUID outfit_cat_id)
        {
            var cats = new List<LLViewerInventoryCategory>();
            var items = new List<LLViewerInventoryItem>();
            Inv.collectDescendentsIf(outfit_cat_id, cats, items, LLInventoryModel.EXCLUDE_TRASH,
                new LLFindWearablesEx(true, false));
            return items.Count > 0;
        }

        /// <summary>LLAppearanceMgr::getCanRemoveFromCOF.</summary>
        public static bool getCanRemoveFromCOF(LLUUID outfit_cat_id)
        {
            if (LLAppearanceMgr.instance().getIsInCOF(outfit_cat_id) == false && outfit_cat_id.isNull())
            {
                return false;
            }
            return getCanRemoveOutfit(outfit_cat_id);
        }

        /// <summary>LLAppearanceMgr::getCanAddToCOF: some not-worn wearable in the outfit.</summary>
        public static bool getCanAddToCOF(LLUUID outfit_cat_id)
        {
            if (LLAgentWearables.gAgentWearables.isCOFChangeInProgress())
            {
                return false;
            }
            var cats = new List<LLViewerInventoryCategory>();
            var items = new List<LLViewerInventoryItem>();
            Inv.collectDescendentsIf(outfit_cat_id, cats, items, LLInventoryModel.EXCLUDE_TRASH,
                new LLFindWearablesEx(false, false));
            return items.Count > 0;
        }

        /// <summary>LLAppearanceMgr::getCanReplaceCOF.</summary>
        public static bool getCanReplaceCOF(LLUUID outfit_cat_id)
        {
            // Don't allow wearing anything while we're changing appearance.
            if (LLAgentWearables.gAgentWearables.isCOFChangeInProgress())
            {
                return false;
            }
            // Check whether it's the base outfit.
            if (outfit_cat_id.isNull())
            {
                return false;
            }
            // Check whether the outfit contains any wearables
            var cats = new List<LLViewerInventoryCategory>();
            var items = new List<LLViewerInventoryItem>();
            Inv.collectDescendentsIf(outfit_cat_id, cats, items, LLInventoryModel.EXCLUDE_TRASH,
                new LLFindWearablesEx(false, true));
            if (items.Count > 0)
            {
                return true;
            }
            items.Clear();
            Inv.collectDescendentsIf(outfit_cat_id, cats, items, LLInventoryModel.EXCLUDE_TRASH,
                new LLFindWearablesEx(true, true));
            return items.Count > 0;
        }

        /// <summary>get_is_category_renameable.</summary>
        public static bool get_is_category_renameable(LLUUID id)
        {
            LLViewerInventoryCategory cat = Inv.getCategory(id);
            if (cat == null)
            {
                return false;
            }
            if (LLFolderType.lookupIsProtectedType(cat.getPreferredType()))
            {
                return false;
            }
            return cat.getOwnerID() == Inv.getAgentID();
        }

        /// <summary>get_is_category_removable (outfit folders: owned, not protected, not the COF).</summary>
        public static bool get_is_category_removable(LLUUID id)
        {
            if (!get_is_category_renameable(id))
            {
                return false;
            }
            return id != LLAppearanceMgr.instance().getCOF() && id != Inv.findCategoryUUIDForType(LLFolderType.EType.FT_MY_OUTFITS);
        }

        /// <summary>get_is_item_removable.</summary>
        public static bool get_is_item_removable(LLUUID id)
        {
            LLViewerInventoryItem item = Inv.getItem(id);
            if (item == null)
            {
                return false;
            }
            if (Inv.isObjectDescendentOf(id, Inv.getLibraryRootFolderID()))
            {
                return false;
            }
            // Can't delete an item that's in the library.
            if (!Inv.isObjectDescendentOf(id, Inv.getRootFolderID()))
            {
                return false;
            }
            // Disable delete from COF folder; have users explicitly choose "detach/take off".
            if (LLAppearanceMgr.instance().getIsProtectedCOFItem(id))
            {
                return false;
            }
            return !LLAppearanceMgr.get_is_item_worn(id);
        }

        /// <summary>get_can_item_be_worn.</summary>
        public static bool get_can_item_be_worn(LLUUID id)
        {
            LLViewerInventoryItem item = Inv.getItem(id);
            if (item == null)
            {
                return false;
            }
            if (LLAppearanceMgr.instance().isLinkedInCOF(item.getLinkedUUID()))
            {
                // an item having links in COF (i.e. a worn item)
                return false;
            }
            if (Inv.isObjectDescendentOf(id, LLAppearanceMgr.instance().getCOF()))
            {
                // a non-link object in COF (should not normally happen)
                return false;
            }
            LLUUID trash_id = Inv.findCategoryUUIDForType(LLFolderType.EType.FT_TRASH);
            // item can't be worn if base obj in trash, see EXT-7015
            if (Inv.isObjectDescendentOf(item.getLinkedUUID(), trash_id))
            {
                return false;
            }
            switch (item.getType())
            {
                case LLAssetType.EType.AT_OBJECT:
                    // Not being worn yet.
                    return OutfitAgentState.isAgentAvatarValid && !AttachmentSnapshot.isWearingAttachment(item.getLinkedUUID());
                case LLAssetType.EType.AT_BODYPART:
                case LLAssetType.EType.AT_CLOTHING:
                    if (LLAgentWearables.gAgentWearables.isWearingItem(item.getLinkedUUID()))
                    {
                        return false;
                    }
                    // "Wear" is enabled only if the item can be worn (FS: and not locked by RLVa, checked on wear)
                    return true;
                case LLAssetType.EType.AT_GESTURE:
                    return !OutfitAgentState.isGestureActive(item.getLinkedUUID());
                default:
                    return false;
            }
        }

        /// <summary>wear_multiple.</summary>
        public static void wear_multiple(List<LLUUID> ids, bool replace)
        {
            LLAppearanceMgr.instance().wearItemsOnAvatar(ids, true, replace, null);
        }

        /// <summary>gInventory.removeCategory: the folder goes to the trash.</summary>
        public static void removeCategory(LLUUID cat_id)
        {
            LLUUID trash = Inv.findCategoryUUIDForType(LLFolderType.EType.FT_TRASH);
            if (trash.notNull())
            {
                LLViewerInventoryOps.move_inventory_object(cat_id, trash, true, null);
            }
        }

        /// <summary>LLWearableType::getIconName of an inventory item (the list rows' icon).</summary>
        public static string itemIcon(LLViewerInventoryItem item)
        {
            if (item == null)
            {
                return "Inv_Invalid";
            }
            switch (item.getType())
            {
                case LLAssetType.EType.AT_OBJECT:
                    return "Inv_Object";
                case LLAssetType.EType.AT_GESTURE:
                    return "Inv_Gesture";
                case LLAssetType.EType.AT_BODYPART:
                case LLAssetType.EType.AT_CLOTHING:
                    return LLWearableType.getIconName((LLWearableType.EType)item.getWearableType());
                default:
                    return "Inv_Invalid";
            }
        }

        /// <summary>LLWearableItemsList's worn suffix ("(worn)" / attachment point).</summary>
        public static string wornSuffix(LLViewerInventoryItem item)
        {
            if (item == null)
            {
                return "";
            }
            if (item.getType() == LLAssetType.EType.AT_OBJECT)
            {
                AttachmentSnapshot.AttachedObject att = AttachmentSnapshot.getWornAttachment(item.getLinkedUUID());
                if (att != null)
                {
                    return AppearanceFloater.Format(AppearanceFloater.Trans("WornOnAttachmentPoint"), "ATTACHMENT_POINT",
                        AppearanceFloater.Trans(att.PointName ?? ""));
                }
                return "";
            }
            return LLAppearanceMgr.get_is_item_worn(item.getLinkedUUID()) ? AppearanceFloater.Trans("worn") : "";
        }
    }

    /// <summary>
    /// LLPanelAppearanceTab: the base of the Outfit Gallery / Outfits / Wearing tabs (filter, actions, menus).
    /// </summary>
    public abstract class LLPanelAppearanceTab : XuiPanelModel
    {
        protected readonly LLPanelOutfitsInventory mOwner;
        protected string mFilterSubString = "";

        protected LLPanelAppearanceTab(string name, LLPanelOutfitsInventory owner) : base(name)
        {
            mOwner = owner;
        }

        /// <summary>The menu file of the tab's sort button (null: none) and of its gear button.</summary>
        public virtual string SortMenu => null;
        public virtual string GearMenu => null;

        public virtual void setFilterSubString(string str)
        {
            mFilterSubString = str ?? "";
            onFilterSubStringChanged(mFilterSubString);
        }

        /// <summary>LLPanelAppearanceTab::checkFilterSubString: the sidepanel's filter applied when the tab shows.</summary>
        public void checkFilterSubString(string str)
        {
            if (!string.Equals(str ?? "", mFilterSubString, StringComparison.OrdinalIgnoreCase))
            {
                setFilterSubString(str);
            }
        }

        protected virtual void onFilterSubStringChanged(string str) { }
        public virtual void onOpen() { }
        public abstract bool isActionEnabled(string command);
        public virtual void updateAvatarComplexity(int complexity) { }
        internal virtual void dispose() { }

        protected bool matchesFilter(string name) =>
            mFilterSubString.Length == 0 || (name ?? "").IndexOf(mFilterSubString, StringComparison.OrdinalIgnoreCase) >= 0;

        /// <summary>The worn items of the COF as LLPanelWearing collects them (links resolved).</summary>
        protected static List<LLViewerInventoryItem> cofItems()
        {
            var cats = new List<LLViewerInventoryCategory>();
            var items = new List<LLViewerInventoryItem>();
            LLUUID cof = LLAppearanceMgr.instance()?.getCOF() ?? LLUUID.Null;
            if (cof.notNull())
            {
                LLInventoryModel.gInventory.collectDescendents(cof, cats, items, LLInventoryModel.EXCLUDE_TRASH);
            }
            return items;
        }
    }

    /// <summary>
    /// LLOutfitListBase / LLOutfitsList (panel_outfits_list.xml): one accordion tab per outfit folder of My Outfits,
    /// each with the outfit's items (LLWearableItemsList). Rows of list "outfits_accordion": outfit rows (id = the
    /// folder) and item rows (id = "folder:item", "parent" = the folder). Selection is one outfit or items of one.
    /// </summary>
    public class LLOutfitsList : LLPanelAppearanceTab
    {
        public const string Name = "outfitslist_tab";
        public const string List = "outfits_accordion";
        protected readonly LLInventoryCallbackObserver mObserver;
        protected readonly List<LLUUID> mOutfits = new List<LLUUID>();
        protected readonly HashSet<LLUUID> mExpanded = new HashSet<LLUUID>();
        protected LLUUID mSelectedOutfitUUID = LLUUID.Null;
        protected readonly List<LLUUID> mSelectedItems = new List<LLUUID>();
        protected bool mDirty = true;
        protected bool mTrashEnabled;
        protected string mSortMode = "alphabetical";
        protected bool mShowEntireOutfit;

        public LLOutfitsList(LLPanelOutfitsInventory owner) : this(Name, owner) { }

        protected LLOutfitsList(string name, LLPanelOutfitsInventory owner) : base(name, owner)
        {
            mObserver = new LLInventoryCallbackObserver(_ => mDirty = true);
            LLInventoryModel.gInventory.addObserver(mObserver);
            LLOutfitObserver o = LLOutfitObserver.instance();
            if (o != null)
            {
                o.BOFChanged += markDirty;
                o.COFChanged += markDirty;
            }
            mSortMode = OutfitAgentState.getBOOL("FSOutfitsSortNewestFirst", false) ? "newest_first" : "alphabetical";
            mShowEntireOutfit = OutfitAgentState.getBOOL("FSOutfitsShowEntireOutfitInSearch", false);
        }

        private void markDirty() => mDirty = true;

        internal override void dispose()
        {
            LLInventoryModel.gInventory.removeObserver(mObserver);
            LLOutfitObserver o = LLOutfitObserver.instance();
            if (o != null)
            {
                o.BOFChanged -= markDirty;
                o.COFChanged -= markDirty;
            }
        }

        public override string SortMenu => "menu_outfit_list_sort.xml";
        public override string GearMenu => "menu_outfit_gear.xml";

        public override void onOpen()
        {
            // LLOutfitListBase::onOpen: fetch My Outfits, then refreshList
            LLUUID outfits = LLInventoryModel.gInventory.findCategoryUUIDForType(LLFolderType.EType.FT_MY_OUTFITS);
            if (outfits.notNull())
            {
                LLViewerInventoryOps.fetch_descendents(outfits, true, true, false, null);
            }
            mDirty = true;
        }

        protected override void onIdle()
        {
            if (mDirty && Visible)
            {
                mDirty = false;
                refreshList();
            }
        }

        protected override void onFilterSubStringChanged(string str) => mDirty = true;

        /// <summary>LLOutfitListBase::refreshList: the outfit folders of My Outfits, sorted.</summary>
        protected virtual void refreshList()
        {
            mOutfits.Clear();
            LLUUID outfits = LLInventoryModel.gInventory.findCategoryUUIDForType(LLFolderType.EType.FT_MY_OUTFITS);
            if (outfits.isNull())
            {
                setRows(List, new List<JsonValue>());
                return;
            }
            var cats = new List<LLViewerInventoryCategory>();
            var items = new List<LLViewerInventoryItem>();
            LLInventoryModel.gInventory.collectDescendentsIf(outfits, cats, items, LLInventoryModel.EXCLUDE_TRASH,
                new LLIsFolderType(LLFolderType.EType.FT_OUTFIT));
            // folders directly under My Outfits only (LLOutfitListBase: getDirectDescendentsOf)
            cats.RemoveAll(c => c.getParentUUID() != outfits);
            sortOutfits(cats);
            foreach (LLViewerInventoryCategory c in cats)
            {
                mOutfits.Add(c.getUUID());
            }
            buildRows(cats);
        }

        protected virtual void sortOutfits(List<LLViewerInventoryCategory> cats)
        {
            if (mSortMode == "newest_first")
            {
                // FS: newest first by the outfit's newest item
                cats.Sort((a, b) => newestDate(b.getUUID()).CompareTo(newestDate(a.getUUID())));
            }
            else
            {
                cats.Sort((a, b) => string.Compare(a.getName(), b.getName(), StringComparison.OrdinalIgnoreCase));
            }
        }

        private static long newestDate(LLUUID cat)
        {
            var cats = new List<LLViewerInventoryCategory>();
            var items = new List<LLViewerInventoryItem>();
            LLInventoryModel.gInventory.collectDescendents(cat, cats, items, LLInventoryModel.EXCLUDE_TRASH);
            long newest = 0;
            foreach (LLViewerInventoryItem i in items)
            {
                newest = Math.Max(newest, i.getCreationDate());
            }
            return newest;
        }

        private void buildRows(List<LLViewerInventoryCategory> cats)
        {
            LLUUID base_outfit = LLAppearanceMgr.instance().getBaseOutfitUUID();
            var rows = new List<JsonValue>();
            foreach (LLViewerInventoryCategory cat in cats)
            {
                var cats2 = new List<LLViewerInventoryCategory>();
                var items = new List<LLViewerInventoryItem>();
                LLInventoryModel.gInventory.collectDescendents(cat.getUUID(), cats2, items, LLInventoryModel.EXCLUDE_TRASH);
                items.Sort((a, b) => string.Compare(a.getName(), b.getName(), StringComparison.OrdinalIgnoreCase));
                bool name_match = matchesFilter(cat.getName());
                var item_rows = new List<JsonValue>();
                foreach (LLViewerInventoryItem item in items)
                {
                    if (item.getType() == LLAssetType.EType.AT_TEXTURE)
                    {
                        continue; // the outfit's photo
                    }
                    bool match = (name_match && mShowEntireOutfit) || matchesFilter(item.getName());
                    if (mFilterSubString.Length > 0 && !match && !name_match)
                    {
                        continue;
                    }
                    JsonValue r = Row(cat.getUUID() + ":" + item.getUUID(), "name", item.getName(),
                        "suffix", LLAppearanceHelpers.wornSuffix(item));
                    r.Set("parent", cat.getUUID().ToString());
                    r.Set("icon", LLAppearanceHelpers.itemIcon(item));
                    r.Set("bold", LLAppearanceMgr.get_is_item_worn(item.getLinkedUUID()));
                    item_rows.Add(r);
                }
                if (mFilterSubString.Length > 0 && !name_match && item_rows.Count == 0)
                {
                    continue;
                }
                JsonValue o = Row(cat.getUUID().ToString(), "name", cat.getName());
                o.Set("kind", "outfit");
                o.Set("bold", cat.getUUID() == base_outfit);   // LLOutfitsList::highlightBaseOutfit
                o.Set("expanded", mExpanded.Contains(cat.getUUID()) || mFilterSubString.Length > 0);
                rows.Add(o);
                rows.AddRange(item_rows);
            }
            setRows(List, rows);
        }

        /// <summary>The accordion tab of the outfit opened (LLOutfitsList::expandOutfit / onOpenOutfit).</summary>
        public void expandOutfit(LLUUID id)
        {
            mExpanded.Add(id);
            mSelectedOutfitUUID = id;
            setSelected(List, new[] { id.ToString() });
            mDirty = true;
        }

        protected override void onAction(string action, JsonValue fields)
        {
            // the accordion tab opened / closed: {"row", "expanded"}
            if (action == "expand" && LLUUID.TryParse(fields["row"].AsString(), out LLUUID id))
            {
                if (fields["expanded"].AsBool())
                {
                    mExpanded.Add(id);
                }
                else
                {
                    mExpanded.Remove(id);
                }
            }
        }

        protected override void onSelect(string list, IReadOnlyList<string> ids)
        {
            mSelectedItems.Clear();
            mSelectedOutfitUUID = LLUUID.Null;
            foreach (string s in ids)
            {
                int colon = s.IndexOf(':');
                if (colon < 0)
                {
                    LLUUID.TryParse(s, out mSelectedOutfitUUID);
                }
                else
                {
                    LLUUID.TryParse(s.Substring(0, colon), out mSelectedOutfitUUID);
                    if (LLUUID.TryParse(s.Substring(colon + 1), out LLUUID item))
                    {
                        mSelectedItems.Add(item);
                    }
                }
            }
            mOwner.onTabSelectionChanged();
        }

        protected override void onDoubleClick(string list, string row)
        {
            // LLWearableItemsList double click: wear the item; an outfit tab: nothing (accordion toggles)
            int colon = row.IndexOf(':');
            if (colon > 0 && LLUUID.TryParse(row.Substring(colon + 1), out LLUUID item))
            {
                LLAppearanceHelpers.wear_multiple(new List<LLUUID> { item }, false);
            }
        }

        public bool hasItemSelected() => mSelectedItems.Count > 0;
        public LLUUID getSelectedOutfitUUID() => mSelectedOutfitUUID;

        /// <summary>LLOutfitsList::wearSelectedItems.</summary>
        public void wearSelectedItems()
        {
            if (mSelectedItems.Count == 0)
            {
                return;
            }
            LLAppearanceHelpers.wear_multiple(new List<LLUUID>(mSelectedItems), false);
        }

        public void setTrashEnabled(bool enabled) => mTrashEnabled = enabled;

        /// <summary>LLOutfitListBase::removeSelected: the "DeleteOutfits" question, then deleteSelectedOutfits.</summary>
        public void removeSelected()
        {
            LLUUID id = mSelectedOutfitUUID;
            if (id.isNull())
            {
                return;
            }
            AppearanceFloater.Host?.notify("DeleteOutfits", JsonValue.Object(), (option, _) =>
            {
                if (option == 0 && LLAppearanceHelpers.get_is_category_removable(id))
                {
                    LLAppearanceHelpers.removeCategory(id);
                    mDirty = true;
                }
            });
        }

        /// <summary>LLOutfitListBase::performAction.</summary>
        public void performAction(string action) => performAction(action, mSelectedOutfitUUID);

        protected void performAction(string action, LLUUID selected_outfit)
        {
            LLViewerInventoryCategory cat = LLInventoryModel.gInventory.getCategory(selected_outfit);
            if (cat == null)
            {
                return;
            }
            if (action == "replaceoutfit")
            {
                LLAppearanceMgr.instance().wearInventoryCategory(cat, false, false);
            }
            else if (action == "addtooutfit")
            {
                LLAppearanceMgr.instance().wearInventoryCategory(cat, false, true);
            }
            else if (action == "rename_outfit")
            {
                renameOutfit(selected_outfit);
            }
        }

        private static void renameOutfit(LLUUID id)
        {
            LLViewerInventoryCategory cat = LLInventoryModel.gInventory.getCategory(id);
            if (cat == null)
            {
                return;
            }
            AppearanceFloater.Host?.notify("RenameOutfit", AppearanceFloater.Args("NAME", cat.getName()), (option, text) =>
            {
                if (option == 0)
                {
                    LLAppearanceMgr.instance().renameOutfitTo(id, text);
                }
            });
        }

        /// <summary>LLOutfitListBase::isActionEnabled.</summary>
        public override bool isActionEnabled(string command)
        {
            LLUUID sel = mSelectedOutfitUUID;
            if (command == "delete")
            {
                return sel.notNull() && mSelectedItems.Count == 0 && LLAppearanceHelpers.get_is_category_removable(sel);
            }
            if (command == "rename")
            {
                return LLAppearanceHelpers.get_is_category_renameable(sel);
            }
            if (command == "save_outfit")
            {
                bool outfit_locked = LLAppearanceMgr.instance().isOutfitLocked();
                bool outfit_dirty = LLAppearanceMgr.instance().isOutfitDirty();
                // allow save only if outfit isn't locked and is dirty
                return !outfit_locked && outfit_dirty;
            }
            if (command == "wear")
            {
                if (LLAgentWearables.gAgentWearables.isCOFChangeInProgress())
                {
                    return false;
                }
                if (hasItemSelected())
                {
                    return canWearSelected();
                }
                // outfit selected
                return LLAppearanceHelpers.getCanReplaceCOF(sel);
            }
            if (command == "take_off")
            {
                // Enable "Take Off" if any of selected items can be taken off or the selected outfit contains items
                // that can be taken off.
                return hasItemSelected() && canTakeOffSelected()
                    || !hasItemSelected() && LLAppearanceHelpers.getCanRemoveFromCOF(sel);
            }
            if (command == "wear_add")
            {
                // *TODO: do we ever get here?
                return LLAppearanceHelpers.getCanAddToCOF(sel);
            }
            return false;
        }

        private bool canWearSelected()
        {
            if (!OutfitAgentState.isAgentAvatarValid)
            {
                return false;
            }
            foreach (LLUUID id in mSelectedItems)
            {
                if (LLAppearanceMgr.get_is_item_worn(id))
                {
                    return false;
                }
            }
            return mSelectedItems.Count > 0;
        }

        private bool canTakeOffSelected()
        {
            foreach (LLUUID id in mSelectedItems)
            {
                LLViewerInventoryItem item = LLInventoryModel.gInventory.getItem(id);
                if (item != null && LLAppearanceMgr.get_is_item_worn(item.getLinkedUUID()))
                {
                    return true;
                }
            }
            return false;
        }

        // ---- menus (menu_outfit_tab.xml / menu_outfit_gear.xml / menu_outfit_list_sort.xml) ------------------------

        public override string menuFor(string opener) => opener == "outfit" ? "menu_outfit_tab.xml"
            : opener == "item" ? "menu_wearable_list_item.xml" : opener == "gear" ? GearMenu
            : opener == "sort" ? SortMenu : null;

        public override void menuClick(string menu, string function, string parameter, string context)
        {
            LLUUID outfit = mSelectedOutfitUUID;
            if (context != null && LLUUID.TryParse(context, out LLUUID ctx))
            {
                outfit = ctx;
            }
            switch (function)
            {
                // LLOutfitContextMenu / LLOutfitListGearMenuBase
                case "Outfit.WearReplace":
                case "Gear.Wear":
                    performAction("replaceoutfit", outfit);
                    break;
                case "Outfit.WearAdd":
                case "Gear.WearAdd":
                    performAction("addtooutfit", outfit);
                    break;
                case "Outfit.TakeOff":
                case "Gear.TakeOff":
                    if (function == "Gear.TakeOff" && hasItemSelected())
                    {
                        LLAppearanceMgr.instance().removeItemsFromAvatar(new List<LLUUID>(mSelectedItems));
                    }
                    else
                    {
                        LLAppearanceMgr.instance().takeOffOutfit(outfit);
                    }
                    break;
                case "Outfit.Edit":
                    AppearanceFloater.showPanel("edit_outfit");
                    break;
                case "Outfit.Rename":
                case "Gear.Rename":
                    renameOutfit(outfit);
                    break;
                case "Outfit.Save":
                case "Gear.Save":
                    mOwner.saveOutfit(false);
                    break;
                case "Outfit.Delete":
                case "Gear.Delete":
                    mSelectedOutfitUUID = outfit;
                    removeSelected();
                    break;
                case "Sort.Expand":
                    mExpanded.UnionWith(mOutfits);
                    mDirty = true;
                    break;
                case "Sort.Collapse":
                    mExpanded.Clear();
                    mDirty = true;
                    break;
                case "Sort.OnSort":
                    onSortMenu(parameter);
                    break;
                // menu_wearable_list_item.xml on an item row
                case "Wearable.Wear":
                    LLAppearanceHelpers.wear_multiple(new List<LLUUID>(mSelectedItems), true);
                    break;
                case "Wearable.Add":
                    LLAppearanceHelpers.wear_multiple(new List<LLUUID>(mSelectedItems), false);
                    break;
                case "Wearable.TakeOffDetach":
                case "Clothing.TakeOff":
                case "Attachment.Detach":
                    LLAppearanceMgr.instance().removeItemsFromAvatar(new List<LLUUID>(mSelectedItems));
                    break;
                case "Wearable.CreateNew":
                    if (mSelectedItems.Count > 0)
                    {
                        LLViewerInventoryItem item = LLInventoryModel.gInventory.getItem(mSelectedItems[0]);
                        if (item != null)
                        {
                            LLAgentWearables.createWearable((LLWearableType.EType)item.getWearableType(), true);
                        }
                    }
                    break;
                case "Gear.Create":
                case "Outfit.Create":
                {
                    // LLOutfitListGearMenuBase::onCreate: a new wearable of the type, worn
                    LLWearableType.EType t = LLWearableType.typeNameToType(parameter);
                    if (t != LLWearableType.EType.WT_INVALID)
                    {
                        LLAgentWearables.createWearable(t, true);
                    }
                    break;
                }
            }
        }

        protected virtual void onSortMenu(string parameter)
        {
            switch (parameter)
            {
                case "alphabetical":
                    mSortMode = "alphabetical";
                    OutfitAgentStateSettings.setBOOL("FSOutfitsSortNewestFirst", false);
                    break;
                case "newest_first":
                    mSortMode = "newest_first";
                    OutfitAgentStateSettings.setBOOL("FSOutfitsSortNewestFirst", true);
                    break;
                case "show_entire_outfit":
                    mShowEntireOutfit = !mShowEntireOutfit;
                    OutfitAgentStateSettings.setBOOL("FSOutfitsShowEntireOutfitInSearch", mShowEntireOutfit);
                    break;
            }
            mDirty = true;
        }

        public override bool? menuQuery(string menu, string function, string parameter, string context)
        {
            if (function == "Sort.OnEnable")
            {
                switch (parameter)
                {
                    case "alphabetical": return mSortMode == "alphabetical";
                    case "newest_first": return mSortMode == "newest_first";
                    case "show_entire_outfit": return mShowEntireOutfit;
                    case "favorites_to_top": return false;
                }
            }
            if (function == "Outfit.OnEnable" || function == "Gear.OnEnable")
            {
                return onEnable(parameter, outfitOf(context));
            }
            if (function == "Outfit.OnVisible" || function == "Gear.OnVisible")
            {
                return onVisible(parameter, outfitOf(context));
            }
            return null;
        }

        private LLUUID outfitOf(string context) =>
            context != null && LLUUID.TryParse(context, out LLUUID id) ? id : mSelectedOutfitUUID;

        // LLOutfitContextMenu::onEnable / LLOutfitListGearMenuBase::onEnable
        private bool onEnable(string param, LLUUID outfit_cat_id)
        {
            switch (param)
            {
                case "rename": return LLAppearanceHelpers.get_is_category_renameable(outfit_cat_id);
                case "wear_replace":
                case "wear": return LLAppearanceHelpers.getCanReplaceCOF(outfit_cat_id);
                case "wear_add": return LLAppearanceHelpers.getCanAddToCOF(outfit_cat_id);
                case "take_off": return LLAppearanceHelpers.getCanRemoveFromCOF(outfit_cat_id);
                case "delete": return LLAppearanceHelpers.get_is_category_removable(outfit_cat_id);
            }
            return true;
        }

        // LLOutfitContextMenu::onVisible / LLOutfitListGearMenuBase::onVisible
        private bool onVisible(string param, LLUUID outfit_cat_id)
        {
            bool is_worn = LLAppearanceMgr.instance().getBaseOutfitUUID() == outfit_cat_id;
            switch (param)
            {
                case "edit": return is_worn;
                case "wear_replace":
                case "wear": return !is_worn;
                case "delete": return LLAppearanceHelpers.get_is_category_removable(outfit_cat_id);
                case "favorites_add":
                case "favorites_remove": return false; // CF: outfit favourites are not ported (red item)
            }
            return outfit_cat_id.notNull() || string.IsNullOrEmpty(param);
        }

        public override bool? menuItemVisible(string menu, string item, string context)
        {
            if (menu == "menu_wearable_list_item.xml")
            {
                return wearableItemVisible(item);
            }
            return null;
        }

        /// <summary>LLWearableItemsList::ContextMenu::updateItemsVisibility for the selected items.</summary>
        private bool? wearableItemVisible(string item)
        {
            int n_worn = 0, n_items = 0, n_clothes = 0, n_bodyparts = 0, n_objects = 0, n_already_worn = 0;
            foreach (LLUUID id in mSelectedItems)
            {
                LLViewerInventoryItem it = LLInventoryModel.gInventory.getItem(id);
                if (it == null)
                {
                    continue;
                }
                n_items++;
                bool worn = LLAppearanceMgr.get_is_item_worn(it.getLinkedUUID());
                if (worn) { n_worn++; n_already_worn++; }
                switch (it.getType())
                {
                    case LLAssetType.EType.AT_CLOTHING: n_clothes++; break;
                    case LLAssetType.EType.AT_BODYPART: n_bodyparts++; break;
                    case LLAssetType.EType.AT_OBJECT: n_objects++; break;
                }
            }
            bool can_be_worn = n_items > 0 && n_already_worn < n_items;
            switch (item)
            {
                case "wear_wear": return n_bodyparts == 0 && can_be_worn && n_objects == 0;
                case "wear_replace": return can_be_worn && (n_objects > 0 || n_bodyparts > 0);
                case "wear_add": return n_items == n_objects + n_clothes && can_be_worn;
                case "take_off_or_detach": return n_worn == n_items && n_worn > 0 && n_bodyparts == 0 && (n_objects == 0 || n_clothes == 0) && false;
                case "detach": return n_worn == n_items && n_objects == n_items && n_items > 0;
                case "take_off": return n_worn == n_items && n_clothes == n_items && n_items > 0;
                case "object_profile": return n_items == 1 && n_objects == 1;
                case "touch": return false;
                case "edit": return false;
                case "delete_from_outfit": return false;
                case "create_new": return n_items == 1 && (n_clothes == 1 || n_bodyparts == 1);
                case "favorites_add":
                case "favorites_remove": return false;
                case "show_original": return n_items == 1;
                case "--no options--": return n_items == 0;
            }
            return null;
        }

        public override void updateAvatarComplexity(int complexity)
        {
            setText("avatar_complexity_label", AppearanceFloater.Format(mOwner.getString("avatar_complexity_label"),
                "WEIGHT", complexity.ToString()));
        }
    }

    /// <summary>
    /// LLOutfitGallery (panel_outfit_gallery.xml): the outfit folders as thumbnail tiles (LLOutfitGalleryItem). Rows of
    /// list "gallery": id = the folder, cols name; image = the folder's thumbnail (getThumbnailUUID) or the outfit's
    /// texture link (the outfit photo).
    /// </summary>
    public sealed class LLOutfitGallery : LLOutfitsList
    {
        public new const string Name = "outfit_gallery_tab";
        public const string Gallery = "gallery_scroll_panel";
        private string mGallerySort = "by_name";
        private bool mImagesToTop;

        public LLOutfitGallery(LLPanelOutfitsInventory owner) : base(Name, owner)
        {
            mImagesToTop = OutfitAgentState.getBOOL("OutfitGallerySortByName", true) == false;
        }

        public override string SortMenu => "menu_outfit_gallery_sort.xml";
        public override string GearMenu => "menu_outfit_gear.xml";

        public override string menuFor(string opener) => opener == "outfit" ? "menu_gallery_outfit_tab.xml"
            : opener == "gear" ? GearMenu : opener == "sort" ? SortMenu : null;

        protected override void refreshList()
        {
            mOutfits.Clear();
            LLUUID outfits = LLInventoryModel.gInventory.findCategoryUUIDForType(LLFolderType.EType.FT_MY_OUTFITS);
            var rows = new List<JsonValue>();
            if (outfits.notNull())
            {
                LLInventoryModel.gInventory.getDirectDescendentsOf(outfits, out List<LLViewerInventoryCategory> cats, out _);
                cats = cats == null ? new List<LLViewerInventoryCategory>()
                    : cats.FindAll(c => c.getPreferredType() == LLFolderType.EType.FT_OUTFIT && matchesFilter(c.getName()));
                // LLOutfitGallery::reArrangeRows: by name, optionally images to the top
                cats.Sort((a, b) =>
                {
                    if (mImagesToTop)
                    {
                        bool ia = imageOf(a).notNull(), ib = imageOf(b).notNull();
                        if (ia != ib) return ia ? -1 : 1;
                    }
                    return string.Compare(a.getName(), b.getName(), StringComparison.OrdinalIgnoreCase);
                });
                LLUUID base_outfit = LLAppearanceMgr.instance().getBaseOutfitUUID();
                foreach (LLViewerInventoryCategory c in cats)
                {
                    mOutfits.Add(c.getUUID());
                    JsonValue r = Row(c.getUUID().ToString(), "name", c.getName());
                    LLUUID img = imageOf(c);
                    if (img.notNull())
                    {
                        r.Set("image", img.ToString());
                    }
                    r.Set("worn", c.getUUID() == base_outfit);   // LLOutfitGalleryItem::setOutfitWorn
                    rows.Add(r);
                }
            }
            setRows(Gallery, rows);
            setVisible("no_outfits_txt", rows.Count == 0);
        }

        /// <summary>LLOutfitGallery::getPhotoAssetId: the folder's thumbnail, else the outfit's texture link.</summary>
        private static LLUUID imageOf(LLViewerInventoryCategory c)
        {
            LLUUID thumb = c.getThumbnailUUID();
            if (thumb.notNull())
            {
                return thumb;
            }
            var cats = new List<LLViewerInventoryCategory>();
            var items = new List<LLViewerInventoryItem>();
            LLInventoryModel.gInventory.collectDescendents(c.getUUID(), cats, items, LLInventoryModel.EXCLUDE_TRASH);
            foreach (LLViewerInventoryItem i in items)
            {
                LLViewerInventoryItem linked = i.getLinkedItem() ?? i;
                if (linked.getActualType() == LLAssetType.EType.AT_TEXTURE)
                {
                    return linked.getAssetUUID();
                }
            }
            return LLUUID.Null;
        }

        protected override void onDoubleClick(string list, string row)
        {
            // LLOutfitGalleryItem::handleDoubleClick: wear the outfit
            if (LLUUID.TryParse(row, out LLUUID id))
            {
                performAction("replaceoutfit", id);
            }
        }

        /// <summary>LLOutfitGallery::wearSelectedOutfit.</summary>
        public void wearSelectedOutfit()
        {
            LLAppearanceMgr.instance().replaceCurrentOutfit(getSelectedOutfitUUID());
        }

        protected override void onSortMenu(string parameter)
        {
            if (parameter == "images_to_top")
            {
                mImagesToTop = !mImagesToTop;
            }
            else if (parameter == "by_name")
            {
                mImagesToTop = false;
            }
            OutfitAgentStateSettings.setBOOL("OutfitGallerySortByName", !mImagesToTop);
            mDirty = true;
        }

        public override bool? menuQuery(string menu, string function, string parameter, string context)
        {
            if (function == "Sort.OnEnable")
            {
                switch (parameter)
                {
                    case "images_to_top": return mImagesToTop;
                    case "by_name": return !mImagesToTop;
                    case "favorites_to_top": return false;
                }
            }
            return base.menuQuery(menu, function, parameter, context);
        }
    }

    /// <summary>
    /// LLPanelWearing (panel_wearing.xml): the COF's worn items (LLWearableItemsList "cof_items_list") and the
    /// temporary attachments list ("temp_attachments_list"), with menu_wearing_tab / menu_wearing_gear.
    /// </summary>
    public sealed class LLPanelWearing : LLPanelAppearanceTab
    {
        public const string Name = "cof_tab";
        private const string ItemsList = "cof_items_list";
        private const string TempList = "temp_attachments_list";
        private readonly LLInventoryCallbackObserver mObserver;
        private bool mDirty = true;
        private bool mIsInitialized;
        private readonly List<LLUUID> mSelected = new List<LLUUID>();
        private readonly List<LLUUID> mSelectedTemp = new List<LLUUID>();
        private readonly LLTimer mTempTimer = new LLTimer();
        private int mTempCount = -1;

        public LLPanelWearing(LLPanelOutfitsInventory owner) : base(Name, owner)
        {
            mObserver = new LLInventoryCallbackObserver(_ => mDirty = true);
            LLInventoryModel.gInventory.addObserver(mObserver);
            mTempTimer.start();
        }

        internal override void dispose() => LLInventoryModel.gInventory.removeObserver(mObserver);

        public override string GearMenu => "menu_wearing_gear.xml";

        public override void onOpen()
        {
            if (!mIsInitialized)
            {
                // LLPanelWearing::onOpen: the COF fetch, then the list
                LLViewerInventoryOps.fetch_cof(new LLBoostFuncInventoryCallback(_ => mDirty = true));
                mIsInitialized = true;
            }
            mDirty = true;
        }

        protected override void onFilterSubStringChanged(string str) => mDirty = true;

        protected override void onIdle()
        {
            if (mTempTimer.getElapsedTimeF32() >= 1f)
            {
                mTempTimer.reset();
                int n = LLAgentWearables.getTempAttachments().Count;
                if (n != mTempCount)
                {
                    mTempCount = n;
                    mDirty = true;
                }
            }
            if (!mDirty || !Visible)
            {
                return;
            }
            mDirty = false;
            // LLWearableItemsList::updateList(cof_id): body parts, clothing (by layer order), attachments
            List<LLViewerInventoryItem> items = cofItems();
            items.RemoveAll(i => i.getActualType() == LLAssetType.EType.AT_LINK_FOLDER || !matchesFilter(i.getName()));
            items.Sort(compareWorn);
            var rows = new List<JsonValue>();
            foreach (LLViewerInventoryItem item in items)
            {
                JsonValue r = Row(item.getUUID().ToString(), "name", item.getName(), "suffix", LLAppearanceHelpers.wornSuffix(item));
                r.Set("icon", LLAppearanceHelpers.itemIcon(item));
                rows.Add(r);
            }
            setRows(ItemsList, rows);
            // the temp attachments (getAttachedObjects with isTempAttachment)
            var temp_rows = new List<JsonValue>();
            foreach (AttachmentSnapshot.AttachedObject o in LLAgentWearables.getTempAttachments())
            {
                // CF: the object names come from the attachment snapshot's point; the object name request
                // (LLPanelWearing's mAttachmentsMap names) is part of the red "object names" item
                JsonValue r = Row(o.ObjectID.ToString(), "text", AppearanceFloater.Trans(o.PointName ?? ""), "weight", "");
                r.Set("icon", "Inv_Object");
                temp_rows.Add(r);
            }
            setRows(TempList, temp_rows);
            setVisible("tab_temp_attachments", temp_rows.Count > 0);
        }

        // LLWearableItemsList::LLWearableItemTypeNameComparator: type order, then layer order, then name
        private static int compareWorn(LLViewerInventoryItem a, LLViewerInventoryItem b)
        {
            int oa = order(a), ob = order(b);
            if (oa != ob)
            {
                return oa.CompareTo(ob);
            }
            return string.Compare(a.getName(), b.getName(), StringComparison.OrdinalIgnoreCase);
        }

        private static int order(LLViewerInventoryItem i)
        {
            switch (i.getType())
            {
                case LLAssetType.EType.AT_BODYPART: return i.getWearableType();
                case LLAssetType.EType.AT_CLOTHING: return 100 + i.getWearableType();
                case LLAssetType.EType.AT_OBJECT: return 1000;
                default: return 2000;
            }
        }

        protected override void onSelect(string list, IReadOnlyList<string> ids)
        {
            List<LLUUID> into = list == TempList ? mSelectedTemp : mSelected;
            into.Clear();
            foreach (string s in ids)
            {
                if (LLUUID.TryParse(s, out LLUUID id))
                {
                    into.Add(id);
                }
            }
            mOwner.onTabSelectionChanged();
        }

        public override bool isActionEnabled(string command)
        {
            if (command == "save_outfit")
            {
                bool outfit_locked = LLAppearanceMgr.instance().isOutfitLocked();
                bool outfit_dirty = LLAppearanceMgr.instance().isOutfitDirty();
                // allow save only if outfit isn't locked and is dirty
                return !outfit_locked && outfit_dirty;
            }
            if (command == "take_off")
            {
                foreach (LLUUID id in mSelected)
                {
                    if (LLAppearanceHelpers.get_is_item_removable(id) || LLAppearanceMgr.get_is_item_worn(linked(id)))
                    {
                        return true;
                    }
                }
                return false;
            }
            return false;
        }

        private static LLUUID linked(LLUUID id) => LLInventoryModel.gInventory.getLinkedItemID(id);

        public override string menuFor(string opener) => opener == "item" ? "menu_wearing_tab.xml"
            : opener == "gear" ? GearMenu : null;

        public override void menuClick(string menu, string function, string parameter, string context)
        {
            var linked_ids = new List<LLUUID>();
            foreach (LLUUID id in mSelected)
            {
                linked_ids.Add(linked(id));
            }
            switch (function)
            {
                case "Wearing.TakeOff":
                case "Wearing.TakeOffDetach":
                case "Wearing.Detach":
                case "Gear.TakeOff":
                    LLAppearanceMgr.instance().removeItemsFromAvatar(new List<LLUUID>(mSelected));
                    break;
                case "Wearing.EditOutfit":
                case "Gear.EditOutfit":
                    AppearanceFloater.showPanel("edit_outfit");
                    break;
                case "Gear.Copy":
                    // LLWearingGearMenu::onCopy: the worn list as text (Unity owns the clipboard)
                    copyRequested = buildCopyText();
                    break;
            }
        }

        /// <summary>The text the gear menu's "Copy outfit list" asked to put on the clipboard (Unity takes it).</summary>
        public string copyRequested { get; set; }

        private string buildCopyText()
        {
            var sb = new System.Text.StringBuilder();
            foreach (JsonValue r in getRows(ItemsList))
            {
                sb.Append(r["cols"]["name"].AsString()).Append('\n');
            }
            return sb.ToString();
        }

        public override bool? menuQuery(string menu, string function, string parameter, string context)
        {
            if (function == "Gear.OnEnable")
            {
                switch (parameter)
                {
                    case "take_off": return isActionEnabled("take_off");
                    case "touch_attach":
                    case "edit_item": return false;
                }
            }
            return null;
        }

        public override bool? menuItemVisible(string menu, string item, string context)
        {
            if (menu != "menu_wearing_tab.xml")
            {
                return null;
            }
            // LLWearingContextMenu::updateMenuItemsVisibility
            int n_clothes = 0, n_bodyparts = 0, n_attachments = 0, n = 0;
            foreach (LLUUID id in mSelected)
            {
                LLViewerInventoryItem it = LLInventoryModel.gInventory.getItem(id);
                if (it == null) continue;
                n++;
                switch (it.getType())
                {
                    case LLAssetType.EType.AT_CLOTHING: n_clothes++; break;
                    case LLAssetType.EType.AT_BODYPART: n_bodyparts++; break;
                    case LLAssetType.EType.AT_OBJECT: n_attachments++; break;
                }
            }
            bool allow_detach = n_attachments > 0 && n_attachments == n;
            bool allow_take_off = n_clothes > 0 && n_clothes == n;
            switch (item)
            {
                case "touch_attach":
                case "edit_item": return n == 1 && n_attachments == 1;
                case "take_off": return allow_take_off;
                case "detach": return allow_detach;
                case "take_off_or_detach": return n > 0 && n_bodyparts == 0 && !allow_take_off && !allow_detach;
                case "edit_outfit_separator":
                case "edit_outfit": return true;
                case "favorites_add":
                case "favorites_remove": return false;
                case "show_original": return n == 1;
            }
            return null;
        }

        public override void updateAvatarComplexity(int complexity)
        {
            setText("avatar_complexity_label", AppearanceFloater.Format(mOwner.getString("avatar_complexity_label"),
                "WEIGHT", complexity.ToString()));
        }
    }
}
