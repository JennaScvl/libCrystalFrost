/*
 * libcrystalfrost - the inventory bridge: see cf_inventory_bridge.h.
 *
 * This library is derived from the Firestorm viewer and is licensed under
 * the GNU Lesser General Public License, version 2.1.
 */
#include "llviewerprecompiledheaders.h"
#include "cf_inventory_bridge.h"

#include <string>
#include <vector>
#include <boost/json.hpp>

#include "cf_mpsc.h"
#include "cf_msgapi.h"      // PollQueue
#include "llsdjson.h"       // LlsdFromJson

#include "llagent.h"
#include "llinventorymodel.h"
#include "llinventorymodelbackgroundfetch.h"
#include "llinventoryobserver.h"
#include "llviewerinventory.h"

namespace cf
{
namespace inventory_bridge
{
namespace
{
    namespace json = boost::json;

    // ---- library thread -> the client ----
    PollQueue gEvents("cf_inventory_poll", 65536);
    // ---- any thread -> the library thread ----
    MpscList<std::string> gOps;

    // library thread
    LLUUID gDumpedRoot;                 // the root the last dump was for (null: no dump / cleared)
    constexpr size_t DUMP_CHUNK = 1000; // records per dump event

    std::string idStr(const LLUUID& id) { return id.asString(); }

    json::object catRecord(const LLViewerInventoryCategory* cat)
    {
        json::object o;
        o["id"] = idStr(cat->getUUID());
        o["parent"] = idStr(cat->getParentUUID());
        o["name"] = cat->getName();
        o["type"] = (S32)cat->getPreferredType();
        o["version"] = cat->getVersion();
        o["descendents"] = cat->getDescendentCount();
        o["owner"] = idStr(cat->getOwnerID());
        o["thumbnail"] = idStr(cat->getThumbnailUUID());
        return o;
    }

    json::object itemRecord(const LLViewerInventoryItem* item)
    {
        // the item's OWN fields (LLInventoryItem's), never resolved through a link
        const LLInventoryItem* raw = item;
        const LLPermissions& perm = raw->LLInventoryItem::getPermissions();
        const LLSaleInfo& sale = raw->LLInventoryItem::getSaleInfo();
        json::object o;
        o["id"] = idStr(item->getUUID());
        o["parent"] = idStr(item->getParentUUID());
        o["name"] = raw->LLInventoryItem::getName();
        o["desc"] = raw->LLInventoryItem::getDescription();
        o["type"] = (S32)item->getActualType();
        o["inv_type"] = (S32)raw->LLInventoryItem::getInventoryType();
        o["flags"] = raw->LLInventoryItem::getFlags();
        o["asset_id"] = idStr(raw->LLInventoryItem::getAssetUUID());
        if (item->getIsLinkType())
        {
            o["linked_id"] = idStr(raw->LLInventoryItem::getLinkedUUID());
        }
        o["creator"] = idStr(perm.getCreator());
        o["owner"] = idStr(perm.getOwner());
        o["last_owner"] = idStr(perm.getLastOwner());
        o["group"] = idStr(perm.getGroup());
        o["group_owned"] = perm.isGroupOwned();
        o["perm_base"] = perm.getMaskBase();
        o["perm_owner"] = perm.getMaskOwner();
        o["perm_group"] = perm.getMaskGroup();
        o["perm_everyone"] = perm.getMaskEveryone();
        o["perm_next"] = perm.getMaskNextOwner();
        o["sale_type"] = (S32)sale.getSaleType();
        o["sale_price"] = sale.getSalePrice();
        o["creation_date"] = (int64_t)raw->LLInventoryItem::getCreationDate();
        o["thumbnail"] = idStr(raw->LLInventoryItem::getThumbnailUUID());
        o["complete"] = item->isFinished();
        return o;
    }

    void push(const json::object& o)
    {
        gEvents.push(json::serialize(o));
    }

    // ---- the callbacks (LLInventoryCallback -> fire / result) ------------------------------------------------------
    class BridgeCallback : public LLInventoryCallback
    {
    public:
        explicit BridgeCallback(int64_t request_id) : mRequestId(request_id) {}

        void fire(const LLUUID& id) override
        {
            mIds.push_back(id);
            json::object o;
            o["op"] = "fire";
            o["request_id"] = mRequestId;
            o["id"] = idStr(id);
            // the object's record first, so the C# has it before its callback runs (an AIS callback can fire before
            // gInventory notifies its observers)
            if (const LLViewerInventoryCategory* cat = gInventory.getCategory(id))
            {
                o["category"] = catRecord(cat);
            }
            else if (const LLViewerInventoryItem* item = gInventory.getItem(id))
            {
                o["item"] = itemRecord(item);
            }
            push(o);
        }

        ~BridgeCallback() override
        {
            json::object o;
            o["op"] = "result";
            o["request_id"] = mRequestId;
            o["ok"] = true;
            json::array ids;
            for (const LLUUID& id : mIds)
            {
                ids.emplace_back(idStr(id));
            }
            o["ids"] = std::move(ids);
            push(o);
        }

    private:
        int64_t             mRequestId;
        std::vector<LLUUID> mIds;
    };

    void failed(int64_t request_id, const std::string& error)
    {
        json::object o;
        o["op"] = "result";
        o["request_id"] = request_id;
        o["ok"] = false;
        o["ids"] = json::array();
        o["error"] = error;
        push(o);
    }

    // ---- the observer ----------------------------------------------------------------------------------------------
    class Observer;
    Observer* gObserver = nullptr;

    class Observer : public LLInventoryObserver
    {
    public:
        ~Observer() override
        {
            // cleanupInventory deletes its observers: tick() adds a new one
            if (gObserver == this)
            {
                gObserver = nullptr;
            }
        }

        void changed(U32 mask) override
        {
            if (gDumpedRoot.isNull())
            {
                return;     // the dump will carry the state
            }
            json::object o;
            o["op"] = "changes";
            o["mask"] = mask;
            json::array cats, items, removed, added;
            for (const LLUUID& id : gInventory.getChangedIDs())
            {
                if (const LLViewerInventoryCategory* cat = gInventory.getCategory(id))
                {
                    cats.emplace_back(catRecord(cat));
                }
                else if (const LLViewerInventoryItem* item = gInventory.getItem(id))
                {
                    items.emplace_back(itemRecord(item));
                }
                else
                {
                    removed.emplace_back(idStr(id));
                }
            }
            for (const LLUUID& id : gInventory.getAddedIDs())
            {
                added.emplace_back(idStr(id));
            }
            o["categories"] = std::move(cats);
            o["items"] = std::move(items);
            o["removed"] = std::move(removed);
            o["added"] = std::move(added);
            if (gInventory.getTransactionId().notNull())
            {
                o["transaction_id"] = idStr(gInventory.getTransactionId());
            }
            push(o);
        }
    };

    // ---- the dump --------------------------------------------------------------------------------------------------
    void dump()
    {
        json::object reset;
        reset["op"] = "reset";
        reset["root"] = idStr(gInventory.getRootFolderID());
        reset["library_root"] = idStr(gInventory.getLibraryRootFolderID());
        reset["library_owner"] = idStr(gInventory.getLibraryOwnerID());
        reset["agent"] = idStr(gAgent.getID());
        push(reset);

        size_t total_cats = 0, total_items = 0;
        json::array cats, items;
        auto flush = [&](bool force)
        {
            if (!force && cats.size() + items.size() < DUMP_CHUNK)
            {
                return;
            }
            if (cats.empty() && items.empty())
            {
                return;
            }
            json::object o;
            o["op"] = "dump";
            o["categories"] = std::move(cats);
            o["items"] = std::move(items);
            push(o);
            cats = json::array();
            items = json::array();
        };

        for (const LLUUID& root : { gInventory.getRootFolderID(), gInventory.getLibraryRootFolderID() })
        {
            if (root.isNull())
            {
                continue;
            }
            if (const LLViewerInventoryCategory* cat = gInventory.getCategory(root))
            {
                cats.emplace_back(catRecord(cat));
                ++total_cats;
            }
            LLInventoryModel::cat_array_t cat_array;
            LLInventoryModel::item_array_t item_array;
            gInventory.collectDescendents(root, cat_array, item_array, LLInventoryModel::INCLUDE_TRASH);
            for (const auto& cat : cat_array)
            {
                cats.emplace_back(catRecord(cat));
                ++total_cats;
                flush(false);
            }
            for (const auto& item : item_array)
            {
                items.emplace_back(itemRecord(item));
                ++total_items;
                flush(false);
            }
        }
        flush(true);

        json::object done;
        done["op"] = "dump_done";
        done["categories"] = (uint64_t)total_cats;
        done["items"] = (uint64_t)total_items;
        push(done);
    }

    // ---- JSON helpers ----------------------------------------------------------------------------------------------
    const json::value* field(const json::object& o, const char* name)
    {
        auto it = o.find(name);
        return it == o.end() || it->value().is_null() ? nullptr : &it->value();
    }

    std::string getStr(const json::object& o, const char* name, const std::string& def = std::string())
    {
        const json::value* v = field(o, name);
        return v && v->is_string() ? std::string(v->as_string().c_str(), v->as_string().size()) : def;
    }

    LLUUID getId(const json::object& o, const char* name)
    {
        return LLUUID(getStr(o, name));
    }

    double getNum(const json::object& o, const char* name, double def)
    {
        const json::value* v = field(o, name);
        if (!v) return def;
        if (v->is_int64()) return (double)v->as_int64();
        if (v->is_uint64()) return (double)v->as_uint64();
        if (v->is_double()) return v->as_double();
        if (v->is_bool()) return v->as_bool() ? 1.0 : 0.0;
        return def;
    }

    bool getBool(const json::object& o, const char* name, bool def)
    {
        const json::value* v = field(o, name);
        if (!v) return def;
        if (v->is_bool()) return v->as_bool();
        return getNum(o, name, def ? 1.0 : 0.0) != 0.0;
    }

    std::vector<LLUUID> getIds(const json::object& o)
    {
        std::vector<LLUUID> ids;
        if (const json::value* v = field(o, "ids"); v && v->is_array())
        {
            for (const json::value& e : v->as_array())
            {
                if (e.is_string())
                {
                    ids.emplace_back(std::string(e.as_string().c_str(), e.as_string().size()));
                }
            }
        }
        else if (const json::value* one = field(o, "id"); one && one->is_string())
        {
            ids.emplace_back(std::string(one->as_string().c_str(), one->as_string().size()));
        }
        return ids;
    }

    LLSD getLLSD(const json::object& o, const char* name)
    {
        const json::value* v = field(o, name);
        return v ? LlsdFromJson(*v) : LLSD();
    }

    // ---- the ops ---------------------------------------------------------------------------------------------------
    void runTest(int64_t request_id);

    void runOp(const std::string& text)
    {
        boost::system::error_code ec;
        json::value root = json::parse(text, ec);
        if (ec || !root.is_object())
        {
            LL_WARNS("Inventory") << "cf_inventory_op: not a JSON object: " << text << LL_ENDL;
            return;
        }
        const json::object& o = root.as_object();
        const std::string op = getStr(o, "op");
        const int64_t request_id = (int64_t)getNum(o, "request_id", 0);

        if (op == "inventory_test")
        {
            runTest(request_id);
            return;
        }
        if (!gInventory.isInventoryUsable())
        {
            failed(request_id, "inventory not usable");
            return;
        }

        if (op == "create_category")
        {
            // LLInventoryModel::createNewCategory: the callback gets the new id (null on failure)
            LLPointer<LLInventoryCallback> cb = new BridgeCallback(request_id);
            gInventory.createNewCategory(getId(o, "parent"),
                                         (LLFolderType::EType)(S32)getNum(o, "type", (double)LLFolderType::FT_NONE),
                                         getStr(o, "name"),
                                         [cb](const LLUUID& new_id) mutable
                                         {
                                             if (new_id.notNull())
                                             {
                                                 cb->fire(new_id);
                                             }
                                         },
                                         getId(o, "thumbnail"));
        }
        else if (op == "link_inventory_objects" || op == "link_inventory_object")
        {
            LLInventoryObject::const_object_list_t objects;
            for (const LLUUID& id : getIds(o))
            {
                if (LLConstPointer<LLInventoryObject> obj = gInventory.getObject(id))
                {
                    objects.push_back(obj);
                }
                else
                {
                    LL_WARNS("Inventory") << "link_inventory_objects: no object " << id << LL_ENDL;
                }
            }
            link_inventory_array(getId(o, "category"), objects, new BridgeCallback(request_id));
        }
        else if (op == "remove_inventory_objects" || op == "remove_inventory_object")
        {
            LLPointer<LLInventoryCallback> cb = new BridgeCallback(request_id);
            for (const LLUUID& id : getIds(o))
            {
                remove_inventory_object(id, cb);
            }
        }
        else if (op == "remove_inventory_category")
        {
            remove_inventory_category(getId(o, "id"), new BridgeCallback(request_id));
        }
        else if (op == "purge_descendents")
        {
            purge_descendents_of(getId(o, "id"), new BridgeCallback(request_id));
        }
        else if (op == "remove_folder_contents")
        {
            remove_folder_contents(getId(o, "id"), getBool(o, "keep_outfit_links", false),
                                   new BridgeCallback(request_id));
        }
        else if (op == "slam_inventory_folder")
        {
            slam_inventory_folder(getId(o, "id"), getLLSD(o, "contents"), new BridgeCallback(request_id));
        }
        else if (op == "update_inventory_item")
        {
            update_inventory_item(getId(o, "id"), getLLSD(o, "updates"), new BridgeCallback(request_id));
        }
        else if (op == "update_inventory_category")
        {
            update_inventory_category(getId(o, "id"), getLLSD(o, "updates"), new BridgeCallback(request_id));
        }
        else if (op == "copy_inventory_item")
        {
            const LLUUID item_id = getId(o, "id");
            LLUUID owner = getId(o, "current_owner");
            if (owner.isNull())
            {
                if (const LLViewerInventoryItem* item = gInventory.getItem(item_id))
                {
                    owner = item->getPermissions().getOwner();
                }
            }
            copy_inventory_item(gAgent.getID(), owner, item_id, getId(o, "parent"), getStr(o, "new_name"),
                                new BridgeCallback(request_id));
        }
        else if (op == "move_inventory_object")
        {
            const LLUUID id = getId(o, "id");
            const bool restamp = getBool(o, "restamp", false);
            LLPointer<LLInventoryCallback> cb = new BridgeCallback(request_id);
            if (LLViewerInventoryItem* item = gInventory.getItem(id))
            {
                gInventory.changeItemParent(item, getId(o, "parent"), restamp);
                cb->fire(id);
            }
            else if (LLViewerInventoryCategory* cat = gInventory.getCategory(id))
            {
                gInventory.changeCategoryParent(cat, getId(o, "parent"), restamp);
                cb->fire(id);
            }
            else
            {
                LL_WARNS("Inventory") << "move_inventory_object: no object " << id << LL_ENDL;
            }
        }
        else if (op == "fetch_descendents")
        {
            const LLUUID id = getId(o, "id");
            if (getBool(o, "links", false))
            {
                LLPointer<LLInventoryCallback> cb = new BridgeCallback(request_id);
                LLInventoryModelBackgroundFetch::getInstance()->fetchFolderAndLinks(id, [cb]() {});
            }
            else
            {
                if (getBool(o, "recursive", false))
                {
                    LLInventoryModelBackgroundFetch::getInstance()->start(id, true);
                }
                else
                {
                    LLInventoryModelBackgroundFetch::getInstance()->scheduleFolderFetch(id, getBool(o, "forced", false));
                }
                LLPointer<LLInventoryCallback> cb = new BridgeCallback(request_id);
            }
        }
        else if (op == "fetch_cof")
        {
            LLPointer<LLInventoryCallback> cb = new BridgeCallback(request_id);
            LLInventoryModelBackgroundFetch::getInstance()->fetchCOF([cb]() {});
        }
        else if (op == "fetch_item")
        {
            LLInventoryModelBackgroundFetch::getInstance()->scheduleItemFetch(getId(o, "id"), getBool(o, "forced", false));
            LLPointer<LLInventoryCallback> cb = new BridgeCallback(request_id);
        }
        else if (op == "create_inventory_item")
        {
            const U32 next_owner_perm = (U32)getNum(o, "next_owner_perm", (double)(PERM_MOVE | PERM_TRANSFER));
            LLPointer<LLInventoryCallback> cb = new BridgeCallback(request_id);
            if (field(o, "wearable_type"))
            {
                create_inventory_wearable(gAgent.getID(), gAgent.getSessionID(), getId(o, "parent"),
                                          LLTransactionID::tnull, getStr(o, "name"), getStr(o, "desc"),
                                          (LLAssetType::EType)(S32)getNum(o, "asset_type", 0),
                                          (LLWearableType::EType)(S32)getNum(o, "wearable_type", 0),
                                          next_owner_perm, cb);
            }
            else
            {
                create_inventory_item(gAgent.getID(), gAgent.getSessionID(), getId(o, "parent"),
                                      LLTransactionID::tnull, getStr(o, "name"), getStr(o, "desc"),
                                      (LLAssetType::EType)(S32)getNum(o, "asset_type", 0),
                                      (LLInventoryType::EType)(S32)getNum(o, "inv_type", 0),
                                      (U8)getNum(o, "subtype", 0), next_owner_perm, cb);
            }
        }
        else
        {
            LL_WARNS("Inventory") << "cf_inventory_op: unknown op \"" << op << "\"" << LL_ENDL;
            failed(request_id, "unknown op " + op);
        }
    }

    // Test harnesses: the record builders on objects outside the model, the callback's fire / result, and the
    // not-usable answer, without a session.
    void runTest(int64_t request_id)
    {
        LLPointer<LLViewerInventoryCategory> cat = new LLViewerInventoryCategory(
            LLUUID("11111111-0000-0000-0000-000000000001"), LLUUID("11111111-0000-0000-0000-000000000000"),
            LLFolderType::FT_CLOTHING, "Test Folder", gAgent.getID());
        LLPermissions perm;
        perm.init(gAgent.getID(), gAgent.getID(), LLUUID::null, LLUUID::null);
        LLPointer<LLViewerInventoryItem> link = new LLViewerInventoryItem(
            LLUUID("11111111-0000-0000-0000-000000000002"), cat->getUUID(), perm,
            LLUUID("11111111-0000-0000-0000-000000000003"), LLAssetType::AT_LINK, LLInventoryType::IT_WEARABLE,
            "Test Link", "desc", LLSaleInfo::DEFAULT, 0, 1700000000);
        json::object o;
        o["op"] = "test";
        o["request_id"] = request_id;
        o["category"] = catRecord(cat);
        o["item"] = itemRecord(link);
        o["usable"] = gInventory.isInventoryUsable();
        push(o);
        {
            LLPointer<LLInventoryCallback> cb = new BridgeCallback(request_id);
            cb->fire(cat->getUUID());
        }   // -> fire, then result{ids:[cat]}
        if (!gInventory.isInventoryUsable())
        {
            failed(request_id, "inventory not usable");
        }
        LL_INFOS("Inventory") << "inventory_test: done" << LL_ENDL;
    }
}

// ---- library thread ---------------------------------------------------------------------------------------------

void init()
{
    if (!gObserver)
    {
        gObserver = new Observer();
        gInventory.addObserver(gObserver);
    }
}

void tick()
{
    if (!gObserver || !gInventory.containsObserver(gObserver))
    {
        gObserver = new Observer();
        gInventory.addObserver(gObserver);
    }

    const bool usable = gInventory.isInventoryUsable();
    if (usable && gInventory.getRootFolderID() != gDumpedRoot)
    {
        gDumpedRoot = gInventory.getRootFolderID();
        dump();
    }
    else if (!usable && gDumpedRoot.notNull())
    {
        gDumpedRoot.setNull();
        gEvents.push("{\"op\":\"cleared\"}");
    }

    std::vector<std::string> ops;
    gOps.drain([&ops](std::string& text) { ops.push_back(std::move(text)); });
    for (const std::string& text : ops)
    {
        runOp(text);
    }
}

// ---- any thread -------------------------------------------------------------------------------------------------

void op(const char* json)
{
    if (json && *json)
    {
        gOps.push(std::string(json));
    }
}

int32_t poll(char* buffer, int32_t capacity)
{
    return gEvents.poll(buffer, capacity);
}

}
}
