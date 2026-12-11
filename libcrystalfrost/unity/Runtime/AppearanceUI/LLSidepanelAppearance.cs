// Part of libcrystalfrost.
// This library is derived from the Firestorm viewer (newview/llsidepanelappearance.cpp, llpaneloutfitsinventory.cpp)
// and is licensed under the GNU Lesser General Public License, version 2.1 (see LICENSE in the package root).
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
    /// LLSidepanelAppearance (sidepanel_appearance.xml, panel "appearance panel"): the current look strip, the filter,
    /// and the three panels it switches between (My Outfits / Edit Outfit / Edit Wearable). Firestorm's order of calls
    /// is kept; the camera and customize mode go through LLAppearanceService.beginEdit / endEdit
    /// (LLVOAvatarSelf::onCustomizeStart / onCustomizeEnd, run in the library).
    /// </summary>
    public sealed class LLSidepanelAppearance : XuiPanelModel
    {
        public const string File = "sidepanel_appearance.xml";
        private readonly XuiNode mXui;

        public readonly LLPanelOutfitsInventory mPanelOutfitsInventory;
        public readonly LLPanelOutfitEdit mOutfitEdit;
        public readonly LLPanelEditWearable mEditWearable;

        private string mFilterSubString = "";
        private bool mOpened;
        private bool mOutfitsVisible;
        private bool mOutfitEditVisible;
        private bool mEditWearableVisible;
        private bool mFloaterVisible;

        public LLSidepanelAppearance() : base("main_panel")
        {
            mXui = XuiFiles.Get(File);
            mPanelOutfitsInventory = AddChild(new LLPanelOutfitsInventory(this));
            mOutfitEdit = AddChild(new LLPanelOutfitEdit(this));
            mEditWearable = AddChild(new LLPanelEditWearable(this));

            // the constructor's observers
            LLOutfitObserver observer = LLOutfitObserver.instance();
            if (observer != null)
            {
                observer.BOFReplaced += onOutfitObserver;
                observer.BOFChanged += onOutfitObserver;
                observer.COFChanged += onOutfitObserver;
            }
            LLAgentWearables.gAgentWearables.addLoadingStartedCallback(onLoadingStarted);
            LLAgentWearables.gAgentWearables.addLoadedCallback(onLoaded);
            OutfitService.OutfitDirtyChanged += onDirtyChanged;

            postBuild();
        }

        private void onOutfitObserver() => refreshCurrentOutfitName("");
        private void onLoadingStarted() => setWearablesLoading(true);
        private void onLoaded() => setWearablesLoading(false);
        private void onDirtyChanged(bool _) => refreshCurrentOutfitName("");

        internal void dispose()
        {
            LLOutfitObserver observer = LLOutfitObserver.instance();
            if (observer != null)
            {
                observer.BOFReplaced -= onOutfitObserver;
                observer.BOFChanged -= onOutfitObserver;
                observer.COFChanged -= onOutfitObserver;
            }
            OutfitService.OutfitDirtyChanged -= onDirtyChanged;
            mPanelOutfitsInventory.dispose();
            mOutfitEdit.dispose();
            mEditWearable.dispose();
        }

        internal string getString(string name) => mXui?.String(name, name) ?? name;

        // LLSidepanelAppearance::postBuild
        private void postBuild()
        {
            // the panels start hidden: onOpen picks one
            setVisible(LLPanelOutfitsInventory.Name, false);
            setVisible(LLPanelOutfitEdit.Name, false);
            setVisible(LLPanelEditWearable.Name, false);
            setWearablesLoading(LLAgentWearables.gAgentWearables.isCOFChangeInProgress());
            // FIRE-35947: the gear / trash buttons stay hidden; sort shows with the outfits panel
            setVisible("options_gear_btn_panel", false);
            setVisible("trash_btn_panel", false);
        }

        /// <summary>LLSidepanelAppearance::onOpen(key).</summary>
        public void onOpen(JsonValue key)
        {
            if (!key.Has("type"))
            {
                // No specific panel requested. If we're opened for the first time then show My Outfits.
                if (!mOpened)
                {
                    showOutfitsInventoryPanel();
                }
            }
            else
            {
                string type = key["type"].AsString();
                if (type == "my_outfits")
                {
                    showOutfitsInventoryPanel("outfitslist_tab");
                }
                else if (type == "now_wearing")
                {
                    showOutfitsInventoryPanel("cof_tab");
                }
                else if (type == "edit_outfit")
                {
                    showOutfitEditPanel();
                }
                else if (type == "edit_shape")
                {
                    showWearableEditPanel();
                }
            }
            mOpened = true;
        }

        // LLSidepanelAppearance::onVisibilityChanged / updateToVisibility (the floater shown or hidden)
        protected override void onVisibilityChange(bool visible)
        {
            if (mFloaterVisible == visible)
            {
                return;
            }
            mFloaterVisible = visible;
            updateToVisibility(visible, false);
        }

        private void updateToVisibility(bool visible, bool reset_accordion)
        {
            if (visible)
            {
                bool is_outfit_edit_visible = mOutfitEditVisible;
                bool is_wearable_edit_visible = mEditWearableVisible;
                if (is_outfit_edit_visible || is_wearable_edit_visible)
                {
                    LLViewerWearable wearable_ptr = mEditWearable.getWearable();
                    if (wearable_ptr == null)
                    {
                        OutfitService.LogWarning("Visibility change to invalid wearable");
                        return;
                    }
                    // Disable camera switch is currently just for WT_PHYSICS type since we don't want to freeze the
                    // avatar when editing its physics.
                    if (!OutfitAgentState.cameraCustomizeAvatar)
                    {
                        LLAppearanceService.beginEdit(LLWearableType.getDisableCameraSwitch(wearable_ptr.getType()));
                    }
                    if (is_wearable_edit_visible)
                    {
                        if (!LLAgentWearables.gAgentWearables.getWearableIndex(wearable_ptr, out _))
                        {
                            // we're no longer wearing the wearable we were last editing, switch back to outfit editor
                            showOutfitEditPanel();
                        }
                    }
                    if (is_outfit_edit_visible && reset_accordion)
                    {
                        mOutfitEdit.resetAccordionState();
                    }
                }
            }
            else
            {
                if (OutfitAgentState.cameraCustomizeAvatar && OutfitAgentState.getBOOL("AppearanceCameraMovement", true))
                {
                    // gAgentCamera.changeCameraToDefault(); gAgentCamera.resetView(): the end of customize mode
                    LLAppearanceService.endEdit(false);
                }
            }
        }

        /// <summary>The floater closed (LLFloaterSidePanelContainer::closeFloater "appearance"): Firestorm's
        /// FS addition closes the wearable editor (keeping its changes) and shows the outfits panel next time.</summary>
        internal void onFloaterClosed()
        {
            if (mEditWearableVisible)
            {
                showOutfitsInventoryPanel();
            }
            onVisibilityChange(false);
        }

        protected override void onEdit(string name, string text)
        {
            if (name == "Filter")
            {
                onFilterEdit(text);
            }
        }

        protected override void onCommitText(string name, string text)
        {
            if (name == "Filter")
            {
                onFilterEdit(text);
            }
        }

        private void onFilterEdit(string search_string)
        {
            if (mFilterSubString != search_string)
            {
                mFilterSubString = search_string ?? "";
                // Searches are case-insensitive
                mPanelOutfitsInventory.onSearchEdit(mFilterSubString);
            }
        }

        public string FilterSubString => mFilterSubString;

        protected override void onButton(string name)
        {
            switch (name)
            {
                case "openoutfit_btn":
                    onOpenOutfitButtonClicked();
                    break;
                case "editappearance_btn":
                    onEditAppearanceButtonClicked();
                    break;
                case "edit_outfit_btn":
                    showOutfitEditPanel();
                    break;
                case "trash_btn":
                    mPanelOutfitsInventory.onTrashButtonClick();
                    break;
            }
        }

        private void onOpenOutfitButtonClicked()
        {
            LLViewerInventoryItem outfit_link = LLAppearanceMgr.instance().getBaseOutfitLink();
            if (outfit_link == null || !outfit_link.getIsLinkType())
            {
                return;
            }
            // the outfits list opens the outfit's tab (LLOutfitsList: the accordion of the base outfit)
            AppearanceFloater.Host?.selectTab("appearance_tabs", "outfitslist_tab");
            mPanelOutfitsInventory.mMyOutfitsPanel.expandOutfit(outfit_link.getLinkedUUID());
        }

        // *TODO: obsolete?
        private void onEditAppearanceButtonClicked()
        {
            if (LLAgentWearables.gAgentWearables.areWearablesLoaded())
            {
                LLAppearanceService.beginEdit();
            }
        }

        public void showOutfitsInventoryPanel() => showOutfitsInventoryPanel("");

        public void showOutfitsInventoryPanel(string tab_name)
        {
            toggleWearableEditPanel(false, null, false);
            toggleOutfitEditPanel(false, false);
            toggleMyOutfitsPanel(true, tab_name);
        }

        public void showOutfitEditPanel()
        {
            if (mOutfitEditVisible)
            {
                return;
            }
            // Accordion's state must be reset in all cases except the one when user is returning back to the
            // mOutfitEdit panel from the mEditWearable panel.
            if (!mEditWearableVisible)
            {
                mOutfitEdit.resetAccordionState();
            }
            // If we're exiting the edit wearable view, and the camera was not focused on the avatar (e.g. such as if
            // we were editing a physics param), then skip the outfits edit mode since otherwise this would trigger the
            // camera focus mode.
            if (mEditWearableVisible && !OutfitAgentState.cameraCustomizeAvatar)
            {
                showOutfitsInventoryPanel();
                return;
            }
            toggleMyOutfitsPanel(false, "");
            toggleWearableEditPanel(false, null, true); // don't switch out of edit appearance mode
            toggleOutfitEditPanel(true, false);
        }

        public void showWearableEditPanel(LLViewerWearable wearable = null, bool disable_camera_switch = false)
        {
            toggleMyOutfitsPanel(false, "");
            toggleOutfitEditPanel(false, true); // don't switch out of edit appearance mode
            toggleWearableEditPanel(true, wearable, disable_camera_switch);
        }

        private void toggleMyOutfitsPanel(bool visible, string tab_name)
        {
            if (mOutfitsVisible == visible && string.IsNullOrEmpty(tab_name))
            {
                // visibility isn't changing, hence nothing to do
                return;
            }
            mOutfitsVisible = visible;
            setVisible(LLPanelOutfitsInventory.Name, visible);
            // *TODO: Move these controls to panel_outfits_inventory.xml so that we don't need to toggle them explicitly.
            setVisible("Filter", visible);
            setVisible("filter_panel", visible);
            setVisible("panel_currentlook", visible);
            // FIRE-35947 Ensure the top menu buttons (gear/sort/trash) are only visible in the outfits panel
            setVisible("options_gear_btn_panel", false);
            setVisible("options_sort_btn_panel", visible && mPanelOutfitsInventory.hasSortMenu());
            setVisible("trash_btn_panel", false);
            if (visible)
            {
                mPanelOutfitsInventory.onOpen();
                if (!string.IsNullOrEmpty(tab_name))
                {
                    mPanelOutfitsInventory.openApearanceTab(tab_name);
                }
            }
        }

        public bool isCOFPanelVisible() => mOutfitsVisible && mPanelOutfitsInventory.isCOFPanelActive();

        private void toggleOutfitEditPanel(bool visible, bool disable_camera_switch)
        {
            if (mOutfitEditVisible == visible)
            {
                // visibility isn't changing, hence nothing to do
                return;
            }
            mOutfitEditVisible = visible;
            setVisible(LLPanelOutfitEdit.Name, visible);
            if (visible)
            {
                mOutfitEdit.onOpen();
                LLAppearanceService.beginEdit(disable_camera_switch);
            }
            else
            {
                // if we're just switching between outfit and wearable editing, don't end customization.
                if (!disable_camera_switch)
                {
                    LLAppearanceService.endEdit(disable_camera_switch);
                    LLAppearanceMgr.instance().updateIsDirty();
                }
            }
        }

        private void toggleWearableEditPanel(bool visible, LLViewerWearable wearable, bool disable_camera_switch)
        {
            if (mEditWearableVisible == visible && (!visible || mEditWearable.getWearable() == wearable))
            {
                // visibility isn't changing and panel doesn't need an update, hence nothing to do
                return;
            }
            // If we're just switching between outfit and wearable editing or updating item, don't end customization
            // and don't switch camera. Don't end customization and don't switch camera without visibility change.
            bool change_state = !disable_camera_switch && mEditWearableVisible != visible;
            if (wearable == null)
            {
                wearable = LLAgentWearables.gAgentWearables.getViewerWearable(LLWearableType.EType.WT_SHAPE, 0);
            }
            if (wearable == null)
            {
                return;
            }
            // Toggle panel visibility.
            mEditWearableVisible = visible;
            setVisible(LLPanelEditWearable.Name, visible);
            mEditWearable.setPanelVisible(visible);
            if (visible)
            {
                LLAppearanceService.beginEdit(!change_state);
                mEditWearable.setWearable(wearable, !change_state);
            }
            else
            {
                // Save changes if closing.
                mEditWearable.saveChanges(false);
                mEditWearable.setWearable(null, false);
                LLAppearanceMgr.instance().updateIsDirty();
                if (change_state)
                {
                    LLAppearanceService.endEdit(!change_state);
                }
            }
        }

        /// <summary>LLSidepanelAppearance::showDefaultSubpart.</summary>
        public void showDefaultSubpart()
        {
            if (mEditWearableVisible)
            {
                mEditWearable.showDefaultSubpart();
            }
        }

        public void refreshCurrentOutfitName(string name)
        {
            // Set current outfit status (wearing/unsaved).
            bool dirty = LLAppearanceMgr.instance().isOutfitDirty();
            setText("currentlook_status", getString(dirty ? "Unsaved Changes" : "Now Wearing"));
            if (string.IsNullOrEmpty(name))
            {
                if (LLAppearanceMgr.instance().getBaseOutfitName(out string outfit_name))
                {
                    setText("currentlook_name", outfit_name);
                    return;
                }
                string string_name = LLAgentWearables.gAgentWearables.isCOFChangeInProgress() ? "Changing outfits" : "No Outfit";
                setText("currentlook_name", getString(string_name));
                setEnabled("openoutfit_btn", false);
            }
            else
            {
                setText("currentlook_name", name);
                // Can't just call update verbs since the folder link may not have been created yet.
                setEnabled("openoutfit_btn", true);
            }
        }

        public void setWearablesLoading(bool loading)
        {
            setVisible("wearables_loading_indicator", loading);
            setVisible("edit_outfit_btn", !loading);
            if (!loading)
            {
                // refresh outfit name when COF is already changed.
                refreshCurrentOutfitName("");
            }
        }

        /// <summary>LLSidepanelAppearance::fetchInventory / inventoryFetched: the worn items' fetch ends with
        /// the "New Look" verbs enabled (LLInventoryFetchItemsObserver, here a fetch of the COF).</summary>
        internal void fetchInventory()
        {
            LLViewerInventoryOps.fetch_cof(new LLBoostFuncInventoryCallback(_ => inventoryFetched()));
        }

        private void inventoryFetched() => mPanelOutfitsInventory.updateVerbs();

        // the avatar complexity labels of the three tabs (FS: Show avatar complexity in appearance floater)
        internal void updateAvatarComplexity(int complexity)
        {
            mPanelOutfitsInventory.updateAvatarComplexity(complexity);
        }

        public bool OutfitsVisible => mOutfitsVisible;
        public bool OutfitEditVisible => mOutfitEditVisible;
        public bool EditWearableVisible => mEditWearableVisible;
    }

    /// <summary>
    /// LLPanelOutfitsInventory (panel_outfits_inventory.xml, panel "panel_outfits_inventory"): the Outfit Gallery /
    /// Outfits / Wearing tabs (LLPanelAppearanceTab) and the Save / Save as / Wear buttons.
    /// </summary>
    public sealed class LLPanelOutfitsInventory : XuiPanelModel
    {
        public const string Name = "panel_outfits_inventory";
        public const string OUTFITS_TAB_NAME = "outfitslist_tab";
        public const string OUTFIT_GALLERY_TAB_NAME = "outfit_gallery_tab";
        public const string COF_TAB_NAME = "cof_tab";
        private const string SAVE_BTN = "save_btn";
        private const string SAVE_AS_BTN = "save_as_btn";
        private const string TABS = "appearance_tabs";

        private readonly LLSidepanelAppearance mParent;
        private readonly XuiNode mXui;
        public readonly LLOutfitsList mMyOutfitsPanel;
        public readonly LLOutfitGallery mOutfitGalleryPanel;
        public readonly LLPanelWearing mCurrentOutfitPanel;
        private LLPanelAppearanceTab mActivePanel;
        private bool mInitialized;
        private readonly LLTimer mTempAttachmentUpdateTimer = new LLTimer();
        private int mCurrentTempAttachmentCount;
        private readonly LLInventoryCallbackObserver mCOFObserver;

        public LLPanelOutfitsInventory(LLSidepanelAppearance parent) : base(Name)
        {
            mParent = parent;
            mXui = XuiFiles.Get("panel_outfits_inventory.xml");
            mOutfitGalleryPanel = AddChild(new LLOutfitGallery(this));
            mMyOutfitsPanel = AddChild(new LLOutfitsList(this));
            mCurrentOutfitPanel = AddChild(new LLPanelWearing(this));

            LLAgentWearables.gAgentWearables.addLoadedCallback(onWearablesLoaded);
            LLAgentWearables.gAgentWearables.addLoadingStartedCallback(onWearablesLoading);
            LLOutfitObserver observer = LLOutfitObserver.instance();
            if (observer != null)
            {
                observer.BOFChanged += updateVerbs;
                observer.COFChanged += updateVerbs;
                observer.OutfitLockChanged += updateVerbs;
            }
            mCOFObserver = new LLInventoryCallbackObserver(onInventoryChanged);
            postBuild();
        }

        internal void dispose()
        {
            if (mInitialized)
            {
                OutfitAgentStateSettings.setS32("LastAppearanceTab", tabIndex(AppearanceFloater.Host?.currentTab(TABS)));
            }
            LLOutfitObserver observer = LLOutfitObserver.instance();
            if (observer != null)
            {
                observer.BOFChanged -= updateVerbs;
                observer.COFChanged -= updateVerbs;
                observer.OutfitLockChanged -= updateVerbs;
            }
            LLInventoryModel.gInventory.removeObserver(mCOFObserver);
            mMyOutfitsPanel.dispose();
            mOutfitGalleryPanel.dispose();
            mCurrentOutfitPanel.dispose();
        }

        internal LLSidepanelAppearance getAppearanceSP() => mParent;
        internal string getString(string name, params string[] kv) =>
            AppearanceFloater.Format(mXui?.String(name, name) ?? name, kv);

        private void onWearablesLoaded() => setWearablesLoading(false);
        private void onWearablesLoading() => setWearablesLoading(true);
        private void setWearablesLoading(bool _) => updateVerbs();

        private void postBuild()
        {
            // the background fetch of My Outfits (LLInventoryModelBackgroundFetch::start)
            LLUUID outfits_cat = LLInventoryModel.gInventory.findCategoryUUIDForType(LLFolderType.EType.FT_MY_OUTFITS);
            if (outfits_cat.notNull())
            {
                LLViewerInventoryOps.fetch_descendents(outfits_cat, true, true, false, null);
            }
            mTempAttachmentUpdateTimer.start();
        }

        private static readonly string[] TabOrder = { OUTFIT_GALLERY_TAB_NAME, OUTFITS_TAB_NAME, COF_TAB_NAME };

        private static int tabIndex(string name)
        {
            int i = System.Array.IndexOf(TabOrder, name);
            return i < 0 ? 0 : i;
        }

        public void onOpen()
        {
            if (!mInitialized)
            {
                mParent.fetchInventory();
                mParent.refreshCurrentOutfitName("");
                LLInventoryModel.gInventory.addObserver(mCOFObserver);
                onCOFChanged();
                int last = OutfitAgentState.getS32("LastAppearanceTab", 0);
                AppearanceFloater.Host?.selectTab(TABS, TabOrder[last >= 0 && last < TabOrder.Length ? last : 0]);
                mInitialized = true;
            }
            onTabChange();
        }

        private void onInventoryChanged(uint mask)
        {
            // LLInventoryCategoriesObserver on the COF
            LLUUID cof = LLAppearanceMgr.instance()?.getCOF() ?? LLUUID.Null;
            foreach (LLUUID id in LLInventoryModel.gInventory.getChangedIDs())
            {
                if (id == cof)
                {
                    onCOFChanged();
                    return;
                }
            }
        }

        public void updateVerbs() => updateListCommands();

        public void onSearchEdit(string str)
        {
            mActivePanel?.setFilterSubString(str);
        }

        private void onWearButtonClick()
        {
            if (isOutfitsListPanelActive())
            {
                if (mMyOutfitsPanel.hasItemSelected())
                {
                    mMyOutfitsPanel.wearSelectedItems();
                }
                else
                {
                    mMyOutfitsPanel.performAction("replaceoutfit");
                }
            }
            else if (isOutfitsGalleryPanelActive())
            {
                mOutfitGalleryPanel.wearSelectedOutfit();
            }
        }

        internal void saveOutfit(bool as_new)
        {
            if (!as_new && LLAppearanceMgr.instance().updateBaseOutfit())
            {
                // we don't need to ask for an outfit name, and updateBaseOutfit() successfully saved.
                // If updateBaseOutfit fails, ask for an outfit name anyways
                return;
            }
            // LLPanelOutfitsInventory::onSave
            if (!LLAppearanceMgr.instance().getBaseOutfitName(out string outfit_name))
            {
                outfit_name = AppearanceFloater.Trans("New Outfit");
            }
            AppearanceFloater.Host?.notify("SaveOutfitAs", AppearanceFloater.Args("DESC", outfit_name), onSaveCommit);
        }

        // LLPanelOutfitsInventory::onSaveCommit
        private void onSaveCommit(int option, string text)
        {
            if (option == 0)
            {
                string name = (text ?? "").Trim();
                if (name.Length > 0)
                {
                    LLAppearanceMgr.instance().makeNewOutfitLinks(name);
                    mParent.showOutfitsInventoryPanel();
                    AppearanceFloater.Host?.selectTab(TABS, OUTFITS_TAB_NAME);
                }
            }
        }

        protected override void onIdle()
        {
            // draw(): the temporary attachments count, once a second
            if (mTempAttachmentUpdateTimer.getElapsedTimeF32() >= 1f)
            {
                mTempAttachmentUpdateTimer.reset();
                int count = LLAgentWearables.getTempAttachments().Count;
                if (count != mCurrentTempAttachmentCount)
                {
                    mCurrentTempAttachmentCount = count;
                    onCOFChanged();
                }
            }
            // the tab the user picked (Unity owns the tab container): onTabChange
            string current = AppearanceFloater.Host?.currentTab(TABS);
            if (current != null && (mActivePanel == null || mActivePanel.RootName != current))
            {
                onTabChange();
            }
        }

        private void onCOFChanged()
        {
            if (!OutfitAgentState.isAgentAvatarValid)
            {
                return;
            }
            LLUUID cof = LLAppearanceMgr.instance().getCOF();
            var cats = new List<LLViewerInventoryCategory>();
            var obj_items = new List<LLViewerInventoryItem>();
            LLInventoryModel.gInventory.collectDescendentsIf(cof, cats, obj_items, LLInventoryModel.EXCLUDE_TRASH,
                new LLIsType(LLAssetType.EType.AT_OBJECT));
            int attachments = obj_items.Count + mCurrentTempAttachmentCount;
            string title = getString("cof_tab_label", "COUNT", attachments.ToString(), "MAX", OutfitAgentState.maxAttachments.ToString());
            // mAppearanceTabs->setPanelTitle(index of the Wearing tab, title)
            setProperty(COF_TAB_NAME, "tab_title", JsonValue.String(title));
        }

        public void openApearanceTab(string tab_name) => AppearanceFloater.Host?.selectTab(TABS, tab_name);

        private void updateListCommands()
        {
            bool trash_enabled = isActionEnabled("delete");
            bool wear_enabled = isActionEnabled("wear");
            bool wear_visible = !isCOFPanelActive();
            bool make_outfit_enabled = isActionEnabled("save_outfit");
            mMyOutfitsPanel.setTrashEnabled(trash_enabled);
            mOutfitGalleryPanel.setTrashEnabled(trash_enabled);
            mParent.setEnabled("trash_btn", trash_enabled);
            setEnabled("wear_btn", wear_enabled);
            setVisible("wear_btn", wear_visible);
            setVisible("wear_btn_lp", wear_visible);
            setEnabled(SAVE_BTN, make_outfit_enabled);
            setToolTip("wear_btn", getString(!isOutfitsGalleryPanelActive() && mMyOutfitsPanel.hasItemSelected()
                ? "wear_items_tooltip" : "wear_outfit_tooltip"));
        }

        internal void onTrashButtonClick()
        {
            if (isOutfitsListPanelActive())
            {
                mMyOutfitsPanel.removeSelected();
            }
            else if (isOutfitsGalleryPanelActive())
            {
                mOutfitGalleryPanel.removeSelected();
            }
        }

        private bool isActionEnabled(string command) => mActivePanel != null && mActivePanel.isActionEnabled(command);

        protected override void onButton(string name)
        {
            switch (name)
            {
                case SAVE_BTN:
                    saveOutfit(false);
                    break;
                case SAVE_AS_BTN:
                    saveOutfit(true);
                    break;
                case "wear_btn":
                    onWearButtonClick();
                    break;
            }
        }

        private void onTabChange()
        {
            string current = AppearanceFloater.Host?.currentTab(TABS);
            LLPanelAppearanceTab panel = current == OUTFITS_TAB_NAME ? mMyOutfitsPanel
                : current == COF_TAB_NAME ? (LLPanelAppearanceTab)mCurrentOutfitPanel
                : current == OUTFIT_GALLERY_TAB_NAME ? mOutfitGalleryPanel : null;
            if (panel == null)
            {
                return;
            }
            mActivePanel = panel;
            mActivePanel.checkFilterSubString(mParent.FilterSubString);
            mActivePanel.onOpen();
            // the sort menu button shows for tabs with a sort menu
            mParent.setVisible("options_sort_btn_panel", mParent.OutfitsVisible && hasSortMenu());
            updateVerbs();
        }

        internal bool hasSortMenu() => mActivePanel != null && mActivePanel.SortMenu != null;
        internal string sortMenu => mActivePanel?.SortMenu;
        internal string gearMenu => mActivePanel?.GearMenu;
        internal LLPanelAppearanceTab ActivePanel => mActivePanel;

        public bool isCOFPanelActive() => mActivePanel == mCurrentOutfitPanel;
        public bool isOutfitsListPanelActive() => mActivePanel == mMyOutfitsPanel;
        public bool isOutfitsGalleryPanelActive() => mActivePanel == mOutfitGalleryPanel;

        internal void onTabSelectionChanged() => updateVerbs();

        internal void updateAvatarComplexity(int complexity)
        {
            mMyOutfitsPanel.updateAvatarComplexity(complexity);
            mOutfitGalleryPanel.updateAvatarComplexity(complexity);
            mCurrentOutfitPanel.updateAvatarComplexity(complexity);
        }

    }

    /// <summary>gSavedSettings writes the panels make (the user's settings go through the library's settings op).</summary>
    internal static class OutfitAgentStateSettings
    {
        public static void setS32(string name, int value) =>
            TeleportService.Op("set_setting", JsonValue.Object().Set("name", name).Set("value", value));
        public static void setBOOL(string name, bool value) =>
            TeleportService.Op("set_setting", JsonValue.Object().Set("name", name).Set("value", value));
        public static void setU32(string name, uint value) =>
            TeleportService.Op("set_setting", JsonValue.Object().Set("name", name).Set("value", value));
    }
}
