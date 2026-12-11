/*
 * libcrystalfrost - the inventory bridge (API 70): a C# mirror of LLInventoryModel (unity/Runtime/Inventory), the
 * base the C# LLAppearanceMgr / LLAgentWearables / outfits ports build on.
 *
 * gInventory stays native (login skeleton, AIS / UDP updates, the background fetch, the cache). An
 * LLInventoryObserver on it turns every notifyObservers() into a delta for the C# model, and the C# asks for the
 * model's mutators (llviewerinventory.cpp's create / link / remove / update / copy, createNewCategory, the fetches)
 * by op. Every op carries a request_id; the LLInventoryCallback the op runs with reports back, so the C# chains its
 * callbacks exactly as Firestorm's LLInventoryCallback / LLBoostFuncInventoryCallback / AISAPI callbacks do.
 *
 * Native -> C# (cf_inventory_poll), in order, {"op":...}:
 *   reset{root, library_root, library_owner, agent}   the model is (re)usable: drop everything, a dump follows
 *   dump{categories:[cat...], items:[item...]}        the dump, in chunks (parents before children is NOT promised:
 *                                                     the C# links children once dump_done arrives)
 *   dump_done{categories, items}                      the dump is complete (counts)
 *   changes{mask, categories:[cat...], items:[item...], removed:[id...], added:[id...], transaction_id?}
 *                                                     one LLInventoryObserver::changed(mask): every changed id as its
 *                                                     current record, or in removed when the model no longer has it;
 *                                                     added = gInventory.getAddedIDs()
 *   cleared                                           the model went away (logout): the C# empties its mirror
 *   fire{request_id, id, category?|item?}             LLInventoryCallback::fire(id) (the object's record when the
 *                                                     model has it, so the C# has it before its callback runs)
 *   result{request_id, ok, ids:[...], error?}         the op's callback was released (Firestorm's destroy func:
 *                                                     LLBoostFuncInventoryCallback's nullary_func), ids = every id
 *                                                     fired; or the op failed at once (ok false, error)
 *   test{...}                                         inventory_test's output
 *
 *   cat  = {"id","parent","name","type"(LLFolderType preferred),"version","descendents","owner","thumbnail"}
 *   item = {"id","parent","name","desc","type"(the actual LLAssetType, link types included),"inv_type","flags",
 *           "asset_id","linked_id"(links only: getLinkedUUID),"creator","owner","last_owner","group","group_owned",
 *           "perm_base","perm_owner","perm_group","perm_everyone","perm_next","sale_type","sale_price",
 *           "creation_date","thumbnail","complete"}
 *   The item fields are the item's OWN (LLInventoryItem's), never resolved through a link: the C# resolves links as
 *   LLViewerInventoryItem does.
 *
 * C# -> native (cf_inventory_op), run on the library thread in order; every op takes "request_id" (a number):
 *   create_category{parent, type?, name, thumbnail?}           gInventory.createNewCategory -> fire(new id)
 *   link_inventory_objects{category, ids:[...]}                link_inventory_array (link_inventory_object: ids of 1,
 *                                                              or "id")
 *   remove_inventory_objects{ids:[...]}                        remove_inventory_items for items, remove_inventory_object
 *                                                              for categories (remove_inventory_object: "id")
 *   remove_inventory_category{id}                              remove_inventory_category
 *   purge_descendents{id}                                      purge_descendents_of
 *   remove_folder_contents{id, keep_outfit_links}              remove_folder_contents
 *   slam_inventory_folder{id, contents:[llsd...]}              slam_inventory_folder
 *   update_inventory_item{id, updates:{name?,desc?,...}}       update_inventory_item(id, LLSD updates)
 *   update_inventory_category{id, updates:{name?,...}}         update_inventory_category
 *   copy_inventory_item{id, parent, current_owner?, new_name?} copy_inventory_item (current_owner default: the item's
 *                                                              owner)
 *   move_inventory_object{id, parent, restamp?}                gInventory.changeItemParent / changeCategoryParent
 *   fetch_descendents{id, recursive?, links?, forced?}         links: fetchFolderAndLinks (result when done);
 *                                                              else LLInventoryModelBackgroundFetch start (recursive)
 *                                                              or scheduleFolderFetch (result at once)
 *   fetch_cof{}                                                LLInventoryModelBackgroundFetch::fetchCOF (result when
 *                                                              done)
 *   fetch_item{id, forced?}                                    scheduleItemFetch (result at once)
 *   create_inventory_item{parent, name, desc?, asset_type, inv_type, subtype?, wearable_type?, next_owner_perm?}
 *                                                              create_inventory_item, or create_inventory_wearable
 *                                                              when wearable_type is given
 *   inventory_test{}                                           (test harnesses) the record builders and the op
 *                                                              parser, without a session
 * Ops before the inventory is usable answer result{ok:false, error:"inventory not usable"}.
 *
 * This library is derived from the Firestorm viewer and is licensed under
 * the GNU Lesser General Public License, version 2.1.
 */
#pragma once

#include <cstdint>

namespace cf
{
    namespace inventory_bridge
    {
        // ---- library thread ----
        void init();    // the observer
        void tick();    // the dump / cleared transitions, then the queued ops in order

        // ---- any thread (the C API) ----
        void    op(const char* json);
        int32_t poll(char* buffer, int32_t capacity);
    }
}
