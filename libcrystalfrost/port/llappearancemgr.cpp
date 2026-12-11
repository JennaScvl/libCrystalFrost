/**
 * @file llappearancemgr.cpp
 * @brief Manager for initiating appearance changes on the viewer
 *
 * $LicenseInfo:firstyear=2004&license=viewerlgpl$
 * Second Life Viewer Source Code
 * Copyright (C) 2010, Linden Research, Inc.
 *
 * This library is free software; you can redistribute it and/or
 * modify it under the terms of the GNU Lesser General Public
 * License as published by the Free Software Foundation;
 * version 2.1 of the License only.
 *
 * This library is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the GNU
 * Lesser General Public License for more details.
 *
 * You should have received a copy of the GNU Lesser General Public
 * License along with this library; if not, write to the Free Software
 * Foundation, Inc., 51 Franklin Street, Fifth Floor, Boston, MA  02110-1301  USA
 *
 * Linden Research, Inc., 945 Battery Street, San Francisco, CA  94111  USA
 * $/LicenseInfo$
 */

#include "llviewerprecompiledheaders.h"

// libcrystalfrost port: Firestorm's LLAppearanceMgr. API 72: its outfit logic runs in C# (unity/Runtime/Outfits); what
// stays here is the seams (each mutator enqueues a request for the C#, client/cf_outfit_bridge.h), the queries over the
// native gInventory, the server appearance request (network) and the callAfter*Fetch helpers; see the CF-CUT(OUTFIT-CS)
// block below.

#include <boost/lexical_cast.hpp>
// CF-CUT(UI): #include "llaccordionctrltab.h"
#include "llagent.h"
#include "llagentcamera.h"
#include "llagentwearables.h"
// CF-CUT(MISC): #include "llappearancelistener.h" (the "LLAppearance" LLEventAPI for scripted viewer control)
#include "llappearancemgr.h"
#include "../client/cf_outfit_bridge.h"     // libcrystalfrost (API 72): the seams
#include "llattachmentsmgr.h"
#include "llcommandhandler.h"
#include "llfocusmgr.h"         // libcrystalfrost: gFocusMgr (LLWearFolderHandler)
#include "lleventtimer.h"
// CF-CUT(UI): #include "llfloatersidepanelcontainer.h"
#include "llgesturemgr.h"
#include "llinventorybridge.h"      // libcrystalfrost: port/llinventorybridge.h holds only the non-UI free functions
#include "llinventoryfunctions.h"
#include "llinventorymodelbackgroundfetch.h"
#include "llinventoryobserver.h"
#include "llmd5.h"
// CF-CUT(UI): #include "llnotificationsutil.h"
#include "llmd5.h"
#include "lloutfitobserver.h"
// CF-CUT(UI): #include "lloutfitslist.h"
// CF-CUT(SELECT): #include "llselectmgr.h"
// CF-CUT(UI): #include "llsidepanelappearance.h"
#include "llviewerobjectlist.h"
#include "llvoavatar.h"
#include "llvoavatarself.h"
#include "llviewerregion.h"
#include "llwearablelist.h"
#include "llsdutil.h"
#include "llsdserialize.h"
#include "llhttpretrypolicy.h"
#include "llaisapi.h"
#include "llhttpsdhandler.h"
#include "llcorehttputil.h"
#include "llappviewer.h"
#include "llcoros.h"
#include "lleventcoro.h"
// CF-CUT(STATS): #include "lluiusage.h"

#include "llavatarpropertiesprocessor.h"

// [RLVa:KB] - Checked: 2011-05-22 (RLVa-1.3.1)
#include "rlvactions.h"
#include "rlvhandler.h"
#include "rlvhelper.h"
#include "rlvlocks.h"
// [/RLVa:KB]

// CF-CUT(MISC): #include "fslslbridge.h" (the Firestorm LSL bridge attachment)

// CF-CUT(MISC): LLAppearanceListener sAppearanceListener; (the "LLAppearance" LLEventAPI for scripted viewer control)

namespace
{
    const S32   BAKE_RETRY_MAX_COUNT = 5;
    const F32   BAKE_RETRY_TIMEOUT = 2.0F;
}

// *TODO$: LLInventoryCallback should be deprecated to conform to the new boost::bind/coroutine model.
// temp code in transition
void doAppearanceCb(LLPointer<LLInventoryCallback> cb, LLUUID id)
{
    if (cb.notNull())
        cb->fire(id);
}

std::string self_av_string()
{
    // On logout gAgentAvatarp can already be invalid
    return isAgentAvatarValid() ? gAgentAvatarp->avString() : "";
}

// RAII thingy to guarantee that a variable gets reset when the Setter
// goes out of scope.  More general utility would be handy - TODO:
// check boost.
class BoolSetter
{
public:
    BoolSetter(bool& var):
        mVar(var)
    {
        mVar = true;
    }
    ~BoolSetter()
    {
        mVar = false;
    }
private:
    bool& mVar;
};

char ORDER_NUMBER_SEPARATOR('@');

LLUUID findDescendentCategoryIDByName(const LLUUID& parent_id, const std::string& name)
{
    LLInventoryModel::cat_array_t cat_array;
    LLInventoryModel::item_array_t item_array;
    LLNameCategoryCollector has_name(name);
    gInventory.collectDescendentsIf(parent_id,
                                    cat_array,
                                    item_array,
                                    LLInventoryModel::EXCLUDE_TRASH,
                                    has_name);
    if (0 == cat_array.size())
        return LLUUID();
    else
    {
        LLViewerInventoryCategory *cat = cat_array.at(0);
        if (cat)
            return cat->getUUID();
        else
        {
            LL_WARNS() << "null cat" << LL_ENDL;
            return LLUUID();
        }
    }
}


// ================================================================================================================
// libcrystalfrost (API 72): LLAppearanceMgr's outfit logic runs in C# (unity/Runtime/Outfits/LLAppearanceMgr.cs) on
// the Unity main thread. Every mutator below is a seam: it only enqueues a "request" event (client/cf_outfit_bridge.h)
// and the C# runs Firestorm's function. A native LLInventoryCallback / nullary_func_t handed to a seam is held by the
// bridge ("cb" / "post"); the C# fires / releases / runs it (ops callback_fire, callback_release, post_update) where
// Firestorm would have. The queries (getCOF, getIsInCOF, getCan*, isLinkedInCOF, ...) stay below, verbatim, over the
// native gInventory the C# mirror is fed from.
//
// CF-CUT(OUTFIT-CS): moved to C# (unity/Runtime/Outfits/LLAppearanceMgr.cs): class LLOutfitUnLockTimer,
//     LLCallAfterInventoryBatchMgr, LLCallAfterInventoryCopyMgr, LLWearCategoryAfterCopy, LLTrackPhaseWrapper,
//     LLUpdateAppearanceOnDestroy's / LLUpdateAppearanceAndEditWearableOnDestroy's / LLRequestServerAppearance-
//     UpdateOnDestroy's bodies (they now only reach the seams), LLBrokenLinkObserver, LLFoundData,
//     LLWearableHoldingPattern (+ recovered_item_link_cb, recovered_item_cb, onWearableAssetFetch), removeDuplicateItems,
//     wear_on_avatar_cb, needs_to_replace, wearItemsOnAvatar, wearItemOnAvatar, changeOutfit, replaceCurrentOutfit,
//     removeOutfitPhoto, renameOutfit, setOutfitLocked, addCategoryToCurrentOutfit, takeOffOutfit,
//     shallowCopyCategory, slamCategoryLinks, shallowCopyCategoryContents, purgeBaseOutfitLink, filterWearableItems,
//     updateCOF (both), updatePanelOutfitName, createBaseOutfitLink, updateAgentWearables (the passive store's
//     set_worn op runs its RLVa notifications + setWearableOutfit, client/cf_outfit_bridge.cpp), remove_non_link_items,
//     item_array_diff, findExcessOrDuplicateItems, findAllExcessOrDuplicateItems, enforceCOFItemRestrictions,
//     sort_by_linked_uuid, get_sorted_base_and_cof_items, updateAppearanceFromCOF (its attachment block is the
//     update_attachments op), getUserDescendents, wearInventoryCategory, wearCategoryFinal,
//     wearInventoryCategoryOnAvatar, wearOutfitByName, areMatchingWearables, LLDeferredCOFLinkObserver,
//     addCOFItemLink (both), removeAllClothesFromAvatar, removeAllAttachmentsFromAvatar, LLUpdateOnCOFLinkRemove,
//     removeCOFItemLinks, removeCOFLinksOfType, updateIsDirty, copyLibraryGestures, onFirstFullyVisible,
//     appearance_mgr_update_dirty_state, update_base_outfit_after_ordering, updateBaseOutfit,
//     updateClothingOrderingInfo, show_created_outfit, onOutfitFolderCreated, onOutfitFolderCreatedAndClothing-
//     Ordered, makeNewOutfitLinks, wearBaseOutfit, removeItemsFromAvatar, removeItemFromAvatar,
//     addDoomedTempAttachment, moveWearable, reorderWearable, reorderWearableGroup, persistWearableOrder,
//     registerAttachment / unregisterAttachment's COF link part.
//     Kept native (network): requestServerAppearanceUpdate, serverAppearanceUpdateCoro, syncCofVersionAndRefresh(Coro),
//     onIdle's re-request; the C# asks for them by op (server_appearance_update, sync_cof_version).
// ================================================================================================================

namespace
{
    LLSD idsLLSD(const uuid_vec_t& ids)
    {
        LLSD a = LLSD::emptyArray();
        for (const LLUUID& id : ids)
        {
            a.append(id);
        }
        return a;
    }

    LLSD itemsLLSD(const LLInventoryModel::item_array_t& items)
    {
        LLSD a = LLSD::emptyArray();
        for (const LLViewerInventoryItem* item : items)
        {
            if (item)
            {
                a.append(item->getUUID());
            }
        }
        return a;
    }

    // a held nullary_func_t, 0 for no_op
    S32 holdPost(const nullary_func_t& func)
    {
        if (!func)
        {
            return 0;
        }
        if (auto target = func.target<void(*)()>(); target && *target == &no_op)
        {
            return 0;
        }
        return cf::outfit_bridge::holdFunc(func);
    }

    S32 holdCb(const LLPointer<LLInventoryCallback>& cb)
    {
        return cf::outfit_bridge::holdCallback(cb);
    }
}

// ---- the callbacks whose destruction asks for an appearance update (Firestorm's classes; bodies cut to seams) ----

LLUpdateAppearanceOnDestroy::LLUpdateAppearanceOnDestroy(bool enforce_item_restrictions,
                                                         bool enforce_ordering,
                                                         nullary_func_t post_update_func
    ):
    mFireCount(0),
    mEnforceItemRestrictions(enforce_item_restrictions),
    mEnforceOrdering(enforce_ordering),
    mPostUpdateFunc(post_update_func)
{
}

void LLUpdateAppearanceOnDestroy::fire(const LLUUID& inv_item)
{
    ++mFireCount;
}

LLUpdateAppearanceOnDestroy::~LLUpdateAppearanceOnDestroy()
{
    if (!LLApp::isExiting())
    {
        // speculative fix for MAINT-1150
        LL_INFOS("Avatar") << self_av_string() << "done update appearance on destroy" << LL_ENDL;
        // CF-CUT(STATS): selfStopPhase("update_appearance_on_destroy");
        LLAppearanceMgr::instance().updateAppearanceFromCOF(mEnforceItemRestrictions,
                                                            mEnforceOrdering,
                                                            mPostUpdateFunc);
    }
}

LLUpdateAppearanceAndEditWearableOnDestroy::LLUpdateAppearanceAndEditWearableOnDestroy(const LLUUID& item_id):
    mItemID(item_id)
{
}

LLRequestServerAppearanceUpdateOnDestroy::~LLRequestServerAppearanceUpdateOnDestroy()
{
    LL_DEBUGS("Avatar") << "ATT requesting server appearance update" << LL_ENDL;
    if (!LLApp::isExiting())
    {
        LLAppearanceMgr::instance().requestServerAppearanceUpdate();
    }
}

LLUpdateAppearanceAndEditWearableOnDestroy::~LLUpdateAppearanceAndEditWearableOnDestroy()
{
    if (!LLApp::isExiting())
    {
        // edit_wearable_and_customize_avatar(mItemID) runs in the C#
        LLSD fields;
        fields["item_id"] = mItemID;
        cf::outfit_bridge::request("update_from_cof_and_edit", fields);
    }
}

// ---- seams ----

void LLAppearanceMgr::wearItemsOnAvatar(const uuid_vec_t& item_ids_to_wear,
                                       bool do_update,
                                       bool replace,
                                       LLPointer<LLInventoryCallback> cb)
{
    LLSD fields;
    fields["ids"] = idsLLSD(item_ids_to_wear);
    fields["do_update"] = do_update;
    fields["replace"] = replace;
    fields["cb"] = holdCb(cb);
    cf::outfit_bridge::request("wear_items", fields);
}

void LLAppearanceMgr::wearItemOnAvatar(const LLUUID& item_id_to_wear,
                                       bool do_update,
                                       bool replace,
                                       LLPointer<LLInventoryCallback> cb)
{
    uuid_vec_t ids;
    ids.push_back(item_id_to_wear);
    wearItemsOnAvatar(ids, do_update, replace, cb);
}

void LLAppearanceMgr::changeOutfit(bool proceed, const LLUUID& category, bool append)
{
    LLSD fields;
    fields["proceed"] = proceed;
    fields["id"] = category;
    fields["append"] = append;
    cf::outfit_bridge::request("change_outfit", fields);
}

void LLAppearanceMgr::replaceCurrentOutfit(const LLUUID& new_outfit)
{
    LLSD fields;
    fields["id"] = new_outfit;
    cf::outfit_bridge::request("replace_outfit", fields);
}

void LLAppearanceMgr::removeOutfitPhoto(const LLUUID& outfit_id)
{
    LLSD fields;
    fields["id"] = outfit_id;
    cf::outfit_bridge::request("remove_outfit_photo", fields);
}

void LLAppearanceMgr::renameOutfit(const LLUUID& outfit_id)
{
    LLSD fields;
    fields["id"] = outfit_id;
    cf::outfit_bridge::request("rename_outfit", fields);
}

void LLAppearanceMgr::setOutfitLocked(bool locked)
{
    LLSD fields;
    fields["locked"] = locked;
    cf::outfit_bridge::request("set_outfit_locked", fields);
}

void LLAppearanceMgr::addCategoryToCurrentOutfit(const LLUUID& cat_id)
{
    LLSD fields;
    fields["id"] = cat_id;
    cf::outfit_bridge::request("add_category", fields);
}

void LLAppearanceMgr::takeOffOutfit(const LLUUID& cat_id)
{
    LLSD fields;
    fields["id"] = cat_id;
    cf::outfit_bridge::request("take_off_outfit", fields);
}

void LLAppearanceMgr::shallowCopyCategory(const LLUUID& src_id, const LLUUID& dst_id,
                                          LLPointer<LLInventoryCallback> cb)
{
    LLSD fields;
    fields["src_id"] = src_id;
    fields["dst_id"] = dst_id;
    fields["cb"] = holdCb(cb);
    cf::outfit_bridge::request("shallow_copy_category", fields);
}

void LLAppearanceMgr::slamCategoryLinks(const LLUUID& src_id, const LLUUID& dst_id,
                                        bool include_folder_links, LLPointer<LLInventoryCallback> cb)
{
    LLSD fields;
    fields["src_id"] = src_id;
    fields["dst_id"] = dst_id;
    fields["include_folder_links"] = include_folder_links;
    fields["cb"] = holdCb(cb);
    cf::outfit_bridge::request("slam_category_links", fields);
}

void LLAppearanceMgr::shallowCopyCategoryContents(const LLUUID& src_id, const LLUUID& dst_id,
                                                  LLPointer<LLInventoryCallback> cb)
{
    LLSD fields;
    fields["src_id"] = src_id;
    fields["dst_id"] = dst_id;
    fields["cb"] = holdCb(cb);
    cf::outfit_bridge::request("shallow_copy_category_contents", fields);
}

void LLAppearanceMgr::purgeBaseOutfitLink(const LLUUID& category, LLPointer<LLInventoryCallback> cb)
{
    LLSD fields;
    fields["id"] = category;
    fields["cb"] = holdCb(cb);
    cf::outfit_bridge::request("purge_base_outfit_link", fields);
}

void LLAppearanceMgr::updateCOF(const LLUUID& category, bool append)
{
    LLSD fields;
    fields["id"] = category;
    fields["append"] = append;
    cf::outfit_bridge::request("update_cof_category", fields);
}

void LLAppearanceMgr::updateCOF(LLInventoryModel::item_array_t& body_items_new,
                                LLInventoryModel::item_array_t& wear_items_new,
                                LLInventoryModel::item_array_t& obj_items_new,
                                LLInventoryModel::item_array_t& gest_items_new,
                                bool append /*=false*/, const LLUUID& idOutfit /*=LLUUID::null*/, LLPointer<LLInventoryCallback> link_waiter /*= NULL*/)
{
    LLSD fields;
    fields["body_items"] = itemsLLSD(body_items_new);
    fields["wear_items"] = itemsLLSD(wear_items_new);
    fields["obj_items"] = itemsLLSD(obj_items_new);
    fields["gest_items"] = itemsLLSD(gest_items_new);
    fields["append"] = append;
    fields["outfit_id"] = idOutfit;
    fields["cb"] = holdCb(link_waiter);
    cf::outfit_bridge::request("update_cof_items", fields);
}

void LLAppearanceMgr::updatePanelOutfitName(const std::string& name)
{
    // CF-CUT(UI): the appearance side panel's outfit name (the C# panels follow LLOutfitObserver)
}

void LLAppearanceMgr::createBaseOutfitLink(const LLUUID& category, LLPointer<LLInventoryCallback> link_waiter)
{
    LLSD fields;
    fields["id"] = category;
    fields["cb"] = holdCb(link_waiter);
    cf::outfit_bridge::request("create_base_outfit_link", fields);
}

void LLAppearanceMgr::updateAgentWearables(LLWearableHoldingPattern* holder)
{
    // CF-CUT(OUTFIT-CS): the holding pattern is C#'s; it sends set_worn (client/cf_outfit_bridge.cpp applyWorn)
}

S32 LLAppearanceMgr::countActiveHoldingPatterns()
{
    return mCSActiveHoldingPatterns;
}

S32 LLAppearanceMgr::findExcessOrDuplicateItems(const LLUUID& cat_id,
                                                LLAssetType::EType type,
                                                S32 max_items_per_type,
                                                S32 max_items_total,
                                                LLInventoryObject::object_list_t& items_to_kill)
{
    // CF-CUT(OUTFIT-CS): enforceCOFItemRestrictions' helper runs in C#
    return 0;
}

void LLAppearanceMgr::findAllExcessOrDuplicateItems(const LLUUID& cat_id,
                                                    LLInventoryObject::object_list_t& items_to_kill)
{
    // CF-CUT(OUTFIT-CS): enforceCOFItemRestrictions' helper runs in C#
}

void LLAppearanceMgr::enforceCOFItemRestrictions(LLPointer<LLInventoryCallback> cb)
{
    LLSD fields;
    fields["cb"] = holdCb(cb);
    cf::outfit_bridge::request("enforce_cof_item_restrictions", fields);
}

void LLAppearanceMgr::updateAppearanceFromCOF(bool enforce_item_restrictions,
                                              bool enforce_ordering,
                                              nullary_func_t post_update_func)
{
    LLSD fields;
    fields["enforce_item_restrictions"] = enforce_item_restrictions;
    fields["enforce_ordering"] = enforce_ordering;
    fields["post"] = holdPost(post_update_func);
    cf::outfit_bridge::request("update_from_cof", fields);
}

void LLAppearanceMgr::wearInventoryCategory(LLInventoryCategory* category, bool copy, bool append)
{
    if (!category) return;
    LLSD fields;
    fields["id"] = category->getUUID();
    fields["name"] = category->getName();
    // wear_category()'s "Quick Appearance" stand-in category carries no parent / type of its own
    fields["preferred_type"] = (S32)category->getPreferredType();
    fields["copy"] = copy;
    fields["append"] = append;
    cf::outfit_bridge::request("wear_category", fields);
}

S32 LLAppearanceMgr::getActiveCopyOperations() const
{
    return mCSActiveCopyOperations;
}

void LLAppearanceMgr::wearCategoryFinal(const LLUUID& cat_id, bool copy_items, bool append)
{
    LLSD fields;
    fields["id"] = cat_id;
    fields["copy"] = copy_items;
    fields["append"] = append;
    cf::outfit_bridge::request("wear_category_final", fields);
}

void LLAppearanceMgr::wearInventoryCategoryOnAvatar( LLInventoryCategory* category, bool append )
{
    if (!category) return;
    LLSD fields;
    fields["id"] = category->getUUID();
    fields["append"] = append;
    cf::outfit_bridge::request("wear_category_on_avatar", fields);
}

void LLAppearanceMgr::wearOutfitByName(const std::string& name)
{
    LLSD fields;
    fields["name"] = name;
    cf::outfit_bridge::request("wear_outfit_by_name", fields);
}

void LLAppearanceMgr::addCOFItemLink(const LLUUID &item_id,
                                     LLPointer<LLInventoryCallback> cb,
                                     const std::string description)
{
    LLSD fields;
    fields["id"] = item_id;
    fields["description"] = description;
    fields["cb"] = holdCb(cb);
    cf::outfit_bridge::request("add_cof_item_link", fields);
}

void LLAppearanceMgr::addCOFItemLink(const LLInventoryItem *item,
                                     LLPointer<LLInventoryCallback> cb,
                                     const std::string description)
{
    if (item)
    {
        addCOFItemLink(item->getUUID(), cb, description);
    }
}

void LLAppearanceMgr::removeAllClothesFromAvatar()
{
    cf::outfit_bridge::request("remove_all_clothes");
}

void LLAppearanceMgr::removeAllAttachmentsFromAvatar()
{
    cf::outfit_bridge::request("remove_all_attachments");
}

void LLAppearanceMgr::removeCOFItemLinks(const LLUUID& item_id, LLPointer<LLInventoryCallback> cb, bool immediate_delete)
{
    LLSD fields;
    fields["id"] = item_id;
    fields["immediate_delete"] = immediate_delete;
    fields["cb"] = holdCb(cb);
    cf::outfit_bridge::request("remove_cof_item_links", fields);
}

void LLAppearanceMgr::removeCOFLinksOfType(LLWearableType::EType type, LLPointer<LLInventoryCallback> cb)
{
    LLSD fields;
    fields["type"] = (S32)type;
    fields["cb"] = holdCb(cb);
    cf::outfit_bridge::request("remove_cof_links_of_type", fields);
}

void LLAppearanceMgr::updateIsDirty()
{
    cf::outfit_bridge::request("update_is_dirty");
}

void LLAppearanceMgr::copyLibraryGestures()
{
    cf::outfit_bridge::request("copy_library_gestures");
}

void LLAppearanceMgr::onFirstFullyVisible()
{
    cf::outfit_bridge::request("first_fully_visible");
}

bool LLAppearanceMgr::updateBaseOutfit()
{
    if (isOutfitLocked())
    {
        // don't allow modify locked outfit
        llassert(!isOutfitLocked());
        return false;
    }
    cf::outfit_bridge::request("update_base_outfit");
    return getBaseOutfitUUID().notNull();
}

void LLAppearanceMgr::updateClothingOrderingInfo(LLUUID cat_id,
                                                 LLPointer<LLInventoryCallback> cb)
{
    LLSD fields;
    fields["id"] = cat_id;
    fields["cb"] = holdCb(cb);
    cf::outfit_bridge::request("update_clothing_ordering_info", fields);
}

void LLAppearanceMgr::onOutfitFolderCreated(const LLUUID& folder_id, bool show_panel)
{
    LLSD fields;
    fields["id"] = folder_id;
    fields["show_panel"] = show_panel;
    cf::outfit_bridge::request("outfit_folder_created", fields);
}

void LLAppearanceMgr::onOutfitFolderCreatedAndClothingOrdered(const LLUUID& folder_id, bool show_panel)
{
    LLSD fields;
    fields["id"] = folder_id;
    fields["show_panel"] = show_panel;
    cf::outfit_bridge::request("outfit_folder_created_and_ordered", fields);
}

void LLAppearanceMgr::makeNewOutfitLinks(const std::string& new_folder_name, bool show_panel)
{
    LLSD fields;
    fields["name"] = new_folder_name;
    fields["show_panel"] = show_panel;
    cf::outfit_bridge::request("make_new_outfit", fields);
}

void LLAppearanceMgr::wearBaseOutfit()
{
    cf::outfit_bridge::request("wear_base_outfit");
}

void LLAppearanceMgr::removeItemsFromAvatar(const uuid_vec_t& ids_to_remove, nullary_func_t post_update_func, LLPointer<LLInventoryCallback> cb /*= NULL*/, bool immediate_delete /*= false*/)
{
    LLSD fields;
    fields["ids"] = idsLLSD(ids_to_remove);
    fields["immediate_delete"] = immediate_delete;
    fields["post"] = holdPost(post_update_func);
    fields["cb"] = holdCb(cb);
    cf::outfit_bridge::request("remove_items", fields);
}

void LLAppearanceMgr::removeItemFromAvatar(const LLUUID& id_to_remove, nullary_func_t post_update_func, LLPointer<LLInventoryCallback> cb /*= NULL*/, bool immediate_delete /*= false*/)
{
    uuid_vec_t ids_to_remove;
    ids_to_remove.push_back(id_to_remove);
    removeItemsFromAvatar(ids_to_remove, post_update_func, cb, immediate_delete);
}

void LLAppearanceMgr::addDoomedTempAttachment(const LLUUID& id_to_remove)
{
    // CF-CUT(OUTFIT-CS): the C#'s removeItemsFromAvatar dooms temp attachments; appearance_state carries the set
    mDoomedTempAttachmentIDs.insert(id_to_remove);
}

bool LLAppearanceMgr::shouldRemoveTempAttachment(const LLUUID& item_id)
{
    doomed_temp_attachments_t::iterator iter = mDoomedTempAttachmentIDs.find(item_id);
    if (iter != mDoomedTempAttachmentIDs.end())
    {
        mDoomedTempAttachmentIDs.erase(iter);
        return true;
    }
    return false;
}

bool LLAppearanceMgr::moveWearable(LLViewerInventoryItem* item, bool closer_to_body)
{
    if (!item || !item->isWearableType()) return false;
    if (item->getType() != LLAssetType::AT_CLOTHING) return false;
    if (!gInventory.isObjectDescendentOf(item->getUUID(), getCOF())) return false;
    LLSD fields;
    fields["id"] = item->getUUID();
    fields["closer_to_body"] = closer_to_body;
    cf::outfit_bridge::request("move_wearable", fields);
    return true;
}

bool LLAppearanceMgr::reorderWearable(LLViewerInventoryItem* item, U32 new_index)
{
    if (!item || !item->isWearableType()) return false;
    if (item->getType() != LLAssetType::AT_CLOTHING) return false;
    if (!gInventory.isObjectDescendentOf(item->getUUID(), getCOF())) return false;
    LLSD fields;
    fields["id"] = item->getUUID();
    fields["index"] = (S32)new_index;
    cf::outfit_bridge::request("reorder_wearable", fields);
    return true;
}

bool LLAppearanceMgr::reorderWearableGroup(LLWearableType::EType type, const uuid_vec_t& ordered_link_ids)
{
    LLSD fields;
    fields["type"] = (S32)type;
    fields["ids"] = idsLLSD(ordered_link_ids);
    cf::outfit_bridge::request("reorder_wearable_group", fields);
    return true;
}

void LLAppearanceMgr::persistWearableOrder(LLWearableType::EType type)
{
    LLSD fields;
    fields["type"] = (S32)type;
    cf::outfit_bridge::request("persist_wearable_order", fields);
}

void LLAppearanceMgr::filterWearableItems(LLInventoryModel::item_array_t& items, S32 max_per_type, S32 max_total, bool skip_bodyparts)
{
    // CF-CUT(OUTFIT-CS): runs in C#
}

void LLAppearanceMgr::getUserDescendents(const LLUUID& category,
                                         LLInventoryModel::item_array_t& wear_items,
                                         LLInventoryModel::item_array_t& obj_items,
                                         LLInventoryModel::item_array_t& gest_items)
{
    // CF-CUT(OUTFIT-CS): runs in C#
}

void LLAppearanceMgr::cfApplyState(S32 links, S32 dirty, S32 locked, S32 in_update, bool set_doomed,
                                   const uuid_vec_t& doomed, S32 holding_patterns, S32 copy_operations)
{
    if (links) mAttachmentInvLinkEnabled = (links == 2);
    if (dirty) mOutfitIsDirty = (dirty == 2);
    if (locked) mOutfitLocked = (locked == 2);
    if (in_update) mIsInUpdateAppearanceFromCOF = (in_update == 2);
    if (set_doomed)
    {
        mDoomedTempAttachmentIDs.clear();
        mDoomedTempAttachmentIDs.insert(doomed.begin(), doomed.end());
    }
    if (holding_patterns >= 0) mCSActiveHoldingPatterns = holding_patterns;
    if (copy_operations >= 0) mCSActiveCopyOperations = copy_operations;
}


const LLUUID LLAppearanceMgr::getCOF() const
{
    return mCOFID;
}

S32 LLAppearanceMgr::getCOFVersion() const
{
    LLViewerInventoryCategory *cof = gInventory.getCategory(getCOF());
    if (cof)
    {
        return cof->getVersion();
    }
    else
    {
        return LLViewerInventoryCategory::VERSION_UNKNOWN;
    }
}

void LLAppearanceMgr::initCOFID()
{
    mCOFID = gInventory.findCategoryUUIDForType(LLFolderType::FT_CURRENT_OUTFIT);
}

const LLViewerInventoryItem* LLAppearanceMgr::getBaseOutfitLink()
{
    const LLUUID& current_outfit_cat = getCOF();
    LLInventoryModel::cat_array_t cat_array;
    LLInventoryModel::item_array_t item_array;
    // Can't search on FT_OUTFIT since links to categories return FT_CATEGORY for type since they don't
    // return preferred type.
    LLIsType is_category( LLAssetType::AT_CATEGORY );
    gInventory.collectDescendentsIf(current_outfit_cat,
                                    cat_array,
                                    item_array,
                                    false,
                                    is_category);
    for (LLInventoryModel::item_array_t::const_iterator iter = item_array.begin();
         iter != item_array.end();
         iter++)
    {
        const LLViewerInventoryItem *item = (*iter);
        const LLViewerInventoryCategory *cat = item->getLinkedCategory();
        if (cat && cat->getPreferredType() == LLFolderType::FT_OUTFIT)
        {
            const LLUUID parent_id = cat->getParentUUID();
            LLViewerInventoryCategory*  parent_cat =  gInventory.getCategory(parent_id);
            // if base outfit moved to trash it means that we don't have base outfit
            if (parent_cat != NULL && parent_cat->getPreferredType() == LLFolderType::FT_TRASH)
            {
                return NULL;
            }
            return item;
        }
    }
    return NULL;
}

bool LLAppearanceMgr::getBaseOutfitName(std::string& name)
{
    const LLViewerInventoryItem* outfit_link = getBaseOutfitLink();
    if(outfit_link)
    {
        const LLViewerInventoryCategory *cat = outfit_link->getLinkedCategory();
        if (cat)
        {
            name = cat->getName();
            return true;
        }
    }
    return false;
}

const LLUUID LLAppearanceMgr::getBaseOutfitUUID()
{
    const LLViewerInventoryItem* outfit_link = getBaseOutfitLink();
    if (!outfit_link || !outfit_link->getIsLinkType()) return LLUUID::null;

    const LLViewerInventoryCategory* outfit_cat = outfit_link->getLinkedCategory();
    if (!outfit_cat) return LLUUID::null;

    if (outfit_cat->getPreferredType() != LLFolderType::FT_OUTFIT)
    {
        LL_WARNS() << "Expected outfit type:" << LLFolderType::FT_OUTFIT << " but got type:" << outfit_cat->getType() << " for folder name:" << outfit_cat->getName() << LL_ENDL;
        return LLUUID::null;
    }

    return outfit_cat->getUUID();
}

bool LLAppearanceMgr::getCanMakeFolderIntoOutfit(const LLUUID& folder_id)
{
    // These are the wearable items that are required for considering this
    // folder as containing a complete outfit.
    U32 required_wearables = 0;
    required_wearables |= 1LL << LLWearableType::WT_SHAPE;
    required_wearables |= 1LL << LLWearableType::WT_SKIN;
    required_wearables |= 1LL << LLWearableType::WT_HAIR;
    required_wearables |= 1LL << LLWearableType::WT_EYES;

    // These are the wearables that the folder actually contains.
    U32 folder_wearables = 0;
    LLInventoryModel::cat_array_t* cats;
    LLInventoryModel::item_array_t* items;
    gInventory.getDirectDescendentsOf(folder_id, cats, items);
    for (LLInventoryModel::item_array_t::const_iterator iter = items->begin();
         iter != items->end();
         ++iter)
    {
        const LLViewerInventoryItem* item = (*iter);
        if (item->isWearableType())
        {
            const LLWearableType::EType wearable_type = item->getWearableType();
            folder_wearables |= 1LL << wearable_type;
        }
    }

    // If the folder contains the required wearables, return true.
    return ((required_wearables & folder_wearables) == required_wearables);
}

bool LLAppearanceMgr::getCanRemoveOutfit(const LLUUID& outfit_cat_id)
{
    // Disallow removing the base outfit.
    if (outfit_cat_id == getBaseOutfitUUID())
    {
        return false;
    }

    // Check if the outfit folder itself is removable.
    if (!get_is_category_removable(&gInventory, outfit_cat_id))
    {
        return false;
    }

    // Check for the folder's non-removable descendants.
    LLFindNonRemovableObjects filter_non_removable;
    LLInventoryModel::cat_array_t cats;
    LLInventoryModel::item_array_t items;
    gInventory.collectDescendentsIf(outfit_cat_id, cats, items, false, filter_non_removable);
    if (!cats.empty() || !items.empty())
    {
        return false;
    }

    return true;
}

// static
bool LLAppearanceMgr::getCanRemoveFromCOF(const LLUUID& outfit_cat_id)
{
    if (gAgentWearables.isCOFChangeInProgress())
    {
        return false;
    }
// [RLVa:KB] - Checked: RLVa-2.0.3
    if ( (RlvActions::isRlvEnabled()) && (RlvFolderLocks::instance().isLockedFolder(outfit_cat_id, RLV_LOCK_REMOVE)) )
    {
        return false;
    }
// [/RLVa:KB]

    LLInventoryModel::cat_array_t cats;
    LLInventoryModel::item_array_t items;
    LLFindWearablesEx is_worn(/*is_worn=*/ true, /*include_body_parts=*/ false);
    gInventory.collectDescendentsIf(outfit_cat_id,
        cats,
        items,
        LLInventoryModel::EXCLUDE_TRASH,
        is_worn);
    return items.size() > 0;
}

// static
bool LLAppearanceMgr::getCanAddToCOF(const LLUUID& outfit_cat_id)
{
    if (gAgentWearables.isCOFChangeInProgress())
    {
        return false;
    }

// [RLVa:KB] - Checked: RLVa-2.0.3
    if ( (RlvActions::isRlvEnabled()) && (RlvFolderLocks::instance().isLockedFolder(outfit_cat_id, RLV_LOCK_ADD)) )
    {
        return false;
    }
// [/RLVa:KB]

    LLInventoryModel::cat_array_t cats;
    LLInventoryModel::item_array_t items;
    LLFindWearablesEx not_worn(/*is_worn=*/ false, /*include_body_parts=*/ false);
    gInventory.collectDescendentsIf(outfit_cat_id,
        cats,
        items,
        LLInventoryModel::EXCLUDE_TRASH,
        not_worn);

    return items.size() > 0;
}

bool LLAppearanceMgr::getCanReplaceCOF(const LLUUID& outfit_cat_id)
{
    // Don't allow wearing anything while we're changing appearance.
    if (gAgentWearables.isCOFChangeInProgress())
    {
        return false;
    }

// [RLVa:KB] - Checked: RLVa-2.0.3
    // Block "Replace Current Outfit" if the user can't wear the new folder
    if ( (RlvActions::isRlvEnabled()) && (RlvFolderLocks::instance().isLockedFolder(outfit_cat_id, RLV_LOCK_ADD)) )
    {
        return false;
    }
// [/RLVa:KB]

    // Check whether it's the base outfit.
    if (outfit_cat_id.isNull())
    {
        return false;
    }

    // Check whether the outfit contains any wearables
    LLInventoryModel::cat_array_t cats;
    LLInventoryModel::item_array_t items;
    LLFindWearables is_wearable;
    gInventory.collectDescendentsIf(outfit_cat_id,
        cats,
        items,
        LLInventoryModel::EXCLUDE_TRASH,
        is_wearable);

    return items.size() > 0;
}

// Moved from LLWearableList::ContextMenu for wider utility.
bool LLAppearanceMgr::canAddWearables(const uuid_vec_t& item_ids, bool warn_on_type_mismatch) const
{
    // TODO: investigate wearables may not be loaded at this point EXT-8231

    U32 n_objects = 0;
    U32 n_clothes = 0;

    // Count given clothes (by wearable type) and objects.
    for (uuid_vec_t::const_iterator it = item_ids.begin(); it != item_ids.end(); ++it)
    {
        const LLViewerInventoryItem* item = gInventory.getItem(*it);
        if (!item)
        {
            return false;
        }

        if (item->getType() == LLAssetType::AT_OBJECT)
        {
            ++n_objects;
        }
        else if (item->getType() == LLAssetType::AT_CLOTHING)
        {
            ++n_clothes;
        }
        else if (item->getType() == LLAssetType::AT_BODYPART || item->getType() == LLAssetType::AT_GESTURE)
        {
            return isAgentAvatarValid();
        }
        else
        {
            if (warn_on_type_mismatch)
            {
            LL_WARNS() << "Unexpected wearable type" << LL_ENDL;
            }
            return false;
        }
    }

    // Check whether we can add all the objects.
    if (!isAgentAvatarValid() || !gAgentAvatarp->canAttachMoreObjects(n_objects))
    {
        return false;
    }

    // Check whether we can add all the clothes.
    U32 sum_clothes = n_clothes + gAgentWearables.getClothingLayerCount();
    return sum_clothes <= LLAgentWearables::MAX_CLOTHING_LAYERS;
}

//a predicate for sorting inventory items by actual descriptions
bool sort_by_actual_description(const LLInventoryItem* item1, const LLInventoryItem* item2)
{
    if (!item1 || !item2)
    {
        LL_WARNS() << "either item1 or item2 is NULL" << LL_ENDL;
        return true;
    }

    return item1->getActualDescription() < item2->getActualDescription();
}

void LLAppearanceMgr::getDescendentsOfAssetType(const LLUUID& category,
                                                    LLInventoryModel::item_array_t& items,
                                                    LLAssetType::EType type)
{
    LLInventoryModel::cat_array_t cats;
    LLIsType is_of_type(type);
    gInventory.collectDescendentsIf(category,
                                    cats,
                                    items,
                                    LLInventoryModel::EXCLUDE_TRASH,
                                    is_of_type);
}


LLInventoryModel::item_array_t LLAppearanceMgr::findCOFItemLinks(const LLUUID& item_id)
{
    LLInventoryModel::item_array_t result;

    LLUUID linked_id = gInventory.getLinkedItemID(item_id);
    LLInventoryModel::cat_array_t cat_array;
    LLInventoryModel::item_array_t item_array;
    gInventory.collectDescendents(LLAppearanceMgr::getCOF(),
                                  cat_array,
                                  item_array,
                                  LLInventoryModel::EXCLUDE_TRASH);
    for (S32 i=0; i<item_array.size(); i++)
    {
        const LLViewerInventoryItem* inv_item = item_array.at(i).get();
        if (inv_item->getLinkedUUID() == linked_id)
        {
            result.push_back(item_array.at(i));
        }
    }
    return result;
}

bool LLAppearanceMgr::isLinkedInCOF(const LLUUID& item_id)
{
    LLInventoryModel::item_array_t links = LLAppearanceMgr::instance().findCOFItemLinks(item_id);
    return links.size() > 0;
}

void LLAppearanceMgr::divvyWearablesByType(const LLInventoryModel::item_array_t& items, wearables_by_type_t& items_by_type)
{
    items_by_type.resize(LLWearableType::WT_COUNT);
    if (items.empty()) return;

    for (S32 i=0; i<items.size(); i++)
    {
        LLViewerInventoryItem *item = items.at(i);
        if (!item)
        {
            LL_WARNS("Appearance") << "NULL item found" << LL_ENDL;
            continue;
        }
        // Ignore non-wearables.
        if (!item->isWearableType())
            continue;
        LLWearableType::EType type = item->getWearableType();
        if(type < 0 || type >= LLWearableType::WT_COUNT)
        {
            LL_WARNS("Appearance") << "Invalid wearable type. Inventory type does not match wearable flag bitfield." << LL_ENDL;
            continue;
        }
        items_by_type[type].push_back(item);
    }
}

std::string build_order_string(LLWearableType::EType type, U32 i)
{
        std::ostringstream order_num;
        order_num << ORDER_NUMBER_SEPARATOR << type * 100 + i;
        return order_num.str();
}

struct WearablesOrderComparator
{
    LOG_CLASS(WearablesOrderComparator);
    WearablesOrderComparator(const LLWearableType::EType type)
    {
        mControlSize = static_cast<U32>(build_order_string(type, 0).size());
    };

    bool operator()(const LLInventoryItem* item1, const LLInventoryItem* item2)
    {
        const std::string& desc1 = item1->getActualDescription();
        const std::string& desc2 = item2->getActualDescription();

        bool item1_valid = (desc1.size() == mControlSize) && (ORDER_NUMBER_SEPARATOR == desc1[0]);
        bool item2_valid = (desc2.size() == mControlSize) && (ORDER_NUMBER_SEPARATOR == desc2[0]);

        if (item1_valid && item2_valid)
            return desc1 < desc2;

        //we need to sink down invalid items: items with empty descriptions, items with "Broken link" descriptions,
        //items with ordering information but not for the associated wearables type
        if (!item1_valid && item2_valid)
            return false;
        else if (item1_valid && !item2_valid)
            return true;

        return item1->getName() < item2->getName();
    }

    U32 mControlSize;
};

void LLAppearanceMgr::getWearableOrderingDescUpdates(LLInventoryModel::item_array_t& wear_items,
                                                     desc_map_t& desc_map)
{
    wearables_by_type_t items_by_type(LLWearableType::WT_COUNT);
    divvyWearablesByType(wear_items, items_by_type);

    for (U32 type = LLWearableType::WT_SHIRT; type < LLWearableType::WT_COUNT; type++)
    {
        U32 size = static_cast<U32>(items_by_type[type].size());
        if (!size) continue;

        //sinking down invalid items which need reordering
        std::sort(items_by_type[type].begin(), items_by_type[type].end(), WearablesOrderComparator((LLWearableType::EType) type));

        //requesting updates only for those links which don't have "valid" descriptions
        for (U32 i = 0; i < size; i++)
        {
            LLViewerInventoryItem* item = items_by_type[type][i];
            if (!item) continue;

            std::string new_order_str = build_order_string((LLWearableType::EType)type, i);
            if (new_order_str == item->getActualDescription()) continue;

            desc_map[item->getUUID()] = new_order_str;
        }
    }
}

bool LLAppearanceMgr::validateClothingOrderingInfo(LLUUID cat_id)
{
    // COF is processed if cat_id is not specified
    if (cat_id.isNull())
    {
        cat_id = getCOF();
    }

    LLInventoryModel::item_array_t wear_items;
    getDescendentsOfAssetType(cat_id, wear_items, LLAssetType::AT_CLOTHING);

    // Identify items for which desc needs to change.
    desc_map_t desc_map;
    getWearableOrderingDescUpdates(wear_items, desc_map);

    for (desc_map_t::const_iterator it = desc_map.begin();
         it != desc_map.end(); ++it)
    {
        const LLUUID& item_id = it->first;
        const std::string& new_order_str = it->second;
        LLViewerInventoryItem *item = gInventory.getItem(item_id);
        LL_WARNS() << "Order validation fails: " << item->getName()
                << " needs to update desc to: " << new_order_str
                << " (from: " << item->getActualDescription() << ")" << LL_ENDL;
    }

    return desc_map.size() == 0;
}


LLSD LLAppearanceMgr::dumpCOF() const
{
    LLSD links = LLSD::emptyArray();
    LLMD5 md5;

    LLInventoryModel::cat_array_t cat_array;
    LLInventoryModel::item_array_t item_array;
    gInventory.collectDescendents(getCOF(),cat_array,item_array,LLInventoryModel::EXCLUDE_TRASH);
    for (S32 i=0; i<item_array.size(); i++)
    {
        const LLViewerInventoryItem* inv_item = item_array.at(i).get();
        LLSD item;
        LLUUID item_id(inv_item->getUUID());
        md5.update((unsigned char*)item_id.mData, 16);
        item["description"] = inv_item->getActualDescription();
        md5.update(inv_item->getActualDescription());
        item["asset_type"] = inv_item->getActualType();
        LLUUID linked_id(inv_item->getLinkedUUID());
        item["linked_id"] = linked_id;
        md5.update((unsigned char*)linked_id.mData, 16);

        if (LLAssetType::AT_LINK == inv_item->getActualType())
        {
            const LLViewerInventoryItem* linked_item = inv_item->getLinkedItem();
            if (NULL == linked_item)
            {
                LL_WARNS() << "Broken link for item '" << inv_item->getName()
                        << "' (" << inv_item->getUUID()
                        << ") during requestServerAppearanceUpdate" << LL_ENDL;
                continue;
            }
            // Some assets may be 'hidden' and show up as null in the viewer.
            //if (linked_item->getAssetUUID().isNull())
            //{
            //  LL_WARNS() << "Broken link (null asset) for item '" << inv_item->getName()
            //          << "' (" << inv_item->getUUID()
            //          << ") during requestServerAppearanceUpdate" << LL_ENDL;
            //  continue;
            //}
            LLUUID linked_asset_id(linked_item->getAssetUUID());
            md5.update((unsigned char*)linked_asset_id.mData, 16);
            U32 flags = linked_item->getFlags();
            md5.update(std::to_string(flags));
        }
        else if (LLAssetType::AT_LINK_FOLDER != inv_item->getActualType())
        {
            LL_WARNS() << "Non-link item '" << inv_item->getName()
                    << "' (" << inv_item->getUUID()
                    << ") type " << (S32) inv_item->getActualType()
                    << " during requestServerAppearanceUpdate" << LL_ENDL;
            continue;
        }
        links.append(item);
    }
    LLSD result = LLSD::emptyMap();
    result["cof_contents"] = links;
    char cof_md5sum[MD5HEX_STR_SIZE];
    md5.finalize();
    md5.hex_digest(cof_md5sum);
    result["cof_md5sum"] = std::string(cof_md5sum);
    return result;
}

void LLAppearanceMgr::cleanup()
{
    mIsInUpdateAppearanceFromCOF = false;
    mOutstandingAppearanceBakeRequest = false;
    mRerequestAppearanceBake = false;
    mCOFID.setNull();
}

// static
void LLAppearanceMgr::onIdle(void *)
{
    LLAppearanceMgr* mgr = LLAppearanceMgr::getInstance();
    if (mgr->mRerequestAppearanceBake)
    {
        mgr->requestServerAppearanceUpdate();
    }
}

void LLAppearanceMgr::requestServerAppearanceUpdate()
{
    // Workaround: we shouldn't request update from server prior to uploading all attachments, but it is
    // complicated to check for pending attachment uploads, so we are just waiting for uploads to complete
    if (!mOutstandingAppearanceBakeRequest && gAssetStorage->getNumPendingUploads() == 0)
    {
        mRerequestAppearanceBake = false;
        LLCoprocedureManager::CoProcedure_t proc = boost::bind(&LLAppearanceMgr::serverAppearanceUpdateCoro, this, _1);
        LLCoprocedureManager::instance().enqueueCoprocedure("AIS", "LLAppearanceMgr::serverAppearanceUpdateCoro", proc);
    }
    else
    {
        // Shedule update
        mRerequestAppearanceBake = true;
    }
}

void LLAppearanceMgr::serverAppearanceUpdateCoro(LLCoreHttpUtil::HttpCoroutineAdapter::ptr_t &httpAdapter)
{
    BoolSetter outstanding(mOutstandingAppearanceBakeRequest);
    if (!gAgent.getRegion())
    {
        LL_WARNS("Avatar") << "Region not set, cannot request server appearance update" << LL_ENDL;
        return;
    }
    if (gAgent.getRegion()->getCentralBakeVersion() == 0)
    {
        LL_WARNS("Avatar") << "Region does not support baking" << LL_ENDL;
        return;
    }

    std::string url = gAgent.getRegion()->getCapability("UpdateAvatarAppearance");
    if (url.empty())
    {
        LL_WARNS("Agent") << "Could not retrieve region capability \"UpdateAvatarAppearance\"" << LL_ENDL;
        return;
    }

    //----------------
    if (gAgentAvatarp->isEditingAppearance())
    {
        LL_WARNS("Avatar") << "Avatar editing appearance, not sending request." << LL_ENDL;
        // don't send out appearance updates if in appearance editing mode
        return;
    }

    llcoro::suspend();
    if (LLApp::isExiting())
    {
        return;
    }
    S32 retryCount(0);
    bool bRetry;
    do
    {
        // If we have already received an update for this or higher cof version,
        // put a warning in the log and cancel the request.
        S32 cofVersion = getCOFVersion();
        S32 lastRcv = gAgentAvatarp->mLastUpdateReceivedCOFVersion;
        S32 lastReq = gAgentAvatarp->mLastUpdateRequestCOFVersion;

        LL_INFOS("Avatar") << "Requesting COF version " << cofVersion <<
            " (Last Received:" << lastRcv << ")" <<
            " (Last Requested:" << lastReq << ")" << LL_ENDL;

        if (cofVersion == LLViewerInventoryCategory::VERSION_UNKNOWN)
        {
            LL_INFOS("AVatar") << "COF version is unknown... not requesting until COF version is known." << LL_ENDL;
            return;
        }
        else
        {
            if (cofVersion <= lastRcv)
            {
                LL_WARNS("Avatar") << "Have already received update for cof version " << lastRcv
                    << " but requesting for " << cofVersion << LL_ENDL;
                return;
            }
            if (lastReq >= cofVersion)
            {
                LL_WARNS("Avatar") << "Request already in flight for cof version " << lastReq
                    << " but requesting for " << cofVersion << LL_ENDL;
                return;
            }
        }

        // Actually send the request.
        LL_DEBUGS("Avatar") << "Will send request for cof_version " << cofVersion << LL_ENDL;

        bRetry = false;
        LLCore::HttpRequest::ptr_t httpRequest = std::make_shared<LLCore::HttpRequest>();

        if (gSavedSettings.getBOOL("DebugForceAppearanceRequestFailure"))
        {
            cofVersion += 999;
            LL_WARNS("Avatar") << "Forcing version failure on COF Baking" << LL_ENDL;
        }

        LL_INFOS("Avatar") << "Requesting bake for COF version " << cofVersion << LL_ENDL;

        LLSD postData;
        if (gSavedSettings.getBOOL("DebugAvatarExperimentalServerAppearanceUpdate"))
        {
            postData = dumpCOF();
        }
        else
        {
            postData["cof_version"] = cofVersion;
        }

        gAgentAvatarp->mLastUpdateRequestCOFVersion = cofVersion;

        // libcrystalfrost: was postAndSuspend(httpRequest, url, postData) (default-constructed headers). Every library
        // request carries the configured User-Agent header (llcorehttp would otherwise send Firestorm's APP_NAME),
        // see client/cf_http.h.
        LLCore::HttpHeaders::ptr_t httpHeaders = cf::http::newHeaders();
        LLSD result = httpAdapter->postAndSuspend(httpRequest, url, postData, httpHeaders);

        if (LLApp::isExiting())
        {
            return;
        }

        LLSD httpResults = result[LLCoreHttpUtil::HttpCoroutineAdapter::HTTP_RESULTS];
        LLCore::HttpStatus status = LLCoreHttpUtil::HttpCoroutineAdapter::getStatusFromLLSD(httpResults);

        // libcrystalfrost: diagnostics (the owner's test log shows the server appearance request and its response).
        LL_INFOS("libcrystalfrost") << "Server appearance request (UpdateAvatarAppearance) for COF version " << cofVersion
                                 << ": HTTP " << status.toString() << ", success " << result["success"].asBoolean()
                                 << (result.has("error") ? ", error \"" + result["error"].asString() + "\"" : std::string())
                                 << (result.has("expected") ? ", expected " + result["expected"].asString() : std::string())
                                 << LL_ENDL;

        if (!status || !result["success"].asBoolean())
        {
            std::string message = (result.has("error")) ? result["error"].asString() : status.toString();
            LL_WARNS("Avatar") << "Appearance Failure. server responded with \"" << message << "\"" << LL_ENDL;

            // We may have requested a bake for a stale COF (especially if the inventory
            // is still updating.  If that is the case re send the request with the
            // corrected COF version.  (This may also be the case if the viewer is running
            // on multiple machines.
            if (result.has("expected"))
            {
                S32 expectedCofVersion = result["expected"].asInteger();
                LL_WARNS("Avatar") << "Server expected " << expectedCofVersion << " as COF version" << LL_ENDL;

                // Force an update texture request for ourself.  The message will return
                // through the UDP and be handled in LLVOAvatar::processAvatarAppearance
                // this should ensure that we receive a new canonical COF from the sim
                // host. Hopefully it will return before the timeout.
                LLAvatarPropertiesProcessor::getInstance()->sendAvatarTexturesRequest(gAgent.getID());

                bRetry = true;
                // Wait for a 1/2 second before trying again.  Just to keep from asking too quickly.
                if (++retryCount > BAKE_RETRY_MAX_COUNT)
                {
                    LL_WARNS("Avatar") << "Bake retry count exceeded!" << LL_ENDL;
                    break;
                }
                F32 timeout = pow(BAKE_RETRY_TIMEOUT, static_cast<float>(retryCount)) - 1.0f;

                LL_WARNS("Avatar") << "Bake retry #" << retryCount << " in " << timeout << " seconds." << LL_ENDL;

                llcoro::suspendUntilTimeout(timeout);
                if (LLApp::isExiting())
                {
                    return;
                }
                bRetry = true;
                continue;
            }
            else
            {
                LL_WARNS("Avatar") << "No retry attempted." << LL_ENDL;
                break;
            }
        }

        LL_DEBUGS("Avatar") << "succeeded" << LL_ENDL;
        if (gSavedSettings.getBOOL("DebugAvatarAppearanceMessage"))
        {
            dump_sequential_xml(gAgentAvatarp->getDebugName() + "_appearance_request_ok", result);
        }

    } while (bRetry);
}

// [SL:KB] - Patch: Appearance-Misc
// Bad hack but if the viewer and server COF versions get out of sync all appearance requests will start to fail from that point on and require a relog to fix
void LLAppearanceMgr::syncCofVersionAndRefresh()
{
    LLCoros::instance().launch("syncCofVersionAndRefreshCoro",
        boost::bind(&LLAppearanceMgr::syncCofVersionAndRefreshCoro, this));
}

void LLAppearanceMgr::syncCofVersionAndRefreshCoro()
{
    // If we don't have a region, report it as an error
    if (gAgent.getRegion() == NULL)
    {
        LL_WARNS("Avatar") << "Region not set, cannot request cof_version increment" << LL_ENDL;
        return;
    }

    std::string url = gAgent.getRegion()->getCapability("IncrementCOFVersion");
    if (url.empty())
    {
        LL_WARNS("Avatar") << "No cap for IncrementCofVersion." << LL_ENDL;
        return;
    }

    LL_INFOS("Avatar") << "Requesting cof_version be incremented via capability to: " << url << LL_ENDL;

    LLCoreHttpUtil::HttpCoroutineAdapter::ptr_t httpAdapter(
        new LLCoreHttpUtil::HttpCoroutineAdapter("syncCofVersionAndRefreshCoro", LLCore::HttpRequest::DEFAULT_POLICY_ID));

    llcoro::suspend();
    S32 retryCount(0);
    bool bRetry;
    do
    {
        // Actually send the request.
        LL_DEBUGS("Avatar") << "Will send request COF sync" << LL_ENDL;

        bRetry = false;
        LLCore::HttpRequest::ptr_t httpRequest = std::make_shared<LLCore::HttpRequest>();

        // libcrystalfrost: was getAndSuspend(httpRequest, url) (default-constructed headers). Every library request
        // carries the configured User-Agent header (llcorehttp would otherwise send Firestorm's APP_NAME), see
        // client/cf_http.h.
        LLCore::HttpHeaders::ptr_t httpHeaders = cf::http::newHeaders();
        LLSD result = httpAdapter->getAndSuspend(httpRequest, url, httpHeaders);

        LLSD httpResults = result[LLCoreHttpUtil::HttpCoroutineAdapter::HTTP_RESULTS];
        LLCore::HttpStatus status = LLCoreHttpUtil::HttpCoroutineAdapter::getStatusFromLLSD(httpResults);

        if (!status)
        {
            std::string message = (result.has("error")) ? result["error"].asString() : status.toString();
            LL_WARNS("Avatar") << "Appearance Failure. server responded with \"" << message << "\"" << LL_ENDL;

            // Wait for a 1/2 second before trying again.  Just to keep from asking too quickly.
            if (++retryCount > BAKE_RETRY_MAX_COUNT)
            {
                LL_WARNS("Avatar") << "COF increment retry count exceeded!" << LL_ENDL;
                break;
            }
            F32 timeout = pow(BAKE_RETRY_TIMEOUT, static_cast<float>(retryCount)) - 1.0f;

            LL_WARNS("Avatar") << "COF increment retry #" << retryCount << " in " << timeout << " seconds." << LL_ENDL;

            llcoro::suspendUntilTimeout(timeout);
            bRetry = true;
        }
        else
        {
            LL_INFOS("Avatar") << "Successfully incremented agent's COF." << LL_ENDL;

            result.erase(LLCoreHttpUtil::HttpCoroutineAdapter::HTTP_RESULTS);

            if (!result.isMap())
            {
                LL_WARNS("Avatar") << "Malformed response contents" << LL_ENDL;
                bRetry = true;
                continue;
            }

            // Slam the server version onto the local version
            LLViewerInventoryCategory* pCOF = gInventory.getCategory(LLAppearanceMgr::instance().getCOF());
            if (pCOF)
            {
                S32 cofVersion = result["version"].asInteger();
                LL_INFOS("Avatar") << "Slamming server COF version: was " << pCOF->getVersion() << " now " << cofVersion << LL_ENDL;
                pCOF->setVersion(cofVersion);
                llassert(gAgentAvatarp->mLastUpdateReceivedCOFVersion < cofVersion);
                gAgentAvatarp->mLastUpdateReceivedCOFVersion = cofVersion;
            }

            // The viewer version tends to be ahead of the server version so make sure our new request doesn't appear to be stale
            gAgentAvatarp->mLastUpdateRequestCOFVersion = gAgentAvatarp->mLastUpdateReceivedCOFVersion;

        }

    } while (bRetry);

    // Try and request an update even if we fail
    LLAppearanceMgr::instance().requestServerAppearanceUpdate();
}
// [/SL:KB]

/*static*/
void LLAppearanceMgr::debugAppearanceUpdateCOF(const LLSD& content)
{
    dump_sequential_xml(gAgentAvatarp->getDebugName() + "_appearance_request_error", content);

    LL_INFOS("Avatar") << "AIS COF, version received: " << content["expected"].asInteger()
        << " ================================= " << LL_ENDL;
    std::set<LLUUID> ais_items, local_items;
    const LLSD& cof_raw = content["cof_raw"];
    for (LLSD::array_const_iterator it = cof_raw.beginArray();
        it != cof_raw.endArray(); ++it)
    {
        const LLSD& item = *it;
        if (item["parent_id"].asUUID() == LLAppearanceMgr::instance().getCOF())
        {
            ais_items.insert(item["item_id"].asUUID());
            if (item["type"].asInteger() == 24) // link
            {
                LL_INFOS("Avatar") << "AIS Link: item_id: " << item["item_id"].asUUID()
                    << " linked_item_id: " << item["asset_id"].asUUID()
                    << " name: " << item["name"].asString()
                    << LL_ENDL;
            }
            else if (item["type"].asInteger() == 25) // folder link
            {
                LL_INFOS("Avatar") << "AIS Folder link: item_id: " << item["item_id"].asUUID()
                    << " linked_item_id: " << item["asset_id"].asUUID()
                    << " name: " << item["name"].asString()
                    << LL_ENDL;
            }
            else
            {
                LL_INFOS("Avatar") << "AIS Other: item_id: " << item["item_id"].asUUID()
                    << " linked_item_id: " << item["asset_id"].asUUID()
                    << " name: " << item["name"].asString()
                    << " type: " << item["type"].asInteger()
                    << LL_ENDL;
            }
        }
    }
    LL_INFOS("Avatar") << LL_ENDL;
    LL_INFOS("Avatar") << "Local COF, version requested: " << content["observed"].asInteger()
        << " ================================= " << LL_ENDL;
    LLInventoryModel::cat_array_t cat_array;
    LLInventoryModel::item_array_t item_array;
    gInventory.collectDescendents(LLAppearanceMgr::instance().getCOF(),
        cat_array, item_array, LLInventoryModel::EXCLUDE_TRASH);
    for (S32 i = 0; i < item_array.size(); i++)
    {
        const LLViewerInventoryItem* inv_item = item_array.at(i).get();
        local_items.insert(inv_item->getUUID());
        LL_INFOS("Avatar") << "LOCAL: item_id: " << inv_item->getUUID()
            << " linked_item_id: " << inv_item->getLinkedUUID()
            << " name: " << inv_item->getName()
            << " parent: " << inv_item->getParentUUID()
            << LL_ENDL;
    }
    LL_INFOS("Avatar") << " ================================= " << LL_ENDL;
    S32 local_only = 0, ais_only = 0;
    for (std::set<LLUUID>::iterator it = local_items.begin(); it != local_items.end(); ++it)
    {
        if (ais_items.find(*it) == ais_items.end())
        {
            LL_INFOS("Avatar") << "LOCAL ONLY: " << *it << LL_ENDL;
            local_only++;
        }
    }
    for (std::set<LLUUID>::iterator it = ais_items.begin(); it != ais_items.end(); ++it)
    {
        if (local_items.find(*it) == local_items.end())
        {
            LL_INFOS("Avatar") << "AIS ONLY: " << *it << LL_ENDL;
            ais_only++;
        }
    }
    if (local_only == 0 && ais_only == 0)
    {
        LL_INFOS("Avatar") << "COF contents identical, only version numbers differ (req "
            << content["observed"].asInteger()
            << " rcv " << content["expected"].asInteger()
            << ")" << LL_ENDL;
    }
}


std::string LLAppearanceMgr::getAppearanceServiceURL() const
{
    if (gSavedSettings.getString("DebugAvatarAppearanceServiceURLOverride").empty())
    {
        return mAppearanceServiceURL;
    }
    return gSavedSettings.getString("DebugAvatarAppearanceServiceURLOverride");
}


//static
void LLAppearanceMgr::sortItemsByActualDescription(LLInventoryModel::item_array_t& items)
{
    if (items.size() < 2) return;

    std::sort(items.begin(), items.end(), sort_by_actual_description);
}

//#define DUMP_CAT_VERBOSE

void LLAppearanceMgr::dumpCat(const LLUUID& cat_id, const std::string& msg)
{
    LLInventoryModel::cat_array_t cats;
    LLInventoryModel::item_array_t items;
    gInventory.collectDescendents(cat_id, cats, items, LLInventoryModel::EXCLUDE_TRASH);

#ifdef DUMP_CAT_VERBOSE
    LL_INFOS() << LL_ENDL;
    LL_INFOS() << str << LL_ENDL;
    S32 hitcount = 0;
    for(S32 i=0; i<items.size(); i++)
    {
        LLViewerInventoryItem *item = items.get(i);
        if (item)
            hitcount++;
        LL_INFOS() << i <<" "<< item->getName() <<LL_ENDL;
    }
#endif
    LL_INFOS() << msg << " count " << items.size() << LL_ENDL;
}

void LLAppearanceMgr::dumpItemArray(const LLInventoryModel::item_array_t& items,
                                    const std::string& msg)
{
    for (S32 i=0; i<items.size(); i++)
    {
        LLViewerInventoryItem *item = items.at(i);
        LLViewerInventoryItem *linked_item = item ? item->getLinkedItem() : NULL;
        LLUUID asset_id;
        if (linked_item)
        {
            asset_id = linked_item->getAssetUUID();
        }
        LL_DEBUGS("Avatar") << self_av_string() << msg << " " << i <<" " << (item ? item->getName() : "(nullitem)") << " " << asset_id.asString() << LL_ENDL;
    }
}

bool LLAppearanceMgr::mActive = true;

LLAppearanceMgr::LLAppearanceMgr():
    mAttachmentInvLinkEnabled(false),
    mOutfitIsDirty(false),
    mOutfitLocked(false),
    mInFlightTimer(),
    mIsInUpdateAppearanceFromCOF(false),
    mOutstandingAppearanceBakeRequest(false),
    mRerequestAppearanceBake(false)
{
    // CF-CUT(OUTFIT-CS): LLOutfitObserver::addCOFSavedCallback(setOutfitLocked(false)) and the LLOutfitUnLockTimer
    //                    ("OutfitOperationsTimeout") are the C#'s (unity/Runtime/Outfits/LLAppearanceMgr.cs)

    gIdleCallbacks.addFunction(&LLAttachmentsMgr::onIdle, NULL);
    gIdleCallbacks.addFunction(&LLAppearanceMgr::onIdle, NULL); //sheduling appearance update requests
}

LLAppearanceMgr::~LLAppearanceMgr()
{
    mActive = false;
}

void LLAppearanceMgr::setAttachmentInvLinkEnable(bool val)
{
    LL_DEBUGS("Avatar") << "setAttachmentInvLinkEnable => " << (int) val << LL_ENDL;
    mAttachmentInvLinkEnabled = val;
    // libcrystalfrost (API 72): the C#'s LLAppearanceMgr owns the flag (its attachment link decisions read it)
    LLSD fields;
    fields["value"] = val;
    cf::outfit_bridge::request("set_attachment_inv_link_enable", fields);
}
boost::signals2::connection LLAppearanceMgr::setAttachmentsChangedCallback(attachments_changed_callback_t cb)
{
    return mAttachmentsChangeSignal.connect(cb);
}

void dumpAttachmentSet(const std::set<LLUUID>& atts, const std::string& msg)
{
       LL_INFOS() << msg << LL_ENDL;
       for (std::set<LLUUID>::const_iterator it = atts.begin();
               it != atts.end();
               ++it)
       {
               LLUUID item_id = *it;
               LLViewerInventoryItem *item = gInventory.getItem(item_id);
               if (item)
                       LL_INFOS() << "atts " << item->getName() << LL_ENDL;
               else
                       LL_INFOS() << "atts " << "UNKNOWN[" << item_id.asString() << "]" << LL_ENDL;
       }
       LL_INFOS() << LL_ENDL;
}


void LLAppearanceMgr::registerAttachment(const LLUUID& item_id)
{
    LLViewerInventoryItem *item = gInventory.getItem(item_id);
    LL_DEBUGS("Avatar") << "ATT registering attachment "
                        << (item ? item->getName() : "UNKNOWN") << " " << item_id << LL_ENDL;
    gInventory.addChangedMask(LLInventoryObserver::LABEL, item_id);

    LLAttachmentsMgr::instance().onAttachmentArrived(item_id);

    // libcrystalfrost (API 72): the C#'s LLAppearanceMgr::registerAttachment (its attachments-changed signal)
    LLSD fields;
    fields["item_id"] = item_id;
    cf::outfit_bridge::request("register_attachment", fields);

    // <FS:Ansariel> Better attachment list
    //mAttachmentsChangeSignal();
    mAttachmentsChangeSignal(item_id);
}

void LLAppearanceMgr::unregisterAttachment(const LLUUID& item_id)
{
    LLViewerInventoryItem *item = gInventory.getItem(item_id);
    LL_DEBUGS("Avatar") << "ATT unregistering attachment "
                        << (item ? item->getName() : "UNKNOWN") << " " << item_id << LL_ENDL;
    gInventory.addChangedMask(LLInventoryObserver::LABEL, item_id);

    LLAttachmentsMgr::instance().onDetachCompleted(item_id);
    // CF-CUT(OUTFIT-CS): "if (mAttachmentInvLinkEnabled && isLinkedInCOF(item_id)) removeCOFItemLinks(item_id);" is the
    //                    C#'s unregisterAttachment, which the request runs
    LLSD fields;
    fields["item_id"] = item_id;
    cf::outfit_bridge::request("unregister_attachment", fields);

    // <FS:Ansariel> Better attachment list
    //mAttachmentsChangeSignal();
    mAttachmentsChangeSignal(item_id);
}

bool LLAppearanceMgr::getIsInCOF(const LLUUID& obj_id) const
{
    const LLUUID& cof = getCOF();
    if (obj_id == cof)
        return true;
    const LLInventoryObject* obj = gInventory.getObject(obj_id);
    if (obj && obj->getParentUUID() == cof)
        return true;
    return false;
}

bool LLAppearanceMgr::getIsInCOF(const LLInventoryObject* obj) const
{
    const LLUUID& cof = getCOF();
    if (obj->getUUID() == cof)
        return true;
    if (obj && obj->getParentUUID() == cof)
        return true;
    return false;
}

bool LLAppearanceMgr::getIsProtectedCOFItem(const LLUUID& obj_id) const
{
    if (!getIsInCOF(obj_id)) return false;

    // If a non-link somehow ended up in COF, allow deletion.
    const LLInventoryObject *obj = gInventory.getObject(obj_id);
    if (obj && !obj->getIsLinkType())
    {
        return false;
    }

    // For now, don't allow direct deletion from the COF.  Instead, force users
    // to choose "Detach" or "Take Off".
    return true;
}

bool LLAppearanceMgr::getIsProtectedCOFItem(const LLInventoryObject* obj) const
{
    if (!getIsInCOF(obj)) return false;

    // If a non-link somehow ended up in COF, allow deletion.
    if (obj && !obj->getIsLinkType())
    {
        return false;
    }

    // For now, don't allow direct deletion from the COF.  Instead, force users
    // to choose "Detach" or "Take Off".
    return true;
}

class CallAfterCategoryFetchStage2: public LLInventoryFetchItemsObserver
{
public:
    CallAfterCategoryFetchStage2(const uuid_vec_t& ids,
                                 nullary_func_t callable) :
        LLInventoryFetchItemsObserver(ids),
        mCallable(callable)
    {
    }
    ~CallAfterCategoryFetchStage2()
    {
    }
    virtual void done()
    {
        LL_INFOS() << this << " done with incomplete " << mIncomplete.size()
                << " complete " << mComplete.size() <<  " calling callable" << LL_ENDL;

        gInventory.removeObserver(this);
        doOnIdleOneTime(mCallable);
        delete this;
    }
protected:
    nullary_func_t mCallable;
};

class CallAfterCategoryFetchStage1: public LLInventoryFetchDescendentsObserver
{
public:
    CallAfterCategoryFetchStage1(const LLUUID& cat_id, nullary_func_t callable) :
        LLInventoryFetchDescendentsObserver(cat_id),
        mCallable(callable)
    {
    }
    ~CallAfterCategoryFetchStage1()
    {
    }
    /*virtual*/ void startFetch()
    {
        bool ais3 = AISAPI::isAvailable();
        for (uuid_vec_t::const_iterator it = mIDs.begin(); it != mIDs.end(); ++it)
        {
            LLViewerInventoryCategory* cat = gInventory.getCategory(*it);
            if (!cat) continue;
            if (cat->getVersion() == LLViewerInventoryCategory::VERSION_UNKNOWN)
            {
                // CHECK IT: isCategoryComplete() checks both version and descendant count but
                // fetch() only works for Unknown version and doesn't care about descentants,
                // as result fetch won't start and folder will potentially get stuck as
                // incomplete in observer.
                // Likely either both should use only version or both should check descendants.
                cat->fetch();       //blindly fetch it without seeing if anything else is fetching it.
                mIncomplete.push_back(*it); //Add to list of things being downloaded for this observer.
            }
            else if (!isCategoryComplete(cat))
            {
                LL_DEBUGS("Inventory") << "Categoty " << *it << " incomplete despite having version" << LL_ENDL;
                LLInventoryModelBackgroundFetch::instance().scheduleFolderFetch(*it, true);
                mIncomplete.push_back(*it);
            }
            else if (ais3)
            {
                LLInventoryModel::cat_array_t* cats;
                LLInventoryModel::item_array_t* items;
                gInventory.getDirectDescendentsOf(cat->getUUID(), cats, items);

                if (items)
                {
                    S32 complete_count = 0;
                    S32 incomplete_count = 0;
                    for (LLInventoryModel::item_array_t::const_iterator it = items->begin(); it < items->end(); ++it)
                    {
                        if (!(*it)->isFinished())
                        {
                            incomplete_count++;
                        }
                        else
                        {
                            complete_count++;
                        }
                    }
                    // AIS can fetch couple items, but if there
                    // is more than a dozen it will be very slow
                    // it's faster to get whole folder in such case
                    if (incomplete_count > LLInventoryFetchItemsObserver::MAX_INDIVIDUAL_ITEM_REQUESTS
                        || (incomplete_count > 1 && complete_count == 0))
                    {
                        LLInventoryModelBackgroundFetch::instance().scheduleFolderFetch(*it, true);
                        mIncomplete.push_back(*it);
                    }
                    else
                    {
                        // let stage2 handle incomplete ones
                        mComplete.push_back(*it);
                    }
                }
                // else should have been handled by isCategoryComplete
            }
            else
            {
                mComplete.push_back(*it);
            }
        }
    }
    virtual void done()
    {
        if (mComplete.size() <= 0)
        {
            // Ex: timeout
            LL_WARNS() << "Failed to load data. Removing observer " << LL_ENDL;
            gInventory.removeObserver(this);
            doOnIdleOneTime(mCallable);

            delete this;
            return;
        }

        // What we do here is get the complete information on the
        // items in the requested category, and set up an observer
        // that will wait for that to happen.
        LLInventoryModel::cat_array_t* cats;
        LLInventoryModel::item_array_t* items;
        gInventory.getDirectDescendentsOf(mComplete.front(), cats, items);

        auto count = items->size();
        if(!count)
        {
            LL_WARNS() << "Nothing fetched in category " << mComplete.front()
                    << LL_ENDL;
            gInventory.removeObserver(this);
            doOnIdleOneTime(mCallable);

            delete this;
            return;
        }

        LLViewerInventoryCategory* cat = gInventory.getCategory(mComplete.front());
        S32 version = cat ? cat->getVersion() : -2;
        LL_INFOS() << "stage1, category " << mComplete.front() << " got " << count << " items, version " << version << " passing to stage2 " << LL_ENDL;
        uuid_vec_t ids;
        for(size_t i = 0; i < count; ++i)
        {
            ids.push_back(items->at(i)->getUUID());
        }

        gInventory.removeObserver(this);

        // do the fetch
        CallAfterCategoryFetchStage2 *stage2 = new CallAfterCategoryFetchStage2(ids, mCallable);
        stage2->startFetch();
        if(stage2->isFinished())
        {
            // everything is already here - call done.
            stage2->done();
        }
        else
        {
            // it's all on it's way - add an observer, and the inventory
            // will call done for us when everything is here.
            gInventory.addObserver(stage2);
        }
        delete this;
    }
protected:
    nullary_func_t mCallable;
};

void callAfterCOFFetch(nullary_func_t cb)
{
    if (AISAPI::isAvailable())
    {
        // For reliability assume that we have no relevant cache, so
        // fetch cof along with items cof's links point to.
        LLInventoryModelBackgroundFetch::getInstance()->fetchCOF(cb);
    }
    else
    {
        LL_INFOS() << "AIS API v3 not available, using callAfterCategoryFetch" << LL_ENDL;
        LLUUID cat_id = LLAppearanceMgr::instance().getCOF();
        LLViewerInventoryCategory* cat = gInventory.getCategory(cat_id);

        // Special case, startup should have marked cof as FETCH_RECURSIVE
        // to prevent dupplicate request, remove that
        cat->setFetching(LLViewerInventoryCategory::FETCH_NONE);
        callAfterCategoryFetch(cat_id, cb);
    }
}

void callAfterCategoryFetch(const LLUUID& cat_id, nullary_func_t cb)
{
    CallAfterCategoryFetchStage1* stage1 = new CallAfterCategoryFetchStage1(cat_id, cb);
    stage1->startFetch();
    if (stage1->isFinished())
    {
        stage1->done();
    }
    else
    {
        gInventory.addObserver(stage1);
    }
}

void callAfterCategoryLinksFetch(const LLUUID &cat_id, nullary_func_t cb)
{
    if (AISAPI::isAvailable())
    {
        // Assume that we have no relevant cache. Fetch folder, and items folder's links point to.
        LLInventoryModelBackgroundFetch::getInstance()->fetchFolderAndLinks(cat_id, cb);
    }
    else
    {
        LL_WARNS() << "AIS API v3 not available, can't use AISAPI::FetchCOF" << LL_ENDL;
        callAfterCategoryFetch(cat_id, cb);
    }

}

void add_wearable_type_counts(const uuid_vec_t& ids,
                              S32& clothing_count,
                              S32& bodypart_count,
                              S32& object_count,
                              S32& other_count)
{
    for (uuid_vec_t::const_iterator it = ids.begin(); it != ids.end(); ++it)
    {
        const LLUUID& item_id_to_wear = *it;
        LLViewerInventoryItem* item_to_wear = gInventory.getItem(item_id_to_wear);
        if (item_to_wear)
        {
            if (item_to_wear->getType() == LLAssetType::AT_CLOTHING)
            {
                clothing_count++;
            }
            else if (item_to_wear->getType() == LLAssetType::AT_BODYPART)
            {
                bodypart_count++;
            }
            else if (item_to_wear->getType() == LLAssetType::AT_OBJECT)
            {
                object_count++;
            }
            else
            {
                other_count++;
            }
        }
        else
        {
            other_count++;
        }
    }
}

void wear_multiple(const uuid_vec_t& ids, bool replace)
{
    S32 clothing_count = 0;
    S32 bodypart_count = 0;
    S32 object_count = 0;
    S32 other_count = 0;
    add_wearable_type_counts(ids, clothing_count, bodypart_count, object_count, other_count);

    LLPointer<LLInventoryCallback> cb = NULL;
    if (clothing_count > 0 || bodypart_count > 0)
    {
        cb = new LLUpdateAppearanceOnDestroy;
    }
    LLAppearanceMgr::instance().wearItemsOnAvatar(ids, true, replace, cb);
}

bool wear_category(const LLSD& query_map, bool append)
{
    LLUUID folder_uuid;

    if (query_map.has("folder_name"))
    {
        std::string outfit_folder_name = query_map["folder_name"];
        folder_uuid = findDescendentCategoryIDByName(gInventory.getLibraryRootFolderID(), outfit_folder_name);
        if (folder_uuid.isNull())
            LL_WARNS() << "Couldn't find " << std::quoted(outfit_folder_name) << " in the Library" << LL_ENDL;
    }
    if (folder_uuid.isNull() && query_map.has("folder_id"))
    {
        folder_uuid = query_map["folder_id"].asUUID();
    }

    if (folder_uuid.notNull())
    {
        if (LLViewerInventoryCategory* cat = gInventory.getCategory(folder_uuid))
        {
            if (gInventory.isObjectDescendentOf(folder_uuid, gInventory.getRootFolderID())) // <FS:Beq/>  set and unused
            {
                LLPointer<LLInventoryCategory> new_category = new LLInventoryCategory(folder_uuid, LLUUID::null, LLFolderType::FT_CLOTHING, "Quick Appearance");
                LLAppearanceMgr::getInstance()->wearInventoryCategory(new_category, true, append);
            }
            else
            {
                LLAppearanceMgr::getInstance()->wearInventoryCategory(cat, true, append);
            }
            return true;
        }
        else
        {
            LL_WARNS() << "Couldn't find folder id" << folder_uuid << " in Inventory" << LL_ENDL;
        }
    }

    return false;
}

bool LLAppearanceMgr::wearOutfit(const LLSD& query_map, bool append)
{
    return wear_category(query_map, append);
}

class LLWearFolderHandler : public LLCommandHandler
{
public:
    // not allowed from outside the app
    LLWearFolderHandler() : LLCommandHandler("wear_folder", UNTRUSTED_BLOCK) {}

    bool handle(const LLSD& tokens,
                const LLSD& query_map,
                const std::string& grid,
                LLMediaCtrl* web)
    {
        if (wear_category(query_map, false))
        {
            // Assume this is coming from the predefined avatars web floater
            // CF-CUT(STATS): LLUIUsage::instance().logCommand("Avatar.WearPredefinedAppearance");

            // *TODOw: This may not be necessary if initial outfit is chosen already -- josh
            gAgent.setOutfitChosen(true);
        }

        // release avatar picker keyboard focus
        gFocusMgr.setKeyboardFocus( NULL );

        return true;
    }
};

class LLAddFolderHandler : public LLCommandHandler
{
public:
    // not allowed from outside the app
    LLAddFolderHandler() : LLCommandHandler("add_folder", UNTRUSTED_BLOCK) {}

    bool handle(const LLSD& tokens, const LLSD& query_map, const std::string& grid, LLMediaCtrl* web)
    {
        wear_category(query_map, true);

        return true;
    }
};

class LLRemoveFolderHandler : public LLCommandHandler
{
public:
    LLRemoveFolderHandler() : LLCommandHandler("remove_folder", UNTRUSTED_BLOCK) {}

    bool handle(const LLSD& tokens, const LLSD& query_map, const std::string& grid, LLMediaCtrl* web)
    {
        if (query_map.has("folder_id"))
        {
            LLUUID folder_id = query_map["folder_id"].asUUID();
            if (folder_id.notNull())
            {
                if (LLViewerInventoryCategory* cat = gInventory.getCategory(folder_id))
                {
                    LLAppearanceMgr::instance().takeOffOutfit(cat->getLinkedUUID());
                }
                else
                {
                    LL_WARNS() << "Couldn't find folder id" << folder_id << " in Inventory" << LL_ENDL;
                }
            }
        }
        return true;
    }
};

LLWearFolderHandler gWearFolderHandler;
LLAddFolderHandler gAddFolderHandler;
LLRemoveFolderHandler gRemoveFolderHandler;
