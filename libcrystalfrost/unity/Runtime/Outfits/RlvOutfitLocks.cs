// Part of libcrystalfrost (LGPL 2.1). The RLVa wear / detach lock checks the outfit port runs at Firestorm's call sites,
// over the lock state the library publishes (the "rlv" event of the API 72 wearable bridge, client/cf_wearable_bridge.h).
//
// RLVa itself (commands, lock bookkeeping, RlvFolderLocks::refreshLockedLookups) stays in the library; it sends the
// resolved lock tables whenever they change. The CHECKS are ported here verbatim so they read C#'s own worn state
// (gAgentWearables, the attachments snapshot) and the C# inventory mirror:
//   rlvcommon.cpp   rlvPredCanWearItem / rlvPredCanNotWearItem / rlvPredCanRemoveItem
//   rlvhelper.cpp   RlvForceWear::isWearableItem / isWearingItem, rlvGetFirst/LastParenthesisedText
//   rlvlocks.h/.cpp RlvAttachPtLookup (getAttachPointIndex by name / folder / item, legacy naming),
//                   RlvAttachmentLocks (canAttach, canDetach, isLockedAttachment, isLockedAttachmentPoint,
//                   hasLockedAttachmentPoint), RlvWearableLocks (canWear, canRemove, isLockedWearable,
//                   hasLockedWearable(Type)), RlvFolderLocks (isLockedFolder, canRemoveItem, hasLockedFolder,
//                   isLockedAttachment / isLockedWearable)
//   rlvinventory.h  RlvInventory::getFoldedParent / isFoldedFolder
//
// The JSON of the snapshot is read only in Apply (one place to change if the native field list changes).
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
    /// <summary>rlvdefines.h ERlvLockMask.</summary>
    public static class ERlvLockMask
    {
        public const int RLV_LOCK_NONE = 0x00;
        public const int RLV_LOCK_ADD = 0x01;
        public const int RLV_LOCK_REMOVE = 0x02;
        public const int RLV_LOCK_ANY = RLV_LOCK_ADD | RLV_LOCK_REMOVE;
    }

    /// <summary>rlvdefines.h ERlvWearMask.</summary>
    public static class ERlvWearMask
    {
        public const int RLV_WEAR_LOCKED = 0x00;    // User can not wear the item at all
        public const int RLV_WEAR_ADD = 0x01;       // User can wear the item in addition to what's already worn
        public const int RLV_WEAR_REPLACE = 0x02;   // User can wear the item and replace what's currently worn
        public const int RLV_WEAR = 0x03;           // Convenience: combines RLV_WEAR_ADD and RLV_WEAR_REPLACE
    }

    public static class RlvOutfitLocks
    {
        // RlvFolderLocks: folderlock_source_t's ST_* / ELockPermission / ELockScope (rlvlocks.h)
        public const int ST_ATTACHMENT = 0x01, ST_ATTACHMENTPOINT = 0x02, ST_FOLDER = 0x04, ST_ROOTFOLDER = 0x08,
                         ST_SHAREDPATH = 0x10, ST_WEARABLETYPE = 0x20, ST_NONE = 0x00, ST_MASK_ANY = 0xFF;
        public const int PERM_ALLOW = 0x1, PERM_DENY = 0x2;
        public const int SCOPE_NODE = 0, SCOPE_SUBTREE = 1;

        private sealed class FolderLock
        {
            public LLUUID idRlvObj;
            public int eLockType;
            public int eLockPermission;
            public int eLockScope;
        }

        private static bool sEnabled;
        private static bool sLegacyNaming;
        private static bool sDeprecateExplicitPoint;
        private static readonly HashSet<int> sWearableTypeRem = new HashSet<int>();
        private static readonly HashSet<int> sWearableTypeAdd = new HashSet<int>();
        private static readonly HashSet<int> sAttachPtRem = new HashSet<int>();
        private static readonly HashSet<int> sAttachPtAdd = new HashSet<int>();
        private static readonly HashSet<LLUUID> sAttachObjRem = new HashSet<LLUUID>();
        // m_LockedFolderMap (resolved by the library's refreshLockedLookups), in the library's order
        private static readonly Dictionary<LLUUID, List<FolderLock>> sLockedFolderMap = new Dictionary<LLUUID, List<FolderLock>>();
        private static int sRootLockType;
        private static int sCntLockRem, sCntLockAdd;
        private static readonly HashSet<LLUUID> sLockedAttachmentRem = new HashSet<LLUUID>();
        private static readonly HashSet<LLUUID> sLockedWearableRem = new HashSet<LLUUID>();
        // RlvAttachPtLookup::m_AttachPtLookupMap (lower-case point names, plus "root")
        private static readonly Dictionary<string, int> sAttachPtLookupMap = new Dictionary<string, int>();

        /// <summary>The lock state changed (a new snapshot arrived).</summary>
        public static event Action Changed;

        /// <summary>rlv_handler_t::isEnabled() / RlvActions::isRlvEnabled().</summary>
        public static bool isEnabled => sEnabled;

        // ---- the snapshot (the only JSON reader) ------------------------------------------------------------------

        internal static void Apply(JsonValue ev)
        {
            sEnabled = ev["enabled"].AsBool();
            sLegacyNaming = ev["legacy_naming"].AsBool();
            sDeprecateExplicitPoint = ev["deprecate_explicit_point"].AsBool();
            Fill(sWearableTypeRem, ev["wearable_rem_locked"]);
            Fill(sWearableTypeAdd, ev["wearable_add_locked"]);
            Fill(sAttachPtRem, ev["attach_rem_locked_points"]);
            Fill(sAttachPtAdd, ev["attach_add_locked_points"]);
            FillIds(sAttachObjRem, ev["attach_rem_locked_objects"]);
            sLockedFolderMap.Clear();
            foreach (JsonValue l in ev["folder_locks"].Items)
            {
                LLUUID folder_id = l["folder_id"].AsUUID();
                if (!sLockedFolderMap.TryGetValue(folder_id, out List<FolderLock> list))
                {
                    sLockedFolderMap[folder_id] = list = new List<FolderLock>();
                }
                list.Add(new FolderLock
                {
                    // API 72 (cf_outfit_bridge): lock "add" | "rem", permission "allow" | "deny", scope "node" | "subtree"
                    idRlvObj = l["rlv_object"].AsUUID(),
                    eLockType = l["lock"].AsString() == "add" ? ERlvLockMask.RLV_LOCK_ADD : ERlvLockMask.RLV_LOCK_REMOVE,
                    eLockPermission = l["permission"].AsString() == "allow" ? 1 : 2,
                    eLockScope = l["scope"].AsString() == "subtree" ? 1 : 0,
                });
            }
            sRootLockType = ev["root_lock_type"].AsInt();
            sCntLockRem = ev["folder_lock_rem_count"].AsInt();
            sCntLockAdd = ev["folder_lock_add_count"].AsInt();
            FillIds(sLockedAttachmentRem, ev["locked_attachments_rem"]);
            FillIds(sLockedWearableRem, ev["locked_wearables_rem"]);
            Changed?.Invoke();
        }

        internal static void Reset()
        {
            sEnabled = false;
            sWearableTypeRem.Clear(); sWearableTypeAdd.Clear();
            sAttachPtRem.Clear(); sAttachPtAdd.Clear(); sAttachObjRem.Clear();
            sLockedFolderMap.Clear();
            sRootLockType = sCntLockRem = sCntLockAdd = 0;
            sLockedAttachmentRem.Clear(); sLockedWearableRem.Clear();
            sAttachPtLookupMap.Clear();
        }

        private static void Fill(HashSet<int> set, JsonValue list)
        {
            set.Clear();
            foreach (JsonValue v in list.Items) set.Add(v.AsInt());
        }

        private static void FillIds(HashSet<LLUUID> set, JsonValue list)
        {
            set.Clear();
            foreach (JsonValue v in list.Items) set.Add(v.AsUUID());
        }

        // ---- RlvAttachPtLookup -------------------------------------------------------------------------------------

        // RlvAttachPtLookup::initLookupTable (from the attachments snapshot's point names)
        private static void initLookupTable()
        {
            if (sAttachPtLookupMap.Count > 0) return;
            foreach (KeyValuePair<int, string> pt in AttachmentSnapshot.PointNames)
            {
                string strAttachPtName = (pt.Value ?? string.Empty).ToLowerInvariant();
                if (!sAttachPtLookupMap.ContainsKey(strAttachPtName))
                    sAttachPtLookupMap[strAttachPtName] = pt.Key;
                // HACK: the RLV API randomly renames "Avatar Center" to "Root" so make sure we add it (but keep the
                // official name)
                if ("avatar center" == strAttachPtName && !sAttachPtLookupMap.ContainsKey("root"))
                    sAttachPtLookupMap["root"] = pt.Key;
            }
        }

        /// <summary>RlvAttachPtLookup::getAttachPointIndex(std::string).</summary>
        public static int getAttachPointIndex(string strText)
        {
            initLookupTable();
            return sAttachPtLookupMap.TryGetValue((strText ?? string.Empty).ToLowerInvariant(), out int idx) ? idx : 0;
        }

        /// <summary>RlvAttachPtLookup::getAttachPoint(idx) != NULL: the point exists on the self avatar.</summary>
        public static bool hasAttachPoint(int idxAttachPt) =>
            OutfitAgentState.isAgentAvatarValid && AttachmentSnapshot.PointNames.ContainsKey(idxAttachPt);

        /// <summary>RlvAttachPtLookup::getAttachPointIndex(const LLInventoryCategory*).</summary>
        public static int getAttachPointIndex(LLViewerInventoryCategory pFolder)
        {
            if (pFolder == null)
                return 0;

            // RLVa-1.0.1 added support for legacy matching
            if (sLegacyNaming)
                return getAttachPointIndexLegacy(pFolder);

            // Otherwise the only valid way to specify an attachment point in a folder name is: ^\.\(\s+attachpt\s+\)
            string name = pFolder.getName();
            string strAttachPt = rlvGetFirstParenthesisedText(name, out int idxMatch).Trim();
            return ((1 == idxMatch) && name.Length > 0 && ('.' == name[0])) ? getAttachPointIndex(strAttachPt) : 0;
        }

        /// <summary>RlvAttachPtLookup::getAttachPointIndex(const LLInventoryItem*, fFollowLinks).</summary>
        public static int getAttachPointIndex(LLViewerInventoryItem pItem, bool fFollowLinks = true)
        {
            // Sanity check - if it's not an object then it can't have an attachment point
            if ((pItem == null) || (LLAssetType.EType.AT_OBJECT != pItem.getType()))
                return 0;

            // If the item is an inventory link then we first examine its target before examining the link itself
            if ((LLAssetType.EType.AT_LINK == pItem.getActualType()) && fFollowLinks)
            {
                int idx = getAttachPointIndex(LLInventoryModel.gInventory.getItem(pItem.getLinkedUUID()), false);
                if (idx != 0)
                    return idx;
            }

            // The attachment point should be placed at the end of the item's name, surrounded by parenthesis
            string strAttachPt = (LLAssetType.EType.AT_LINK != pItem.getActualType())
                ? rlvGetLastParenthesisedText(pItem.getName(), out _) : string.Empty;
            strAttachPt = strAttachPt.Trim();

            // If the item is modify   : we look at the item's name first and only then at the containing folder
            // If the item is no modify: we look at the containing folder's name first and only then at the item itself
            int idxAttachPt;
            if (pItem.allowModifyBy(LLInventoryModel.gInventory.getAgentID()))
            {
                idxAttachPt = (strAttachPt.Length != 0) ? getAttachPointIndex(strAttachPt) : 0;
                if (idxAttachPt == 0)
                    idxAttachPt = getAttachPointIndex(LLInventoryModel.gInventory.getCategory(pItem.getParentUUID()));
            }
            else
            {
                idxAttachPt = getAttachPointIndex(LLInventoryModel.gInventory.getCategory(pItem.getParentUUID()));
                if ((idxAttachPt == 0) && (strAttachPt.Length != 0))
                    idxAttachPt = getAttachPointIndex(strAttachPt);
            }
            return idxAttachPt;
        }

        /// <summary>RlvAttachPtLookup::getAttachPoint(pItem): the point index if it exists on the avatar, else 0.</summary>
        public static int getAttachPoint(LLViewerInventoryItem pItem)
        {
            int idx = getAttachPointIndex(pItem);
            return hasAttachPoint(idx) ? idx : 0;
        }

        // RlvAttachPtLookup::getAttachPointIndexLegacy
        private static int getAttachPointIndexLegacy(LLViewerInventoryCategory pFolder)
        {
            string name = pFolder?.getName() ?? string.Empty;
            if (name.Length == 0)
                return 0;

            // Check for a (...) block *somewhere* in the name
            string strAttachPt = rlvGetFirstParenthesisedText(name, out int idxMatch);
            if (strAttachPt.Length != 0)
            {
                // Could be "(attachpt)", ".(attachpt)" or "Folder name (attachpt)"
                if ((0 != idxMatch) && ((1 != idxMatch) || ('.' == name[0])) &&      // No '(' or '.(' start
                    (idxMatch + strAttachPt.Length + 1 != name.Length))                 // or there's extra text
                {
                    // It's definitely not one of the first two so assume it's the last form
                    strAttachPt = rlvGetLastParenthesisedText(name, out _);
                }
            }
            else
            {
                // There's no paranthesised block, but it could still be "attachpt" or ".attachpt"
                strAttachPt = name;
                if ('.' == strAttachPt[0])
                    strAttachPt = strAttachPt.Substring(1);
            }
            return getAttachPointIndex(strAttachPt);
        }

        /// <summary>rlvhelper.cpp rlvGetFirstParenthesisedText (idxMatch -1 = npos).</summary>
        public static string rlvGetFirstParenthesisedText(string strText, out int idxMatch)
        {
            idxMatch = -1; // Assume we won't find anything
            strText = strText ?? string.Empty;
            int idxStart = strText.IndexOf('(');
            if (idxStart < 0)
                return string.Empty;

            int cntLevel = 1, idxIt = idxStart;
            while ((cntLevel > 0) && (++idxIt < strText.Length))
            {
                if ('(' == strText[idxIt])
                    cntLevel++;
                else if (')' == strText[idxIt])
                    cntLevel--;
            }

            if (idxIt < strText.Length)
            {
                idxMatch = idxStart; // Return the character index of the starting '('
                return strText.Substring(idxStart + 1, idxIt - idxStart - 1);
            }
            return string.Empty;
        }

        /// <summary>rlvhelper.cpp rlvGetLastParenthesisedText.</summary>
        public static string rlvGetLastParenthesisedText(string strText, out int idxStart)
        {
            idxStart = -1;
            strText = strText ?? string.Empty;
            int idxEnd = strText.LastIndexOf(')');
            if (idxEnd < 0)
                return string.Empty;

            int cntLevel = 1, idxIt = idxEnd;
            while ((cntLevel > 0) && (--idxIt >= 0))
            {
                if (')' == strText[idxIt])
                    cntLevel++;
                else if ('(' == strText[idxIt])
                    cntLevel--;
            }

            if (idxIt >= 0 && idxIt < strText.Length)
            {
                idxStart = idxIt;
                return strText.Substring(idxIt + 1, idxEnd - idxIt - 1);
            }
            return string.Empty;
        }

        // ---- RlvInventory ------------------------------------------------------------------------------------------

        /// <summary>RlvInventory::isFoldedFolder (composite folders are an RLVa experimental build option: off).</summary>
        public static bool isFoldedFolder(LLViewerInventoryCategory pFolder, bool fCheckComposite)
        {
            if (pFolder == null) return false;
            string name = pFolder.getName();
            return (sLegacyNaming || (name.Length > 0 && '.' == name[0])) &&
                   ((0 != getAttachPointIndex(pFolder))           // .(<attachpt>) type folder
                    || (".(nostrip)" == name));                    // .(nostrip) folder
        }

        /// <summary>RlvInventory::getFoldedParent.</summary>
        public static LLUUID getFoldedParent(LLUUID idFolder, bool fCheckComposite)
        {
            LLViewerInventoryCategory pFolder = LLInventoryModel.gInventory.getCategory(idFolder);
            while (pFolder != null && isFoldedFolder(pFolder, fCheckComposite))
                pFolder = LLInventoryModel.gInventory.getCategory(pFolder.getParentUUID());
            return pFolder?.getUUID() ?? LLUUID.Null;
        }

        // ---- RlvFolderLocks ----------------------------------------------------------------------------------------

        /// <summary>RlvFolderLocks::hasLockedFolder.</summary>
        public static bool hasLockedFolder(int eLock) =>
            (((eLock & ERlvLockMask.RLV_LOCK_REMOVE) != 0) && (sCntLockRem != 0)) ||
            (((eLock & ERlvLockMask.RLV_LOCK_ADD) != 0) && (sCntLockAdd != 0));

        /// <summary>RlvFolderLocks::hasLockedAttachment.</summary>
        public static bool folderHasLockedAttachment() => sLockedAttachmentRem.Count > 0;

        /// <summary>RlvFolderLocks::isLockedAttachment(item id).</summary>
        public static bool folderIsLockedAttachment(LLUUID idItem) => sLockedAttachmentRem.Contains(idItem);

        /// <summary>RlvFolderLocks::isLockedWearable(item id).</summary>
        public static bool folderIsLockedWearable(LLUUID idItem) => sLockedWearableRem.Contains(idItem);

        /// <summary>RlvFolderLocks::isLockedFolder(idFolder, eLockTypeMask, eSourceTypeMask) (no source list).</summary>
        public static bool isLockedFolder(LLUUID idFolder, int eLockTypeMask, int eSourceTypeMask = ST_MASK_ANY)
        {
            // Sanity check - if there are no folder locks then we don't have to actually do anything
            if (!hasLockedFolder(eLockTypeMask))
                return false;

            // Folded folders will be locked if their "parent" is locked
            idFolder = getFoldedParent(idFolder, true);
            if (idFolder.isNull())
                return false;

            // Walk up the folder tree and check if anything has 'idFolder' locked
            var idsRlvObjRem = new List<LLUUID>();
            var idsRlvObjAdd = new List<LLUUID>();
            LLUUID idFolderRoot = LLInventoryModel.gInventory.getRootFolderID();
            LLUUID idFolderCur = idFolder;
            while (idFolderRoot != idFolderCur)
            {
                if (sLockedFolderMap.TryGetValue(idFolderCur, out List<FolderLock> locks))
                {
                    foreach (FolderLock pLockDescr in locks)
                    {
                        // We can skip over the current lock if:
                        //   - the current lock type doesn't match eLockTypeMask
                        //   - it's a node lock and the current folder doesn't match
                        //   - we encountered a PERM_ALLOW lock from the current lock owner before which supercedes any
                        //     subsequent locks
                        //   - the lock source type doesn't match the mask passed in eSourceTypeMask
                        int eCurLockType = pLockDescr.eLockType & eLockTypeMask;
                        List<LLUUID> pidRlvObjList = (ERlvLockMask.RLV_LOCK_REMOVE == eCurLockType) ? idsRlvObjRem : idsRlvObjAdd;
                        if ((0 == eCurLockType) || ((SCOPE_NODE == pLockDescr.eLockScope) && (idFolder != idFolderCur)) ||
                            pidRlvObjList.Contains(pLockDescr.idRlvObj) ||
                            (0 == (pLockDescr.eLockType & eSourceTypeMask)))   // (verbatim RLVa: compares the lock type)
                        {
                            continue;
                        }

                        if (PERM_DENY == pLockDescr.eLockPermission)
                        {
                            return true;    // Folder is explicitly denied, indicate locked folder to our caller
                        }
                        else if (PERM_ALLOW == pLockDescr.eLockPermission)
                        {
                            pidRlvObjList.Add(pLockDescr.idRlvObj); // Folder is explicitly allowed, save the owner
                        }
                    }
                }

                // Move up to the folder tree
                LLViewerInventoryCategory pParent = LLInventoryModel.gInventory.getCategory(idFolderCur);
                idFolderCur = (pParent != null) ? pParent.getParentUUID() : idFolderRoot;
            }

            // If we didn't encounter an explicit deny lock with no exception then the folder is locked if the entire
            // inventory is locked down
            return ((sRootLockType & eLockTypeMask) != 0) && ((eSourceTypeMask & ST_ROOTFOLDER) != 0) &&
                   (idsRlvObjRem.Count == 0) && (idsRlvObjAdd.Count == 0);
        }

        /// <summary>RlvFolderLocks::canRemoveItem.</summary>
        public static bool canRemoveItemFromFolder(LLUUID idItem)
        {
            // Block removing items from locked folders (but disregard root folder locks)
            LLViewerInventoryItem pItem = LLInventoryModel.gInventory.getItem(idItem);
            LLUUID idFolder = pItem?.getParentUUID() ?? LLUUID.Null;
            int maskSource = ST_MASK_ANY & ~ST_ROOTFOLDER;
            return idFolder.notNull() && !isLockedFolder(idFolder, ERlvLockMask.RLV_LOCK_ANY, maskSource);
        }

        // ---- RlvAttachmentLocks ------------------------------------------------------------------------------------

        /// <summary>RlvAttachmentLocks::isLockedAttachmentPoint(idx, eLock).</summary>
        public static bool isLockedAttachmentPoint(int idxAttachPt, int eLock) =>
            (((eLock & ERlvLockMask.RLV_LOCK_REMOVE) != 0) && sAttachPtRem.Contains(idxAttachPt)) ||
            (((eLock & ERlvLockMask.RLV_LOCK_ADD) != 0) && sAttachPtAdd.Contains(idxAttachPt));

        /// <summary>RlvAttachmentLocks::hasLockedAttachmentPoint(eLock).</summary>
        public static bool hasLockedAttachmentPoint(int eLock) =>
            (((eLock & ERlvLockMask.RLV_LOCK_REMOVE) != 0) &&
             ((sAttachPtRem.Count > 0) || (sAttachObjRem.Count > 0) || folderHasLockedAttachment())) ||
            (((eLock & ERlvLockMask.RLV_LOCK_ADD) != 0) && (sAttachPtAdd.Count > 0));

        /// <summary>RlvAttachmentLocks::isLockedAttachment(const LLViewerObject*).</summary>
        public static bool isLockedAttachment(AttachmentSnapshot.AttachedObject pAttachObj)
        {
            // Object is locked if:
            //   - it's specifically marked as non-detachable (ie @detach=n)
            //   - it's attached to an attachment point that is RLV_LOCK_REMOVE locked (ie @remattach:<attachpt>=n)
            //   - it's part of a locked folder
            return (pAttachObj != null) &&
                   (sAttachObjRem.Contains(pAttachObj.ObjectID) ||
                    isLockedAttachmentPoint(pAttachObj.Point, ERlvLockMask.RLV_LOCK_REMOVE) ||
                    (!pAttachObj.Temp && folderIsLockedAttachment(pAttachObj.ItemID)));
        }

        /// <summary>RlvAttachmentLocks::canAttach(): at least one attachment point can be attached to.</summary>
        public static bool canAttach()
        {
            if (OutfitAgentState.isAgentAvatarValid)
            {
                foreach (int idxAttachPt in AttachmentSnapshot.PointNames.Keys)
                {
                    if (!isLockedAttachmentPoint(idxAttachPt, ERlvLockMask.RLV_LOCK_ADD))
                        return true;
                }
            }
            return false;
        }

        /// <summary>RlvAttachmentLocks::canDetach(const LLViewerJointAttachment*, fDetachAll) (point index; 0 = none).</summary>
        public static bool canDetach(int idxAttachPt, bool fDetachAll = false)
        {
            bool has_point = hasAttachPoint(idxAttachPt);
            if (has_point)
            {
                foreach (AttachmentSnapshot.AttachedObject obj in AttachmentSnapshot.objectsAt(idxAttachPt))
                {
                    if (fDetachAll ^ (!isLockedAttachment(obj)))
                        return !fDetachAll;
                }
            }
            return has_point && fDetachAll;
        }

        /// <summary>RlvAttachmentLocks::canAttach(const LLViewerJointAttachment*) (point index).</summary>
        public static int canAttachToPoint(int idxAttachPt)
        {
            // Non-attachable attachment point  => RLV_WEAR_LOCKED
            // One or more locked attachment(s) => RLV_WEAR_ADD
            // Unlocked attachment(s)           => RLV_WEAR_ADD | RLV_WEAR_REPLACE
            // Empty attachment point           => RLV_WEAR_ADD | RLV_WEAR_REPLACE
            return (hasAttachPoint(idxAttachPt) && !isLockedAttachmentPoint(idxAttachPt, ERlvLockMask.RLV_LOCK_ADD))
                ? ((canDetach(idxAttachPt, true) ? ERlvWearMask.RLV_WEAR_REPLACE : 0) | ERlvWearMask.RLV_WEAR_ADD)
                : ERlvWearMask.RLV_WEAR_LOCKED;
        }

        /// <summary>RlvAttachmentLocks::canAttach(const LLInventoryItem*, LLViewerJointAttachment** ppAttachPtOut).</summary>
        public static int canAttach(LLViewerInventoryItem pItem, out int attachPtOut)
        {
            // The specified item can be attached if:
            //   - it doesn't specify an attachment point and there is at least one attachment point that can be attached to
            //   - the attachment point it specifies can be attached to
            int pAttachPt = getAttachPoint(pItem);
            attachPtOut = pAttachPt;
            return (canAttach() && (pItem != null) && !isLockedFolder(pItem.getParentUUID(), ERlvLockMask.RLV_LOCK_ADD))
                ? ((pAttachPt == 0) ? ERlvWearMask.RLV_WEAR : canAttachToPoint(pAttachPt)) : ERlvWearMask.RLV_WEAR_LOCKED;
        }

        public static int canAttach(LLViewerInventoryItem pItem) => canAttach(pItem, out _);

        /// <summary>RlvAttachmentLocks::canDetach(const LLInventoryItem*).</summary>
        public static bool canDetach(LLViewerInventoryItem pItem)
        {
            AttachmentSnapshot.AttachedObject pAttachObj =
                ((pItem != null) && OutfitAgentState.isAgentAvatarValid) ? AttachmentSnapshot.getWornAttachment(pItem.getLinkedUUID()) : null;
            return (pAttachObj == null) || !isLockedAttachment(pAttachObj);
        }

        // ---- RlvWearableLocks --------------------------------------------------------------------------------------

        /// <summary>RlvWearableLocks::isLockedWearableType.</summary>
        public static bool isLockedWearableType(LLWearableType.EType eType, int eLock) =>
            (((eLock & ERlvLockMask.RLV_LOCK_REMOVE) != 0) && sWearableTypeRem.Contains((int)eType)) ||
            (((eLock & ERlvLockMask.RLV_LOCK_ADD) != 0) && sWearableTypeAdd.Contains((int)eType));

        /// <summary>RlvWearableLocks::hasLockedWearableType.</summary>
        public static bool hasLockedWearableType(int eLock) =>
            (((eLock & ERlvLockMask.RLV_LOCK_REMOVE) != 0) && (sWearableTypeRem.Count > 0)) ||
            (((eLock & ERlvLockMask.RLV_LOCK_ADD) != 0) && (sWearableTypeAdd.Count > 0));

        /// <summary>RlvWearableLocks::isLockedWearable.</summary>
        public static bool isLockedWearable(LLViewerWearable pWearable) =>
            (pWearable != null) &&
            (isLockedWearableType(pWearable.getType(), ERlvLockMask.RLV_LOCK_REMOVE) || folderIsLockedWearable(pWearable.getItemID()));

        /// <summary>RlvWearableLocks::hasLockedWearable(eType).</summary>
        public static bool hasLockedWearable(LLWearableType.EType eType)
        {
            // NOTE: we return true if there is at least 1 non-removable wearable currently worn on this wearable type
            LLAgentWearables w = LLAgentWearables.gAgentWearables;
            for (int idx = 0, cnt = w.getWearableCount(eType); idx < cnt; idx++)
                if (isLockedWearable(w.getViewerWearable(eType, idx)))
                    return true;
            return false;
        }

        /// <summary>RlvWearableLocks::canWear(LLWearableType::EType).</summary>
        public static int canWear(LLWearableType.EType eType)
        {
            // The specified wearable type can be worn on if:
            //   - the wearable type itself isn't RLV_LOCK_ADD locked => RLV_WEAR_ADD
            //     (and there are less than the maximum amount currently worn)
            //   - it doesn't have any non-removable wearables        => RLV_WEAR_REPLACE | RLV_WEAR_ADD = RLV_WEAR
            return (!isLockedWearableType(eType, ERlvLockMask.RLV_LOCK_ADD))
                ? ((!hasLockedWearable(eType))
                    ? ERlvWearMask.RLV_WEAR
                    : (LLAgentWearables.gAgentWearables.canAddWearable(eType)) ? ERlvWearMask.RLV_WEAR_ADD : ERlvWearMask.RLV_WEAR_LOCKED)
                : ERlvWearMask.RLV_WEAR_LOCKED;
        }

        /// <summary>RlvWearableLocks::canWear(const LLViewerInventoryItem*).</summary>
        public static int canWear(LLViewerInventoryItem pItem)
        {
            // The specified item can be worn if the wearable type it specifies can be worn on
            return ((pItem != null) && !isLockedFolder(pItem.getParentUUID(), ERlvLockMask.RLV_LOCK_ADD))
                ? canWear((LLWearableType.EType)pItem.getWearableType()) : ERlvWearMask.RLV_WEAR_LOCKED;
        }

        /// <summary>RlvWearableLocks::canRemove(const LLInventoryItem*).</summary>
        public static bool canRemove(LLViewerInventoryItem pItem)
        {
            // The specified item can be removed if its wearable can be removed
            LLViewerWearable pWearable = (pItem != null) ? LLAgentWearables.gAgentWearables.getWearableFromItemID(pItem.getLinkedUUID()) : null;
            return (pWearable != null) && !isLockedWearable(pWearable);
        }

        // ---- RlvForceWear / rlvcommon predicates -------------------------------------------------------------------

        /// <summary>RlvForceWear::isWearableItem.</summary>
        public static bool isWearableItem(LLViewerInventoryItem pItem)
        {
            LLAssetType.EType assetType = pItem?.getType() ?? LLAssetType.EType.AT_NONE;
            return (LLAssetType.EType.AT_BODYPART == assetType) || (LLAssetType.EType.AT_CLOTHING == assetType) ||
                   (LLAssetType.EType.AT_OBJECT == assetType) || (LLAssetType.EType.AT_GESTURE == assetType);
        }

        /// <summary>RlvForceWear::isWearingItem.</summary>
        public static bool isWearingItem(LLViewerInventoryItem pItem)
        {
            if (pItem == null) return false;
            switch (pItem.getActualType())
            {
                case LLAssetType.EType.AT_BODYPART:
                case LLAssetType.EType.AT_CLOTHING:
                    return LLAgentWearables.gAgentWearables.isWearingItem(pItem.getUUID());
                case LLAssetType.EType.AT_OBJECT:
                    return OutfitAgentState.isAgentAvatarValid && AttachmentSnapshot.isWearingAttachment(pItem.getUUID());
                case LLAssetType.EType.AT_GESTURE:
                    return OutfitAgentState.isGestureActive(pItem.getUUID());
                case LLAssetType.EType.AT_LINK:
                    return isWearingItem(LLInventoryModel.gInventory.getItem(pItem.getLinkedUUID()));
                default:
                    return false;
            }
        }

        /// <summary>rlvcommon.cpp rlvPredCanWearItem.</summary>
        public static bool rlvPredCanWearItem(LLViewerInventoryItem pItem, int eWearMask)
        {
            if ((pItem != null) && isWearableItem(pItem))
            {
                if (isWearingItem(pItem))
                    return true; // Special exception for currently worn items
                switch (pItem.getType())
                {
                    case LLAssetType.EType.AT_BODYPART:
                        // NOTE: only one body part of each type is allowed so the only way to wear one is if we can
                        // replace the current one
                        return ERlvWearMask.RLV_WEAR_LOCKED != (canWear(pItem) & ERlvWearMask.RLV_WEAR_REPLACE & eWearMask);
                    case LLAssetType.EType.AT_CLOTHING:
                        return ERlvWearMask.RLV_WEAR_LOCKED != (canWear(pItem) & eWearMask);
                    case LLAssetType.EType.AT_OBJECT:
                        return ERlvWearMask.RLV_WEAR_LOCKED != (canAttach(pItem) & eWearMask);
                    case LLAssetType.EType.AT_GESTURE:
                        return true;
                }
            }
            return false;
        }

        /// <summary>rlvcommon.cpp rlvPredCanNotWearItem.</summary>
        public static bool rlvPredCanNotWearItem(LLViewerInventoryItem pItem, int eWearMask) => !rlvPredCanWearItem(pItem, eWearMask);

        /// <summary>rlvcommon.cpp rlvPredCanRemoveItem(const LLUUID&).</summary>
        public static bool rlvPredCanRemoveItem(LLUUID idItem)
        {
            // Check the inventory item if it's available
            LLViewerInventoryItem pItem = LLInventoryModel.gInventory.getItem(idItem);
            if (pItem != null)
            {
                return rlvPredCanRemoveItem(pItem);
            }

            // Temporary attachments don't have inventory items associated with them so check the attachment itself
            if (OutfitAgentState.isAgentAvatarValid)
            {
                AttachmentSnapshot.AttachedObject pAttachObj = AttachmentSnapshot.getWornAttachment(idItem);
                return (pAttachObj != null) && !isLockedAttachment(pAttachObj);
            }
            return false;
        }

        /// <summary>rlvcommon.cpp rlvPredCanRemoveItem(const LLViewerInventoryItem*).</summary>
        public static bool rlvPredCanRemoveItem(LLViewerInventoryItem pItem)
        {
            if (pItem != null)
            {
                switch (pItem.getType())
                {
                    case LLAssetType.EType.AT_BODYPART:
                    case LLAssetType.EType.AT_CLOTHING:
                        return canRemove(pItem);
                    case LLAssetType.EType.AT_OBJECT:
                        return canDetach(pItem);
                    case LLAssetType.EType.AT_GESTURE:
                        return true;
                    case LLAssetType.EType.AT_LINK:
                    case LLAssetType.EType.AT_LINK_FOLDER:
                        // Broken links can always be removed since they don't represent a worn item
                        return true;
                }
            }
            return false;
        }

        /// <summary>rlvcommon.cpp rlvPredCanNotRemoveItem.</summary>
        public static bool rlvPredCanNotRemoveItem(LLViewerInventoryItem pItem) => !rlvPredCanRemoveItem(pItem);

        /// <summary>"RLVaDebugDeprecateExplicitPoint" (rez_attachment reads it).</summary>
        public static bool deprecateExplicitPoint => sDeprecateExplicitPoint;
    }
}
