// libcrystalfrost - a C# mirror of Firestorm's LLInventoryModel (llinventorymodel.h), fed by the API 70 inventory
// bridge (client/cf_inventory_bridge.h). Runs on Unity's MAIN THREAD: Pump(budget) once per frame drains the bridge's
// events within a time budget, applies them, notifies the observers with Firestorm's change masks, and runs the ops'
// callbacks. It never waits on the library: mutators are ops (LLViewerInventoryOps / createNewCategory) that report
// back through fire / result events.
//
// Kept to Firestorm's names and call semantics so LLAppearanceMgr / LLAgentWearables port cleanly: getCategory,
// getItem, getObject, getDirectDescendentsOf, collectDescendents(If), isObjectDescendentOf,
// findCategoryUUIDForType(InRoot), findLibraryCategoryUUIDForType, getRootFolderID, isInventoryUsable,
// addChangedMask / notifyObservers / getChangedIDs / getAddedIDs, addObserver / removeObserver.
// This library is derived from the Firestorm viewer and is licensed under the GNU Lesser General Public License,
// version 2.1.
using System;
using System.Collections.Generic;
using System.Diagnostics;
using CrystalFrost.Runtime.Teleport;

namespace CrystalFrost.Runtime.Inventory
{
    /// <summary>LLInventoryObserver with Firestorm's mask bits (llinventoryobserver.h).</summary>
    public abstract class LLInventoryObserver
    {
        public const uint NONE = 0;
        public const uint LABEL = 1;
        public const uint INTERNAL = 2;
        public const uint ADD = 4;
        public const uint REMOVE = 8;
        public const uint STRUCTURE = 16;
        public const uint CALLING_CARD = 32;
        public const uint GESTURE = 64;
        public const uint REBUILD = 128;
        public const uint SORT = 256;
        public const uint CREATE = 512;
        public const uint UPDATE_CREATE = 1024;
        public const uint UPDATE_FAVORITE = 2048;
        public const uint ALL = 0xffffffff;

        public abstract void changed(uint mask);
    }

    /// <summary>An observer from a delegate.</summary>
    public sealed class LLInventoryCallbackObserver : LLInventoryObserver
    {
        private readonly Action<uint> mChanged;
        public LLInventoryCallbackObserver(Action<uint> changed) { mChanged = changed; }
        public override void changed(uint mask) => mChanged?.Invoke(mask);
    }

    /// <summary>LLInventoryCollectFunctor (llinventoryfunctions.h).</summary>
    public abstract class LLInventoryCollectFunctor
    {
        public abstract bool Invoke(LLViewerInventoryCategory cat, LLViewerInventoryItem item);
        public virtual bool exceedsLimit() => false;
    }

    public sealed class LLInventoryCollectLambda : LLInventoryCollectFunctor
    {
        private readonly Func<LLViewerInventoryCategory, LLViewerInventoryItem, bool> mFunc;
        public LLInventoryCollectLambda(Func<LLViewerInventoryCategory, LLViewerInventoryItem, bool> func) { mFunc = func; }
        public override bool Invoke(LLViewerInventoryCategory cat, LLViewerInventoryItem item) => mFunc(cat, item);
    }

    public sealed class LLAssetIDMatches : LLInventoryCollectFunctor
    {
        private readonly LLUUID mAssetID;
        public LLAssetIDMatches(LLUUID asset_id) { mAssetID = asset_id; }
        public override bool Invoke(LLViewerInventoryCategory cat, LLViewerInventoryItem item) =>
            item != null && item.getAssetUUID() == mAssetID;
    }

    public sealed class LLLinkedItemIDMatches : LLInventoryCollectFunctor
    {
        private readonly LLUUID mBaseItemID;
        public LLLinkedItemIDMatches(LLUUID item_id) { mBaseItemID = item_id; }
        public override bool Invoke(LLViewerInventoryCategory cat, LLViewerInventoryItem item) =>
            item != null && item.getIsLinkType() && item.getLinkedUUID() == mBaseItemID;
    }

    public sealed class LLIsFolderType : LLInventoryCollectFunctor
    {
        private readonly LLFolderType.EType mType;
        public LLIsFolderType(LLFolderType.EType type) { mType = type; }
        public override bool Invoke(LLViewerInventoryCategory cat, LLViewerInventoryItem item) =>
            cat != null && cat.getPreferredType() == mType;
    }

    public sealed class LLIsType : LLInventoryCollectFunctor
    {
        private readonly LLAssetType.EType mType;
        public LLIsType(LLAssetType.EType type) { mType = type; }
        public override bool Invoke(LLViewerInventoryCategory cat, LLViewerInventoryItem item)
        {
            if (mType == LLAssetType.EType.AT_CATEGORY && cat != null) return true;
            return item != null && item.getType() == mType;
        }
    }

    public sealed class LLIsOneOfTypes : LLInventoryCollectFunctor
    {
        private readonly List<LLAssetType.EType> mTypes;
        public LLIsOneOfTypes(IEnumerable<LLAssetType.EType> types) { mTypes = new List<LLAssetType.EType>(types); }
        public override bool Invoke(LLViewerInventoryCategory cat, LLViewerInventoryItem item)
        {
            foreach (LLAssetType.EType type in mTypes)
            {
                if (type == LLAssetType.EType.AT_CATEGORY && cat != null) return true;
                if (item != null && item.getType() == type) return true;
            }
            return false;
        }
    }

    public sealed class LLIsNotType : LLInventoryCollectFunctor
    {
        private readonly LLAssetType.EType mType;
        public LLIsNotType(LLAssetType.EType type) { mType = type; }
        public override bool Invoke(LLViewerInventoryCategory cat, LLViewerInventoryItem item)
        {
            if (mType == LLAssetType.EType.AT_CATEGORY && cat != null) return false;
            if (item != null) return item.getType() != mType;
            return true;
        }
    }

    public sealed class LLIsOfAssetType : LLInventoryCollectFunctor
    {
        private readonly LLAssetType.EType mType;
        public LLIsOfAssetType(LLAssetType.EType type) { mType = type; }
        public override bool Invoke(LLViewerInventoryCategory cat, LLViewerInventoryItem item)
        {
            if (mType == LLAssetType.EType.AT_CATEGORY && cat != null) return true;
            return item != null && item.getActualType() == mType;
        }
    }

    public sealed class LLIsValidItemLink : LLInventoryCollectFunctor
    {
        public override bool Invoke(LLViewerInventoryCategory cat, LLViewerInventoryItem item) =>
            item != null && item.getActualType() == LLAssetType.EType.AT_LINK && !item.getIsBrokenLink();
    }

    public sealed class LLNameCategoryCollector : LLInventoryCollectFunctor
    {
        private readonly string mName;
        public LLNameCategoryCollector(string name) { mName = name ?? string.Empty; }
        public override bool Invoke(LLViewerInventoryCategory cat, LLViewerInventoryItem item) =>
            cat != null && string.Equals(mName, cat.getName(), StringComparison.OrdinalIgnoreCase);
    }

    public sealed class LLFindWearables : LLInventoryCollectFunctor
    {
        public override bool Invoke(LLViewerInventoryCategory cat, LLViewerInventoryItem item) =>
            item != null && (item.getType() == LLAssetType.EType.AT_CLOTHING || item.getType() == LLAssetType.EType.AT_BODYPART);
    }

    public sealed class LLFindWearablesOfType : LLInventoryCollectFunctor
    {
        private int mWearableType;
        public LLFindWearablesOfType(int type) { mWearableType = type; }
        public void setType(int type) => mWearableType = type;
        public override bool Invoke(LLViewerInventoryCategory cat, LLViewerInventoryItem item)
        {
            if (item == null) return false;
            if (item.getType() != LLAssetType.EType.AT_CLOTHING && item.getType() != LLAssetType.EType.AT_BODYPART) return false;
            return item.getWearableType() == mWearableType;
        }
    }

    public sealed class LLFindByMask : LLInventoryCollectFunctor
    {
        private readonly ulong mFilterMask;
        public LLFindByMask(ulong mask) { mFilterMask = mask; }
        public override bool Invoke(LLViewerInventoryCategory cat, LLViewerInventoryItem item) =>
            item != null && (mFilterMask & (1UL << (int)item.getInventoryType())) != 0;
    }

    public sealed class LLFindNonLinksByMask : LLInventoryCollectFunctor
    {
        private ulong mFilterMask;
        public LLFindNonLinksByMask(ulong mask) { mFilterMask = mask; }
        public void setFilterMask(ulong mask) => mFilterMask = mask;
        public override bool Invoke(LLViewerInventoryCategory cat, LLViewerInventoryItem item) =>
            item != null && !item.getIsLinkType() && (mFilterMask & (1UL << (int)item.getInventoryType())) != 0;
    }

    public sealed class LLInventoryModel
    {
        public static readonly LLInventoryModel gInventory = new LLInventoryModel();

        // collectDescendents' include_trash
        public const bool EXCLUDE_TRASH = false;
        public const bool INCLUDE_TRASH = true;

        private readonly Dictionary<LLUUID, LLViewerInventoryCategory> mCategoryMap = new Dictionary<LLUUID, LLViewerInventoryCategory>();
        private readonly Dictionary<LLUUID, LLViewerInventoryItem> mItemMap = new Dictionary<LLUUID, LLViewerInventoryItem>();
        private readonly Dictionary<LLUUID, List<LLViewerInventoryCategory>> mParentChildCategoryTree = new Dictionary<LLUUID, List<LLViewerInventoryCategory>>();
        private readonly Dictionary<LLUUID, List<LLViewerInventoryItem>> mParentChildItemTree = new Dictionary<LLUUID, List<LLViewerInventoryItem>>();

        private LLUUID mRootFolderID, mLibraryRootFolderID, mLibraryOwnerID, mAgentID;
        private bool mIsAgentInvUsable;
        private bool mDumping;

        // notifications
        private uint mModifyMask;
        private readonly HashSet<LLUUID> mChangedItemIDs = new HashSet<LLUUID>();
        private readonly HashSet<LLUUID> mAddedItemIDs = new HashSet<LLUUID>();
        private LLUUID mTransactionId;
        private bool mIsNotifyObservers;
        private readonly List<LLInventoryObserver> mObservers = new List<LLInventoryObserver>();

        // ops in flight: request_id -> callback (null entries keep the id reserved)
        private long mNextRequestId;
        private readonly Dictionary<long, LLInventoryCallback> mCallbacks = new Dictionary<long, LLInventoryCallback>();

        private readonly Stopwatch mClock = new Stopwatch();
        private bool mNativeMissing;

        /// <summary>Why pumping stopped (an old library without API 70), or null.</summary>
        public string LastError { get; private set; }

        // ---- accessors -------------------------------------------------------------------------------------------

        public LLUUID getRootFolderID() => mRootFolderID;
        public LLUUID getLibraryRootFolderID() => mLibraryRootFolderID;
        public LLUUID getLibraryOwnerID() => mLibraryOwnerID;
        public bool isInventoryUsable() => mRootFolderID.notNull() && mIsAgentInvUsable;

        public LLViewerInventoryCategory getCategory(LLUUID id) =>
            mCategoryMap.TryGetValue(id, out LLViewerInventoryCategory cat) ? cat : null;

        public LLViewerInventoryItem getItem(LLUUID id) =>
            mItemMap.TryGetValue(id, out LLViewerInventoryItem item) ? item : null;

        public LLInventoryObject getObject(LLUUID id) => (LLInventoryObject)getCategory(id) ?? getItem(id);

        public int getCategoryCount() => mCategoryMap.Count;
        public int getItemCount() => mItemMap.Count;

        /// <summary>getDirectDescendentsOf: the model's own lists (null when the category has none / is unknown).
        /// Do not modify them.</summary>
        public void getDirectDescendentsOf(LLUUID cat_id, out List<LLViewerInventoryCategory> categories,
                                           out List<LLViewerInventoryItem> items)
        {
            mParentChildCategoryTree.TryGetValue(cat_id, out categories);
            mParentChildItemTree.TryGetValue(cat_id, out items);
        }

        public void getDirectDescendentsOf(LLUUID cat_id, List<LLViewerInventoryCategory> categories,
                                           List<LLViewerInventoryItem> items, LLInventoryCollectFunctor f)
        {
            if (mParentChildCategoryTree.TryGetValue(cat_id, out var cats))
            {
                foreach (LLViewerInventoryCategory cat in cats) if (f.Invoke(cat, null)) categories.Add(cat);
            }
            if (mParentChildItemTree.TryGetValue(cat_id, out var its))
            {
                foreach (LLViewerInventoryItem item in its) if (f.Invoke(null, item)) items.Add(item);
            }
        }

        public bool isObjectDescendentOf(LLUUID obj_id, LLUUID cat_id)
        {
            if (obj_id == cat_id) return true;
            LLInventoryObject obj = getObject(obj_id);
            while (obj != null)
            {
                LLUUID parent_id = obj.getParentUUID();
                if (parent_id.isNull()) return false;
                if (parent_id == cat_id) return true;
                obj = getCategory(parent_id);
            }
            return false;
        }

        public bool isCategoryComplete(LLUUID cat_id)
        {
            LLViewerInventoryCategory cat = getCategory(cat_id);
            if (cat == null || cat.getVersion() == LLViewerInventoryCategory.VERSION_UNKNOWN) return false;
            return cat.getDescendentCount() == cat.getViewerDescendentCount();
        }

        public LLUUID findCategoryUUIDForTypeInRoot(LLFolderType.EType preferred_type, LLUUID root_id)
        {
            LLUUID rv = LLUUID.Null;
            if (preferred_type == LLFolderType.EType.FT_ROOT_INVENTORY)
            {
                rv = root_id;
            }
            else if (root_id.notNull() && mParentChildCategoryTree.TryGetValue(root_id, out var cats))
            {
                foreach (LLViewerInventoryCategory p_cat in cats)
                {
                    if (p_cat != null && p_cat.getPreferredType() == preferred_type)
                    {
                        LLUUID folder_id = p_cat.getUUID();
                        if (rv.isNull() || folder_id < rv) rv = folder_id;
                    }
                }
            }
            return rv;
        }

        public LLUUID findCategoryUUIDForType(LLFolderType.EType preferred_type) =>
            findCategoryUUIDForTypeInRoot(preferred_type, mRootFolderID);

        public LLUUID findLibraryCategoryUUIDForType(LLFolderType.EType preferred_type) =>
            findCategoryUUIDForTypeInRoot(preferred_type, mLibraryRootFolderID);

        public LLUUID findCategoryByName(string name)
        {
            if (mParentChildCategoryTree.TryGetValue(mRootFolderID, out var cats))
            {
                foreach (LLViewerInventoryCategory cat in cats) if (cat.getName() == name) return cat.getUUID();
            }
            return LLUUID.Null;
        }

        public void collectDescendents(LLUUID id, List<LLViewerInventoryCategory> cats, List<LLViewerInventoryItem> items,
                                       bool include_trash)
        {
            collectDescendentsIf(id, cats, items, include_trash, new LLInventoryCollectLambda((c, i) => true));
        }

        /// <summary>LLInventoryModel::collectDescendentsIf, RLVa's follow_folder_links included.</summary>
        public void collectDescendentsIf(LLUUID id, List<LLViewerInventoryCategory> cats, List<LLViewerInventoryItem> items,
                                         bool include_trash, LLInventoryCollectFunctor add, bool follow_folder_links = false)
        {
            if (!include_trash)
            {
                LLUUID trash_id = findCategoryUUIDForType(LLFolderType.EType.FT_TRASH);
                if (trash_id.notNull() && trash_id == id) return;
            }
            if (mParentChildCategoryTree.TryGetValue(id, out var cat_array))
            {
                // a copy: a functor may change the model (Firestorm iterates a pointer to the live vector)
                foreach (LLViewerInventoryCategory cat in cat_array.ToArray())
                {
                    if (add.exceedsLimit()) break;
                    if (add.Invoke(cat, null)) cats.Add(cat);
                    collectDescendentsIf(cat.getUUID(), cats, items, include_trash, add, follow_folder_links);
                }
            }
            mParentChildItemTree.TryGetValue(id, out var item_array);
            if (item_array != null)
            {
                foreach (LLViewerInventoryItem item in item_array.ToArray())
                {
                    if (add.exceedsLimit()) break;
                    if (add.Invoke(null, item)) items.Add(item);
                }
            }
            if (follow_folder_links && item_array != null)
            {
                foreach (LLViewerInventoryItem item in item_array.ToArray())
                {
                    if (item != null && item.getActualType() == LLAssetType.EType.AT_LINK_FOLDER)
                    {
                        LLViewerInventoryCategory linked_cat = item.getLinkedCategory();
                        if (linked_cat != null && linked_cat.getPreferredType() != LLFolderType.EType.FT_OUTFIT)
                        {
                            if (add.Invoke(linked_cat, null)) cats.Add(linked_cat);
                            collectDescendentsIf(linked_cat.getUUID(), cats, items, include_trash, add, false);
                        }
                    }
                }
            }
        }

        /// <summary>LLInventoryModel::collectLinksTo: every link to id (items, or folder links to a category).</summary>
        public List<LLViewerInventoryItem> collectLinksTo(LLUUID id)
        {
            var items = new List<LLViewerInventoryItem>();
            LLUUID target = id;
            if (getItem(id) is LLViewerInventoryItem it && it.getIsLinkType()) target = it.getLinkedUUID();
            foreach (LLViewerInventoryItem item in mItemMap.Values)
            {
                if (item.getIsLinkType() && item.getLinkedUUID() == target) items.Add(item);
            }
            return items;
        }

        /// <summary>The agent the model belongs to (the reset's "agent").</summary>
        public LLUUID getAgentID() => mAgentID;

        /// <summary>LLInventoryModel::getLinkedItemID: a link's target id, else the id itself.</summary>
        public LLUUID getLinkedItemID(LLUUID object_id)
        {
            LLViewerInventoryItem item = getItem(object_id);
            if (item == null) return object_id;
            // Find the base item in case this a link (if it's not a link, this will just be inv_item_id)
            return item.getLinkedUUID();
        }

        /// <summary>LLInventoryModel::getLinkedItem.</summary>
        public LLViewerInventoryItem getLinkedItem(LLUUID object_id) =>
            object_id.notNull() ? getItem(getLinkedItemID(object_id)) : null;

        /// <summary>LLInventoryModel::hashDirectDescendentNames: a hash of the direct child items' names (a change
        /// detector for LLOutfitObserver; MD5 as Firestorm).</summary>
        public LLUUID hashDirectDescendentNames(LLUUID cat_id)
        {
            if (!mParentChildItemTree.TryGetValue(cat_id, out var items) || items == null) return LLUUID.Null;
            using (var md5 = System.Security.Cryptography.MD5.Create())
            {
                var sb = new System.Text.StringBuilder();
                foreach (LLViewerInventoryItem item in items)
                {
                    if (item == null) continue;
                    sb.Append(item.getName());
                }
                byte[] hash = md5.ComputeHash(System.Text.Encoding.UTF8.GetBytes(sb.ToString()));
                return new LLUUID(hash);
            }
        }

        // ---- notifications ---------------------------------------------------------------------------------------

        public void addObserver(LLInventoryObserver observer)
        {
            if (observer != null && !mObservers.Contains(observer)) mObservers.Add(observer);
        }

        public void removeObserver(LLInventoryObserver observer) => mObservers.Remove(observer);
        public bool containsObserver(LLInventoryObserver observer) => mObservers.Contains(observer);

        public IReadOnlyCollection<LLUUID> getChangedIDs() => mChangedItemIDs;
        public IReadOnlyCollection<LLUUID> getAddedIDs() => mAddedItemIDs;
        public LLUUID getTransactionId() => mTransactionId;

        /// <summary>Tells the observers something changed outside the model; the next notify carries it.</summary>
        public void addChangedMask(uint mask, LLUUID referent)
        {
            mModifyMask |= mask;
            if (referent.notNull()) mChangedItemIDs.Add(referent);
            if ((mask & LLInventoryObserver.ADD) != 0 && referent.notNull()) mAddedItemIDs.Add(referent);
        }

        public void notifyObservers() => notifyObservers(LLUUID.Null);

        public void notifyObservers(LLUUID transaction_id)
        {
            if (mIsNotifyObservers)
            {
                return;     // Firestorm: recursive notify is a bug; the change stays for the next notify
            }
            if (mModifyMask == LLInventoryObserver.NONE && mChangedItemIDs.Count == 0)
            {
                return;
            }
            mIsNotifyObservers = true;
            mTransactionId = transaction_id;
            try
            {
                foreach (LLInventoryObserver observer in mObservers.ToArray())
                {
                    if (!mObservers.Contains(observer)) continue;   // removed by an earlier observer
                    try
                    {
                        observer.changed(mModifyMask);
                    }
                    catch (Exception e)
                    {
                        LastError = "observer: " + e.Message;
                    }
                }
            }
            finally
            {
                mModifyMask = LLInventoryObserver.NONE;
                mChangedItemIDs.Clear();
                mAddedItemIDs.Clear();
                mTransactionId = LLUUID.Null;
                mIsNotifyObservers = false;
            }
        }

        public void idleNotifyObservers() => notifyObservers();

        // ---- server-side mutators on the model ---------------------------------------------------------------------

        /// <summary>LLInventoryModel::createNewCategory: callback gets the new id (on Unity's main thread, once the
        /// category is in this model).</summary>
        public void createNewCategory(LLUUID parent_id, LLFolderType.EType preferred_type, string name,
                                      Action<LLUUID> callback = null, LLUUID thumbnail_id = default)
        {
            long request_id = registerCallback(callback != null ? new LLBoostFuncInventoryCallback(callback) : null);
            JsonValue o = JsonValue.Object().Set("op", "create_category").Set("request_id", (double)request_id)
                .Set("parent", parent_id).Set("type", (int)preferred_type).Set("name", name ?? string.Empty);
            if (thumbnail_id.notNull()) o.Set("thumbnail", thumbnail_id);
            InventoryNative.Op(o);
        }

        public void changeItemParent(LLViewerInventoryItem item, LLUUID new_parent_id, bool restamp)
        {
            if (item == null || item.getParentUUID() == new_parent_id) return;
            LLViewerInventoryOps.move_inventory_object(item.getUUID(), new_parent_id, restamp, null);
        }

        public void changeCategoryParent(LLViewerInventoryCategory cat, LLUUID new_parent_id, bool restamp)
        {
            if (cat == null || cat.getParentUUID() == new_parent_id) return;
            LLViewerInventoryOps.move_inventory_object(cat.getUUID(), new_parent_id, restamp, null);
        }

        internal long registerCallback(LLInventoryCallback cb)
        {
            long id = ++mNextRequestId;
            mCallbacks[id] = cb;
            cb?.hold();     // the op's reference (released when its result arrives)
            return id;
        }

        // ---- the pump (Unity's main thread) ------------------------------------------------------------------------

        /// <summary>
        /// Once per frame on Unity's main thread: drains the bridge's events until the queue is empty or budgetMs is
        /// spent (a dump spreads over frames), applies them and notifies the observers. Never blocks.
        /// </summary>
        public void Pump(double budgetMs = 2.0)
        {
            if (mNativeMissing) return;
            mClock.Restart();
            try
            {
                while (true)
                {
                    string text = InventoryNative.Poll();
                    if (text == null) break;
                    JsonValue e = JsonValue.Parse(text);
                    if (e != null && e.IsObject) Apply(e);
                    if (mClock.Elapsed.TotalMilliseconds >= budgetMs) break;
                }
            }
            catch (EntryPointNotFoundException)
            {
                mNativeMissing = true;
                LastError = "libcrystalfrost has no inventory bridge (API 70)";
            }
            catch (DllNotFoundException)
            {
                mNativeMissing = true;
                LastError = "libcrystalfrost not found";
            }
        }

        /// <summary>Logout: empties the mirror and forgets the ops in flight (their callbacks never run, as
        /// Firestorm's die with the session).</summary>
        public void Reset()
        {
            bool had = mCategoryMap.Count > 0 || mItemMap.Count > 0;
            mCategoryMap.Clear();
            mItemMap.Clear();
            mParentChildCategoryTree.Clear();
            mParentChildItemTree.Clear();
            mRootFolderID = mLibraryRootFolderID = mLibraryOwnerID = mAgentID = LLUUID.Null;
            mIsAgentInvUsable = false;
            mDumping = false;
            mCallbacks.Clear();
            mChangedItemIDs.Clear();
            mAddedItemIDs.Clear();
            mModifyMask = LLInventoryObserver.NONE;
            if (had)
            {
                mModifyMask = LLInventoryObserver.ALL;
                notifyObservers();
            }
        }

        private void Apply(JsonValue e)
        {
            switch (e["op"].AsString())
            {
                case "reset":
                    Reset();
                    mRootFolderID = e["root"].AsUUID();
                    mLibraryRootFolderID = e["library_root"].AsUUID();
                    mLibraryOwnerID = e["library_owner"].AsUUID();
                    mAgentID = e["agent"].AsUUID();
                    mDumping = true;
                    break;

                case "dump":
                    foreach (JsonValue r in e["categories"].Items) UpsertCategory(r, false);
                    foreach (JsonValue r in e["items"].Items) UpsertItem(r, false);
                    break;

                case "dump_done":
                    // buildParentChildMap: the children lists from the parents, then usable
                    mDumping = false;
                    BuildParentChildMap();
                    mIsAgentInvUsable = true;
                    mModifyMask = LLInventoryObserver.ALL;
                    notifyObservers();
                    break;

                case "changes":
                {
                    foreach (JsonValue r in e["categories"].Items) UpsertCategory(r, true);
                    foreach (JsonValue r in e["items"].Items) UpsertItem(r, true);
                    foreach (JsonValue r in e["removed"].Items) DeleteObject(r.AsUUID());
                    foreach (JsonValue r in e["added"].Items) mAddedItemIDs.Add(r.AsUUID());
                    mModifyMask |= e["mask"].AsUInt();
                    notifyObservers(e.Has("transaction_id") ? e["transaction_id"].AsUUID() : LLUUID.Null);
                    break;
                }

                case "cleared":
                    Reset();
                    break;

                case "fire":
                {
                    if (e.Has("category")) UpsertCategory(e["category"], !mDumping);
                    if (e.Has("item")) UpsertItem(e["item"], !mDumping);
                    long request_id = e["request_id"].AsLong();
                    if (mCallbacks.TryGetValue(request_id, out LLInventoryCallback cb) && cb != null)
                    {
                        RunCallback(() => cb.fire(e["id"].AsUUID()));
                    }
                    break;
                }

                case "result":
                {
                    long request_id = e["request_id"].AsLong();
                    if (mCallbacks.TryGetValue(request_id, out LLInventoryCallback cb))
                    {
                        mCallbacks.Remove(request_id);
                        if (!e["ok"].AsBool()) LastError = "inventory op " + request_id + ": " + e["error"].AsString();
                        if (cb != null) RunCallback(cb.release);
                    }
                    break;
                }

                case "test":
                    LastError = null;
                    break;
            }
        }

        private void RunCallback(Action a)
        {
            try
            {
                a();
            }
            catch (Exception ex)
            {
                LastError = "inventory callback: " + ex.Message;
            }
        }

        private void UpsertCategory(JsonValue r, bool link)
        {
            LLUUID id = r["id"].AsUUID();
            if (id.isNull()) return;
            if (!mCategoryMap.TryGetValue(id, out LLViewerInventoryCategory cat))
            {
                cat = new LLViewerInventoryCategory(id);
                mCategoryMap[id] = cat;
                cat.apply(r);
                if (link) AddChild(mParentChildCategoryTree, cat.getParentUUID(), cat);
                return;
            }
            LLUUID old_parent = cat.getParentUUID();
            cat.apply(r);
            if (link && old_parent != cat.getParentUUID())
            {
                RemoveChild(mParentChildCategoryTree, old_parent, cat);
                AddChild(mParentChildCategoryTree, cat.getParentUUID(), cat);
            }
        }

        private void UpsertItem(JsonValue r, bool link)
        {
            LLUUID id = r["id"].AsUUID();
            if (id.isNull()) return;
            if (!mItemMap.TryGetValue(id, out LLViewerInventoryItem item))
            {
                item = new LLViewerInventoryItem(id);
                mItemMap[id] = item;
                item.apply(r);
                if (link) AddChild(mParentChildItemTree, item.getParentUUID(), item);
                return;
            }
            LLUUID old_parent = item.getParentUUID();
            item.apply(r);
            if (link && old_parent != item.getParentUUID())
            {
                RemoveChild(mParentChildItemTree, old_parent, item);
                AddChild(mParentChildItemTree, item.getParentUUID(), item);
            }
        }

        // LLInventoryModel::deleteObject: a category takes its descendents with it
        private void DeleteObject(LLUUID id)
        {
            if (mItemMap.TryGetValue(id, out LLViewerInventoryItem item))
            {
                mItemMap.Remove(id);
                RemoveChild(mParentChildItemTree, item.getParentUUID(), item);
                return;
            }
            if (mCategoryMap.TryGetValue(id, out LLViewerInventoryCategory cat))
            {
                if (mParentChildCategoryTree.TryGetValue(id, out var cats))
                {
                    foreach (LLViewerInventoryCategory child in cats.ToArray()) DeleteObject(child.getUUID());
                }
                if (mParentChildItemTree.TryGetValue(id, out var items))
                {
                    foreach (LLViewerInventoryItem child in items.ToArray()) DeleteObject(child.getUUID());
                }
                mParentChildCategoryTree.Remove(id);
                mParentChildItemTree.Remove(id);
                mCategoryMap.Remove(id);
                RemoveChild(mParentChildCategoryTree, cat.getParentUUID(), cat);
            }
        }

        private void BuildParentChildMap()
        {
            mParentChildCategoryTree.Clear();
            mParentChildItemTree.Clear();
            foreach (LLViewerInventoryCategory cat in mCategoryMap.Values)
            {
                AddChild(mParentChildCategoryTree, cat.getParentUUID(), cat);
            }
            foreach (LLViewerInventoryItem item in mItemMap.Values)
            {
                AddChild(mParentChildItemTree, item.getParentUUID(), item);
            }
        }

        private static void AddChild<T>(Dictionary<LLUUID, List<T>> tree, LLUUID parent, T child)
        {
            if (parent.isNull()) return;
            if (!tree.TryGetValue(parent, out List<T> list))
            {
                list = new List<T>();
                tree[parent] = list;
            }
            if (!list.Contains(child)) list.Add(child);
        }

        private static void RemoveChild<T>(Dictionary<LLUUID, List<T>> tree, LLUUID parent, T child)
        {
            if (tree.TryGetValue(parent, out List<T> list)) list.Remove(child);
        }
    }
}
