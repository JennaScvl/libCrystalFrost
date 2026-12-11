// libcrystalfrost - C# mirrors of Firestorm's LLViewerInventoryItem / LLViewerInventoryCategory (llviewerinventory.h),
// LLInventoryCallback / LLBoostFuncInventoryCallback, and the llviewerinventory.cpp free functions LLAppearanceMgr calls
// (link_inventory_array, remove_inventory_items, update_inventory_item, copy_inventory_item, create_inventory_item, ...).
//
// The objects are filled from the inventory bridge's records (client/cf_inventory_bridge.h); they hold the item's OWN
// fields and resolve links on read exactly as LLViewerInventoryItem does. The free functions are ops on the library
// thread (cf_inventory_op): they never block, and the callback runs later on Unity's main thread when
// LLInventoryModel.Pump delivers the op's fire / result events.
// This library is derived from the Firestorm viewer and is licensed under the GNU Lesser General Public License,
// version 2.1.
using System;
using System.Collections.Generic;
using CrystalFrost.Runtime.Teleport;

namespace CrystalFrost.Runtime.Inventory
{
    public abstract class LLInventoryObject
    {
        protected LLUUID mUUID;
        protected LLUUID mParentUUID;
        protected LLUUID mThumbnailUUID;
        protected string mName = string.Empty;
        protected LLAssetType.EType mType = LLAssetType.EType.AT_NONE;

        public LLUUID getUUID() => mUUID;
        public LLUUID getParentUUID() => mParentUUID;
        public virtual LLUUID getThumbnailUUID() => mThumbnailUUID;
        public virtual string getName() => mName;
        public virtual LLAssetType.EType getType() => mType;
        public LLAssetType.EType getActualType() => mType;     // bypasses indirection for linked items
        public bool getIsLinkType() => LLAssetType.lookupIsLinkType(mType);
        public virtual LLUUID getLinkedUUID() => mUUID;

        internal void setParentInternal(LLUUID parent) => mParentUUID = parent;
    }

    public class LLViewerInventoryCategory : LLInventoryObject
    {
        public const int VERSION_UNKNOWN = -1;
        public const int DESCENDENT_COUNT_UNKNOWN = -1;

        private LLFolderType.EType mPreferredType = LLFolderType.EType.FT_NONE;
        private LLUUID mOwnerID;
        private int mVersion = VERSION_UNKNOWN;
        private int mDescendentCount = DESCENDENT_COUNT_UNKNOWN;

        public LLViewerInventoryCategory(LLUUID uuid) { mUUID = uuid; mType = LLAssetType.EType.AT_CATEGORY; }

        public LLFolderType.EType getPreferredType() => mPreferredType;
        public LLUUID getOwnerID() => mOwnerID;
        public int getVersion() => mVersion;
        public int getDescendentCount() => mDescendentCount;
        // Firestorm: the count of children the viewer has (the model's child lists)
        public int getViewerDescendentCount()
        {
            LLInventoryModel.gInventory.getDirectDescendentsOf(mUUID, out var cats, out var items);
            return (cats?.Count ?? 0) + (items?.Count ?? 0);
        }
        public bool isVersionKnown() => mVersion != VERSION_UNKNOWN;

        internal void apply(JsonValue r)
        {
            mParentUUID = r["parent"].AsUUID();
            mName = r["name"].AsString() ?? string.Empty;
            mPreferredType = (LLFolderType.EType)r["type"].AsInt();
            mVersion = r["version"].AsInt();
            mDescendentCount = r["descendents"].AsInt();
            mOwnerID = r["owner"].AsUUID();
            mThumbnailUUID = r["thumbnail"].AsUUID();
        }
    }

    public struct LLPermissionsMirror
    {
        public LLUUID Creator, Owner, LastOwner, Group;
        public bool GroupOwned;
        public uint Base, OwnerMask, GroupMask, Everyone, NextOwner;

        public LLUUID getCreator() => Creator;
        public LLUUID getOwner() => Owner;
        public LLUUID getLastOwner() => LastOwner;
        public LLUUID getGroup() => Group;
        public bool isGroupOwned() => GroupOwned;
        public uint getMaskBase() => Base;
        public uint getMaskOwner() => OwnerMask;
        public uint getMaskGroup() => GroupMask;
        public uint getMaskEveryone() => Everyone;
        public uint getMaskNextOwner() => NextOwner;
    }

    public struct LLSaleInfoMirror
    {
        // LLSaleInfo::EForSale
        public const int FS_NOT = 0, FS_ORIGINAL = 1, FS_COPY = 2, FS_CONTENTS = 3;
        public int SaleType;
        public int SalePrice;
        public int getSaleType() => SaleType;
        public int getSalePrice() => SalePrice;
    }

    public class LLViewerInventoryItem : LLInventoryObject
    {
        // LLWearableType::EType's WT_INVALID / WT_NONE (llwearabletype.h)
        public const int WT_INVALID = 255;
        public const int WT_NONE = -1;

        private string mDescription = string.Empty;
        private LLInventoryType.EType mInventoryType = LLInventoryType.EType.IT_NONE;
        private uint mFlags;
        private LLUUID mAssetUUID;
        private LLPermissionsMirror mPermissions;
        private LLSaleInfoMirror mSaleInfo;
        private long mCreationDate;
        private bool mIsComplete;

        public LLViewerInventoryItem(LLUUID uuid) { mUUID = uuid; }

        internal void apply(JsonValue r)
        {
            mParentUUID = r["parent"].AsUUID();
            mName = r["name"].AsString() ?? string.Empty;
            mDescription = r["desc"].AsString() ?? string.Empty;
            mType = (LLAssetType.EType)r["type"].AsInt();
            mInventoryType = (LLInventoryType.EType)r["inv_type"].AsInt();
            mFlags = r["flags"].AsUInt();
            mAssetUUID = r["asset_id"].AsUUID();
            mPermissions = new LLPermissionsMirror
            {
                Creator = r["creator"].AsUUID(),
                Owner = r["owner"].AsUUID(),
                LastOwner = r["last_owner"].AsUUID(),
                Group = r["group"].AsUUID(),
                GroupOwned = r["group_owned"].AsBool(),
                Base = r["perm_base"].AsUInt(),
                OwnerMask = r["perm_owner"].AsUInt(),
                GroupMask = r["perm_group"].AsUInt(),
                Everyone = r["perm_everyone"].AsUInt(),
                NextOwner = r["perm_next"].AsUInt(),
            };
            mSaleInfo = new LLSaleInfoMirror { SaleType = r["sale_type"].AsInt(), SalePrice = r["sale_price"].AsInt() };
            mCreationDate = r["creation_date"].AsLong();
            mThumbnailUUID = r["thumbnail"].AsUUID();
            mIsComplete = r["complete"].AsBool();
        }

        // ---- links (LLViewerInventoryItem::getLinkedItem / getLinkedCategory) ----
        public LLViewerInventoryItem getLinkedItem()
        {
            if (mType == LLAssetType.EType.AT_LINK)
            {
                LLViewerInventoryItem linked_item = LLInventoryModel.gInventory.getItem(mAssetUUID);
                if (linked_item != null && linked_item.getIsLinkType())
                {
                    return null;    // "Accessing link to link"
                }
                return linked_item;
            }
            return null;
        }

        public LLViewerInventoryCategory getLinkedCategory()
        {
            if (mType == LLAssetType.EType.AT_LINK_FOLDER)
            {
                return LLInventoryModel.gInventory.getCategory(mAssetUUID);
            }
            return null;
        }

        // LLInventoryItem::getLinkedUUID: the inventory id this item points to, else this item's id
        public override LLUUID getLinkedUUID() => getIsLinkType() ? mAssetUUID : mUUID;

        // If the item's type resolves to be a link, indirection failed (or it points to another link).
        public bool getIsBrokenLink() => LLAssetType.lookupIsLinkType(getType());

        // ---- resolved getters (LLViewerInventoryItem's overrides) ----
        public override LLAssetType.EType getType()
        {
            LLViewerInventoryItem linked_item = getLinkedItem();
            if (linked_item != null) return linked_item.getType();
            if (getLinkedCategory() != null) return LLAssetType.EType.AT_CATEGORY;
            return mType;
        }

        public override string getName()
        {
            LLViewerInventoryItem linked_item = getLinkedItem();
            if (linked_item != null) return linked_item.getName();
            LLViewerInventoryCategory linked_category = getLinkedCategory();
            if (linked_category != null) return linked_category.getName();
            return mName;
        }

        public LLUUID getAssetUUID()
        {
            LLViewerInventoryItem linked_item = getLinkedItem();
            return linked_item != null ? linked_item.getAssetUUID() : mAssetUUID;
        }

        public string getDescription()
        {
            LLViewerInventoryItem linked_item = getLinkedItem();
            return linked_item != null ? linked_item.getDescription() : mDescription;
        }

        public LLPermissionsMirror getPermissions()
        {
            LLViewerInventoryItem linked_item = getLinkedItem();
            return linked_item != null ? linked_item.getPermissions() : mPermissions;
        }

        public LLUUID getCreatorUUID() => getPermissions().Creator;

        public LLSaleInfoMirror getSaleInfo()
        {
            LLViewerInventoryItem linked_item = getLinkedItem();
            return linked_item != null ? linked_item.getSaleInfo() : mSaleInfo;
        }

        public override LLUUID getThumbnailUUID()
        {
            LLViewerInventoryItem linked_item = getLinkedItem();
            if (linked_item != null) return linked_item.getThumbnailUUID();
            LLViewerInventoryCategory linked_category = getLinkedCategory();
            if (linked_category != null) return linked_category.getThumbnailUUID();
            return mThumbnailUUID;
        }

        public LLInventoryType.EType getInventoryType()
        {
            LLViewerInventoryItem linked_item = getLinkedItem();
            if (linked_item != null) return linked_item.getInventoryType();
            if (getLinkedCategory() != null) return LLInventoryType.EType.IT_CATEGORY;
            return mInventoryType;
        }

        public uint getFlags()
        {
            LLViewerInventoryItem linked_item = getLinkedItem();
            return linked_item != null ? linked_item.getFlags() : mFlags;
        }

        public long getCreationDate()
        {
            LLViewerInventoryItem linked_item = getLinkedItem();
            return linked_item != null ? linked_item.getCreationDate() : mCreationDate;
        }

        public bool isWearableType() => getInventoryType() == LLInventoryType.EType.IT_WEARABLE;

        // LLWearableType::EType as int (WT_INVALID when not a wearable)
        public int getWearableType()
        {
            if (!isWearableType()) return WT_INVALID;
            return (int)(getFlags() & LLInventoryItemFlags.II_FLAGS_SUBTYPE_MASK);
        }

        public bool isFinished() => mIsComplete;

        // the item's own (unresolved) fields, as LLInventoryItem:: calls give them
        /// <summary>LLInventoryItem::getActualDescription: this item's own description (a link's included).</summary>
        public string getActualDescription() => mDescription;

        /// <summary>LLPermissions::allowModifyBy(agent, group) (the agent's own groups are not known here: group
        /// modify counts only for the item's own group mask with the agent in that group, which the mirror lacks).
        /// </summary>
        public bool allowModifyBy(LLUUID agent_id) => allowOperationBy(LLPermissionsFlags.PERM_MODIFY, agent_id);

        /// <summary>LLPermissions::allowCopyBy(agent).</summary>
        public bool allowCopyBy(LLUUID agent_id)
        {
            LLPermissionsMirror p = getPermissions();
            if (agent_id == p.Owner)
            {
                return (p.OwnerMask & LLPermissionsFlags.PERM_COPY) != 0;
            }
            return (p.Everyone & LLPermissionsFlags.PERM_COPY) != 0
                   && (p.OwnerMask & LLPermissionsFlags.PERM_TRANSFER) != 0;
        }

        /// <summary>LLPermissions::allowOperationBy(op, requester, group = null).</summary>
        public bool allowOperationBy(uint op, LLUUID agent_id)
        {
            LLPermissionsMirror p = getPermissions();
            if (agent_id.notNull() && agent_id == p.Owner)
            {
                return (p.OwnerMask & op) != 0;
            }
            return (p.Everyone & op) != 0;
        }

        public string getRawName() => mName;
        public string getRawDescription() => mDescription;
        public LLUUID getRawAssetUUID() => mAssetUUID;
        public LLInventoryType.EType getRawInventoryType() => mInventoryType;
        public uint getRawFlags() => mFlags;
    }

    // ---- callbacks ------------------------------------------------------------------------------------------------

    /// <summary>LLInventoryCallback: fire(id) per created / changed object.</summary>
    public abstract class LLInventoryCallback
    {
        public abstract void fire(LLUUID inv_item);

        /// <summary>Firestorm's destructor point: the op's callback was released (the native LLPointer went away).
        /// LLBoostFuncInventoryCallback runs its destroy func here.</summary>
        public virtual void onDestroy() { }

        // LLPointer<LLInventoryCallback> reference count. Every op that runs with this callback holds one reference
        // (taken when the op is sent, dropped when its result arrives); a Firestorm caller's own LLPointer is
        // hold() / release() around the code that hands the callback out. onDestroy runs when the last reference
        // goes, so a callback shared by several ops (LLUpdateAppearanceOnDestroy) is destroyed once, after all of
        // them, and one no op took is destroyed when its creator releases it - as in Firestorm.
        private int mRefs;
        private bool mDestroyed;

        /// <summary>Takes a reference (a Firestorm LLPointer copy). Returns this.</summary>
        public LLInventoryCallback hold()
        {
            mRefs++;
            return this;
        }

        /// <summary>Drops a reference; the last one runs onDestroy (once).</summary>
        public void release()
        {
            if (--mRefs > 0 || mDestroyed) return;
            mRefs = 0;
            mDestroyed = true;
            onDestroy();
        }
    }

    /// <summary>LLBoostFuncInventoryCallback: fire funcs per id, destroy func when the op is done.</summary>
    public sealed class LLBoostFuncInventoryCallback : LLInventoryCallback
    {
        private readonly List<Action<LLUUID>> mFireFuncs = new List<Action<LLUUID>>();
        private readonly Action mDestroyFunc;

        public LLBoostFuncInventoryCallback(Action<LLUUID> fire_func = null, Action destroy_func = null)
        {
            if (fire_func != null) mFireFuncs.Add(fire_func);
            mDestroyFunc = destroy_func;
        }

        public void addOnFireFunc(Action<LLUUID> fire_func)
        {
            if (fire_func != null) mFireFuncs.Add(fire_func);
        }

        public override void fire(LLUUID item_id)
        {
            foreach (Action<LLUUID> func in mFireFuncs)
            {
                func(item_id);
            }
        }

        public override void onDestroy() => mDestroyFunc?.Invoke();
    }

    /// <summary>
    /// llviewerinventory.cpp's free functions (and LLInventoryModel's server-side mutators), as ops on the library
    /// thread. Each returns at once; cb (may be null) fires later from LLInventoryModel.Pump.
    /// </summary>
    public static class LLViewerInventoryOps
    {
        private static JsonValue Op(string name, LLInventoryCallback cb)
        {
            JsonValue o = JsonValue.Object().Set("op", name);
            o.Set("request_id", (double)LLInventoryModel.gInventory.registerCallback(cb));
            return o;
        }

        private static JsonValue Ids(IEnumerable<LLUUID> ids)
        {
            JsonValue a = JsonValue.Array();
            foreach (LLUUID id in ids) a.Add(JsonValue.String(id.ToString()));
            return a;
        }

        private static JsonValue Llsd(IDictionary<string, object> updates)
        {
            JsonValue o = JsonValue.Object();
            if (updates == null) return o;
            foreach (KeyValuePair<string, object> kv in updates)
            {
                switch (kv.Value)
                {
                    case null: o.Set(kv.Key, JsonValue.Null()); break;
                    case string s: o.Set(kv.Key, s); break;
                    case bool b: o.Set(kv.Key, b); break;
                    case LLUUID u: o.Set(kv.Key, u); break;
                    case JsonValue j: o.Set(kv.Key, j); break;
                    case IConvertible c: o.Set(kv.Key, c.ToDouble(System.Globalization.CultureInfo.InvariantCulture)); break;
                    default: o.Set(kv.Key, kv.Value.ToString()); break;
                }
            }
            return o;
        }

        public static void link_inventory_object(LLUUID category, LLUUID id, LLInventoryCallback cb) =>
            link_inventory_array(category, new[] { id }, cb);

        public static void link_inventory_object(LLUUID category, LLInventoryObject baseobj, LLInventoryCallback cb) =>
            link_inventory_array(category, new[] { baseobj.getUUID() }, cb);

        public static void link_inventory_array(LLUUID category, IEnumerable<LLUUID> baseobj_ids, LLInventoryCallback cb) =>
            InventoryNative.Op(Op("link_inventory_objects", cb).Set("category", category).Set("ids", Ids(baseobj_ids)));

        public static void link_inventory_array(LLUUID category, IEnumerable<LLInventoryObject> baseobj_array,
                                                LLInventoryCallback cb)
        {
            var ids = new List<LLUUID>();
            foreach (LLInventoryObject obj in baseobj_array) if (obj != null) ids.Add(obj.getUUID());
            link_inventory_array(category, ids, cb);
        }

        public static void remove_inventory_object(LLUUID object_id, LLInventoryCallback cb) =>
            remove_inventory_items(new[] { object_id }, cb);

        public static void remove_inventory_item(LLUUID item_id, LLInventoryCallback cb) =>
            remove_inventory_items(new[] { item_id }, cb);

        public static void remove_inventory_items(IEnumerable<LLUUID> ids, LLInventoryCallback cb) =>
            InventoryNative.Op(Op("remove_inventory_objects", cb).Set("ids", Ids(ids)));

        public static void remove_inventory_items(IEnumerable<LLInventoryObject> items, LLInventoryCallback cb)
        {
            var ids = new List<LLUUID>();
            foreach (LLInventoryObject obj in items) if (obj != null) ids.Add(obj.getUUID());
            remove_inventory_items(ids, cb);
        }

        public static void remove_inventory_category(LLUUID cat_id, LLInventoryCallback cb) =>
            InventoryNative.Op(Op("remove_inventory_category", cb).Set("id", cat_id));

        public static void purge_descendents_of(LLUUID cat_id, LLInventoryCallback cb) =>
            InventoryNative.Op(Op("purge_descendents", cb).Set("id", cat_id));

        public static void remove_folder_contents(LLUUID folder_id, bool keep_outfit_links, LLInventoryCallback cb) =>
            InventoryNative.Op(Op("remove_folder_contents", cb).Set("id", folder_id).Set("keep_outfit_links", keep_outfit_links));

        /// <summary>slam_inventory_folder: contents = the LLSD array Firestorm builds (each an item's LLSD), as JSON.</summary>
        public static void slam_inventory_folder(LLUUID folder_id, JsonValue contents, LLInventoryCallback cb) =>
            InventoryNative.Op(Op("slam_inventory_folder", cb).Set("id", folder_id).Set("contents", contents ?? JsonValue.Array()));

        /// <summary>update_inventory_item(item_id, LLSD updates, cb): updates as name -> value ("name", "desc", ...).</summary>
        public static void update_inventory_item(LLUUID item_id, IDictionary<string, object> updates, LLInventoryCallback cb) =>
            InventoryNative.Op(Op("update_inventory_item", cb).Set("id", item_id).Set("updates", Llsd(updates)));

        public static void update_inventory_item(LLUUID item_id, JsonValue updates, LLInventoryCallback cb) =>
            InventoryNative.Op(Op("update_inventory_item", cb).Set("id", item_id).Set("updates", updates ?? JsonValue.Object()));

        public static void update_inventory_category(LLUUID cat_id, IDictionary<string, object> updates, LLInventoryCallback cb) =>
            InventoryNative.Op(Op("update_inventory_category", cb).Set("id", cat_id).Set("updates", Llsd(updates)));

        public static void update_inventory_category(LLUUID cat_id, JsonValue updates, LLInventoryCallback cb) =>
            InventoryNative.Op(Op("update_inventory_category", cb).Set("id", cat_id).Set("updates", updates ?? JsonValue.Object()));

        /// <summary>copy_inventory_item(agent_id, current_owner, item_id, parent_id, new_name, cb) (the agent is the
        /// library's own).</summary>
        public static void copy_inventory_item(LLUUID current_owner, LLUUID item_id, LLUUID parent_id, string new_name,
                                               LLInventoryCallback cb) =>
            InventoryNative.Op(Op("copy_inventory_item", cb).Set("id", item_id).Set("parent", parent_id)
                .Set("current_owner", current_owner).Set("new_name", new_name ?? string.Empty));

        /// <summary>LLInventoryModel::changeItemParent / changeCategoryParent (server and model).</summary>
        public static void move_inventory_object(LLUUID object_id, LLUUID parent_id, bool restamp, LLInventoryCallback cb) =>
            InventoryNative.Op(Op("move_inventory_object", cb).Set("id", object_id).Set("parent", parent_id).Set("restamp", restamp));

        public static void create_inventory_item(LLUUID parent, string name, string desc, LLAssetType.EType asset_type,
                                                 LLInventoryType.EType inv_type, byte subtype, uint next_owner_perm,
                                                 LLInventoryCallback cb) =>
            InventoryNative.Op(Op("create_inventory_item", cb).Set("parent", parent).Set("name", name ?? string.Empty)
                .Set("desc", desc ?? string.Empty).Set("asset_type", (int)asset_type).Set("inv_type", (int)inv_type)
                .Set("subtype", (int)subtype).Set("next_owner_perm", next_owner_perm));

        /// <summary>create_inventory_wearable (wearable_type: LLWearableType::EType).</summary>
        public static void create_inventory_wearable(LLUUID parent, string name, string desc, LLAssetType.EType asset_type,
                                                     int wearable_type, uint next_owner_perm, LLInventoryCallback cb) =>
            create_inventory_wearable(parent, LLUUID.Null, name, desc, asset_type, wearable_type, next_owner_perm, cb);

        /// <summary>create_inventory_wearable(agent, session, parent, transaction_id, ...): transaction_id is the
        /// wearable's (LLViewerWearable::getTransactionID, the one its saveNewAsset stored the asset under), so the
        /// server ties the new item to that asset.</summary>
        public static void create_inventory_wearable(LLUUID parent, LLUUID transaction_id, string name, string desc,
                                                     LLAssetType.EType asset_type, int wearable_type,
                                                     uint next_owner_perm, LLInventoryCallback cb)
        {
            JsonValue o = Op("create_inventory_item", cb).Set("parent", parent).Set("name", name ?? string.Empty)
                .Set("desc", desc ?? string.Empty).Set("asset_type", (int)asset_type).Set("wearable_type", wearable_type)
                .Set("next_owner_perm", next_owner_perm);
            if (transaction_id.notNull()) o.Set("transaction_id", transaction_id);
            InventoryNative.Op(o);
        }

        /// <summary>A folder fetch. links: LLInventoryModelBackgroundFetch::fetchFolderAndLinks (cb's destroy when
        /// done); recursive: start(cat_id, true); else scheduleFolderFetch. The last two report at once.</summary>
        public static void fetch_descendents(LLUUID cat_id, bool recursive, bool links, bool forced, LLInventoryCallback cb) =>
            InventoryNative.Op(Op("fetch_descendents", cb).Set("id", cat_id).Set("recursive", recursive).Set("links", links)
                .Set("forced", forced));

        public static void fetch_cof(LLInventoryCallback cb) => InventoryNative.Op(Op("fetch_cof", cb));

        public static void fetch_item(LLUUID item_id, bool forced, LLInventoryCallback cb) =>
            InventoryNative.Op(Op("fetch_item", cb).Set("id", item_id).Set("forced", forced));
    }
}
