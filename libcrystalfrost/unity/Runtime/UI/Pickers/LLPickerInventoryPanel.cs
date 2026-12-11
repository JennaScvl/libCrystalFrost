// libcrystalfrost - the texture picker's inventory panel (LLAssetFilteredInventoryPanel "inventory panel" of
// floater_texture_ctrl.xml) over the C# inventory mirror (LLInventoryModel.gInventory): the folder view's rows as
// llui's LLFolderView would show them, built here instead of in the library's folder view.
//
//   llinventorypanel.cpp   initRootContent: "My Inventory", then "Library" (FSShowLibraryFolder); the start folder
//                          opened (openStartFolderOrMyInventory); setSelection opens the item's folders
//   llinventoryfilter.cpp  the filter: object types (1 << inventory type), permissions (the item's permission mask
//                          for the agent must hold the filter's), the name substring (upper case);
//                          SHOW_NON_EMPTY_FOLDERS (a folder shows when something in it passes)
//   llinventoryfunctions   LLInventorySort with InventorySortOrder 7: folders before items, system folders to the
//                          top, folders by name, items by date (newest first) then name
//   llfolderviewitem.cpp   folder_view_item.xml metrics; getIndentation (folder_indentation per level below the top
//                          rows), getLabelXPos; the open arrow's hit area (LLFolderViewFolder::handleMouseDown)
//   llinventorybridge.cpp  labels, suffixes (link, no copy / modify / transfer), italic links, icons
//                          (LLViewerFolderType / LLInventoryIcon names, the link overlay)
//
// Rows are published in the format the renderer's folder rows visual draws (libcrystalfrost/port/cf_folder_rows.h
// ROWS), with "top" measured down from the folder view's top (the renderer converts it to the view's height).
// Runs on Unity's main thread, against the mirror.
//
// This library is derived from the Firestorm viewer and is licensed under
// the GNU Lesser General Public License, version 2.1.

using System;
using System.Collections.Generic;
using CrystalFrost.Runtime.Inventory;

namespace CrystalFrost.Runtime.UI.Pickers
{
    public sealed class LLPickerInventoryPanel
    {
        // folder_view_item.xml
        public const int ITEM_HEIGHT = 21;
        public const int ITEM_TOP_PAD = 4;
        public const int FOLDER_INDENTATION = 8;
        public const int ICON_PAD = 2;
        public const int ICON_WIDTH = 16;
        public const int TEXT_PAD = 1;
        public const int ARROW_SIZE = 12;

        /// <summary>One visible row (cf_folder_rows.h ROWS, top counted down from the folder view's top).</summary>
        public sealed class Row
        {
            public LLUUID id;
            public string label;
            public string suffix;
            public string icon;
            public string overlay;
            public bool folder;
            public bool open;
            public bool selected;
            public int topFromTop;      // the row's top, down from the folder view's top
            public int height;
            public int indent;
            public int labelX;
            public int style;           // LLFontGL style bits: italic 2
            public int highlightStart = -1;
            public int highlightLength;
        }

        // ---- the filter (LLInventoryFilter) ----
        private uint mFilterObjectTypes = 0xffffffff;
        private uint mFilterPermissions;
        private string mFilterSubString = "";
        private bool mShowLibrary = true;

        // ---- the folder view ----
        private readonly HashSet<LLUUID> mOpen = new HashSet<LLUUID>();
        private HashSet<LLUUID> mSavedOpen;            // mSavedFolderState: the open folders before a search
        private LLUUID mSelected;
        private readonly List<Row> mRows = new List<Row>();
        private bool mDirty = true;
        private bool mOpenedStart;
        private LLInventoryObserver mObserver;

        /// <summary>Bumped when the rows changed.</summary>
        public int Version { get; private set; }
        /// <summary>The selected row to show (scrollToShowSelection), once; cleared by the reader.</summary>
        public LLUUID ScrollTo;

        /// <summary>setSelectCallback: the selection changed (the item's id; user_action: the user clicked it).</summary>
        public Action<LLUUID, bool> onSelectionChange;

        public LLPickerInventoryPanel()
        {
            mObserver = new LLInventoryCallbackObserver(_ => mDirty = true);
            LLInventoryModel.gInventory.addObserver(mObserver);
        }

        /// <summary>The panel is gone: no more inventory notifications.</summary>
        public void Dispose()
        {
            if (mObserver != null)
            {
                LLInventoryModel.gInventory.removeObserver(mObserver);
                mObserver = null;
            }
        }

        public void setFilterTypes(uint types) { mFilterObjectTypes = types; mDirty = true; }
        public void setFilterPermMask(uint mask) { mFilterPermissions = mask; mDirty = true; }
        /// <summary>FSShowLibraryFolder.</summary>
        public void setShowLibrary(bool show) { mShowLibrary = show; mDirty = true; }
        public string getFilterSubString() => mFilterSubString;
        public bool isFilterActive() => mFilterSubString.Length > 0;

        /// <summary>LLFloaterTexturePicker::onFilterEdit's panel side: the open folders are saved when a search
        /// starts and restored (with the selection's folders opened) when it ends.</summary>
        public void setFilterSubString(string search_string)
        {
            search_string ??= "";
            string upper = search_string.ToUpperInvariant();
            if (upper.Length == 0)
            {
                if (mFilterSubString.Length == 0)
                {
                    // current filter and new filter empty, do nothing
                    return;
                }
                if (mSavedOpen != null)
                {
                    mOpen.Clear();
                    mOpen.UnionWith(mSavedOpen);
                    mSavedOpen = null;
                }
                // add folder with current item to list of previously opened folders (LLOpenFoldersWithSelection)
                openAncestors(mSelected);
                ScrollTo = mSelected;
            }
            else if (mFilterSubString.Length == 0)
            {
                // first letter in search term, save existing folder open state
                mSavedOpen = new HashSet<LLUUID>(mOpen);
            }
            mFilterSubString = upper;
            mDirty = true;
        }

        public LLUUID getSelectedID() => mSelected;

        /// <summary>The selected inventory item (null: none, or a folder).</summary>
        public LLViewerInventoryItem getSelectedItem() => mSelected.notNull() ? LLInventoryModel.gInventory.getItem(mSelected) : null;

        /// <summary>LLInventoryPanel::setSelection(id, TAKE_FOCUS_NO): selects the item and opens its folders; the
        /// selection callback runs (not a user action).</summary>
        public void setSelection(LLUUID id)
        {
            mSelected = id;
            if (id.notNull())
            {
                openAncestors(id);
                ScrollTo = id;
            }
            mDirty = true;
            onSelectionChange?.Invoke(id, false);
        }

        /// <summary>getRootFolder()->clearSelection().</summary>
        public void clearSelection()
        {
            if (mSelected.notNull())
            {
                mSelected = LLUUID.Null;
                mDirty = true;
            }
        }

        private void openAncestors(LLUUID id)
        {
            LLInventoryModel inv = LLInventoryModel.gInventory;
            LLInventoryObject obj = inv.getObject(id);
            int guard = 0;
            while (obj != null && obj.getParentUUID().notNull() && guard++ < 256)
            {
                LLUUID parent = obj.getParentUUID();
                mOpen.Add(parent);
                obj = inv.getCategory(parent);
            }
            mDirty = true;
        }

        // ---- the filter --------------------------------------------------------------------------------------------

        private static uint permissionMaskOf(LLViewerInventoryItem item, LLUUID agent)
        {
            // LLItemBridge::getPermissionMask
            uint perm = 0;
            if (item.allowCopyBy(agent)) perm |= LLPermissionsFlags.PERM_COPY;
            if (item.allowModifyBy(agent)) perm |= LLPermissionsFlags.PERM_MODIFY;
            if (item.allowOperationBy(LLPermissionsFlags.PERM_TRANSFER, agent)) perm |= LLPermissionsFlags.PERM_TRANSFER;
            return perm;
        }

        /// <summary>The item passes the type and permission filters (not the name).</summary>
        private bool passesTypeAndPerms(LLViewerInventoryItem item)
        {
            int inv_type = (int)item.getInventoryType();
            if (inv_type < 0 || inv_type >= 32 || ((1u << inv_type) & mFilterObjectTypes) == 0)
            {
                return false;
            }
            if (mFilterPermissions != 0)
            {
                uint perm = permissionMaskOf(item, LLInventoryModel.gInventory.getAgentID());
                if ((perm & mFilterPermissions) != mFilterPermissions)
                {
                    return false;
                }
            }
            return true;
        }

        private int matchOffset(string label) => mFilterSubString.Length == 0 ? 0 : (label ?? "").ToUpperInvariant().IndexOf(mFilterSubString, StringComparison.Ordinal);

        // ---- the rows -----------------------------------------------------------------------------------------------

        private readonly Dictionary<LLUUID, bool> mPasses = new Dictionary<LLUUID, bool>();

        // whether anything under the folder passes the filter (SHOW_NON_EMPTY_FOLDERS)
        private bool folderHasPassing(LLUUID cat_id, int depth)
        {
            if (mPasses.TryGetValue(cat_id, out bool known))
            {
                return known;
            }
            mPasses[cat_id] = false;    // a loop in the tree reads as empty
            bool any = false;
            LLInventoryModel.gInventory.getDirectDescendentsOf(cat_id, out List<LLViewerInventoryCategory> cats, out List<LLViewerInventoryItem> items);
            if (items != null)
            {
                foreach (LLViewerInventoryItem item in items)
                {
                    if (passesTypeAndPerms(item) && matchOffset(item.getName()) >= 0)
                    {
                        any = true;
                        break;
                    }
                }
            }
            if (!any && cats != null && depth < 64)
            {
                foreach (LLViewerInventoryCategory cat in cats)
                {
                    if (folderHasPassing(cat.getUUID(), depth + 1))
                    {
                        any = true;
                        break;
                    }
                }
            }
            mPasses[cat_id] = any;
            return any;
        }

        /// <summary>The visible rows, rebuilt when the inventory, filter, open folders or selection changed.</summary>
        public IReadOnlyList<Row> getRows()
        {
            if (mDirty)
            {
                rebuild();
            }
            return mRows;
        }

        /// <summary>The visible rows' total height.</summary>
        public int getRowsHeight()
        {
            IReadOnlyList<Row> rows = getRows();
            return rows.Count * ITEM_HEIGHT;
        }

        private void rebuild()
        {
            mDirty = false;
            mRows.Clear();
            mPasses.Clear();
            LLInventoryModel inv = LLInventoryModel.gInventory;
            LLUUID root = inv.getRootFolderID();
            if (!mOpenedStart && root.notNull())
            {
                // openStartFolderOrMyInventory: "My Inventory" opens
                mOpenedStart = true;
                mOpen.Add(root);
            }
            int top = 0;
            // initRootContent: My Inventory first, Library second (FSShowLibraryFolder)
            if (root.notNull())
            {
                addFolder(inv.getCategory(root), 0, ref top);
            }
            LLUUID library = inv.getLibraryRootFolderID();
            if (mShowLibrary && library.notNull())
            {
                addFolder(inv.getCategory(library), 0, ref top);
            }
            Version++;
        }

        private void addFolder(LLViewerInventoryCategory cat, int depth, ref int top)
        {
            if (cat == null || !folderHasPassing(cat.getUUID(), 0) || depth > 64)
            {
                return;
            }
            LLUUID id = cat.getUUID();
            // a search shows every folder with matches open (the filter opens them); else the user's open folders
            bool open = isFilterActive() || mOpen.Contains(id);
            var row = new Row
            {
                id = id,
                label = cat.getName(),
                suffix = "",
                icon = LLViewerFolderTypeIcons.lookupIconName(cat.getPreferredType(), open),
                overlay = "",
                folder = true,
                open = open,
                selected = id == mSelected,
                topFromTop = top,
                height = ITEM_HEIGHT,
                indent = depth * FOLDER_INDENTATION,
            };
            row.labelX = row.indent + ARROW_SIZE + TEXT_PAD + ICON_WIDTH + ICON_PAD;
            mRows.Add(row);
            top += ITEM_HEIGHT;
            if (!open)
            {
                return;
            }

            LLInventoryModel.gInventory.getDirectDescendentsOf(id, out List<LLViewerInventoryCategory> cats, out List<LLViewerInventoryItem> items);
            // LLInventorySort (InventorySortOrder 7): folders before items; system folders to the top, folders by name
            if (cats != null)
            {
                var sorted = new List<LLViewerInventoryCategory>(cats);
                sorted.Sort((a, b) =>
                {
                    bool sa = isSystemFolder(a), sb = isSystemFolder(b);
                    if (sa != sb)
                    {
                        return sa ? -1 : 1;
                    }
                    return string.Compare(a.getName(), b.getName(), StringComparison.CurrentCultureIgnoreCase);
                });
                foreach (LLViewerInventoryCategory sub in sorted)
                {
                    addFolder(sub, depth + 1, ref top);
                }
            }
            if (items != null)
            {
                // items by date, newest first, then by name
                var sorted = new List<LLViewerInventoryItem>();
                foreach (LLViewerInventoryItem item in items)
                {
                    if (passesTypeAndPerms(item) && matchOffset(item.getName()) >= 0)
                    {
                        sorted.Add(item);
                    }
                }
                sorted.Sort((a, b) =>
                {
                    int byDate = b.getCreationDate().CompareTo(a.getCreationDate());
                    return byDate != 0 ? byDate : string.Compare(a.getName(), b.getName(), StringComparison.CurrentCultureIgnoreCase);
                });
                bool agentInventory = LLInventoryModel.gInventory.isObjectDescendentOf(id, LLInventoryModel.gInventory.getRootFolderID())
                                      || id == LLInventoryModel.gInventory.getRootFolderID();
                foreach (LLViewerInventoryItem item in sorted)
                {
                    addItem(item, depth + 1, agentInventory, ref top);
                }
            }
        }

        private static bool isSystemFolder(LLViewerInventoryCategory cat)
            => cat.getPreferredType() != LLFolderType.EType.FT_NONE && LLFolderType.lookupIsProtectedType(cat.getPreferredType());

        private void addItem(LLViewerInventoryItem item, int depth, bool agentInventory, ref int top)
        {
            LLUUID id = item.getUUID();
            string label = item.getName();
            bool link = item.getIsLinkType();
            var row = new Row
            {
                id = id,
                label = label,
                suffix = labelSuffix(item, link, agentInventory),
                icon = LLViewerFolderTypeIcons.itemIconName(item),
                // LLItemBridge::getIconOverlay: links get the link overlay
                overlay = link ? "Inv_Link" : "",
                folder = false,
                open = false,
                selected = id == mSelected,
                topFromTop = top,
                height = ITEM_HEIGHT,
                indent = depth * FOLDER_INDENTATION,
                // LLItemBridge::getLabelStyle: links in italics
                style = link ? 2 : 0,
            };
            row.labelX = row.indent + ARROW_SIZE + TEXT_PAD + ICON_WIDTH + ICON_PAD;
            int at = matchOffset(label);
            if (mFilterSubString.Length > 0 && at >= 0)
            {
                row.highlightStart = at;
                row.highlightLength = mFilterSubString.Length;
            }
            mRows.Add(row);
            top += ITEM_HEIGHT;
        }

        // LLItemBridge::getLabelSuffix: " (link)" and the agent's missing permissions (agent inventory only)
        private static string labelSuffix(LLViewerInventoryItem item, bool link, bool agentInventory)
        {
            string suffix = "";
            if (link)
            {
                suffix += " (link)";
            }
            if (!agentInventory)
            {
                return suffix;
            }
            LLUUID agent = LLInventoryModel.gInventory.getAgentID();
            if (!item.allowCopyBy(agent)) suffix += " (no copy)";
            if (!item.allowModifyBy(agent)) suffix += " (no modify)";
            if (!item.allowOperationBy(LLPermissionsFlags.PERM_TRANSFER, agent)) suffix += " (no transfer)";
            return suffix;
        }

        // ---- the pointer (folder view rows; y counted down from the folder view's top) ------------------------------

        private Row rowAt(int yFromTop)
        {
            IReadOnlyList<Row> rows = getRows();
            int index = yFromTop / ITEM_HEIGHT;
            return yFromTop >= 0 && index < rows.Count ? rows[index] : null;
        }

        /// <summary>A press on the rows (LLFolderViewItem / LLFolderViewFolder::handleMouseDown): the arrow opens or
        /// closes a folder, elsewhere the row is selected (a user selection: the picker's callback runs).</summary>
        public void handleMouseDown(int x, int yFromTop)
        {
            Row row = rowAt(yFromTop);
            if (row == null)
            {
                return;
            }
            if (row.folder && x < row.indent + ARROW_SIZE + TEXT_PAD * 2 && x >= row.indent)
            {
                toggleOpen(row.id);
                return;
            }
            if (mSelected != row.id)
            {
                mSelected = row.id;
                mDirty = true;
                onSelectionChange?.Invoke(row.id, true);
            }
        }

        /// <summary>A double click (LLFolderViewFolder::handleDoubleClick): a folder opens or closes.</summary>
        public void handleDoubleClick(int x, int yFromTop)
        {
            Row row = rowAt(yFromTop);
            if (row != null && row.folder)
            {
                toggleOpen(row.id);
            }
        }

        private void toggleOpen(LLUUID id)
        {
            if (isFilterActive())
            {
                return;     // the filter keeps folders with matches open
            }
            if (!mOpen.Remove(id))
            {
                mOpen.Add(id);
            }
            mDirty = true;
        }
    }

    /// <summary>
    /// The icon names the folder view shows: LLViewerFolderType's open / closed folder icons (llviewerfoldertype.cpp,
    /// Firestorm's individual system folder icons) and LLInventoryIcon::getIconName (llinventoryicon.cpp) for the
    /// item types the pickers list.
    /// </summary>
    public static class LLViewerFolderTypeIcons
    {
        public static string lookupIconName(LLFolderType.EType type, bool open)
        {
            string name;
            switch (type)
            {
                case LLFolderType.EType.FT_TEXTURE: name = "Textures"; break;
                case LLFolderType.EType.FT_SOUND: name = "Sound"; break;
                case LLFolderType.EType.FT_CALLINGCARD: name = "CallingCard"; break;
                case LLFolderType.EType.FT_LANDMARK: name = "Landmarks"; break;
                case LLFolderType.EType.FT_CLOTHING: name = "Clothing"; break;
                case LLFolderType.EType.FT_OBJECT: name = "Objects"; break;
                case LLFolderType.EType.FT_NOTECARD: name = "Notecards"; break;
                case LLFolderType.EType.FT_ROOT_INVENTORY: name = "Sys"; break;
                case LLFolderType.EType.FT_LSL_TEXT: name = "Scripts"; break;
                case LLFolderType.EType.FT_BODYPART: name = "BodyParts"; break;
                case LLFolderType.EType.FT_TRASH: name = "Trash"; break;
                case LLFolderType.EType.FT_SNAPSHOT_CATEGORY: name = "Snapshots"; break;
                case LLFolderType.EType.FT_LOST_AND_FOUND: name = "Lost"; break;
                case LLFolderType.EType.FT_ANIMATION: name = "Animations"; break;
                case LLFolderType.EType.FT_GESTURE: name = "Gestures"; break;
                case LLFolderType.EType.FT_FAVORITE: name = "Favorites"; break;
                case LLFolderType.EType.FT_CURRENT_OUTFIT:
                case LLFolderType.EType.FT_OUTFIT:
                case LLFolderType.EType.FT_MY_OUTFITS: name = "LookFolder"; break;
                case LLFolderType.EType.FT_MESH: name = "Meshes"; break;
                case LLFolderType.EType.FT_SETTINGS: name = "Settings"; break;
                case LLFolderType.EType.FT_MATERIAL: name = "Materials"; break;
                case LLFolderType.EType.FT_INBOX: name = "Inbox"; break;
                case LLFolderType.EType.FT_OUTBOX: name = "Outbox"; break;
                case LLFolderType.EType.FT_BASIC_ROOT:
                case LLFolderType.EType.FT_MARKETPLACE_LISTINGS: name = "Sys"; break;
                case LLFolderType.EType.FT_MARKETPLACE_STOCK: name = "StockFolder"; break;
                case LLFolderType.EType.FT_MARKETPLACE_VERSION: name = "VersionFolder"; break;
                case LLFolderType.EType.FT_FIRESTORM: name = "Firestorm"; break;
                case LLFolderType.EType.FT_PHOENIX: name = "Phoenix"; break;
                case LLFolderType.EType.FT_RLV: name = "RLV"; break;
                case LLFolderType.EType.FT_MY_SUITCASE: name = "Suitcase"; break;
                default: name = "Folder"; break;     // FT_NONE and the ensembles' default
            }
            return "Inv_" + name + (open ? "Open" : "Closed");
        }

        public static string itemIconName(LLViewerInventoryItem item)
        {
            switch (item.getType())
            {
                case LLAssetType.EType.AT_TEXTURE:
                    return item.getInventoryType() == LLInventoryType.EType.IT_SNAPSHOT ? "Inv_Snapshot" : "Inv_Texture";
                case LLAssetType.EType.AT_MATERIAL:
                    return "Inv_Material";
                case LLAssetType.EType.AT_MESH:
                    return "Inv_Mesh";
                case LLAssetType.EType.AT_LINK:
                    return "Inv_LinkItem";
                case LLAssetType.EType.AT_LINK_FOLDER:
                    return "Inv_LinkFolder";
                default:
                    return "Inv_Unknown";
            }
        }
    }
}
