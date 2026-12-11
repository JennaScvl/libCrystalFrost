/*
 * libcrystalfrost - the outfit bridge (API 72). See cf_outfit_bridge.h and cf_wearable_bridge.h ("API 72").
 *
 * This library is derived from the Firestorm viewer and is licensed under
 * the GNU Lesser General Public License, version 2.1.
 */
#include "llviewerprecompiledheaders.h"

#include "cf_outfit_bridge.h"

#include <map>
#include <memory>
#include <set>
#include <string>
#include <vector>

#include "cf_wearable_bridge.h"

#include "llagent.h"
#include "llagentcamera.h"
#include "llviewernetwork.h"
#include "llagentwearables.h"
#include "llagentcamera.h"
#include "llaisapi.h"
#include "llassetstorage.h"
#include "llinventorymodelbackgroundfetch.h"
#include "llviewernetwork.h"
#include "llappearancemgr.h"
#include "llattachmentsmgr.h"
#include "llgesturemgr.h"
#include "llinventorymodel.h"
#include "llviewercontrol.h"
#include "llviewerinventory.h"
#include "llviewerjointattachment.h"
#include "llviewerobject.h"
#include "llviewerregion.h"
#include "llviewerwearable.h"
#include "llvoavatarself.h"
#include "llwearablelist.h"
#include "llwearabletype.h"

#include "rlvhandler.h"
#include "rlvhelper.h"
#include "rlvinventory.h"
#include "rlvlocks.h"

namespace cf
{
namespace outfit_bridge
{
namespace
{
    namespace json = boost::json;

    // ---- LLSD -> JSON (the seams build their fields as LLSD, as Firestorm's code does) ----
    json::value toJson(const LLSD& sd)
    {
        switch (sd.type())
        {
        case LLSD::TypeBoolean: return json::value(sd.asBoolean());
        case LLSD::TypeInteger: return json::value(static_cast<std::int64_t>(sd.asInteger()));
        case LLSD::TypeReal:    return json::value(sd.asReal());
        case LLSD::TypeString:  return json::value(sd.asString());
        case LLSD::TypeUUID:    return json::value(sd.asUUID().asString());
        case LLSD::TypeDate:    return json::value(sd.asString());
        case LLSD::TypeURI:     return json::value(sd.asString());
        case LLSD::TypeArray:
        {
            json::array a;
            for (LLSD::array_const_iterator it = sd.beginArray(); it != sd.endArray(); ++it)
            {
                a.push_back(toJson(*it));
            }
            return a;
        }
        case LLSD::TypeMap:
        {
            json::object o;
            for (LLSD::map_const_iterator it = sd.beginMap(); it != sd.endMap(); ++it)
            {
                o[it->first] = toJson(it->second);
            }
            return o;
        }
        default:
            return json::value(nullptr);
        }
    }

    // ---- JSON helpers ----
    const json::value* field(const json::object& o, const char* name)
    {
        auto it = o.find(name);
        return it == o.end() ? nullptr : &it->value();
    }

    std::string getStr(const json::object& o, const char* name)
    {
        const json::value* v = field(o, name);
        return v && v->is_string() ? std::string(v->as_string().c_str()) : std::string();
    }

    S64 getInt(const json::object& o, const char* name, S64 def)
    {
        const json::value* v = field(o, name);
        if (!v) return def;
        if (v->is_int64()) return v->as_int64();
        if (v->is_uint64()) return static_cast<S64>(v->as_uint64());
        if (v->is_double()) return static_cast<S64>(v->as_double());
        return def;
    }

    bool getBool(const json::object& o, const char* name, bool def)
    {
        const json::value* v = field(o, name);
        return v && v->is_bool() ? v->as_bool() : def;
    }

    LLUUID asUUID(const json::value& v)
    {
        LLUUID id;
        if (v.is_string())
        {
            id.set(std::string(v.as_string().c_str()), false);
        }
        return id;
    }

    LLUUID getUUID(const json::object& o, const char* name)
    {
        const json::value* v = field(o, name);
        return v ? asUUID(*v) : LLUUID::null;
    }

    uuid_vec_t getIds(const json::object& o, const char* name)
    {
        uuid_vec_t ids;
        const json::value* v = field(o, name);
        if (v && v->is_array())
        {
            for (const json::value& e : v->as_array())
            {
                const LLUUID id = asUUID(e);
                if (id.notNull())
                {
                    ids.push_back(id);
                }
            }
        }
        return ids;
    }

    void push(json::object&& o)
    {
        wearable_bridge::pushEvent(json::serialize(o));
    }

    // ---- held native callbacks ----
    S32                                               gNextHold = 1;
    std::map<S32, LLPointer<LLInventoryCallback>>     gCallbacks;
    std::map<S32, std::function<void()>>              gFuncs;

    // ---- set_worn: the passive store's asset loads ----
    struct WornEntry
    {
        LLWearableType::EType type = LLWearableType::WT_INVALID;
        LLUUID                item_id;
        LLUUID                asset_id;
        std::string           name;
        LLAssetType::EType    asset_type = LLAssetType::AT_NONE;
        LLViewerWearable*     wearable = nullptr;
        bool                  arrived = false;
    };
    struct WornLoad
    {
        S64                    serial = 0;
        std::vector<WornEntry> entries;
        LLTimer                timer;
        F32                    timeout = 60.f;
    };
    std::unique_ptr<WornLoad> gWorn;     // the most recent set_worn (an older one is superseded, as isMostRecent())
    struct WornArrival
    {
        S64    serial;
        size_t index;
    };

    // LLWearableList::getAsset's callback (onWearableAssetFetch's role for the passive store)
    void onWornAsset(LLViewerWearable* wearable, void* userdata)
    {
        std::unique_ptr<WornArrival> arrival(static_cast<WornArrival*>(userdata));
        if (!gWorn || gWorn->serial != arrival->serial || arrival->index >= gWorn->entries.size())
        {
            return;     // superseded by a later set_worn
        }
        WornEntry& entry = gWorn->entries[arrival->index];
        entry.arrived = true;
        entry.wearable = wearable;
        if (!wearable)
        {
            LL_WARNS("Outfit") << "set_worn: wearable asset " << entry.asset_id << " (" << entry.name << ") did not load"
                               << LL_ENDL;
        }
    }

    std::string appliedJson(S64 serial)
    {
        json::array list;
        for (S32 type = 0; type < LLWearableType::WT_COUNT; ++type)
        {
            const U32 count = gAgentWearables.getWearableCount((LLWearableType::EType)type);
            for (U32 index = 0; index < count; ++index)
            {
                const LLViewerWearable* wearable = gAgentWearables.getViewerWearable((LLWearableType::EType)type, index);
                if (!wearable)
                {
                    continue;
                }
                list.push_back(json::object{ { "type", type }, { "index", index },
                                             { "item_id", wearable->getItemID().asString() },
                                             { "asset_id", wearable->getAssetID().asString() },
                                             { "name", wearable->getName() } });
            }
        }
        json::object o;
        o["ev"] = "applied";
        o["serial"] = serial;
        o["wearables_loaded"] = gAgentWearables.areWearablesLoaded();
        o["wearables"] = std::move(list);
        return json::serialize(o);
    }

    // llappearancemgr.cpp LLAppearanceMgr::updateAgentWearables, verbatim from "Collect the item UUIDs" on, over the
    // C#'s found list (already in LLWearableHoldingPattern order) and the library's own copies of the wearables.
    void applyWorn(WornLoad& load)
    {
        LL_DEBUGS("Avatar") << "updateAgentWearables()" << LL_ENDL;
        LLInventoryItem::item_array_t items;
        std::vector< LLViewerWearable* > wearables;
        wearables.reserve(32);
// [RLVa:KB] - Checked: 2011-03-31 (RLVa-1.3.0)
        uuid_vec_t idsCurrent; LLInventoryModel::item_array_t itemsNew;
        if (rlv_handler_t::isEnabled())
        {
            // Collect the item UUIDs of all currently worn wearables
            gAgentWearables.getWearableItemIDs(idsCurrent);
        }
// [/RLVa:KB]

        // For each wearable type, find the wearables of that type.
        for( S32 i = 0; i < LLWearableType::WT_COUNT; i++ )
        {
            for (WornEntry& data : load.entries)
            {
                LLViewerWearable* wearable = data.wearable;
                if( wearable && ((S32)wearable->getType() == i) )
                {
                    LLViewerInventoryItem* item = (LLViewerInventoryItem*)gInventory.getItem(data.item_id);
                    if( item && (item->getAssetUUID() == wearable->getAssetID()) )
                    {
                        items.push_back(item);
                        wearables.push_back(wearable);
// [RLVa:KB] - Checked: 2011-03-31 (RLVa-1.3.0)
                        if ( (rlv_handler_t::isEnabled()) && (gAgentWearables.areInitalWearablesLoaded()) )
                        {
                            // Remove the wearable from current item UUIDs if currently worn and requested, otherwise mark it as a new item
                            uuid_vec_t::iterator itItemID = std::find(idsCurrent.begin(), idsCurrent.end(), item->getUUID());
                            if (idsCurrent.end() != itItemID)
                                idsCurrent.erase(itItemID);
                            else
                                itemsNew.push_back(item);
                        }
// [/RLVa:KB]
                    }
                }
            }
        }

// [RLVa:KB] - Checked: 2011-03-31 (RLVa-1.3.0)
        if ( (rlv_handler_t::isEnabled()) && (gAgentWearables.areInitalWearablesLoaded()) )
        {
            // We need to report removals before additions or scripts will get confused
            for (uuid_vec_t::const_iterator itItemID = idsCurrent.begin(); itItemID != idsCurrent.end(); ++itItemID)
            {
                const LLWearable* pWearable = gAgentWearables.getWearableFromItemID(*itItemID);
                if (pWearable)
                    RlvBehaviourNotifyHandler::onTakeOff(pWearable->getType(), true);
            }
            for (size_t idxItem = 0, cntItem = itemsNew.size(); idxItem < cntItem; idxItem++)
            {
                RlvBehaviourNotifyHandler::onWear(itemsNew.at(idxItem)->getWearableType(), true);
            }
        }
// [/RLVa:KB]

        if(wearables.size() > 0)
        {
            gAgentWearables.setWearableOutfit(items, wearables);
        }
    }

    void setWorn(const json::object& o)
    {
        auto load = std::make_unique<WornLoad>();
        load->serial = getInt(o, "serial", 0);
        load->timeout = gSavedSettings.getF32("MaxWearableWaitTime");
        if (const json::value* list = field(o, "wearables"); list && list->is_array())
        {
            for (const json::value& v : list->as_array())
            {
                if (!v.is_object())
                {
                    continue;
                }
                const json::object& e = v.as_object();
                WornEntry entry;
                entry.type = (LLWearableType::EType)getInt(e, "type", LLWearableType::WT_INVALID);
                entry.item_id = getUUID(e, "item_id");
                entry.asset_id = getUUID(e, "asset_id");
                entry.name = getStr(e, "name");
                entry.asset_type = (LLAssetType::EType)getInt(e, "asset_type",
                    (entry.type >= 0 && entry.type < LLWearableType::WT_COUNT)
                        ? LLWearableType::getInstance()->getAssetType(entry.type) : LLAssetType::AT_CLOTHING);
                load->entries.push_back(std::move(entry));
            }
        }
        gWorn = std::move(load);
        if (!isAgentAvatarValid())
        {
            LL_WARNS("Outfit") << "set_worn without the agent's avatar" << LL_ENDL;
        }
        const S64 serial = gWorn->serial;
        for (size_t i = 0; gWorn && gWorn->serial == serial && i < gWorn->entries.size(); ++i)
        {
            WornEntry& entry = gWorn->entries[i];
            if (entry.asset_id.isNull() || !isAgentAvatarValid())
            {
                entry.arrived = true;
                continue;
            }
            // LLAppearanceMgr::updateAppearanceFromCOF: LLWearableList::instance().getAsset(found.mAssetID, ...)
            LLWearableList::instance().getAsset(entry.asset_id, entry.name, gAgentAvatarp, entry.asset_type, onWornAsset,
                                                new WornArrival{ serial, i });
        }
    }

    void pollWorn()
    {
        if (!gWorn)
        {
            return;
        }
        bool all = true;
        for (const WornEntry& entry : gWorn->entries)
        {
            all = all && entry.arrived;
        }
        // LLWearableHoldingPattern::pollFetchCompletion: done = completed || timed_out
        if (!all && gWorn->timer.getElapsedTimeF32() < gWorn->timeout)
        {
            return;
        }
        std::unique_ptr<WornLoad> load = std::move(gWorn);
        if (isAgentAvatarValid())
        {
            applyWorn(*load);
        }
        wearable_bridge::pushEvent(appliedJson(load->serial));
    }

    // llappearancemgr.cpp LLAppearanceMgr::updateAppearanceFromCOF: "Update attachments to match those requested",
    // verbatim; obj_items is the C#'s list (getUserDescendents, remove_non_link_items, removeDuplicateItems done).
    void updateAttachments(const uuid_vec_t& ids)
    {
        LLInventoryModel::item_array_t obj_items;
        for (const LLUUID& id : ids)
        {
            if (LLViewerInventoryItem* item = gInventory.getItem(id))
            {
                obj_items.push_back(item);
            }
        }

        // Update attachments to match those requested.
        if (isAgentAvatarValid())
        {
            // Include attachments which should be in COF but don't have their link created yet
            std::set<LLUUID> pendingAttachments;
            LLAttachmentsMgr::instance().getPendingAttachments(pendingAttachments);
            for (const LLUUID& idAttachItem : pendingAttachments)
            {
                if ( !gAgentAvatarp->isWearingAttachment(idAttachItem) || LLAppearanceMgr::instance().isLinkedInCOF(idAttachItem) )
                {
                    LLAttachmentsMgr::instance().clearPendingAttachmentLink(idAttachItem);
                    continue;
                }

                if (LLViewerInventoryItem* pAttachItem = gInventory.getItem(idAttachItem))
                {
                    obj_items.push_back(pAttachItem);
                }
            }

            LL_DEBUGS("Avatar") << "Updating " << obj_items.size() << " attachments" << LL_ENDL;
            LLAgentWearables::llvo_vec_t objects_to_remove;
            LLAgentWearables::llvo_vec_t objects_to_retain;
            LLInventoryModel::item_array_t items_to_add;

            LLAgentWearables::findAttachmentsAddRemoveInfo(obj_items,
                                                           objects_to_remove,
                                                           objects_to_retain,
                                                           items_to_add);

            LL_DEBUGS("Avatar") << "Removing " << objects_to_remove.size() << " attachments" << LL_ENDL;

            // Here we remove the attachment pos overrides for *all*
            // attachments, even those that are not being removed. This is
            // needed to get joint positions all slammed down to their
            // pre-attachment states.
            gAgentAvatarp->clearAttachmentOverrides();

            if (objects_to_remove.size() || items_to_add.size())
            {
                LL_DEBUGS("Avatar") << "ATT will remove " << objects_to_remove.size()
                                    << " and add " << items_to_add.size() << " items" << LL_ENDL;
            }

            // Take off the attachments that will no longer be in the outfit.
            // (don't remove attachments until avatar is fully loaded - reduces random attaching/detaching/reattaching at log-on)
            if (gAgentAvatarp->isFullyLoaded())
            {
                LLAgentWearables::userRemoveMultipleAttachments(objects_to_remove);
            }

            // Restore attachment pos overrides for the attachments that
            // are remaining in the outfit.
            for (LLAgentWearables::llvo_vec_t::iterator it = objects_to_retain.begin();
                 it != objects_to_retain.end();
                 ++it)
            {
                LLViewerObject *objectp = *it;
                if (!objectp->isAnimatedObject())
                {
                    gAgentAvatarp->addAttachmentOverridesForObject(objectp);
                }
            }

            // Add new attachments to match those requested.
            LL_DEBUGS("Avatar") << "Adding " << items_to_add.size() << " attachments" << LL_ENDL;
            LLAgentWearables::userAttachMultipleAttachments(items_to_add);
        }
    }

    // ---- snapshots ----
    std::string gLastAttachments;
    std::string gLastRlv;
    F64         gLastSnapshotCheck = 0.0;

    std::string attachmentsJson()
    {
        json::object o;
        o["ev"] = "attachments";
        json::array objects;
        const bool valid = isAgentAvatarValid();
        if (valid)
        {
            for (const auto& point : gAgentAvatarp->mAttachmentPoints)
            {
                const LLViewerJointAttachment* attachment = point.second;
                if (!attachment)
                {
                    continue;
                }
                for (const auto& object : attachment->mAttachedObjects)
                {
                    const LLViewerObject* objectp = object.get();
                    if (!objectp)
                    {
                        continue;
                    }
                    objects.push_back(json::object{
                        { "object_id", objectp->getID().asString() },
                        { "item_id", objectp->getAttachmentItemID().asString() },
                        { "local_id", objectp->getLocalID() },
                        { "point", point.first },
                        { "point_name", attachment->getName() },
                        { "hud", attachment->getIsHUDAttachment() },
                        { "temp", objectp->isTempAttachment() },
                        { "animated", objectp->isAnimatedObject() } });
                }
            }
        }
        o["objects"] = std::move(objects);
        o["avatar_valid"] = valid;
        o["complete"] = LLAttachmentsMgr::instance().isAttachmentStateComplete();
        o["fully_loaded"] = valid && gAgentAvatarp->isFullyLoaded();
        o["editing_appearance"] = valid && gAgentAvatarp->isEditingAppearance();
        o["max_attachments"] = valid ? gAgentAvatarp->getMaxAttachments() : 0;
        o["max_animated_attachments"] = valid ? gAgentAvatarp->getMaxAnimatedObjectAttachments() : 0;
        o["sex"] = valid ? static_cast<S32>(gAgentAvatarp->getSex()) : 0;
        o["central_bake_version"] = gAgent.getRegion() ? static_cast<S32>(gAgent.getRegion()->getCentralBakeVersion()) : -1;
        o["bakes_on_mesh"] = gAgent.getRegion() ? gAgent.getRegion()->bakesOnMeshEnabled() : false;
        o["initial_attachments_requested"] = gAgentWearables.areInitialAttachmentsRequested();
        o["wearables_loaded"] = gAgentWearables.areWearablesLoaded();
        o["appearance_service_url"] = LLAppearanceMgr::instance().getAppearanceServiceURL();
        // API 72: region caps / fetch state the C# OutfitAgentState reads
        LLViewerRegion* regionp = gAgent.getRegion();
        o["cap_update_avatar_appearance"] = regionp && !regionp->getCapability("UpdateAvatarAppearance").empty();
        o["cap_increment_cof_version"] = regionp && !regionp->getCapability("IncrementCOFVersion").empty();
        o["ais_available"] = AISAPI::isAvailable();
        o["folder_fetch_active"] = LLInventoryModelBackgroundFetch::instance().folderFetchActive();
        o["pending_uploads"] = gAssetStorage ? static_cast<S32>(gAssetStorage->getNumPendingUploads()) : 0;
        o["last_req_cof_version"] = valid ? gAgentAvatarp->mLastUpdateRequestCOFVersion : -1;
        o["last_rcv_cof_version"] = valid ? gAgentAvatarp->mLastUpdateReceivedCOFVersion : -1;
        std::set<LLUUID> pending;
        LLAttachmentsMgr::instance().getPendingAttachments(pending);
        json::array pending_ids;
        for (const LLUUID& id : pending)
        {
            pending_ids.push_back(json::value(id.asString()));
        }
        o["pending_attachment_links"] = std::move(pending_ids);
        json::array gestures;
        for (const auto& entry : LLGestureMgr::instance().getActiveGestures())
        {
            gestures.push_back(json::value(entry.first.asString()));
        }
        o["active_gestures"] = std::move(gestures);
        // API 72: the agent state the C# LLAppearanceMgr / LLAgentWearables read
        o["in_second_life"] = LLGridManager::getInstance()->isInSecondLife();
        o["has_region"] = gAgent.getRegion() != nullptr;
        o["first_login"] = gAgent.isFirstLogin();
        o["outfit_chosen"] = gAgent.isOutfitChosen();
        o["camera_customize_avatar"] = gAgentCamera.cameraCustomizeAvatar();
        o["possibly_broken_links"] = gInventory.hasPosiblyBrockenLinks();
        json::object settings;
        for (const char* name : { "DebugAvatarAppearanceMessage", "DebugAvatarExperimentalServerAppearanceUpdate",
                                  "DebugForceAppearanceRequestFailure" })
        {
            settings[name] = gSavedSettings.getBOOL(name);
        }
        for (const char* name : { "MaxWearableWaitTime", "ForceInitialCOFDelay", "InventoryDebugSimulateLateOpRate",
                                  "InventoryDebugSimulateOpFailureRate" })
        {
            settings[name] = gSavedSettings.getF32(name);
        }
        for (const char* name : { "ForceAssetFail", "ForceMissingType" })
        {
            settings[name] = gSavedSettings.getU32(name);
        }
        settings["OutfitOperationsTimeout"] = gSavedSettings.getS32("OutfitOperationsTimeout");
        settings["DebugAvatarAppearanceServiceURLOverride"] = gSavedSettings.getString("DebugAvatarAppearanceServiceURLOverride");
        o["settings"] = std::move(settings);
        return json::serialize(o);
    }

    json::array typeList(const RlvWearableLocks::rlv_wearabletypelock_map_t& locks)
    {
        std::set<S32> types;
        for (const auto& entry : locks)
        {
            types.insert(static_cast<S32>(entry.first));
        }
        json::array a;
        for (S32 type : types)
        {
            a.push_back(type);
        }
        return a;
    }

    json::array pointList(const RlvAttachmentLocks::rlv_attachptlock_map_t& locks)
    {
        std::set<S32> points;
        for (const auto& entry : locks)
        {
            points.insert(entry.first);
        }
        json::array a;
        for (S32 point : points)
        {
            a.push_back(point);
        }
        return a;
    }

    json::array idList(const uuid_vec_t& ids)
    {
        json::array a;
        for (const LLUUID& id : ids)
        {
            a.push_back(json::value(id.asString()));
        }
        return a;
    }

    std::string rlvJson()
    {
        json::object o;
        o["ev"] = "rlv";
        const bool enabled = rlv_handler_t::isEnabled();
        o["enabled"] = enabled;
        if (enabled)
        {
            // RlvWearableLocks (per wearable type; RLV_LOCK_ADD / RLV_LOCK_REMOVE)
            o["wearable_add_locked"] = typeList(gRlvWearableLocks.getWearableTypeLocks(RLV_LOCK_ADD));
            o["wearable_rem_locked"] = typeList(gRlvWearableLocks.getWearableTypeLocks(RLV_LOCK_REMOVE));
            // RlvAttachmentLocks (per attachment point, per attached object)
            o["attach_add_locked_points"] = pointList(gRlvAttachmentLocks.getAttachPtLocks(RLV_LOCK_ADD));
            o["attach_rem_locked_points"] = pointList(gRlvAttachmentLocks.getAttachPtLocks(RLV_LOCK_REMOVE));
            std::set<LLUUID> objects;
            for (const auto& entry : gRlvAttachmentLocks.getAttachObjLocks())
            {
                objects.insert(entry.first);
            }
            json::array object_ids;
            for (const LLUUID& id : objects)
            {
                object_ids.push_back(json::value(id.asString()));
            }
            o["attach_rem_locked_objects"] = std::move(object_ids);
            o["has_locked_hud"] = gRlvAttachmentLocks.hasLockedHUD();

            // RlvFolderLocks: the resolved look-ups (refreshLockedLookups): folder -> lock descriptions
            const RlvFolderLocks& folders = RlvFolderLocks::instance();
            json::array folder_locks;
            folders.cfForEachLockedFolder([&folder_locks](const LLUUID& id, const RlvFolderLocks::folderlock_descr_t& d)
            {
                folder_locks.push_back(json::object{
                    { "folder_id", id.asString() },
                    { "lock", (d.eLockType == RLV_LOCK_ADD) ? "add" : "rem" },
                    { "permission", (d.eLockPermission == RlvFolderLocks::PERM_ALLOW) ? "allow" : "deny" },
                    { "scope", (d.eLockScope == RlvFolderLocks::SCOPE_SUBTREE) ? "subtree" : "node" },
                    { "source_type", static_cast<S32>(d.lockSource.first) },
                    { "rlv_object", d.idRlvObj.asString() } });
            });
            o["folder_locks"] = std::move(folder_locks);
            o["root_lock_type"] = folders.cfRootLockType();
            o["folder_lock_add_count"] = folders.cfCountLockAdd();
            o["folder_lock_rem_count"] = folders.cfCountLockRem();
            o["locked_attachments_rem"] = idList(folders.cfLockedAttachmentsRem());
            o["locked_wearables_rem"] = idList(folders.cfLockedWearablesRem());
            o["shared_root"] = RlvInventory::instance().getSharedRootID().asString();
            o["legacy_naming"] = RlvSettings::getEnableLegacyNaming();
            {
                // llinventorybridge.cpp rez_attachment's control
                static LLCachedControl<bool> fRlvDeprecateAttachPt(gSavedSettings, "RLVaDebugDeprecateExplicitPoint", false);
                o["deprecate_explicit_point"] = (bool)fRlvDeprecateAttachPt;
            }

            // the active behaviours (RlvHandler::hasBehaviour), by name
            json::array behaviours;
            for (S32 bhvr = 0; bhvr < RLV_BHVR_COUNT; ++bhvr)
            {
                if (gRlvHandler.hasBehaviour((ERlvBehaviour)bhvr))
                {
                    const RlvBehaviourInfo* info = RlvBehaviourDictionary::instance().getBehaviourInfo((ERlvBehaviour)bhvr, RLV_TYPE_ADD);
                    behaviours.push_back(json::value(info ? info->getBehaviour() : std::to_string(bhvr)));
                }
            }
            o["behaviours"] = std::move(behaviours);
        }
        return json::serialize(o);
    }

    void snapshots(bool force)
    {
        const F64 now = LLTimer::getTotalSeconds();
        if (!force && now - gLastSnapshotCheck < 0.25)
        {
            return;
        }
        gLastSnapshotCheck = now;
        if (!isAgentAvatarValid() && !gAgent.getRegion())
        {
            return;     // no session yet: nothing to publish (op attachments / rlv still answer)
        }
        std::string attachments = attachmentsJson();
        if (force || attachments != gLastAttachments)
        {
            gLastAttachments = attachments;
            wearable_bridge::pushEvent(std::move(attachments));
        }
        std::string rlv = rlvJson();
        if (force || rlv != gLastRlv)
        {
            gLastRlv = rlv;
            wearable_bridge::pushEvent(std::move(rlv));
        }
    }
}

// ---- library thread ---------------------------------------------------------------------------------------------

void request(const std::string& what, const LLSD& fields)
{
    json::value v = toJson(fields.isMap() ? fields : LLSD::emptyMap());
    json::object o = v.is_object() ? std::move(v.as_object()) : json::object();
    o["ev"] = "request";
    o["what"] = what;
    LL_DEBUGS("Outfit") << "outfit request " << what << LL_ENDL;
    push(std::move(o));
}

S32 holdCallback(const LLPointer<LLInventoryCallback>& cb)
{
    if (cb.isNull())
    {
        return 0;
    }
    const S32 id = gNextHold++;
    gCallbacks[id] = cb;
    return id;
}

S32 holdFunc(const std::function<void()>& func)
{
    if (!func)
    {
        return 0;
    }
    const S32 id = gNextHold++;
    gFuncs[id] = func;
    return id;
}

bool runOp(const std::string& name, const json::object& o)
{
    if (name == "set_worn")
    {
        setWorn(o);
    }
    else if (name == "update_attachments")
    {
        updateAttachments(getIds(o, "item_ids"));
    }
    else if (name == "attach")
    {
        // LLAttachmentsMgr::addAttachmentRequest (rez_attachment, wear_on_avatar_cb, RlvForceWear)
        if (const json::value* list = field(o, "items"); list && list->is_array())
        {
            for (const json::value& v : list->as_array())
            {
                if (v.is_object())
                {
                    const json::object& e = v.as_object();
                    LLAttachmentsMgr::instance().addAttachmentRequest(getUUID(e, "item_id"),
                        static_cast<U8>(getInt(e, "point", 0)), getBool(e, "add", true), getBool(e, "rlv_force", false));
                }
            }
        }
    }
    else if (name == "attach_items")
    {
        // LLAgentWearables::userAttachMultipleAttachments
        LLInventoryModel::item_array_t items;
        for (const LLUUID& id : getIds(o, "item_ids"))
        {
            if (LLViewerInventoryItem* item = gInventory.getItem(id))
            {
                items.push_back(item);
            }
        }
        LLAgentWearables::userAttachMultipleAttachments(items);
    }
    else if (name == "detach")
    {
        // LLAgentWearables::userRemoveMultipleAttachments for the objects the items are attached as
        LLAgentWearables::llvo_vec_t objects;
        if (isAgentAvatarValid())
        {
            for (const LLUUID& id : getIds(o, "item_ids"))
            {
                if (LLViewerObject* objectp = gAgentAvatarp->getWornAttachment(id))
                {
                    objects.push_back(objectp);
                }
            }
        }
        LLAgentWearables::userRemoveMultipleAttachments(objects);
    }
    else if (name == "detach_into_inventory")
    {
        for (const LLUUID& id : getIds(o, "item_ids"))
        {
            LLVOAvatarSelf::detachAttachmentIntoInventory(id);
        }
    }
    else if (name == "attachment_links_done")
    {
        // LLAttachmentsMgr::onRegisterAttachmentComplete's clearPendingAttachmentLink (the COF link decision is C#'s)
        for (const LLUUID& id : getIds(o, "item_ids"))
        {
            LLAttachmentsMgr::instance().clearPendingAttachmentLink(id);
        }
    }
    else if (name == "activate_gestures")
    {
        LLInventoryModel::item_array_t items;
        for (const LLUUID& id : getIds(o, "item_ids"))
        {
            if (LLViewerInventoryItem* item = gInventory.getItem(id))
            {
                items.push_back(item);
            }
        }
        LLGestureMgr::instance().activateGestures(items);
    }
    else if (name == "deactivate_gestures")
    {
        for (const LLUUID& id : getIds(o, "item_ids"))
        {
            LLGestureMgr::instance().deactivateGesture(id);
        }
    }
    else if (name == "server_appearance_update")
    {
        LLAppearanceMgr::instance().requestServerAppearanceUpdate();
    }
    else if (name == "sync_cof_version")
    {
        LLAppearanceMgr::instance().syncCofVersionAndRefresh();
    }
    else if (name == "save_wearable_as")
    {
        // LLAgentWearables::saveWearableAs (LLPanelEditWearable "Save As"); its callback wears the copy through the
        // seams (addCOFItemLink, editWearable)
        const S64 type = getInt(o, "type", -1);
        if (type >= 0 && type < LLWearableType::WT_COUNT)
        {
            gAgentWearables.saveWearableAs((LLWearableType::EType)type, static_cast<U32>(getInt(o, "index", 0)),
                                           getStr(o, "name"), getStr(o, "description"),
                                           getBool(o, "save_in_lost_and_found", false));
        }
    }
    else if (name == "legacy_appearance")
    {
        gAgent.sendAgentSetAppearance();
    }
    else if (name == "agent_wearables_update")
    {
        gAgentWearables.cfSendAgentWearablesUpdate();
    }
    else if (name == "dummy_agent_wearables_update")
    {
        gAgentWearables.sendDummyAgentWearablesUpdate();
    }
    else if (name == "notify_loading")
    {
        if (getBool(o, "started", false))
        {
            gAgentWearables.notifyLoadingStarted();
        }
        else
        {
            gAgentWearables.notifyLoadingFinished();
        }
    }
    else if (name == "set_crossing_region")
    {
        if (isAgentAvatarValid())
        {
            gAgentAvatarp->setIsCrossingRegion(getBool(o, "value", false));
        }
    }
    else if (name == "set_outfit_chosen")
    {
        gAgent.setOutfitChosen(getBool(o, "value", true));
    }
    else if (name == "appearance_state")
    {
        LLAppearanceMgr::instance().cfApplyState(
            field(o, "attachment_links_enabled") ? 1 + getBool(o, "attachment_links_enabled", false) : 0,
            field(o, "outfit_dirty") ? 1 + getBool(o, "outfit_dirty", false) : 0,
            field(o, "outfit_locked") ? 1 + getBool(o, "outfit_locked", false) : 0,
            field(o, "in_update") ? 1 + getBool(o, "in_update", false) : 0,
            field(o, "doomed_temp_attachments") != nullptr, getIds(o, "doomed_temp_attachments"),
            static_cast<S32>(getInt(o, "holding_patterns", -1)), static_cast<S32>(getInt(o, "copy_operations", -1)));
    }
    else if (name == "rlv_force_wear_done")
    {
        RlvForceWear::updatePendingAttachments();
    }
    else if (name == "callback_fire")
    {
        auto it = gCallbacks.find(static_cast<S32>(getInt(o, "cb", 0)));
        if (it != gCallbacks.end() && it->second.notNull())
        {
            it->second->fire(getUUID(o, "id"));
        }
    }
    else if (name == "callback_release")
    {
        gCallbacks.erase(static_cast<S32>(getInt(o, "cb", 0)));     // the destructor runs here
    }
    else if (name == "post_update")
    {
        auto it = gFuncs.find(static_cast<S32>(getInt(o, "post", 0)));
        if (it != gFuncs.end())
        {
            std::function<void()> func = std::move(it->second);
            gFuncs.erase(it);
            if (getBool(o, "run", true) && func)
            {
                func();
            }
        }
    }
    else if (name == "attachments")
    {
        gLastAttachments = attachmentsJson();
        wearable_bridge::pushEvent(std::string(gLastAttachments));
    }
    else if (name == "rlv")
    {
        gLastRlv = rlvJson();
        wearable_bridge::pushEvent(std::string(gLastRlv));
    }
    else if (name == "outfit_test")
    {
        json::object e;
        e["ev"] = "outfit_test";
        const std::string failure = selfTest();
        e["ok"] = failure.empty();
        e["error"] = failure;
        push(std::move(e));
    }
    else
    {
        return false;
    }
    return true;
}

void tick()
{
    pollWorn();
    snapshots(false);
}

void cleanup()
{
    gWorn.reset();
    gCallbacks.clear();
    gFuncs.clear();
    gLastAttachments.clear();
    gLastRlv.clear();
}

std::string selfTest()
{
    LLSD fields;
    fields["ids"] = LLSD::emptyArray();
    LLUUID id;
    id.generate();
    fields["ids"].append(id);
    fields["replace"] = true;
    fields["count"] = 3;
    const json::value v = toJson(fields);
    if (!v.is_object())
    {
        return "LLSD map did not convert to an object";
    }
    const json::object& o = v.as_object();
    if (!field(o, "ids") || !field(o, "ids")->is_array() || field(o, "ids")->as_array().size() != 1
        || asUUID(field(o, "ids")->as_array()[0]) != id)
    {
        return "uuid array did not round-trip";
    }
    if (!getBool(o, "replace", false) || getInt(o, "count", 0) != 3)
    {
        return "scalars did not round-trip";
    }
    bool ran = false;
    const S32 hold = holdFunc([&ran]() { ran = true; });
    json::object op{ { "op", "post_update" }, { "post", hold }, { "run", true } };
    runOp("post_update", op);
    if (!ran || gFuncs.count(hold))
    {
        return "post_update did not run the held function";
    }
    if (holdCallback(LLPointer<LLInventoryCallback>()) != 0)
    {
        return "a null callback was held";
    }
    return std::string();
}
}
}
