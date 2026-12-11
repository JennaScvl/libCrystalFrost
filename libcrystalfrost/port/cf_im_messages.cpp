/*
 * libcrystalfrost - the instant message, offer and friendship parts of Firestorm's llviewermessage.cpp.
 *
 * Verbatim ranges of indra/newview/llviewermessage.cpp, in upstream order (each marked with its source lines);
 * removed code is marked CF-CUT. process_improved_im() and the calling card handlers are registered by the
 * session in Firestorm's order (register_viewer_callbacks()). The rest of llviewermessage.cpp is in
 * port/seams/llviewermessage.cpp, port/cf_chat_messages.cpp, port/cf_script_messages.cpp and
 * port/cf_object_messages.cpp.
 *
 * This library is derived from the Firestorm viewer and is licensed under
 * the GNU Lesser General Public License, version 2.1.
 */
#include "llviewerprecompiledheaders.h"
#include "../client/cf_msgapi.h"     // libcrystalfrost: LiveMessageScope (the lure dialogs' forward)
// libcrystalfrost: upstream reaches these through its fuller headers
#include "llmutelist.h"
#include "llweb.h"
#include "llviewermessage.h"
#include "llanimationstates.h"
#include "llaudioengine.h"
#include "llavataractions.h"
#include "llavatarnamecache.h"      // IDEVO HACK
#include "lleventtimer.h"
// CF-CUT(include): #include "llfloatercreatelandmark.h"
#include "llfloaterreg.h"
#include "llfolderview.h"
#include "llfollowcamparams.h"
#include "llinventorydefines.h"
#include "lllslconstants.h"
#include "llmaterialtable.h"
#include "llmemory.h"
#include "llregionhandle.h"
#include "llsd.h"
#include "llsdserialize.h"
#include "llteleportflags.h"
#include "lltoastnotifypanel.h"
#include "lltransactionflags.h"
#include "llfilesystem.h"
#include "llxfermanager.h"
#include "mean_collision_data.h"
#include "llagent.h"
#include "llagentbenefits.h"
#include "llagentcamera.h"
#include "llcallingcard.h"
// CF-CUT(include): #include "llbuycurrencyhtml.h"
#include "llcontrolavatar.h"
#include "llfirstuse.h"
// CF-CUT(include): #include "llfloaterbump.h"
// CF-CUT(include): #include "llfloaterbuyland.h"
#include "llfloaterland.h"
#include "llfloaterregioninfo.h"
// CF-CUT(include): #include "llfloaterlandholdings.h"
#include "llfloaterpreference.h"
#include "llfloatersidepanelcontainer.h"
// CF-CUT(include): #include "llfloatersnapshot.h"
// CF-CUT(include): #include "llhudeffecttrail.h"
// CF-CUT(include): #include "llhudmanager.h"
#include "llimprocessing.h"
#include "llinventoryfunctions.h"
#include "llinventoryobserver.h"
#include "llinventorypanel.h"
#include "fsfloaternearbychat.h"
#include "llmarketplacefunctions.h"
#include "llnotifications.h"
#include "llnotificationsutil.h"
// CF-CUT(include): #include "llpanelgrouplandmoney.h"
#include "llpanelmaininventory.h"
#include "llrecentpeople.h"
#include "llscriptfloater.h"
#include "llscriptruntimeperms.h"
#include "llselectmgr.h"
#include "llstartup.h"
#include "llsky.h"
#include "llslurl.h"
#include "llstatenums.h"
#include "llstatusbar.h"
#include "llimview.h"
#include "llspeakers.h"
#include "lltrans.h"
#include "lltranslate.h"
#include "llviewerfoldertype.h"
#include "llvoavatar.h"             // IDEVO HACK
#include "lluri.h"
#include "llviewergenericmessage.h"
#include "llviewermenu.h"
#include "llviewerinventory.h"
#include "llviewerjoystick.h"
#include "llviewernetwork.h" // <FS:AW opensim currency support>
#include "llviewerobjectlist.h"
#include "llviewerparcelmgr.h"
// CF-CUT(include): #include "llviewerstats.h"
// CF-CUT(include): #include "llviewerstatsrecorder.h"
// CF-CUT(include): #include "llviewertexteditor.h"
#include "llviewerthrottle.h"
#include "llviewerwindow.h"
// CF-CUT(include): #include "llvlmanager.h"
#include "llvoavatarself.h"
#include "llvovolume.h"
#include "llworld.h"
// CF-CUT(include): #include "llworldmap.h"
#include "pipeline.h"
#include "llfloaterworldmap.h"
#include "llviewerdisplay.h"
#include "llkeythrottle.h"
#include "llgroupactions.h"
#include "llagentui.h"
#include "llpanelblockedlist.h"
// CF-CUT(include): #include "llpanelplaceprofile.h"
#include "llviewerregion.h"
// CF-CUT(include): #include "llfloaterregionrestarting.h"
#include "rlvactions.h"
#include "rlvhandler.h"
#include "rlvinventory.h"
#include "rlvui.h"
#include "llnotificationmanager.h" //
#include "llexperiencecache.h"
#include "llexperiencecache.h"
#include "lluiusage.h"
#include <boost/regex.hpp>
// CF-CUT(include): #include "animationexplorer.h"      // <FS:Zi> Animation Explorer
#include "fsareasearch.h"
// CF-CUT(include): #include "fsassetblacklist.h"
#include "fscommon.h"
#include "fsfloaterplacedetails.h"
#include "fsradar.h"
#include "fskeywords.h" // <FS:PP> FIRE-10178: Keyword Alerts in group IM do not work unless the group is in the foreground
#include "fslslbridge.h"
// CF-CUT(include): #include "fsmoneytracker.h"
#include "llattachmentsmgr.h"
#include "lleconomy.h"
// CF-CUT(include): #include "llfloaterbump.h"
#include "llfloaterreg.h"
#include "llfriendcard.h"
#include "omnifilterengine.h"       // <FS:Zi> Omnifilter support
// CF-CUT(include): #include "permissionstracker.h"     // <FS:Zi> Permissions Tracker
#include "tea.h" // <FS:AW opensim currency support>
#include "NACLantispam.h"
#include "chatbar_as_cmdline.h"


// llviewermessage.cpp lines 184-188, verbatim: inventory offer throttle globals

//inventory offer throttle globals
LLFrameTimer gThrottleTimer;
const U32 OFFER_THROTTLE_MAX_COUNT=5; //number of items per time period
const F32 OFFER_THROTTLE_TIME=10.f; //time period in seconds

// llviewermessage.cpp lines 223-454, verbatim: friendship offers
void accept_friendship_coro(std::string url, LLSD notification)
{
    LLCore::HttpRequest::policy_t httpPolicy(LLCore::HttpRequest::DEFAULT_POLICY_ID);
    LLCoreHttpUtil::HttpCoroutineAdapter::ptr_t
        httpAdapter = std::make_shared<LLCoreHttpUtil::HttpCoroutineAdapter>("friendshipResponceErrorProcessing", httpPolicy);
    LLCore::HttpRequest::ptr_t httpRequest = std::make_shared<LLCore::HttpRequest>();
    if (url.empty())
    {
        LL_WARNS("Friendship") << "Empty capability!" << LL_ENDL;
        return;
    }

    LLSD payload = notification["payload"];
    url += "?from=" + payload["from_id"].asString();
    url += "&agent_name=\"" + LLURI::escape(gAgentAvatarp->getFullname()) + "\"";

    LLSD data;
    LLSD result = httpAdapter->postAndSuspend(httpRequest, url, data);

    LLSD httpResults = result[LLCoreHttpUtil::HttpCoroutineAdapter::HTTP_RESULTS];
    LLCore::HttpStatus status = LLCoreHttpUtil::HttpCoroutineAdapter::getStatusFromLLSD(httpResults);

    if (!status)
    {
        LL_WARNS("Friendship") << "HTTP status, " << status.toTerseString() <<
            ". friendship offer accept failed." << LL_ENDL;
    }
    else
    {
        if (!result.has("success") || !result["success"].asBoolean())
        {
            LL_WARNS("Friendship") << "Server failed to process accepted friendship. " << httpResults << LL_ENDL;
        }
        else
        {
            LL_DEBUGS("Friendship") << "Adding friend to list" << httpResults << LL_ENDL;
            // add friend to recent people list
            LLRecentPeople::instance().add(payload["from_id"]);

            LLNotificationsUtil::add("FriendshipAcceptedByMe",
                notification["substitutions"], payload);
        }
    }
}

void decline_friendship_coro(std::string url, LLSD notification, S32 option)
{
    if (url.empty())
    {
        LL_WARNS("Friendship") << "Empty capability!" << LL_ENDL;
        return;
    }
    LLCore::HttpRequest::policy_t httpPolicy(LLCore::HttpRequest::DEFAULT_POLICY_ID);
    LLCoreHttpUtil::HttpCoroutineAdapter::ptr_t
        httpAdapter = std::make_shared<LLCoreHttpUtil::HttpCoroutineAdapter>("friendshipResponceErrorProcessing", httpPolicy);
    LLCore::HttpRequest::ptr_t httpRequest = std::make_shared<LLCore::HttpRequest>();

    LLSD payload = notification["payload"];
    url += "?from=" + payload["from_id"].asString();

    LLSD result = httpAdapter->deleteAndSuspend(httpRequest, url);

    LLSD httpResults = result[LLCoreHttpUtil::HttpCoroutineAdapter::HTTP_RESULTS];
    LLCore::HttpStatus status = LLCoreHttpUtil::HttpCoroutineAdapter::getStatusFromLLSD(httpResults);

    if (!status)
    {
        LL_WARNS("Friendship") << "HTTP status, " << status.toTerseString() <<
            ". friendship offer decline failed." << LL_ENDL;
    }
    else
    {
        if (!result.has("success") || !result["success"].asBoolean())
        {
            LL_WARNS("Friendship") << "Server failed to process declined friendship. " << httpResults << LL_ENDL;
        }
        else
        {
            LL_DEBUGS("Friendship") << "Friendship declined" << httpResults << LL_ENDL;
            if (option == 1)
            {
                LLNotificationsUtil::add("FriendshipDeclinedByMe",
                    notification["substitutions"], payload);
            }
            else if (option == 2)
            {
                // start IM session
                LLAvatarActions::startIM(payload["from_id"].asUUID());
            }
        }
    }
}

bool friendship_offer_callback(const LLSD& notification, const LLSD& response)
{
    S32 option = LLNotificationsUtil::getSelectedOption(notification, response);
    LLMessageSystem* msg = gMessageSystem;
    const LLSD& payload = notification["payload"];
    LLNotificationPtr notification_ptr = LLNotifications::instance().find(notification["id"].asUUID());

    // this will be skipped if the user offering friendship is blocked
    if (notification_ptr)
    {
        switch(option)
        {
        case 0:
        {
            LLUIUsage::instance().logCommand("Agent.AcceptFriendship");
            // accept
            LLAvatarTracker::formFriendship(payload["from_id"]);

            const LLUUID fid = gInventory.findCategoryUUIDForType(LLFolderType::FT_CALLINGCARD);

            // This will also trigger an onlinenotification if the user is online
            std::string url = gAgent.getRegionCapability("AcceptFriendship");
            // <FS:Ansariel> This only seems to work for offline FRs if FSUseReadOfflineMsgsCap has been used
            if (!gSavedSettings.getBOOL("FSUseReadOfflineMsgsCap"))
            {
                url = "";
            }
            // </FS:Ansariel>
            LL_DEBUGS("Friendship") << "Cap string: " << url << LL_ENDL;
            if (!url.empty() && payload.has("online") && !payload["online"].asBoolean())
            {
                LL_DEBUGS("Friendship") << "Accepting friendship via capability" << LL_ENDL;
                LLCoros::instance().launch("LLMessageSystem::acceptFriendshipOffer",
                    boost::bind(accept_friendship_coro, url, notification));
            }
            else if (payload.has("session_id") && payload["session_id"].asUUID().notNull())
            {
                LL_DEBUGS("Friendship") << "Accepting friendship via viewer message" << LL_ENDL;
                msg->newMessageFast(_PREHASH_AcceptFriendship);
                msg->nextBlockFast(_PREHASH_AgentData);
                msg->addUUIDFast(_PREHASH_AgentID, gAgent.getID());
                msg->addUUIDFast(_PREHASH_SessionID, gAgent.getSessionID());
                msg->nextBlockFast(_PREHASH_TransactionBlock);
                msg->addUUIDFast(_PREHASH_TransactionID, payload["session_id"]);
                msg->nextBlockFast(_PREHASH_FolderData);
                msg->addUUIDFast(_PREHASH_FolderID, fid);
                msg->sendReliable(LLHost(payload["sender"].asString()));

                // add friend to recent people list
                LLRecentPeople::instance().add(payload["from_id"]);
                LLNotificationsUtil::add("FriendshipAcceptedByMe",
                    notification["substitutions"], payload);
            }
            else
            {
                LL_WARNS("Friendship") << "Failed to accept friendship offer, neither capability nor transaction id are accessible" << LL_ENDL;
            }
            break;
        }
        case 1: // Decline
        // fall-through
        case 2: // Send IM - decline and start IM session
            {
                LLUIUsage::instance().logCommand("Agent.DeclineFriendship");
                // decline
                // We no longer notify other viewers, but we DO still send
                // the rejection to the simulator to delete the pending userop.
                std::string url = gAgent.getRegionCapability("DeclineFriendship");
                // <FS:Ansariel> This only seems to work for offline FRs if FSUseReadOfflineMsgsCap has been used
                if (!gSavedSettings.getBOOL("FSUseReadOfflineMsgsCap"))
                {
                    url = "";
                }
                // </FS:Ansariel>
                LL_DEBUGS("Friendship") << "Cap string: " << url << LL_ENDL;
                if (!url.empty() && payload.has("online") && !payload["online"].asBoolean())
                {
                    LL_DEBUGS("Friendship") << "Declining friendship via capability" << LL_ENDL;
                    LLCoros::instance().launch("LLMessageSystem::declineFriendshipOffer",
                        boost::bind(decline_friendship_coro, url, notification, option));
                }
                else if (payload.has("session_id") && payload["session_id"].asUUID().notNull())
                {
                    LL_DEBUGS("Friendship") << "Declining friendship via viewer message" << LL_ENDL;
                    msg->newMessageFast(_PREHASH_DeclineFriendship);
                    msg->nextBlockFast(_PREHASH_AgentData);
                    msg->addUUIDFast(_PREHASH_AgentID, gAgent.getID());
                    msg->addUUIDFast(_PREHASH_SessionID, gAgent.getSessionID());
                    msg->nextBlockFast(_PREHASH_TransactionBlock);
                    msg->addUUIDFast(_PREHASH_TransactionID, payload["session_id"]);
                    msg->sendReliable(LLHost(payload["sender"].asString()));

                    if (option == 1) // due to fall-through
                    {
                        LLNotificationsUtil::add("FriendshipDeclinedByMe",
                            notification["substitutions"], payload);
                    }
                    else if (option == 2)
                    {
                        // start IM session
                        LLAvatarActions::startIM(payload["from_id"].asUUID());
                    }
                }
                else
                {
                    LL_WARNS("Friendship") << "Failed to decline friendship offer, neither capability nor transaction id are accessible" << LL_ENDL;
                }
        }
        default:
            // close button probably, possibly timed out
            break;
        }
        // TODO: this set of calls has undesirable behavior under Windows OS (CHUI-985):
        // here appears three additional toasts instead one modified
        // need investigation and fix

// <FS:Ansariel> [FS communication UI] Commenting out CHUI-112;
//               Reposting the notification form will squeeze it somewhere
//               within the IM floater and we don't need it for our comm. UI.
//      // LLNotificationFormPtr modified_form(new LLNotificationForm(*notification_ptr->getForm()));
//      // modified_form->setElementEnabled("Accept", false);
//      // modified_form->setElementEnabled("Decline", false);
//      // notification_ptr->updateForm(modified_form);
//      // notification_ptr->repost();
//// [SL:KB] - Patch: UI-Notifications | Checked: 2013-05-09 (Catznip-3.5)
//      // Assume that any offer notification with "getCanBeStored() == true" is the result of RLVa routing it to the notifcation syswell
//      //*const*/ LLNotificationsUI::LLScreenChannel* pChannel = LLNotificationsUI::LLChannelManager::instance().getNotificationScreenChannel();
//      //*const*/ LLNotificationsUI::LLToast* pToast = (pChannel) ? pChannel->getToastByNotificationID(notification["id"].asUUID()) : NULL;
//      //if ( (!pToast) || (!pToast->getCanBeStored()) )
//      //{
//// [/SL:KB]
//      //  notification_ptr->repost();
// </FS:Ansariel>
    }

    return false;
}
static LLNotificationFunctorRegistration friendship_offer_callback_reg("OfferFriendship", friendship_offer_callback);
static LLNotificationFunctorRegistration friendship_offer_callback_reg_nm("OfferFriendshipNoMessage", friendship_offer_callback);

// llviewermessage.cpp lines 1219-1246, verbatim: the group notice offer observer
class LLOpenTaskGroupOffer : public LLInventoryAddedObserver
{
protected:
    /*virtual*/ void done()
    {
        uuid_vec_t added;
        for(uuid_set_t::const_iterator it = gInventory.getAddedIDs().begin(); it != gInventory.getAddedIDs().end(); ++it)
        {
            added.push_back(*it);
        }

        // <FS:Ansariel> Moved check out of check_offer_throttle
        //open_inventory_offer(added, "group_offer");
        if (gSavedSettings.getBOOL("ShowNewInventory"))
        {
            open_inventory_offer(added, "group_offer");
        }
        else if (!added.empty() && gSavedSettings.getBOOL("ShowInInventory"))
        {
            LLInventoryPanel::openInventoryPanelAndSetSelection(true, added.back());
        }
        // </FS:Ansariel>
        gInventory.removeObserver(this);
        delete this;
    }
};

//one global instance to bind them

// llviewermessage.cpp lines 1283-1588, verbatim: agent offers, the offer throttle, open_inventory_offer
class LLDiscardAgentOffer : public LLInventoryFetchItemsObserver
{
    LOG_CLASS(LLDiscardAgentOffer);

public:
    LLDiscardAgentOffer(const LLUUID& folder_id, const LLUUID& object_id) :
        LLInventoryFetchItemsObserver(object_id),
        mFolderID(folder_id),
        mObjectID(object_id) {}

    virtual void done()
    {
        LL_DEBUGS("Messaging") << "LLDiscardAgentOffer::done()" << LL_ENDL;

        // We're invoked from LLInventoryModel::notifyObservers().
        // If we now try to remove the inventory item, it will cause a nested
        // notifyObservers() call, which won't work.
        // So defer moving the item to trash until viewer gets idle (in a moment).
        // Use removeObject() rather than removeItem() because at this level,
        // the object could be either an item or a folder.
        LLAppViewer::instance()->addOnIdleCallback(boost::bind(&LLInventoryModel::removeObject, &gInventory, mObjectID));
        gInventory.removeObserver(this);
        delete this;
    }

protected:
    LLUUID mFolderID;
    LLUUID mObjectID;
};


//Returns true if we are OK, false if we are throttled
//Set check_only true if you want to know the throttle status
//without registering a hit
bool check_offer_throttle(const std::string& from_name, bool check_only)
{
    static U32 throttle_count;
    static bool throttle_logged;
    LLChat chat;
    std::string log_message;

    // <FS:Ansariel> This controls if items should be opened in open_inventory_offer()??? No way!
    //if (!gSavedSettings.getBOOL("ShowNewInventory"))
    //  return false;
    // </FS:Ansariel>

    if (check_only)
    {
        return gThrottleTimer.hasExpired();
    }

    if(gThrottleTimer.checkExpirationAndReset(OFFER_THROTTLE_TIME))
    {
        LL_DEBUGS("Messaging") << "Throttle Expired" << LL_ENDL;
        throttle_count=1;
        throttle_logged=false;
        return true;
    }
    else //has not expired
    {
        LL_DEBUGS("Messaging") << "Throttle Not Expired, Count: " << throttle_count << LL_ENDL;
        // When downloading the initial inventory we get a lot of new items
        // coming in and can't tell that from spam.

        // Ansariel: Customizable throttle!
        static LLCachedControl<U32> fsOfferThrottleMaxCount(gSavedSettings, "FSOfferThrottleMaxCount");
        if (LLStartUp::getStartupState() >= STATE_STARTED
            //&& throttle_count >= OFFER_THROTTLE_MAX_COUNT)
            && throttle_count >= fsOfferThrottleMaxCount)
        {
            if (!throttle_logged)
            {
                // Use the name of the last item giver, who is probably the person
                // spamming you.

                LLStringUtil::format_map_t arg;
                std::string log_msg;
                std::ostringstream time ;
                time<<OFFER_THROTTLE_TIME;

                arg["APP_NAME"] = LLAppViewer::instance()->getSecondLifeTitle();
                arg["TIME"] = time.str();


                if (!from_name.empty())
                {
                    // <FS:PP> gSavedSettings to LLCachedControl
                    static LLCachedControl<bool> fsNotifyIncomingObjectSpamFrom(gSavedSettings, "FSNotifyIncomingObjectSpamFrom");
                    if (fsNotifyIncomingObjectSpamFrom)
                    // </FS:PP>
                    {
                        arg["FROM_NAME"] = from_name;
                        log_msg = LLTrans::getString("ItemsComingInTooFastFrom", arg);
                    }
                }
                else
                {
                    // <FS:PP> gSavedSettings to LLCachedControl
                    static LLCachedControl<bool> fsNotifyIncomingObjectSpam(gSavedSettings, "FSNotifyIncomingObjectSpam");
                    if (fsNotifyIncomingObjectSpam)
                    // </FS:PP>
                    {
                        log_msg = LLTrans::getString("ItemsComingInTooFast", arg);
                    }
                }

                //this is kinda important, so actually put it on screen
                if (log_msg != "")
                {
                    LLSD args;
                    args["MESSAGE"] = log_msg;
                    LLNotificationsUtil::add("SystemMessage", args);
                }

                throttle_logged=true;
            }
            return false;
        }
        else
        {
            throttle_count++;
            return true;
        }
    }
}

// Return "true" if we have a preview method for that asset type, "false" otherwise
bool check_asset_previewable(const LLAssetType::EType asset_type)
{
    return  (asset_type == LLAssetType::AT_NOTECARD)  ||
            (asset_type == LLAssetType::AT_LANDMARK)  ||
            (asset_type == LLAssetType::AT_TEXTURE)   ||
            (asset_type == LLAssetType::AT_ANIMATION) ||
            (asset_type == LLAssetType::AT_SCRIPT)    ||
            (asset_type == LLAssetType::AT_SOUND) ||
            (asset_type == LLAssetType::AT_MATERIAL);
}

// <FS:Ansariel> FIRE-15886
//void open_inventory_offer(const uuid_vec_t& objects, const std::string& from_name)
void open_inventory_offer(const uuid_vec_t& objects, const std::string& from_name, bool from_agent_manual /* = false*/)
{
    for (uuid_vec_t::const_iterator obj_iter = objects.begin();
         obj_iter != objects.end();
         ++obj_iter)
    {
        const LLUUID& obj_id = (*obj_iter);
        if(!highlight_offered_object(obj_id))
        {
            const LLViewerInventoryCategory *parent = gInventory.getFirstNondefaultParent(obj_id);
            if (parent && (parent->getPreferredType() == LLFolderType::FT_TRASH))
            {
                gInventory.checkTrashOverflow();
            }
            continue;
        }

        const LLInventoryObject *obj = gInventory.getObject(obj_id);
        if (!obj)
        {
            LL_WARNS() << "Cannot find object [ itemID:" << obj_id << " ] to open." << LL_ENDL;
            continue;
        }

        const LLAssetType::EType asset_type = obj->getActualType();

        // Either an inventory item or a category.
        const LLInventoryItem* item = dynamic_cast<const LLInventoryItem*>(obj);
        if (item && check_asset_previewable(asset_type))
        {
            ////////////////////////////////////////////////////////////////////////////////
            // Special handling for various types.
            if (check_offer_throttle(from_name, false)) // If we are throttled, don't display
            {
                LL_DEBUGS("Messaging") << "Highlighting inventory item: " << item->getUUID()  << LL_ENDL;
                // If we opened this ourselves, focus it
                const bool take_focus = from_name.empty() ? TAKE_FOCUS_YES : TAKE_FOCUS_NO;
                switch(asset_type)
                {
                    case LLAssetType::AT_NOTECARD:
                    {
                        LLFloaterReg::showInstance("preview_notecard", LLSD(obj_id), take_focus);
                        break;
                    }
                    case LLAssetType::AT_LANDMARK:
                    {
                        LLInventoryCategory* parent_folder = gInventory.getCategory(item->getParentUUID());
                        if ("inventory_handler" == from_name)
                        {
                            // <FS:Ansariel> FIRE-817: Separate place details floater
                            //LLFloaterSidePanelContainer::showPanel("places", LLSD().with("type", "landmark").with("id", item->getUUID()));
                            FSFloaterPlaceDetails::showPlaceDetails(LLSD().with("type", "landmark").with("id", item->getUUID()));
                            // </FS:Ansariel>
                        }
                        else if("group_offer" == from_name)
                        {
                            // "group_offer" is passed by LLOpenTaskGroupOffer
                            // Notification about added landmark will be generated under the "from_name.empty()" called from LLOpenTaskOffer::done().
                            LLSD args;
                            args["type"] = "landmark";
                            args["id"] = obj_id;

                            // <FS:Ansariel> FIRE-817: Separate place details floater
                            //LLFloaterSidePanelContainer::showPanel("places", args);
                            FSFloaterPlaceDetails::showPlaceDetails(args);
                            // </FS:Ansariel>

                            continue;
                        }
                        else if(from_name.empty() && gSavedSettings.getBOOL("FSLandmarkCreatedNotification")) // Ansariel: Make notification optional
                        {
                            std::string folder_name;
                            if (parent_folder)
                            {
                                // Localize folder name.
                                // *TODO: share this code?
                                folder_name = parent_folder->getName();
                                if (LLFolderType::lookupIsProtectedType(parent_folder->getPreferredType()))
                                {
                                    LLTrans::findString(folder_name, "InvFolder " + folder_name);
                                }
                            }
                            else
                            {
                                 folder_name = LLTrans::getString("Unknown");
                            }

                            // we receive a message from LLOpenTaskOffer, it mean that new landmark has been added.
                            LLSD args;
                            args["LANDMARK_NAME"] = item->getName();
                            args["FOLDER_NAME"] = folder_name;
                            LLNotificationsUtil::add("LandmarkCreated", args);
                        }
                    }
                    break;
                    case LLAssetType::AT_TEXTURE:
                    {
                        LLFloaterReg::showInstance("preview_texture", LLSD(obj_id), take_focus);
                        break;
                    }
                    case LLAssetType::AT_ANIMATION:
                        LLFloaterReg::showInstance("preview_anim", LLSD(obj_id), take_focus);
                        break;
                    case LLAssetType::AT_SCRIPT:
                        LLFloaterReg::showInstance("preview_script", LLSD(obj_id), take_focus);
                        break;
                    case LLAssetType::AT_SOUND:
                        LLFloaterReg::showInstance("preview_sound", LLSD(obj_id), take_focus);
                        break;
                    case LLAssetType::AT_MATERIAL:
                        // Explicitly do nothing -- we don't want to open the material editor every time you add a material to inventory
                        break;
                    default:
                        LL_DEBUGS("Messaging") << "No preview method for previewable asset type : " << LLAssetType::lookupHumanReadable(asset_type)  << LL_ENDL;
                        break;
                }
            }
        }

        ////////////////////////////////////////////////////////////////////////////////
        static LLUICachedControl<bool> find_original_new_floater("FindOriginalOpenWindow", false);
        //show in a new single-folder window
        if(find_original_new_floater && !from_name.empty())
        {
            const LLInventoryObject *obj = gInventory.getObject(obj_id);
            if (obj && obj->getParentUUID().notNull())
            {
                if (obj->getActualType() == LLAssetType::AT_CATEGORY)
                {
                    LLPanelMainInventory::newFolderWindow(obj_id);
                }
                else
                {
                    LLPanelMainInventory::newFolderWindow(obj->getParentUUID(), obj_id);
                }
            }
        }
        else
        {
            // Highlight item
            // <FS:Ansariel> Only show if either ShowInInventory is true OR it is an inventory
            //               offer from an agent and the asset is not previewable
            //bool show_in_inventory = gSavedSettings.get<bool>("ShowInInventory");
            //bool auto_open =
            //    show_in_inventory && // don't open if ShowInInventory is false
            //    !from_name.empty();  // don't open if it's not from anyone

            //// SL-20419 : Don't change active tab if floater is visible
            //LLFloater* instance = LLFloaterReg::findInstance("inventory");
            //bool use_main_panel = instance && instance->getVisible();

            //if (auto_open)
            //{
            //    LLFloaterReg::showInstance("inventory");
            //}

            //LLInventoryPanel::openInventoryPanelAndSetSelection(auto_open, obj_id, use_main_panel);

            const bool auto_open = gSavedSettings.getBOOL("ShowInInventory") || (from_agent_manual && !check_asset_previewable(asset_type));
            if (auto_open) // <FS:Ansariel> Don't mess with open inventory panels when ShowInInventory is false
                LLInventoryPanel::openInventoryPanelAndSetSelection(auto_open, obj_id, true);
            // </FS:Ansariel>
        }
    }
}


// llviewermessage.cpp lines 1628-2762, verbatim: LLOfferInfo, lures, process_improved_im, the do-not-disturb and rejection replies, calling cards
void inventory_offer_mute_callback(const LLUUID& blocked_id,
                                   const std::string& full_name,
                                   bool is_group)
{
    // *NOTE: blocks owner if the offer came from an object
    LLMute::EType mute_type = is_group ? LLMute::GROUP : LLMute::AGENT;

    LLMute mute(blocked_id, full_name, mute_type);
    if (LLMuteList::getInstance()->add(mute))
    {
        LLPanelBlockedList::showPanelAndSelect(blocked_id);
    }

    // purge the message queue of any previously queued inventory offers from the same source.
    class OfferMatcher : public LLNotificationsUI::LLScreenChannel::Matcher
    {
    public:
        OfferMatcher(const LLUUID& to_block) : blocked_id(to_block) {}
        bool matches(const LLNotificationPtr notification) const
        {
            if(notification->getName() == "ObjectGiveItem"
                || notification->getName() == "OwnObjectGiveItem"
                || notification->getName() == "UserGiveItemLegacy" // <FS:Ansariel> FIRE-3832: Silent accept/decline of inventory offers
                || notification->getName() == "UserGiveItem")
            {
                return (notification->getPayload()["from_id"].asUUID() == blocked_id);
            }
            return false;
        }
    private:
        const LLUUID& blocked_id;
    };

    LLNotificationsUI::LLChannelManager::getInstance()->killToastsFromChannel(
        LLNotificationsUI::NOTIFICATION_CHANNEL_UUID,
        OfferMatcher(blocked_id));
}


void inventory_offer_mute_avatar_callback(const LLUUID& blocked_id,
    const LLAvatarName& av_name)
{
    inventory_offer_mute_callback(blocked_id, av_name.getUserName(), false);
}


std::string LLOfferInfo::mResponderType = "offer_info";

LLOfferInfo::LLOfferInfo()
 : LLNotificationResponderInterface()
 , mFromGroup(false)
 , mFromObject(false)
 , mIM(IM_NOTHING_SPECIAL)
 , mType(LLAssetType::AT_NONE)
 , mPersist(false)
{
}

LLOfferInfo::LLOfferInfo(const LLSD& sd)
{
    mIM = (EInstantMessage)sd["im_type"].asInteger();
    mFromID = sd["from_id"].asUUID();
    mFromGroup = sd["from_group"].asBoolean();
    mFromObject = sd["from_object"].asBoolean();
    mTransactionID = sd["transaction_id"].asUUID();
    mFolderID = sd["folder_id"].asUUID();
    mObjectID = sd["object_id"].asUUID();
    mType = LLAssetType::lookup(sd["type"].asString().c_str());
    mFromName = sd["from_name"].asString();
    mDesc = sd["description"].asString();
    mHost = LLHost(sd["sender"].asString());
    mPersist = sd["persist"].asBoolean();
}

LLOfferInfo::LLOfferInfo(const LLOfferInfo& info)
{
    mIM = info.mIM;
    mFromID = info.mFromID;
    mFromGroup = info.mFromGroup;
    mFromObject = info.mFromObject;
    mTransactionID = info.mTransactionID;
    mFolderID = info.mFolderID;
    mObjectID = info.mObjectID;
    mType = info.mType;
    mFromName = info.mFromName;
    mDesc = info.mDesc;
    mHost = info.mHost;
    mPersist = info.mPersist;
}

LLSD LLOfferInfo::asLLSD()
{
    LLSD sd;
    sd["responder_type"] = mResponderType;
    sd["im_type"] = mIM;
    sd["from_id"] = mFromID;
    sd["from_group"] = mFromGroup;
    sd["from_object"] = mFromObject;
    sd["transaction_id"] = mTransactionID;
    sd["folder_id"] = mFolderID;
    sd["object_id"] = mObjectID;
    sd["type"] = LLAssetType::lookup(mType);
    sd["from_name"] = mFromName;
    sd["description"] = mDesc;
    sd["sender"] = mHost.getIPandPort();
    sd["persist"] = mPersist;
    return sd;
}

void LLOfferInfo::fromLLSD(const LLSD& params)
{
    *this = params;
}

void LLOfferInfo::sendReceiveResponse(bool accept, const LLUUID &destination_folder_id)
{
    if(IM_INVENTORY_OFFERED == mIM)
    {
        // add buddy to recent people list
//      LLRecentPeople::instance().add(mFromID);
// [RLVa:KB] - Checked: RLVa-2.0.1
        // RELEASE-RLVa: [RLVa-2.0.1] Make sure this stays in sync with the condition in inventory_offer_handler()
        bool fRlvCanShowName = (!RlvActions::isRlvEnabled()) ||
            (RlvActions::canShowName(RlvActions::SNC_DEFAULT, mFromID)) || (!RlvUtil::isNearbyAgent(mFromID)) || (RlvUIEnabler::hasOpenIM(mFromID)) || (RlvUIEnabler::hasOpenProfile(mFromID));
        if (fRlvCanShowName)
            LLRecentPeople::instance().add(mFromID);
// [/RLVa:KB]
    }

    if (mTransactionID.isNull())
    {
        // Not provided, message won't work
        LL_WARNS("Messaging") << "Missing transaction id, response for " << mIM << " won't work" << LL_ENDL;
        return;
    }

    LLMessageSystem* msg = gMessageSystem;
    msg->newMessageFast(_PREHASH_ImprovedInstantMessage);
    msg->nextBlockFast(_PREHASH_AgentData);
    msg->addUUIDFast(_PREHASH_AgentID, gAgent.getID());
    msg->addUUIDFast(_PREHASH_SessionID, gAgent.getSessionID());
    msg->nextBlockFast(_PREHASH_MessageBlock);
    msg->addBOOLFast(_PREHASH_FromGroup, false);
    msg->addUUIDFast(_PREHASH_ToAgentID, mFromID);
    msg->addU8Fast(_PREHASH_Offline, IM_ONLINE);
    msg->addUUIDFast(_PREHASH_ID, mTransactionID);
    msg->addU32Fast(_PREHASH_Timestamp, NO_TIMESTAMP); // no timestamp necessary
    std::string name;
    LLAgentUI::buildFullname(name);
    msg->addStringFast(_PREHASH_FromAgentName, name);
    msg->addStringFast(_PREHASH_Message, "");
    msg->addU32Fast(_PREHASH_ParentEstateID, 0);
    msg->addUUIDFast(_PREHASH_RegionID, LLUUID::null);
    msg->addVector3Fast(_PREHASH_Position, gAgent.getPositionAgent());

    // ACCEPT. The math for the dialog works, because the accept
    // for inventory_offered, task_inventory_offer or
    // group_notice_inventory is 1 greater than the offer integer value.
    // Generates IM_INVENTORY_ACCEPTED, IM_TASK_INVENTORY_ACCEPTED,
    // or IM_GROUP_NOTICE_INVENTORY_ACCEPTED
    // Decline for inventory_offered, task_inventory_offer or
    // group_notice_inventory is 2 greater than the offer integer value.

    EInstantMessage im = mIM;
    if (mIM == IM_GROUP_NOTICE_REQUESTED)
    {
        // Request has no responder dialogs
        im = IM_GROUP_NOTICE;
    }

    if (accept)
    {
        msg->addU8Fast(_PREHASH_Dialog, (U8)(im + 1));
        msg->addBinaryDataFast(_PREHASH_BinaryBucket, &(destination_folder_id.mData),
                                sizeof(destination_folder_id.mData));

        LL_DEBUGS("Messaging") << "Processing" << (U8)(im + 1) << " with transaction id " << mTransactionID << LL_ENDL;
    }
    else
    {
        msg->addU8Fast(_PREHASH_Dialog, (U8)(im + 2));
        msg->addBinaryDataFast(_PREHASH_BinaryBucket, EMPTY_BINARY_BUCKET, EMPTY_BINARY_BUCKET_SIZE);
    }
    // send the message
    msg->sendReliable(mHost);

    // transaction id is usable only once
    // Note: a bit of a hack, clicking group notice attachment will not close notice
    // so we reset no longer usable transaction id to know not to send message again
    // Once capabilities for responses will be implemented LLOfferInfo will have to
    // remember that it already responded in another way and ignore IOR_DECLINE
    mTransactionID.setNull();
}

// <FS:Ansariel> Optional V1-like inventory accept messages
void LLOfferInfo::send_decline_response(void)
{
    LLUUID destination_folder_id = gInventory.findCategoryUUIDForType(LLFolderType::FT_TRASH);

    LLMessageSystem* msg = gMessageSystem;
    msg->newMessageFast(_PREHASH_ImprovedInstantMessage);
    msg->nextBlockFast(_PREHASH_AgentData);
    msg->addUUIDFast(_PREHASH_AgentID, gAgent.getID());
    msg->addUUIDFast(_PREHASH_SessionID, gAgent.getSessionID());
    msg->nextBlockFast(_PREHASH_MessageBlock);
    msg->addBOOLFast(_PREHASH_FromGroup, false);
    msg->addUUIDFast(_PREHASH_ToAgentID, mFromID);
    msg->addU8Fast(_PREHASH_Offline, IM_ONLINE);
    msg->addUUIDFast(_PREHASH_ID, mTransactionID);
    msg->addU32Fast(_PREHASH_Timestamp, NO_TIMESTAMP); // no timestamp necessary
    std::string name;
    LLAgentUI::buildFullname(name);
    msg->addStringFast(_PREHASH_FromAgentName, name);
    msg->addStringFast(_PREHASH_Message, "");
    msg->addU32Fast(_PREHASH_ParentEstateID, 0);
    msg->addUUIDFast(_PREHASH_RegionID, LLUUID::null);
    msg->addVector3Fast(_PREHASH_Position, gAgent.getPositionAgent());
    msg->addU8Fast(_PREHASH_Dialog, (U8)(mIM + 2));
    msg->addBinaryDataFast(_PREHASH_BinaryBucket, &(destination_folder_id.mData), sizeof(destination_folder_id.mData));
    msg->sendReliable(mHost);
}
// </FS:Ansariel> Optional V1-like inventory accept messages

void LLOfferInfo::handleRespond(const LLSD& notification, const LLSD& response)
{
    initRespondFunctionMap();

    const std::string name = notification["name"].asString();
    if(mRespondFunctions.find(name) == mRespondFunctions.end())
    {
        LL_WARNS() << "Unexpected notification name : " << name << LL_ENDL;
        llassert(!"Unexpected notification name");
        return;
    }

    mRespondFunctions[name](notification, response);
}

void inventory_offer_name_callback(const LLAvatarName& av_name, const std::string& from_name, const std::string& message)
{
    LLSD args;
    args["MESSAGE"] = llformat(from_name.c_str(), av_name.getUserName().c_str()) + message;
    LLNotificationsUtil::add("SystemMessageTip", args);
}

bool LLOfferInfo::inventory_offer_callback(const LLSD& notification, const LLSD& response)
{
    LLChat chat;
    std::string log_message;
    S32 button = LLNotificationsUtil::getSelectedOption(notification, response);

    LLInventoryObserver* opener = NULL;
    LLViewerInventoryCategory* catp = NULL;
    catp = (LLViewerInventoryCategory*)gInventory.getCategory(mObjectID);
    LLViewerInventoryItem* itemp = NULL;
    if(!catp)
    {
        itemp = (LLViewerInventoryItem*)gInventory.getItem(mObjectID);
    }

    LLNotificationPtr notification_ptr = LLNotifications::instance().find(notification["id"].asUUID());

    // For muting, we need to add the mute, then decline the offer.
    // This must be done here because:
    // * callback may be called immediately,
    // * adding the mute sends a message,
    // * we can't build two messages at once.
    if (IOR_MUTE == button) // Block
    {
        if (notification_ptr != NULL)
        {
            if (mFromGroup)
            {
                gCacheName->getGroup(mFromID, boost::bind(&inventory_offer_mute_callback, _1, _2, _3));
            }
            else
            {
                LLAvatarNameCache::get(mFromID, boost::bind(&inventory_offer_mute_avatar_callback, _1, _2));
            }
        }
    }

    std::string from_string; // Used in the pop-up.
    std::string chatHistory_string;  // Used in chat history.

    // TODO: when task inventory offers can also be handled the new way, migrate the code that sets these strings here:
    from_string = chatHistory_string = mFromName;

    // accept goes to proper folder, decline gets accepted to trash, muted gets declined
    bool accept_to_trash = true;

    LLNotificationFormPtr modified_form(notification_ptr ? new LLNotificationForm(*notification_ptr->getForm()) : new LLNotificationForm());

    switch(button)
    {
    case IOR_SHOW:
    case IOR_SHOW_SILENT: // <FS:Ansariel> FIRE-3832: Silent accept/decline of inventory offers
        // we will want to open this item when it comes back.
        LL_DEBUGS("Messaging") << "Initializing an opener for tid: " << mTransactionID
                 << LL_ENDL;
        switch (mIM)
        {
        case IM_INVENTORY_OFFERED:
            {
                // This is an offer from an agent. In this case, the back
                // end has already copied the items into your inventory,
                // so we can fetch it out of our inventory.
// [RLVa:KB] - Checked: 2010-04-18 (RLVa-1.2.0)
                if ( (rlv_handler_t::isEnabled()) && (!RlvSettings::getForbidGiveToRLV()) && (LLAssetType::AT_CATEGORY == mType) && (mDesc.find(RLV_PUTINV_PREFIX) == 0) )
                {
                    RlvGiveToRLVAgentOffer* pOfferObserver = new RlvGiveToRLVAgentOffer(mObjectID);
                    pOfferObserver->startFetch();
                    if (pOfferObserver->isFinished())
                        pOfferObserver->done();
                    else
                        gInventory.addObserver(pOfferObserver);
                }
// [/RLVa:KB]

                // <FS:Ansariel> FIRE-3234: Ask if items should be previewed;
                // ShowOfferedInventory is always true anyway - instead there is
                // ShowNewInventory that is actually changable by the user!
                //if (gSavedSettings.getBOOL("ShowOfferedInventory"))
                {
                    // <FS:Ansariel> FIRE-23476: Don't select inventory offer in inventory if AutoAcceptNewInventory && !ShowInInventory && ShowNewInventory
                    //LLOpenAgentOffer* open_agent_offer = new LLOpenAgentOffer(mObjectID, from_string);
                    LLOpenAgentOffer* open_agent_offer = new LLOpenAgentOffer(mObjectID, from_string, true);
                    // </FS:Ansariel>
                    open_agent_offer->startFetch();
                    if(catp || (itemp && itemp->isFinished()))
                    {
                        open_agent_offer->done();
                    }
                    else
                    {
                        opener = open_agent_offer;
                    }
                }

                // <FS:Ansariel> Optional V1-like inventory accept messages
                if (gSavedSettings.getBOOL("FSUseLegacyInventoryAcceptMessages") && button == IOR_SHOW)
                {
                    send_auto_receive_response();
                }
                // </FS:Ansariel> Optional V1-like inventory accept messages
            }
            break;
        case IM_GROUP_NOTICE:
        case IM_GROUP_NOTICE_REQUESTED:
            opener = new LLOpenTaskGroupOffer;
            sendReceiveResponse(true, mFolderID);
            break;
        case IM_TASK_INVENTORY_OFFERED:
            // This is an offer from a task or group.
            // We don't use a new instance of an opener
            // We instead use the singular observer gOpenTaskOffer
            // Since it already exists, we don't need to actually do anything
            break;
        default:
            LL_WARNS("Messaging") << "inventory_offer_callback: unknown offer type" << LL_ENDL;
            break;
        }

        if (modified_form != NULL)
        {
            modified_form->setElementEnabled("Show", false);
        }
        break;
        // end switch (mIM)

    case IOR_ACCEPT:
    case IOR_ACCEPT_SILENT: // <FS:Ansariel> FIRE-3832: Silent accept/decline of inventory offers
        //don't spam them if they are getting flooded
        if (check_offer_throttle(mFromName, true))
        {
            // <FS:Ansariel> This breaks object owner name parsing
            //log_message = "<nolink>" + chatHistory_string + "</nolink> " + LLTrans::getString("InvOfferGaveYou") + " " + getSanitizedDescription() + LLTrans::getString(".");
            // <FS:Ansariel> FIRE-29677 / SL-13720 workaround
            //log_message = chatHistory_string + " " + LLTrans::getString("InvOfferGaveYou") + " " + getSanitizedDescription() + LLTrans::getString(".");
            // </FS:Ansariel>

            //LLSD args;
            //args["MESSAGE"] = log_message;
            //LLNotificationsUtil::add("SystemMessageTip", args);
            log_message = " " + LLTrans::getString("InvOfferGaveYou") + " " + getSanitizedDescription() + LLTrans::getString(".");

            LLUUID inv_sender_id;
            size_t separator_idx = mFromName.find('|');
            if (separator_idx != std::string::npos && LLUUID::parseUUID(mFromName.substr(0, separator_idx), &inv_sender_id) && mFromName.size() > (++separator_idx))
            {
                LLAvatarNameCache::instance().get(inv_sender_id, boost::bind(&inventory_offer_name_callback, _2, mFromName.substr(separator_idx), log_message));
            }
            else
            {
                LLSD args;
                args["MESSAGE"] = chatHistory_string + log_message;
                LLNotificationsUtil::add("SystemMessageTip", args);
            }
            // </FS:Ansariel>
        }

        // <FS:Ansariel> FIRE-3832: Silent accept/decline of inventory offers
        if (mIM == IM_GROUP_NOTICE || mIM == IM_GROUP_NOTICE_REQUESTED)
        {
            opener = new LLOpenTaskGroupOffer;
            sendReceiveResponse(true, mFolderID);
        }
        else if (mIM == IM_INVENTORY_OFFERED)
        {
// [RLVa:KB] - Checked: 2010-04-18 (RLVa-1.2.0)
            if ( (rlv_handler_t::isEnabled()) && (!RlvSettings::getForbidGiveToRLV()) && (LLAssetType::AT_CATEGORY == mType) && (mDesc.find(RLV_PUTINV_PREFIX) == 0) )
            {
                RlvGiveToRLVAgentOffer* pOfferObserver = new RlvGiveToRLVAgentOffer(mObjectID);
                pOfferObserver->startFetch();
                if (pOfferObserver->isFinished())
                    pOfferObserver->done();
                else
                    gInventory.addObserver(pOfferObserver);
            }
// [/RLVa:KB]

            if (gSavedSettings.getBOOL("FSUseLegacyInventoryAcceptMessages") && button == IOR_ACCEPT)
            {
                send_auto_receive_response();
            }
            if (gSavedSettings.getBOOL("ShowInInventory"))
            {
                LLInventoryPanel::openInventoryPanelAndSetSelection(true, mObjectID);
            }
        }
        // </FS:Ansariel>

        break;

    case IOR_MUTE:
        if (modified_form != NULL)
        {
            modified_form->setElementEnabled("Mute", false);
        }
        accept_to_trash = false; // for notices, but IOR_MUTE normally doesn't happen for notices
        // MUTE falls through to decline
    case IOR_DECLINE:
    case IOR_DECLINE_SILENT: // <FS:Ansariel> FIRE-3832: Silent accept/decline of inventory offers
        {
            {
                LLStringUtil::format_map_t log_message_args;
                log_message_args["DESC"] = mDesc;
                log_message_args["NAME"] = mFromName;
                log_message = LLTrans::getString("InvOfferDecline", log_message_args);
            }
            chat.mText = log_message;
            if( LLMuteList::getInstance()->isMuted(mFromID ) && ! LLMuteList::isLinden(mFromName) )  // muting for SL-42269
            {
                chat.mMuted = true;
                accept_to_trash = false; // will send decline message
            }

            // *NOTE dzaporozhan
            // Disabled logging to old chat floater to fix crash in group notices - EXT-4149
            // LLFloaterChat::addChatHistory(chat);

            if (mObjectID.notNull()) //make sure we can discard
            {
                LLDiscardAgentOffer* discard_agent_offer = new LLDiscardAgentOffer(mFolderID, mObjectID);
                discard_agent_offer->startFetch();
                if ((catp && gInventory.isCategoryComplete(mObjectID)) || (itemp && itemp->isFinished()))
                {
                    discard_agent_offer->done();
                }
                else
                {
                    opener = discard_agent_offer;
                }
            }
            // <FS:Ansariel> Make group notice attachment move to trash optional
            //else if (mIM == IM_GROUP_NOTICE)
            else if (mIM == IM_GROUP_NOTICE && gSavedSettings.getBOOL("FSDismissGroupNoticeAttachmentsToTrash"))
            // </FS:Ansariel>
            {
                // group notice needs to request object to trash so that user will see it later
                // Note: muted agent offers go to trash, not sure if we should do same for notices
                LLUUID trash = gInventory.findCategoryUUIDForType(LLFolderType::FT_TRASH);
                sendReceiveResponse(accept_to_trash, trash);
            }

            // <FS:Ansariel> Optional V1-like inventory accept messages
            if ((gSavedSettings.getBOOL("FSUseLegacyInventoryAcceptMessages") && button == IOR_DECLINE) && mIM == IM_INVENTORY_OFFERED)
            {
                send_decline_response();
            }
            // </FS:Ansariel> Optional V1-like inventory accept messages
            if (modified_form != NULL)
            {
                modified_form->setElementEnabled("Show", false);
                modified_form->setElementEnabled("Discard", false);
            }

            break;
        }
    default:
        // close button probably
        // In case of agent offers item has already been fetched and is in your inventory, we simply won't highlight it
        // OR delete it if the notification gets killed, since we don't want that to be a vector for
        // losing inventory offers.
        // <FS:Ansariel> Make group notice attachment move to trash optional
        //if (mIM == IM_GROUP_NOTICE)
        if (mIM == IM_GROUP_NOTICE && gSavedSettings.getBOOL("FSDismissGroupNoticeAttachmentsToTrash"))
        // </FS:Ansariel>
        {
            LLUUID trash = gInventory.findCategoryUUIDForType(LLFolderType::FT_TRASH);
            sendReceiveResponse(true, trash);
        }
        break;
    }

    if(opener)
    {
        gInventory.addObserver(opener);
    }

    if(!mPersist)
    {
        delete this;
    }

    return false;
}

bool LLOfferInfo::inventory_task_offer_callback(const LLSD& notification, const LLSD& response)
{
    LLChat chat;
    std::string log_message;
    S32 button = LLNotification::getSelectedOption(notification, response);

    // For muting, we need to add the mute, then decline the offer.
    // This must be done here because:
    // * callback may be called immediately,
    // * adding the mute sends a message,
    // * we can't build two messages at once.
    if (2 == button)
    {
        LLNotificationPtr notification_ptr = LLNotifications::instance().find(notification["id"].asUUID());

        llassert(notification_ptr != NULL);
        if (notification_ptr != NULL)
        {
            if (mFromGroup)
            {
                gCacheName->getGroup(mFromID, boost::bind(&inventory_offer_mute_callback, _1, _2, _3));
            }
            else
            {
                LLAvatarNameCache::get(mFromID, boost::bind(&inventory_offer_mute_avatar_callback, _1, _2));
            }
        }
    }

    std::string from_string; // Used in the pop-up.
    std::string chatHistory_string;  // Used in chat history.

    if (mFromObject)
    {
        std::string quot = LLTrans::getString("'");
        if (mFromGroup)
        {
            std::string group_name;
            if (gCacheName->getGroupName(mFromID, group_name))
            {
                from_string = LLTrans::getString("InvOfferAnObjectNamed") + " " +
                    quot + mFromName + quot + " " +
                    LLTrans::getString("InvOfferOwnedByGroup") + " " +
                    quot + group_name + quot;
                chatHistory_string = mFromName + " " +
                    LLTrans::getString("InvOfferOwnedByGroup") + " " +
                    quot + group_name + quot;
            }
            else
            {
                from_string = LLTrans::getString("InvOfferAnObjectNamed") + " " +
                    quot + mFromName + quot + " " +
                    LLTrans::getString("InvOfferOwnedByUnknownGroup");
                chatHistory_string = mFromName + " " +
                    LLTrans::getString("InvOfferOwnedByUnknownGroup");
            }
        }
        else
        {
/*
            LLAvatarName av_name;
            if (LLAvatarNameCache::get(mFromID, &av_name))
            {
                from_string = LLTrans::getString("InvOfferAnObjectNamed") + " " +
                    quot + mFromName + quot + " " +
                    LLTrans::getString("InvOfferOwnedBy") + " " + av_name.getUserName();
                chatHistory_string = mFromName + " " +
                    LLTrans::getString("InvOfferOwnedBy") + " " + av_name.getUserName();
            }
            else
            {
                from_string = LLTrans::getString("InvOfferAnObjectNamed") + " " +
                    quot + mFromName + quot + " " +
                    LLTrans::getString("InvOfferOwnedByUnknownUser");
                chatHistory_string = mFromName + " " +
                    LLTrans::getString("InvOfferOwnedByUnknownUser");
            }
*/
// [SL:KB] - Checked: 2010-11-02 (RLVa-1.2.2a) | Added: RLVa-1.2.2a
            std::string name_slurl = LLSLURL("agent", mFromID, "about").getSLURLString();

// [RLVa:KB] - Checked: RLVa-2.0.1
            // RELEASE-RLVa: [RLVa-2.0.1] Make sure this stays in sync with the condition in inventory_offer_handler()
            bool fRlvCanShowName = (!RlvActions::isRlvEnabled()) ||
                (RlvActions::canShowName(RlvActions::SNC_DEFAULT, mFromID)) || (!RlvUtil::isNearbyAgent(mFromID)) || (RlvUIEnabler::hasOpenIM(mFromID)) || (RlvUIEnabler::hasOpenProfile(mFromID));
            if (!fRlvCanShowName)
                name_slurl = LLSLURL("agent", mFromID, "rlvanonym").getSLURLString();
// [/RLVa:KB]

            from_string = LLTrans::getString("InvOfferAnObjectNamed") + " "+ LLTrans::getString("'") + mFromName
                + LLTrans::getString("'")+" " + LLTrans::getString("InvOfferOwnedBy") + name_slurl;
            chatHistory_string = mFromName + " " + LLTrans::getString("InvOfferOwnedBy") + " " + name_slurl;
// [/SL:KB]
        }
    }
    else
    {
        from_string = chatHistory_string = mFromName;
    }

    LLUUID destination;
    bool accept = true;

    // If user accepted, accept to proper folder, if user discarded, accept to trash.
    switch(button)
    {
        case IOR_ACCEPT:
// [RLVa:KB] - Checked: 2010-09-23 (RLVa-1.2.1)
            // Only treat the offer as 'Give to #RLV' if:
            //   - the user has enabled the feature
            //   - the inventory offer came from a script (and specifies a folder)
            //   - the name starts with the prefix - mDesc format: '[OBJECTNAME]'  ( http://slurl.com/... )
            if ( (rlv_handler_t::isEnabled()) && (IM_TASK_INVENTORY_OFFERED == mIM) && (LLAssetType::AT_CATEGORY == mType) && (mDesc.find(RLV_PUTINV_PREFIX) == 1) )
            {
                if (!RlvSettings::getForbidGiveToRLV())
                {
                    const LLUUID& idRlvRoot = RlvInventory::instance().getSharedRootID();
                    if (idRlvRoot.notNull())
                        mFolderID = idRlvRoot;

                    // "accepted_in_rlv" is sent from RlvGiveToRLVTaskOffer *after* we have the folder
                    RlvGiveToRLVTaskOffer* pOfferObserver = new RlvGiveToRLVTaskOffer(mTransactionID);
                    gInventory.addObserver(pOfferObserver);
                }
                else
                {
                    std::string::size_type idxToken = mDesc.find("'  ( http://");
                    if (std::string::npos != idxToken)
                    {
                        RlvBehaviourNotifyHandler::sendNotification("accepted_in_inv inv_offer " + mDesc.substr(1, idxToken - 1));
                    }
                }
            }
// [/RLVa:KB]

            destination = mFolderID;
            //don't spam user if flooded
            if (check_offer_throttle(mFromName, true))
            {
                // <FS:Ansariel> This breaks object owner name parsing
                //log_message = "<nolink>" + chatHistory_string + "</nolink> " + LLTrans::getString("InvOfferGaveYou") + " " + getSanitizedDescription() + LLTrans::getString(".");
                log_message = chatHistory_string + " " + LLTrans::getString("InvOfferGaveYou") + " " + getSanitizedDescription() + LLTrans::getString(".");
                // </FS:Ansariel>
                LLSD args;
                args["MESSAGE"] = log_message;
                LLNotificationsUtil::add("SystemMessageTip", args);
            }
            break;
        case IOR_MUTE:
            // MUTE falls through to decline
            accept = false;
        case IOR_DECLINE:
        default:
            // close button probably (or any of the fall-throughs from above)
            destination = gInventory.findCategoryUUIDForType(LLFolderType::FT_TRASH);
// [RLVa:KB] - Checked: 2010-09-23 (RLVa-1.2.1e) | Added: RLVa-1.2.1e
            if ( (rlv_handler_t::isEnabled()) &&
                 (IM_TASK_INVENTORY_OFFERED == mIM) && (LLAssetType::AT_CATEGORY == mType) && (mDesc.find(RLV_PUTINV_PREFIX) == 1) )
            {
                std::string::size_type idxToken = mDesc.find("'  ( http://");
                if (std::string::npos != idxToken)
                    RlvBehaviourNotifyHandler::sendNotification("declined inv_offer " + mDesc.substr(1, idxToken - 1));
            }
// [/RLVa:KB]
            // <FS:Ansariel> Leave this notification in
            if (gSavedSettings.getBOOL("LogInventoryDecline"))
            {
                LLStringUtil::format_map_t log_message_args;
                log_message_args["DESC"] = mDesc;
                log_message_args["NAME"] = mFromName;
                log_message = LLTrans::getString("InvOfferDecline", log_message_args);


                LLSD args;
                args["MESSAGE"] = log_message;
                LLNotificationsUtil::add("SystemMessageTip", args);
            }
            // </FS:Ansariel>
            if (accept && LLMuteList::getInstance()->isMuted(mFromID, mFromName))
            {
                // Note: muted offers are usually declined automatically,
                // but user can mute object after receiving message
                accept = false;
            }
            break;
    }

    sendReceiveResponse(accept, destination);

    if(!mPersist)
    {
        delete this;
    }
    return false;
}

std::string LLOfferInfo::getSanitizedDescription()
{
    // currently we get description from server as: 'Object' ( Location )
    // object name shouldn't be shown as a hyperlink
    std::string description = mDesc;

    std::size_t start = mDesc.find_first_of("'");
    std::size_t end = mDesc.find_last_of("'");
    // <FS:Ansariel> FIRE-29194: <nolink> tags showing in offline inventory offer log
    //if ((start != std::string::npos) && (end != std::string::npos))
    if ((start != std::string::npos) && (end != std::string::npos) && start != end)
    // </FS:Ansariel>
    {
        description.insert(start, "<nolink>");
        description.insert(end + 8, "</nolink>");
    }
    return description;
}


void LLOfferInfo::initRespondFunctionMap()
{
    if(mRespondFunctions.empty())
    {
        mRespondFunctions["ObjectGiveItem"] = boost::bind(&LLOfferInfo::inventory_task_offer_callback, this, _1, _2);
        mRespondFunctions["OwnObjectGiveItem"] = boost::bind(&LLOfferInfo::inventory_task_offer_callback, this, _1, _2);
        mRespondFunctions["UserGiveItem"] = boost::bind(&LLOfferInfo::inventory_offer_callback, this, _1, _2);
        // <FS:Ansariel> FIRE-3832: Silent accept/decline of inventory offers
        mRespondFunctions["UserGiveItemLegacy"] = boost::bind(&LLOfferInfo::inventory_offer_callback, this, _1, _2);
    }
}

// CF-CUT(TELEPORT-CS): moved to C# (unity/Runtime/Teleport/LureOffers.cs): lure_callback() ("TeleportOffered") and
// mature_lure_callback() ("TeleportOffered_MaturityExceeded")

bool goto_url_callback(const LLSD& notification, const LLSD& response)
{
    std::string url = notification["payload"]["url"].asString();
    S32 option = LLNotificationsUtil::getSelectedOption(notification, response);
    if(1 == option)
    {
        LLWeb::loadURL(url);
    }
    return false;
}
static LLNotificationFunctorRegistration goto_url_callback_reg("GotoURL", goto_url_callback);

bool inspect_remote_object_callback(const LLSD& notification, const LLSD& response)
{
    S32 option = LLNotificationsUtil::getSelectedOption(notification, response);
    if (0 == option)
    {
        LLFloaterReg::showInstance("inspect_remote_object", notification["payload"]);
    }
    return false;
}
static LLNotificationFunctorRegistration inspect_remote_object_callback_reg("ServerObjectMessage", inspect_remote_object_callback);

class LLPostponedServerObjectNotification: public LLPostponedNotification
{
protected:
    /* virtual */
    void modifyNotificationParams()
    {
        LLSD payload = mParams.payload;
        mParams.payload = payload;
    }
};

void process_improved_im(LLMessageSystem *msg, void **user_data)
{
    LL_PROFILE_ZONE_SCOPED;

    LLUUID from_id;
    bool from_group;
    LLUUID to_id;
    U8 offline;
    U8 d = 0;
    LLUUID session_id;
    U32 timestamp;
    std::string agentName;
    std::string message;
    U32 parent_estate_id = 0;
    LLUUID region_id;
    LLVector3 position;
    U8 binary_bucket[MTUBYTES];
    S32 binary_bucket_size;

    // *TODO: Translate - need to fix the full name to first/last (maybe)
    msg->getUUIDFast(_PREHASH_AgentData, _PREHASH_AgentID, from_id);
    msg->getBOOLFast(_PREHASH_MessageBlock, _PREHASH_FromGroup, from_group);
    msg->getUUIDFast(_PREHASH_MessageBlock, _PREHASH_ToAgentID, to_id);
    msg->getU8Fast(_PREHASH_MessageBlock, _PREHASH_Offline, offline);
    msg->getU8Fast(_PREHASH_MessageBlock, _PREHASH_Dialog, d);
    msg->getUUIDFast(_PREHASH_MessageBlock, _PREHASH_ID, session_id);
    msg->getU32Fast(_PREHASH_MessageBlock, _PREHASH_Timestamp, timestamp);
    //msg->getData("MessageBlock", "Count",     &count);
    msg->getStringFast(_PREHASH_MessageBlock, _PREHASH_FromAgentName, agentName);
    msg->getStringFast(_PREHASH_MessageBlock, _PREHASH_Message, message);
    msg->getU32Fast(_PREHASH_MessageBlock, _PREHASH_ParentEstateID, parent_estate_id);
    msg->getUUIDFast(_PREHASH_MessageBlock, _PREHASH_RegionID, region_id);
    msg->getVector3Fast(_PREHASH_MessageBlock, _PREHASH_Position, position);
    msg->getBinaryDataFast(_PREHASH_MessageBlock, _PREHASH_BinaryBucket, binary_bucket, 0, 0, MTUBYTES);
    binary_bucket_size = msg->getSizeFast(_PREHASH_MessageBlock, _PREHASH_BinaryBucket);
    EInstantMessage dialog = (EInstantMessage)d;
    LLHost sender = msg->getSender();

    LLSD metadata;
    if (msg->getNumberOfBlocksFast(_PREHASH_MetaData) > 0)
    {
        S32 metadata_size = msg->getSizeFast(_PREHASH_MetaData, 0, _PREHASH_Data);
        std::string metadata_buffer;
        metadata_buffer.resize(metadata_size, 0);

        msg->getBinaryDataFast(_PREHASH_MetaData, _PREHASH_Data, &metadata_buffer[0], metadata_size, 0, metadata_size );
        std::stringstream metadata_stream(metadata_buffer);
        if (LLSDSerialize::fromBinary(metadata, metadata_stream, metadata_size) == LLSDParser::PARSE_FAILURE)
        {
            metadata.clear();
        }
    }

    // libcrystalfrost: the lure dialogs forward this very message to the C# (cf::msgapi::forward)
    cf::msgapi::LiveMessageScope live_message;
    LLIMProcessing::processNewMessage(from_id,
        from_group,
        to_id,
        offline,
        dialog,
        session_id,
        timestamp,
        agentName,
        message,
        parent_estate_id,
        region_id,
        position,
        binary_bucket,
        binary_bucket_size,
        sender,
        metadata);
}

void send_do_not_disturb_message (LLMessageSystem* msg, const LLUUID& from_id, const LLUUID& session_id)
{
    if (gAgent.isDoNotDisturb())
    {
        std::string my_name;
        LLAgentUI::buildFullname(my_name);
        // <FS> FS autoresponse feature
        // std::string response = gSavedPerAccountSettings.getString("DoNotDisturbModeResponse");
        std::string response = LLIMProcessing::getAutoresponseTextForAvatar(from_id, true, false, false, false, false, false);
        // </FS>
        pack_instant_message(
            msg,
            gAgent.getID(),
            false,
            gAgent.getSessionID(),
            from_id,
            my_name,
            response,
            IM_ONLINE,
            IM_DO_NOT_DISTURB_AUTO_RESPONSE,
            session_id);
        gAgent.sendReliableMessage();
    }
}

// <FS:PP> FIRE-1245: Option to block/reject teleport offers
void send_rejecting_tp_offers_message (LLMessageSystem* msg, const LLUUID& from_id, const LLUUID& session_id)
{
    std::string my_name;
    LLAgentUI::buildFullname(my_name);
    std::string response = gSavedPerAccountSettings.getString("FSRejectTeleportOffersResponse");
    pack_instant_message(
        msg,
        gAgent.getID(),
        false,
        gAgent.getSessionID(),
        from_id,
        my_name,
        response,
        IM_ONLINE,
        IM_DO_NOT_DISTURB_AUTO_RESPONSE,
        session_id);
    gAgent.sendReliableMessage();
}
// </FS:PP> FIRE-1245: Option to block/reject teleport offers

// <FS:PP> FIRE-15233: Automatic friendship request refusal
void send_rejecting_friendship_requests_message (LLMessageSystem* msg, const LLUUID& from_id, const LLUUID& session_id)
{
    std::string my_name;
    LLAgentUI::buildFullname(my_name);
    std::string response = gSavedPerAccountSettings.getString("FSRejectFriendshipRequestsResponse");
    pack_instant_message(
        msg,
        gAgent.getID(),
        false,
        gAgent.getSessionID(),
        from_id,
        my_name,
        response,
        IM_ONLINE,
        IM_DO_NOT_DISTURB_AUTO_RESPONSE,
        session_id);
    gAgent.sendReliableMessage();
}
// </FS:PP> FIRE-15233: Automatic friendship request refusal

bool callingcard_offer_callback(const LLSD& notification, const LLSD& response)
{
    S32 option = LLNotificationsUtil::getSelectedOption(notification, response);
    LLUUID fid;
    LLUUID from_id;
    LLMessageSystem* msg = gMessageSystem;
    switch(option)
    {
    case 0:
        // accept
        msg->newMessageFast(_PREHASH_AcceptCallingCard);
        msg->nextBlockFast(_PREHASH_AgentData);
        msg->addUUIDFast(_PREHASH_AgentID, gAgent.getID());
        msg->addUUIDFast(_PREHASH_SessionID, gAgent.getSessionID());
        msg->nextBlockFast(_PREHASH_TransactionBlock);
        msg->addUUIDFast(_PREHASH_TransactionID, notification["payload"]["transaction_id"].asUUID());
        fid = gInventory.findCategoryUUIDForType(LLFolderType::FT_CALLINGCARD);
        msg->nextBlockFast(_PREHASH_FolderData);
        msg->addUUIDFast(_PREHASH_FolderID, fid);
        msg->sendReliable(LLHost(notification["payload"]["sender"].asString()));
        break;
    case 1:
        // decline
        msg->newMessageFast(_PREHASH_DeclineCallingCard);
        msg->nextBlockFast(_PREHASH_AgentData);
        msg->addUUIDFast(_PREHASH_AgentID, gAgent.getID());
        msg->addUUIDFast(_PREHASH_SessionID, gAgent.getSessionID());
        msg->nextBlockFast(_PREHASH_TransactionBlock);
        msg->addUUIDFast(_PREHASH_TransactionID, notification["payload"]["transaction_id"].asUUID());
        msg->sendReliable(LLHost(notification["payload"]["sender"].asString()));
        send_do_not_disturb_message(msg, notification["payload"]["source_id"].asUUID());
        break;
    default:
        // close button probably, possibly timed out
        break;
    }

    return false;
}
static LLNotificationFunctorRegistration callingcard_offer_cb_reg("OfferCallingCard", callingcard_offer_callback);

void process_offer_callingcard(LLMessageSystem* msg, void**)
{
    // someone has offered to form a friendship
    LL_DEBUGS("Messaging") << "callingcard offer" << LL_ENDL;

    LLUUID source_id;
    msg->getUUIDFast(_PREHASH_AgentData, _PREHASH_AgentID, source_id);
    // NaCl - Antispam Registry
    if (NACLAntiSpamRegistry::instance().checkQueue(ANTISPAM_QUEUE_CALLING_CARD, source_id, ANTISPAM_SOURCE_AGENT))
    {
        return;
    }
    // NaCl End
    LLUUID tid;
    msg->getUUIDFast(_PREHASH_AgentBlock, _PREHASH_TransactionID, tid);

    LLSD payload;
    payload["transaction_id"] = tid;
    payload["source_id"] = source_id;
    payload["sender"] = msg->getSender().getIPandPort();

    LLViewerObject* source = gObjectList.findObject(source_id);
    LLSD args;
    std::string source_name;
    if(source && source->isAvatar())
    {
        LLNameValue* nvfirst = source->getNVPair("FirstName");
        LLNameValue* nvlast  = source->getNVPair("LastName");
        if (nvfirst && nvlast)
        {
            source_name = LLCacheName::buildFullName(
                nvfirst->getString(), nvlast->getString());
        }
    }

    if(!source_name.empty())
    {
        if (gAgent.isDoNotDisturb()
            || LLMuteList::getInstance()->isMuted(source_id, source_name, LLMute::flagTextChat))
        {
            // automatically decline offer
            LLNotifications::instance().forceResponse(LLNotification::Params("OfferCallingCard").payload(payload), 1);
        }
        else
        {
            args["NAME"] = source_name;
            LLNotificationsUtil::add("OfferCallingCard", args, payload);
        }
    }
    else
    {
        LL_WARNS("Messaging") << "Calling card offer from an unknown source." << LL_ENDL;
    }
}

void process_accept_callingcard(LLMessageSystem* msg, void**)
{
    LLNotificationsUtil::add("CallingCardAccepted");
}

void process_decline_callingcard(LLMessageSystem* msg, void**)
{
    LLNotificationsUtil::add("CallingCardDeclined");
}


// llviewermessage.cpp lines 7797-7811, verbatim: formatted_time
std::string formatted_time(const time_t& the_time)
{
    std::string dateStr = "["+LLTrans::getString("LTimeWeek")+"] ["
                        +LLTrans::getString("LTimeMonth")+"] ["
                        +LLTrans::getString("LTimeDay")+"] ["
                        +LLTrans::getString("LTimeHour")+"]:["
                        +LLTrans::getString("LTimeMin")+"]:["
                        +LLTrans::getString("LTimeSec")+"] ["
                        +LLTrans::getString("LTimeYear")+"]";

    LLSD substitution;
    substitution["datetime"] = (S32) the_time;
    LLStringUtil::format (dateStr, substitution);
    return dateStr;
}

// llviewermessage.cpp lines 7993-8259, verbatim: send_simple_im, group notices, lures, teleport requests
void send_simple_im(const LLUUID& to_id,
                    const std::string& message,
                    EInstantMessage dialog,
                    const LLUUID& id)
{
    std::string my_name;
    LLAgentUI::buildFullname(my_name);
    send_improved_im(to_id,
                     my_name,
                     message,
                     IM_ONLINE,
                     dialog,
                     id,
                     NO_TIMESTAMP,
                     (U8*)EMPTY_BINARY_BUCKET,
                     EMPTY_BINARY_BUCKET_SIZE);
}

void send_group_notice(const LLUUID& group_id,
                       const std::string& subject,
                       const std::string& message,
                       const LLInventoryItem* item)
{
    // Put this notice into an instant message form.
    // This will mean converting the item to a binary bucket,
    // and the subject/message into a single field.
    std::string my_name;
    LLAgentUI::buildFullname(my_name);

    // Combine subject + message into a single string.
    std::ostringstream subject_and_message;
    // TODO: turn all existing |'s into ||'s in subject and message.
    subject_and_message << subject << "|" << message;

    // Create an empty binary bucket.
    U8 bin_bucket[MAX_INVENTORY_BUFFER_SIZE];
    U8* bucket_to_send = bin_bucket;
    bin_bucket[0] = '\0';
    S32 bin_bucket_size = EMPTY_BINARY_BUCKET_SIZE;
    // If there is an item being sent, pack it into the binary bucket.
    if (item)
    {
        LLSD item_def;
        item_def["item_id"] = item->getUUID();
        item_def["owner_id"] = item->getPermissions().getOwner();
        std::ostringstream ostr;
        LLSDSerialize::serialize(item_def, ostr, LLSDSerialize::LLSD_XML);
        bin_bucket_size = static_cast<S32>(ostr.str().copy(
            (char*)bin_bucket, ostr.str().size()));
        bin_bucket[bin_bucket_size] = '\0';
    }
    else
    {
        bucket_to_send = (U8*) EMPTY_BINARY_BUCKET;
    }


    send_improved_im(
            group_id,
            my_name,
            subject_and_message.str(),
            IM_ONLINE,
            IM_GROUP_NOTICE,
            LLUUID::null,
            NO_TIMESTAMP,
            bucket_to_send,
            bin_bucket_size);
}

void send_lures(const LLSD& notification, const LLSD& response)
{
    std::string text = response["message"].asString();
    LLSLURL slurl;
    LLAgentUI::buildSLURL(slurl);
    text.append("\r\n").append(slurl.getSLURLString());

// [RLVa:KB] - Checked: RLVa-2.0.0
    // Filter the lure message if any of the recipients are IM-blocked
    const LLSD& sdRecipients = notification["payload"]["ids"];
    if ( (gRlvHandler.isEnabled()) &&
         (std::any_of(sdRecipients.beginArray(), sdRecipients.endArray(), [](const LLSD& id) { return !RlvActions::canStartIM(id.asUUID()) || !RlvActions::canSendIM(id.asUUID()); })) )
    {
        text = RlvStrings::getString(RlvStringKeys::Hidden::Generic);
    }
// [/RLVa:KB]

    LLMessageSystem* msg = gMessageSystem;
    msg->newMessageFast(_PREHASH_StartLure);
    msg->nextBlockFast(_PREHASH_AgentData);
    msg->addUUIDFast(_PREHASH_AgentID, gAgent.getID());
    msg->addUUIDFast(_PREHASH_SessionID, gAgent.getSessionID());
    msg->nextBlockFast(_PREHASH_Info);
    msg->addU8Fast(_PREHASH_LureType, (U8)0); // sim will fill this in.
    msg->addStringFast(_PREHASH_Message, text);
    for(LLSD::array_const_iterator it = notification["payload"]["ids"].beginArray();
        it != notification["payload"]["ids"].endArray();
        ++it)
    {
        LLUUID target_id = it->asUUID();

        msg->nextBlockFast(_PREHASH_TargetData);
        msg->addUUIDFast(_PREHASH_TargetID, target_id);

        // Record the offer.
        {
// [RLVa:KB] - Checked: RLVa-2.0.1
            bool fRlvCanShowName = (!notification["payload"].has("rlv_shownames")) ? true : !notification["payload"]["rlv_shownames"].asBoolean();
// [/RLVa:KB]
            LLAvatarName av_name;
            LLAvatarNameCache::get(target_id, &av_name);  // for im log filenames
            LLSD args;
// [RLVa:KB] - Checked: 2014-03-31 (Catznip-3.6)
            args["TO_NAME"] = LLSLURL("agent", target_id, (fRlvCanShowName) ? "completename" : "rlvanonym").getSLURLString();;
// [/RLVa:KB]
//          args["TO_NAME"] = LLSLURL("agent", target_id, "completename").getSLURLString();

            LLSD payload;

            //*TODO please rewrite all keys to the same case, lower or upper
            payload["from_id"] = target_id;
            payload["SUPPRESS_TOAST"] = true;
            LLNotificationsUtil::add("TeleportOfferSent", args, payload);

            // Add the recepient to the recent people list.
// [RLVa:KB] - Checked: RLVa-2.0.1
            if (fRlvCanShowName)
                LLRecentPeople::instance().add(target_id);
// [/RLVa:KB]
//          LLRecentPeople::instance().add(target_id);
        }
    }
    gAgent.sendReliableMessage();
}

bool handle_lure_callback(const LLSD& notification, const LLSD& response)
{
    static const unsigned OFFER_RECIPIENT_LIMIT = 250;
    if(notification["payload"]["ids"].size() > OFFER_RECIPIENT_LIMIT)
    {
        // More than OFFER_RECIPIENT_LIMIT targets will overload the message
        // producing an llerror.
        LLSD args;
        args["OFFERS"] = LLSD::Integer(notification["payload"]["ids"].size());
        args["LIMIT"] = static_cast<int>(OFFER_RECIPIENT_LIMIT);
        LLNotificationsUtil::add("TooManyTeleportOffers", args);
        return false;
    }

    S32 option = LLNotificationsUtil::getSelectedOption(notification, response);

    if(0 == option)
    {
        send_lures(notification, response);
    }

    return false;
}

void handle_lure(const LLUUID& invitee)
{
    std::vector<LLUUID> ids;
    ids.push_back(invitee);
    handle_lure(ids);
}

// Prompt for a message to the invited user.
void handle_lure(const uuid_vec_t& ids)
{
    if (ids.empty()) return;

    if (!gAgent.getRegion()) return;

    LLSD edit_args;
// [RLVa:KB] - Checked: 2010-04-07 (RLVa-1.2.0d) | Modified: RLVa-1.0.0a
    edit_args["REGION"] = (!gRlvHandler.hasBehaviour(RLV_BHVR_SHOWLOC)) ? gAgent.getRegion()->getName() : RlvStrings::getString(RlvStringKeys::Hidden::Generic);
// [/RLVa:KB]
//  edit_args["REGION"] = gAgent.getRegion()->getName();

    LLSD payload;
// [RLVa:KB] - Checked: RLVa-2.0.1
    bool fRlvShouldHideNames = false;
    for (const LLUUID& idAgent : ids)
    {
        // Only allow offering teleports if everyone is a @tplure exception or able to map this avie under @showloc=n
        if (gRlvHandler.hasBehaviour(RLV_BHVR_SHOWLOC))
        {
            const LLRelationship* pBuddyInfo = LLAvatarTracker::instance().getBuddyInfo(idAgent);
            if ( (!gRlvHandler.isException(RLV_BHVR_TPLURE, idAgent, ERlvExceptionCheck::Permissive)) &&
                 ((!pBuddyInfo) || (!pBuddyInfo->isOnline()) || (!pBuddyInfo->isRightGrantedTo(LLRelationship::GRANT_MAP_LOCATION))) )
            {
                RlvUtil::notifyBlocked(RlvStringKeys::Blocked::TeleportOffer);
                return;
            }
        }
        fRlvShouldHideNames |= !RlvActions::canShowName(RlvActions::SNC_TELEPORTOFFER, idAgent);
        payload["ids"].append(idAgent);
    }
    payload["rlv_shownames"] = fRlvShouldHideNames;
// [/RLVa:KB]
//  for (std::vector<LLUUID>::const_iterator it = ids.begin();
//      it != ids.end();
//      ++it)
//  {
//      payload["ids"].append(*it);
//  }
    if (gAgent.isGodlike())
    {
        LLNotificationsUtil::add("OfferTeleportFromGod", edit_args, payload, handle_lure_callback);
    }
    else
    {
        LLNotificationsUtil::add("OfferTeleport", edit_args, payload, handle_lure_callback);
    }
}

// CF-CUT(TELEPORT-CS): moved to C# (unity/Runtime/Teleport/LureOffers.cs): teleport_request_callback()
// ("TeleportRequest"; its send_lures is the C#'s op send_lures)

// llviewermessage.cpp lines 8953-8982, verbatim: LLOfferInfo::forceResponse
void LLOfferInfo::forceResponse(InventoryOfferResponse response)
{
    // <FS:Ansariel> Now this is a hell of piece of... forceResponse() will look for the
    //               ELEMENT index, and NOT the button index. So if we want to force a
    //               response of IOR_ACCEPT, we need to pass the correct element
    //               index of the button.
    //LLNotification::Params params("UserGiveItem");
    //params.functor.function(boost::bind(&LLOfferInfo::inventory_offer_callback, this, _1, _2));
    //LLNotifications::instance().forceResponse(params, response);
    S32 element_index;
    switch (response)
    {
        case IOR_ACCEPT:
            element_index = 1;
            break;
        case IOR_DECLINE:
            element_index = 2;
            break;
        case IOR_MUTE:
            element_index = 3;
            break;
        default:
            element_index = -1;
            break;
    }
    LLNotification::Params params("UserGiveItem");
    params.functor.function(boost::bind(&LLOfferInfo::inventory_offer_callback, this, _1, _2));
    LLNotifications::instance().forceResponse(params, element_index);
    // </FS:Ansariel>
}

// llversioninfo.cpp, verbatim (the version seam, seams/llversioninfo.h, has no .cpp)
#include <boost/regex.hpp>
#include "llregex.h"
#include "llversioninfo.h"
LLVersionInfo::FSViewerMaturity LLVersionInfo::getFSViewerMaturity() const
{
    FSViewerMaturity maturity;

    std::string channel = getChannel();

    static const boost::regex is_manual_channel("\\bManual(x64)?\\b");
    static const boost::regex is_beta_channel("\\bBeta(x64)?\\b");
    static const boost::regex is_alpha_channel("\\bAlpha(x64)?\\b");
    static const boost::regex is_release_channel("\\bRelease(x64)?\\b");
    static const boost::regex is_nightly_channel("\\bNightly(x64)?\\b");
    static const boost::regex is_streaming_channel("\\bStreaming\\b");

    if (ll_regex_search(channel, is_release_channel))
    {
        maturity = FSViewerMaturity::RELEASE_VIEWER;
    }
    else if (ll_regex_search(channel, is_beta_channel))
    {
        maturity = FSViewerMaturity::BETA_VIEWER;
    }
    else if (ll_regex_search(channel, is_alpha_channel))
    {
        maturity = FSViewerMaturity::ALPHA_VIEWER;
    }
    else if (ll_regex_search(channel, is_manual_channel))
    {
        maturity = FSViewerMaturity::MANUAL_VIEWER;
    }
    else if (ll_regex_search(channel, is_nightly_channel))
    {
        maturity = FSViewerMaturity::NIGHTLY_VIEWER;
    }
    else if (ll_regex_search(channel, is_streaming_channel))
    {
        maturity = FSViewerMaturity::STREAMING_VIEWER;
    }
    else
    {
        maturity = FSViewerMaturity::UNOFFICIAL_VIEWER;
    }
    return maturity;
}
