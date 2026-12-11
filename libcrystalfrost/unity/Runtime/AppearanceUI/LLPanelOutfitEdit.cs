// Part of libcrystalfrost.
// This library is derived from the Firestorm viewer (newview/llpaneloutfitedit.cpp, llcofwearables.cpp,
// llwearableitemslist.cpp) and is licensed under the GNU Lesser General Public License, version 2.1
// (see LICENSE in the package root).
using System;
using System.Collections.Generic;
using CrystalFrost.Runtime.Appearance;
using CrystalFrost.Runtime.Inventory;
using CrystalFrost.Runtime.Outfits;
using CrystalFrost.Runtime.Teleport;
using CrystalFrost.Runtime.UI.Model;
using CrystalFrost.Runtime.UI.Xui;

namespace CrystalFrost.Runtime.AppearanceUI
{
    /// <summary>
    /// LLCOFWearables (panel_cof_wearables.xml in "cof_wearables_list"): the worn clothing (with "add" dummies of the
    /// types not worn), attachments and body parts. Rows: id = the COF link's id, or "dummy:&lt;type&gt;"; cols name and
    /// suffix; flags show_delete / show_edit / show_lock / show_up / show_down / show_add (the item panels' buttons).
    /// Row button presses arrive as action "row_button" {list, row, button: delete|edit|up|down|add}.
    /// </summary>
    public sealed class LLCOFWearables : XuiPanelModel
    {
        public const string Name = "cof_wearables_list";
        public const string Clothing = "list_clothing";
        public const string Attachments = "list_attachments";
        public const string BodyParts = "list_body_parts";
        private const string Tabs = "wearable_accordion";

        private readonly LLPanelOutfitEdit mOwner;
        private string mSelectedList;
        private string mSelectedRow;

        public LLCOFWearables(LLPanelOutfitEdit owner) : base(Name)
        {
            mOwner = owner;
        }

        /// <summary>LLCOFWearables::refresh: the three lists from the COF (the selection kept).</summary>
        public void refresh()
        {
            LLUUID cof_id = LLAppearanceMgr.instance().getCOF();
            if (cof_id.isNull() || LLInventoryModel.gInventory.getCategory(cof_id) == null)
            {
                return;
            }
            var cats = new List<LLViewerInventoryCategory>();
            var cof_items = new List<LLViewerInventoryItem>();
            LLInventoryModel.gInventory.collectDescendents(cof_id, cats, cof_items, LLInventoryModel.EXCLUDE_TRASH);
            populateAttachmentsAndBodypartsLists(cof_items);
            populateClothingList(cof_items);
            setAttachmentsTitle();
        }

        private static bool allowModify(LLViewerInventoryItem item)
        {
            LLViewerInventoryItem linked = item.getLinkedItem() ?? item;
            return linked.allowModifyBy(LLInventoryModel.gInventory.getAgentID());
        }

        private void populateAttachmentsAndBodypartsLists(List<LLViewerInventoryItem> cof_items)
        {
            var attachments = new List<JsonValue>();
            var bodyparts = new List<JsonValue>();
            var att_items = new List<LLViewerInventoryItem>();
            var bp_items = new List<LLViewerInventoryItem>();
            foreach (LLViewerInventoryItem item in cof_items)
            {
                if (item == null)
                {
                    continue;
                }
                if (item.getType() == LLAssetType.EType.AT_OBJECT)
                {
                    att_items.Add(item);
                }
                else if (item.getType() == LLAssetType.EType.AT_BODYPART)
                {
                    bp_items.Add(item);
                }
            }
            // LLFlatListView's sort: by name (attachments), by wearable type (body parts)
            att_items.Sort((a, b) => string.Compare(a.getName(), b.getName(), StringComparison.OrdinalIgnoreCase));
            bp_items.Sort((a, b) => a.getWearableType().CompareTo(b.getWearableType()));
            foreach (LLViewerInventoryItem item in att_items)
            {
                // buildAttachemntListItem: LLPanelDeletableWearableListItem
                JsonValue r = Row(item.getUUID().ToString(), "name", item.getName(), "suffix", LLAppearanceHelpers.wornSuffix(item));
                r.Set("icon", "Inv_Object");
                r.Set("show_delete", true);
                attachments.Add(r);
            }
            foreach (LLViewerInventoryItem item in bp_items)
            {
                // buildBodypartListItem: lock / edit (no delete for body parts: LLPanelBodyPartsListItem)
                bool allow_modify = allowModify(item);
                JsonValue r = Row(item.getUUID().ToString(), "name", item.getName());
                r.Set("icon", LLAppearanceHelpers.itemIcon(item));
                r.Set("show_lock", !allow_modify);
                r.Set("show_edit", allow_modify);
                bodyparts.Add(r);
            }
            setRows(Attachments, attachments);
            setRows(BodyParts, bodyparts);
        }

        private void populateClothingList(List<LLViewerInventoryItem> cof_items)
        {
            var by_type = new List<LLViewerInventoryItem>[(int)LLWearableType.EType.WT_COUNT];
            foreach (LLViewerInventoryItem item in cof_items)
            {
                if (item != null && item.getType() == LLAssetType.EType.AT_CLOTHING)
                {
                    int t = item.getWearableType();
                    if (t >= 0 && t < by_type.Length)
                    {
                        (by_type[t] ??= new List<LLViewerInventoryItem>()).Add(item);
                    }
                }
            }
            var rows = new List<JsonValue>();
            for (int type = (int)LLWearableType.EType.WT_SHIRT; type < (int)LLWearableType.EType.WT_COUNT; type++)
            {
                List<LLViewerInventoryItem> list = by_type[type];
                if (list == null || list.Count == 0)
                {
                    continue;
                }
                // sortItemsByActualDescription: the link descriptions carry the layer order
                list.Sort((a, b) => string.CompareOrdinal(a.getActualDescription(), b.getActualDescription()));
                int size = list.Count;
                for (int i = size; i != 0; --i)
                {
                    LLViewerInventoryItem item = list[i - 1];
                    bool first = i == size, last = i == 1;
                    bool allow_modify = allowModify(item);
                    JsonValue r = Row(item.getUUID().ToString(), "name", item.getName());
                    r.Set("icon", LLAppearanceHelpers.itemIcon(item));
                    r.Set("show_lock", !allow_modify);
                    r.Set("show_edit", allow_modify);
                    r.Set("show_delete", true);
                    r.Set("show_up", !first);
                    r.Set("show_down", !last);
                    r.Set("separator", last);
                    if (!(first && last))
                    {
                        r.Set("tooltip", AppearanceFloater.Trans("ReorderClothingTooltip"));
                    }
                    rows.Add(r);
                }
            }
            // addClothingTypesDummies: "Add <type>" rows for the types not worn
            for (int type = (int)LLWearableType.EType.WT_SHIRT; type < (int)LLWearableType.EType.WT_COUNT; type++)
            {
                if (by_type[type] != null && by_type[type].Count > 0)
                {
                    continue;
                }
                LLWearableType.EType w_type = (LLWearableType.EType)type;
                JsonValue r = Row("dummy:" + type, "name", AppearanceFloater.Trans(LLWearableType.getTypeName(w_type)));
                r.Set("icon", LLWearableType.getIconName(w_type));
                r.Set("dummy", true);
                r.Set("show_add", true);
                rows.Add(r);
            }
            setRows(Clothing, rows);
        }

        // setAttachmentsTitle: "Attachments (n of max)"
        private void setAttachmentsTitle()
        {
            int count = getRows(Attachments).Count;
            setProperty("tab_attachments", "tab_title", JsonValue.String(AppearanceFloater.Format(
                AppearanceFloater.Trans("Attachments") + " ([COUNT])", "COUNT", count.ToString())));
        }

        protected override void onSelect(string list, IReadOnlyList<string> ids)
        {
            // onSelectionChange: one list holds the selection
            foreach (string other in new[] { Clothing, Attachments, BodyParts })
            {
                if (other != list && getSelected(other).Count > 0)
                {
                    setSelected(other, null);
                }
            }
            mSelectedList = list;
            mSelectedRow = ids.Count > 0 ? ids[0] : null;
            mOwner.filterWearablesBySelectedItem();
        }

        protected override void onAction(string action, JsonValue fields)
        {
            if (action != "row_button")
            {
                return;
            }
            mSelectedList = fields["list"].AsString();
            mSelectedRow = fields["row"].AsString();
            setSelected(mSelectedList, new[] { mSelectedRow });
            switch (fields["button"].AsString())
            {
                case "delete": mOwner.onRemoveFromOutfitClicked(); break;
                case "edit": mOwner.onEditWearableClicked(); break;
                case "up": mOwner.moveWearable(false); break;      // mMoveWearableFurther
                case "down": mOwner.moveWearable(true); break;     // mMoveWearableCloser
                case "add": mOwner.onAddWearableClicked(); break;
            }
        }

        public LLUUID getSelectedUUID() =>
            mSelectedRow != null && LLUUID.TryParse(mSelectedRow, out LLUUID id) ? id : LLUUID.Null;

        public List<LLUUID> getSelectedUUIDs()
        {
            var ids = new List<LLUUID>();
            if (mSelectedList != null)
            {
                foreach (string s in getSelected(mSelectedList))
                {
                    if (LLUUID.TryParse(s, out LLUUID id))
                    {
                        ids.Add(id);
                    }
                    else if (s.StartsWith("dummy:", StringComparison.Ordinal))
                    {
                        ids.Add(LLUUID.Null);
                    }
                }
            }
            return ids;
        }

        /// <summary>The selected row is an "add" dummy: its wearable type (WT_NONE otherwise).</summary>
        public LLWearableType.EType getSelectedDummyType()
        {
            if (mSelectedRow != null && mSelectedRow.StartsWith("dummy:", StringComparison.Ordinal)
                && int.TryParse(mSelectedRow.Substring(6), out int t))
            {
                return (LLWearableType.EType)t;
            }
            return LLWearableType.EType.WT_NONE;
        }

        /// <summary>getExpandedAccordionAssetType / getSelectedAccordionAssetType: the shown tab's asset type.</summary>
        public LLAssetType.EType getExpandedAccordionAssetType()
        {
            switch (AppearanceFloater.Host?.currentTab(Tabs))
            {
                case "tab_clothing": return LLAssetType.EType.AT_CLOTHING;
                case "tab_attachments": return LLAssetType.EType.AT_OBJECT;
                case "tab_body_parts": return LLAssetType.EType.AT_BODYPART;
                default: return LLAssetType.EType.AT_NONE;
            }
        }

        /// <summary>LLCOFWearables::expandDefaultAccordionTab: the clothing tab.</summary>
        public void expandDefaultAccordionTab() => AppearanceFloater.Host?.selectTab(Tabs, "tab_clothing");

        /// <summary>LLCOFWearables::selectClothing: the type's first item, else its dummy.</summary>
        public void selectClothing(LLWearableType.EType clothing_type)
        {
            foreach (JsonValue r in getRows(Clothing))
            {
                string id = r["id"].AsString();
                if (id == "dummy:" + (int)clothing_type)
                {
                    setSelected(Clothing, new[] { id });
                    mSelectedList = Clothing;
                    mSelectedRow = id;
                    return;
                }
                if (LLUUID.TryParse(id, out LLUUID uuid))
                {
                    LLViewerInventoryItem item = LLInventoryModel.gInventory.getItem(uuid);
                    if (item != null && item.getWearableType() == (int)clothing_type)
                    {
                        setSelected(Clothing, new[] { id });
                        mSelectedList = Clothing;
                        mSelectedRow = id;
                        return;
                    }
                }
            }
        }

        public bool hasSelection => mSelectedRow != null;

        // the context menus: menu_cof_clothing / menu_cof_attachment / menu_cof_body_part (LLCOFWearables::onListRightClick)
        public override string menuFor(string opener)
        {
            switch (opener)
            {
                case Clothing: return getSelectedDummyType() == LLWearableType.EType.WT_NONE ? "menu_cof_clothing.xml" : null;
                case Attachments: return "menu_cof_attachment.xml";
                case BodyParts: return "menu_cof_body_part.xml";
            }
            return null;
        }

        public override void menuClick(string menu, string function, string parameter, string context)
        {
            LLUUID selected = getSelectedUUID();
            switch (function)
            {
                case "Clothing.TakeOff":
                case "Attachment.Detach":
                    LLAppearanceMgr.instance().removeItemsFromAvatar(getSelectedUUIDs());
                    break;
                case "Clothing.Edit":
                case "BodyPart.Edit":
                    mOwner.onEditWearableClicked();
                    break;
                case "Clothing.Replace":
                case "BodyPart.Replace":
                    mOwner.onReplaceMenuItemClicked(selected);
                    break;
                case "Clothing.Create":
                case "BodyPart.Create":
                {
                    LLViewerInventoryItem item = LLInventoryModel.gInventory.getLinkedItem(selected);
                    if (item != null)
                    {
                        LLAgentWearables.createWearable((LLWearableType.EType)item.getWearableType(), true);
                    }
                    break;
                }
            }
        }

        public override bool? menuQuery(string menu, string function, string parameter, string context)
        {
            List<LLUUID> ids = getSelectedUUIDs();
            switch (function)
            {
                case "Clothing.OnEnable":
                    // CofClothingContextMenu::onEnable
                    if (parameter == "take_off") return ids.Count > 0 && LLAppearanceMgr.get_is_item_worn(linked(ids[0]));
                    if (parameter == "edit") return ids.Count == 1 && LLAgentWearables.gAgentWearables.isWearableModifiable(ids[0]);
                    if (parameter == "replace") return ids.Count == 1;
                    if (parameter == "create") return ids.Count == 1;
                    return true;
                case "BodyPart.OnEnable":
                    if (parameter == "edit") return ids.Count == 1 && LLAgentWearables.gAgentWearables.isWearableModifiable(ids[0]);
                    if (parameter == "create") return ids.Count == 1;
                    return true;
                case "Attachment.OnEnable":
                    // touch / edit need the object selection tools (LLSelectMgr): red items in the window
                    return parameter == "detach" || false;
            }
            return null;
        }

        private static LLUUID linked(LLUUID id) => LLInventoryModel.gInventory.getLinkedItemID(id);
    }

    /// <summary>
    /// LLPanelOutfitEdit (panel_outfit_edit.xml, "outfit_edit"): the COF lists, the "Add More..." panel (the wearable
    /// list view with its type filter; the folder view is Firestorm's LLInventoryPanel), save / save as / revert.
    /// The add panel's list is "list_view" (rows of inventory items, id = item id).
    /// </summary>
    public sealed class LLPanelOutfitEdit : XuiPanelModel
    {
        public const string Name = "panel_outfit_edit";
        private const string SAVE_BTN = "save_btn";
        private const string REVERT_BTN = "revert_btn";
        private const string ListView = "list_view";
        private const int LVIT_ALL = 0, LVIT_CLOTHING = 1, LVIT_BODYPART = 2, LVIT_ATTACHMENT = 3, LVIT_SHAPE = 4;

        private readonly LLSidepanelAppearance mParent;
        private readonly XuiNode mXui;
        public readonly LLCOFWearables mCOFWearables;
        private readonly List<(string label, Func<LLViewerInventoryItem, bool> collector)> mListViewItemTypes =
            new List<(string, Func<LLViewerInventoryItem, bool>)>();
        private int mListFilter = LVIT_ALL;
        private string mSearchString = "";
        private bool mInitialized;
        private bool mAddWearablesVisible;
        private bool mFilterVisible;
        private bool mDirty = true;
        private readonly List<LLUUID> mAddSelection = new List<LLUUID>();
        private readonly LLInventoryCallbackObserver mObserver;

        public LLPanelOutfitEdit(LLSidepanelAppearance parent) : base(Name)
        {
            mParent = parent;
            mXui = XuiFiles.Get("panel_outfit_edit.xml");
            mCOFWearables = AddChild(new LLCOFWearables(this));
            mObserver = new LLInventoryCallbackObserver(_ => mDirty = true);
            LLInventoryModel.gInventory.addObserver(mObserver);
            LLOutfitObserver o = LLOutfitObserver.instance();
            if (o != null)
            {
                o.COFChanged += onCOFChanged;
                o.BOFChanged += updateVerbs;
                o.OutfitLockChanged += updateVerbs;
            }
            LLAgentWearables.gAgentWearables.addLoadingStartedCallback(onLoadingStarted);
            LLAgentWearables.gAgentWearables.addLoadedCallback(onLoaded);
            postBuild();
        }

        private void onLoadingStarted() => onOutfitChanging(true);
        private void onLoaded() => onOutfitChanging(false);

        internal void dispose()
        {
            LLInventoryModel.gInventory.removeObserver(mObserver);
            LLOutfitObserver o = LLOutfitObserver.instance();
            if (o != null)
            {
                o.COFChanged -= onCOFChanged;
                o.BOFChanged -= updateVerbs;
                o.OutfitLockChanged -= updateVerbs;
            }
        }

        private string getString(string name) => mXui?.String(name, name) ?? name;

        private static Func<LLViewerInventoryItem, bool> OfAssetType(LLAssetType.EType t) =>
            i => i.getActualType() == t;

        private void postBuild()
        {
            // the list view's filters, in EListViewItemType order
            mListViewItemTypes.Add((getString("Filter.All"), i => !i.getIsLinkType() && (i.getType() == LLAssetType.EType.AT_CLOTHING
                || i.getType() == LLAssetType.EType.AT_BODYPART || i.getType() == LLAssetType.EType.AT_OBJECT)));
            mListViewItemTypes.Add((getString("Filter.Clothing"), OfAssetType(LLAssetType.EType.AT_CLOTHING)));
            mListViewItemTypes.Add((getString("Filter.Bodyparts"), OfAssetType(LLAssetType.EType.AT_BODYPART)));
            mListViewItemTypes.Add((getString("Filter.Objects"), i => !i.getIsLinkType() && i.getType() == LLAssetType.EType.AT_OBJECT));
            for (int t = 0; t < (int)LLWearableType.EType.WT_COUNT; t++)
            {
                int wt = t;
                // LLFindActualWearablesOfType: non-link wearables of the type
                mListViewItemTypes.Add((AppearanceFloater.Trans(LLWearableType.getTypeName((LLWearableType.EType)t)),
                    i => !i.getIsLinkType() && i.isWearableType() && i.getWearableType() == wt));
            }
            var items = JsonValue.Array();
            foreach ((string label, Func<LLViewerInventoryItem, bool> _) in mListViewItemTypes)
            {
                items.Add(JsonValue.String(label));
            }
            setProperty("list_view_filter_combobox", "items", items);
            setIndex("list_view_filter_combobox", 0);
            // the folder view (LLInventoryPanel inside the editor) is not ported: list view only
            setVisible("folder_view", false);
            setVisible("folder_view_filter_combobox", false);
            showAddWearablesPanel(false);
        }

        public void onOpen()
        {
            if (!mInitialized)
            {
                displayCurrentOutfit();
                mInitialized = true;
            }
            update();
        }

        private void displayCurrentOutfit()
        {
            updateCurrentOutfitName();
            update();
        }

        private void update()
        {
            mCOFWearables.refresh();
            updateVerbs();
        }

        private void onCOFChanged() => update();

        protected override void onVisibilityChange(bool visible)
        {
            // onVisibilityChanged: the add panel closes, selection resets
            showAddWearablesPanel(false);
            mAddSelection.Clear();
            setSelected(ListView, null);
            if (visible)
            {
                update();
            }
        }

        protected override void onIdle()
        {
            if (mDirty && Visible)
            {
                mDirty = false;
                mCOFWearables.refresh();
                if (mAddWearablesVisible)
                {
                    populateListView();
                }
                updateVerbs();
            }
        }

        public void resetAccordionState() => mCOFWearables.expandDefaultAccordionTab();

        private void updateCurrentOutfitName()
        {
            setText("curr_outfit_name", LLAppearanceMgr.instance().getBaseOutfitName(out string name) ? name : getString("No Outfit"));
        }

        private void updateVerbs()
        {
            bool outfit_is_dirty = LLAppearanceMgr.instance().isOutfitDirty();
            bool outfit_locked = LLAppearanceMgr.instance().isOutfitLocked();
            bool has_baseoutfit = LLAppearanceMgr.instance().getBaseOutfitUUID().notNull();
            setEnabled(SAVE_BTN, !outfit_locked && outfit_is_dirty);
            setEnabled(REVERT_BTN, outfit_is_dirty && has_baseoutfit);
            setText("status", getString(outfit_is_dirty ? "unsaved_changes" : "now_editing"));
            updateCurrentOutfitName();
            updatePlusButton();
        }

        private void onOutfitChanging(bool started) => setVisible("edit_outfit_loading_indicator", started);

        // ---- input -----------------------------------------------------------------------------------------------------

        protected override void onButton(string name)
        {
            switch (name)
            {
                case "back_btn":
                    mParent.showOutfitsInventoryPanel();
                    break;
                case SAVE_BTN:
                    mParent.mPanelOutfitsInventory.saveOutfit(false);
                    break;
                case "save_as_btn":
                    mParent.mPanelOutfitsInventory.saveOutfit(true);
                    break;
                case REVERT_BTN:
                    // LLAppearanceMgr::wearBaseOutfit
                    LLAppearanceMgr.instance().wearBaseOutfit();
                    break;
                case "show_add_wearables_btn":
                    onAddMoreButtonClicked();
                    break;
                case "filter_button":
                    mFilterVisible = !mFilterVisible;
                    showWearablesFilter();
                    break;
                case "plus_btn":
                    onPlusBtnClicked();
                    break;
                case "list_view_btn":
                    showWearablesListView();
                    break;
                case "shop_btn_1":
                case "shop_btn_2":
                    // onShopButtonClicked: LLShopURLDispatcher's marketplace URL (Unity opens it)
                    ShopUrlRequested = "https://marketplace.secondlife.com/";
                    break;
            }
        }

        /// <summary>A URL the shop buttons asked to open (Unity's browser takes it and clears it).</summary>
        public string ShopUrlRequested { get; set; }

        protected override void onCommitIndex(string name, int index, string value)
        {
            if (name == "list_view_filter_combobox")
            {
                onListViewFilterCommitted(index);
            }
        }

        protected override void onEdit(string name, string text)
        {
            if (name == "look_item_filter")
            {
                onSearchEdit(text);
            }
        }

        protected override void onCommitText(string name, string text) => onEdit(name, text);

        protected override void onSelect(string list, IReadOnlyList<string> ids)
        {
            if (list != ListView)
            {
                return;
            }
            mAddSelection.Clear();
            foreach (string s in ids)
            {
                if (LLUUID.TryParse(s, out LLUUID id))
                {
                    mAddSelection.Add(id);
                }
            }
            updatePlusButton();
        }

        protected override void onDoubleClick(string list, string row)
        {
            // LLWearableItemsList double click: wear
            if (list == ListView && LLUUID.TryParse(row, out LLUUID id) && LLAppearanceHelpers.get_can_item_be_worn(id))
            {
                LLAppearanceHelpers.wear_multiple(new List<LLUUID> { id }, false);
            }
        }

        // ---- the add wearables panel ---------------------------------------------------------------------------------

        private void onAddMoreButtonClicked()
        {
            showAddWearablesPanel(!mAddWearablesVisible);
            filterWearablesBySelectedItem();
        }

        private void showAddWearablesPanel(bool show_add_wearables)
        {
            show_add_wearables = show_add_wearables && !RlvShowInv();
            mAddWearablesVisible = show_add_wearables;
            setVisible("add_wearables_panel", show_add_wearables);
            setValue("show_add_wearables_btn", show_add_wearables);
            setVisible("list_view_filter_combobox", show_add_wearables);
            setVisible("filter_button", show_add_wearables);
            if (!show_add_wearables)
            {
                mFilterVisible = false;
                setValue("filter_button", false);
                showWearablesFilter();
            }
            else
            {
                populateListView();
            }
            setVisible("no_add_wearables_button_bar", !show_add_wearables);
            setVisible("add_wearables_button_bar", show_add_wearables);
        }

        // RLV_BHVR_SHOWINV
        private static bool RlvShowInv() => OutfitAgentState.getBOOL("RlvHasShowInv", false);

        private void showWearablesFilter()
        {
            setVisible("filter_panel", mFilterVisible);
            if (!mFilterVisible)
            {
                setText("look_item_filter", "");
                onSearchEdit("");
            }
        }

        private void showWearablesListView()
        {
            setVisible("filtered_wearables_panel", true);
            setValue("list_view_btn", true);
            populateListView();
        }

        private void onListViewFilterCommitted(int index)
        {
            if (index < 0 || index >= mListViewItemTypes.Count)
            {
                return;
            }
            mListFilter = index;
            populateListView();
        }

        private void applyListViewFilter(int type)
        {
            setIndex("list_view_filter_combobox", type);
            onListViewFilterCommitted(type);
        }

        private void onSearchEdit(string str)
        {
            string s = (str ?? "").ToUpperInvariant().TrimStart();
            if (mSearchString != s)
            {
                mSearchString = s;
                populateListView();
            }
        }

        /// <summary>LLFilteredWearableListManager::populateList: the agent's inventory items the filter accepts.</summary>
        private void populateListView()
        {
            if (!mAddWearablesVisible)
            {
                return;
            }
            LLInventoryModel inv = LLInventoryModel.gInventory;
            var cats = new List<LLViewerInventoryCategory>();
            var items = new List<LLViewerInventoryItem>();
            Func<LLViewerInventoryItem, bool> collector = mListViewItemTypes[mListFilter].collector;
            LLUUID trash = inv.findCategoryUUIDForType(LLFolderType.EType.FT_TRASH);
            inv.collectDescendentsIf(inv.getRootFolderID(), cats, items, LLInventoryModel.EXCLUDE_TRASH,
                new LLInventoryCollectLambda((c, i) => i != null && collector(i) && !inv.isObjectDescendentOf(i.getUUID(), trash)));
            // E_SORT_BY_TYPE_NAME: by wearable type, then name
            items.Sort((a, b) =>
            {
                int ta = a.getType() == LLAssetType.EType.AT_OBJECT ? 1000 : a.getWearableType();
                int tb = b.getType() == LLAssetType.EType.AT_OBJECT ? 1000 : b.getWearableType();
                return ta != tb ? ta.CompareTo(tb) : string.Compare(a.getName(), b.getName(), StringComparison.OrdinalIgnoreCase);
            });
            var rows = new List<JsonValue>();
            foreach (LLViewerInventoryItem item in items)
            {
                if (mSearchString.Length > 0 && item.getName().ToUpperInvariant().IndexOf(mSearchString, StringComparison.Ordinal) < 0)
                {
                    continue;
                }
                JsonValue r = Row(item.getUUID().ToString(), "name", item.getName(), "suffix", LLAppearanceHelpers.wornSuffix(item));
                r.Set("icon", LLAppearanceHelpers.itemIcon(item));
                rows.Add(r);
            }
            setRows(ListView, rows);
        }

        private void showFilteredWearablesListView(LLWearableType.EType type)
        {
            showAddWearablesPanel(true);
            showWearablesListView();
            applyListViewFilter(LVIT_SHAPE + (int)type);
        }

        /// <summary>LLPanelOutfitEdit::filterWearablesBySelectedItem (the list view branches).</summary>
        internal void filterWearablesBySelectedItem()
        {
            if (!mAddWearablesVisible)
            {
                return;
            }
            List<LLUUID> ids = mCOFWearables.getSelectedUUIDs();
            bool is_dummy_item = mCOFWearables.getSelectedDummyType() != LLWearableType.EType.WT_NONE;
            if (ids.Count == 0)
            {
                showWearablesListView();
                switch (mCOFWearables.getExpandedAccordionAssetType())
                {
                    case LLAssetType.EType.AT_OBJECT: applyListViewFilter(LVIT_ATTACHMENT); break;
                    case LLAssetType.EType.AT_BODYPART: applyListViewFilter(LVIT_BODYPART); break;
                    default: applyListViewFilter(LVIT_CLOTHING); break;
                }
                return;
            }
            if (ids.Count > 1)
            {
                showWearablesListView();
                applyListViewFilter(LVIT_ALL);
                return;
            }
            if (is_dummy_item)
            {
                onAddWearableClicked();
                return;
            }
            LLViewerInventoryItem item = LLInventoryModel.gInventory.getItem(ids[0]);
            if (item == null)
            {
                showWearablesListView();
                applyListViewFilter(LVIT_ALL);
                return;
            }
            if (item.isWearableType())
            {
                showFilteredWearablesListView((LLWearableType.EType)item.getWearableType());
            }
            else
            {
                showWearablesListView();
                applyListViewFilter(LVIT_ATTACHMENT);
            }
        }

        private void updatePlusButton()
        {
            if (mAddSelection.Count == 0)
            {
                setEnabled("plus_btn", false);
                return;
            }
            bool can_add = mAddSelection.TrueForAll(LLAppearanceHelpers.get_can_item_be_worn);
            setEnabled("plus_btn", can_add);
            LLViewerInventoryItem first_item = LLInventoryModel.gInventory.getItem(mAddSelection[0]);
            setToolTip("plus_btn", can_add && first_item != null && mAddSelection.Count == 1
                && first_item.getType() == LLAssetType.EType.AT_BODYPART ? getString("replace_body_part") : "");
        }

        private void onPlusBtnClicked()
        {
            var link_waiter = new LLUpdateAppearanceOnDestroy();
            foreach (LLUUID selected_id in mAddSelection)
            {
                if (selected_id.notNull())
                {
                    LLAppearanceMgr.instance().wearItemOnAvatar(selected_id, false, true, link_waiter);
                }
            }
        }

        // ---- LLCOFWearables callbacks ----------------------------------------------------------------------------------

        internal void onAddWearableClicked()
        {
            LLWearableType.EType t = mCOFWearables.getSelectedDummyType();
            if (t != LLWearableType.EType.WT_NONE)
            {
                showFilteredWearablesListView(t);
            }
        }

        internal void onReplaceMenuItemClicked(LLUUID selected_item_id)
        {
            LLViewerInventoryItem item = LLInventoryModel.gInventory.getLinkedItem(selected_item_id);
            if (item != null)
            {
                showFilteredWearablesListView((LLWearableType.EType)item.getWearableType());
            }
        }

        internal void onRemoveFromOutfitClicked()
        {
            LLUUID id_to_remove = mCOFWearables.getSelectedUUID();
            LLViewerInventoryItem item = LLInventoryModel.gInventory.getLinkedItem(id_to_remove);
            LLWearableType.EType type = item != null ? (LLWearableType.EType)item.getWearableType() : LLWearableType.EType.WT_NONE;
            LLAppearanceMgr.instance().removeItemFromAvatar(id_to_remove);
            mCOFWearables.selectClothing(type);
        }

        internal void onEditWearableClicked()
        {
            LLUUID selected_item_id = mCOFWearables.getSelectedUUID();
            if (selected_item_id.notNull())
            {
                LLAgentWearables.editWearable(selected_item_id);
            }
        }

        internal void moveWearable(bool closer_to_body)
        {
            LLUUID item_id = mCOFWearables.getSelectedUUID();
            if (item_id.isNull())
            {
                return;
            }
            LLViewerInventoryItem wearable_to_move = LLInventoryModel.gInventory.getItem(item_id);
            LLAppearanceMgr.instance().moveWearable(wearable_to_move, closer_to_body);
        }

        // ---- gear menus: menu_cof_gear.xml (new clothes / body parts) and menu_add_wearable_gear.xml ---------------------

        public override string menuFor(string opener) => opener == "gear_menu_btn" ? "menu_cof_gear.xml"
            : opener == "wearables_gear_menu_btn" ? "menu_add_wearable_gear.xml" : null;

        public override void menuClick(string menu, string function, string parameter, string context)
        {
            if (menu == "menu_cof_gear.xml" && parameter != null)
            {
                // LLCOFWearablesMenu: "Clothing / Body part" submenus built from LLWearableType: create the type
                LLWearableType.EType t = LLWearableType.typeNameToType(parameter);
                if (t != LLWearableType.EType.WT_INVALID)
                {
                    LLAgentWearables.createWearable(t, true);
                }
            }
        }

        public override bool? menuQuery(string menu, string function, string parameter, string context)
        {
            if (function == "AddWearable.Gear.Check")
            {
                return parameter == "by_name";
            }
            if (function == "AddWearable.Gear.Visible")
            {
                return true;
            }
            return null;
        }

        internal void updateAvatarComplexity(int complexity)
        {
            string text = AppearanceFloater.Format(getString("avatar_complexity_label"), "WEIGHT", complexity.ToString());
            setText("avatar_complexity_label", text);
            setText("avatar_complexity_adding_label", text);
        }
    }
}
