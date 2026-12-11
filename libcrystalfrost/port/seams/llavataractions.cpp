/*
 * libcrystalfrost - LLAvatarActions for the avatar-actions seam (see llavataractions.h).
 *
 * This library is derived from the Firestorm viewer and is licensed under
 * the GNU Lesser General Public License, version 2.1.
 */
#include "llviewerprecompiledheaders.h"
#include "llavataractions.h"
#include "llviewernetwork.h"
#include "llweb.h"
#include "llvoiceclient.h"
#include "lltrans.h"

#include "cf_chat_model.h"
#include "cf_profile_model.h"     // libcrystalfrost: the profile floater's model
#include "cf_group_model.h"       // libcrystalfrost: the group picker's model (LLFloaterGroupPicker)
#include "llfloatergroupinvite.h"
#include "roles_constants.h"
#include "llagentpicksinfo.h"
#include "llavatarpropertiesprocessor.h"    // LLPickData
#include "llfloaterpay.h"
#include "llnotificationsutil.h"
#include "llparcel.h"
#include "llviewermessage.h"      // give_money
#include "llviewerparcelmgr.h"
#include "llviewerregion.h"
#include "fsfloaterim.h"
#include "fsradar.h"
#include "llagent.h"
#include "llagentui.h"
#include "llavatarnamecache.h"
#include "llcallingcard.h"
#include "llfloaterreg.h"
#include "llimview.h"
#include "llinventorymodel.h"
#include "llfolderviewmodelinventory.h"
#include "llsidepanelinventory.h"
#include "llfloatersidepanelcontainer.h"
#include "llfolderview.h"
#include "llinventorybridge.h"
#include "llinventorypanel.h"
#include "llmutelist.h"
#include "llfloaterconversationpreview.h"
#include "lllogchat.h"
#include "llnotificationsutil.h"
#include "llrecentpeople.h"
#include "llslurl.h"
#include "lluiusage.h"
#include "llviewercontrol.h"
#include "llviewermenu.h"         // libcrystalfrost: handle_zoom_to_object()
#include "llviewermessage.h"
#include "llviewerobjectlist.h"
#include "llviewerwindow.h"
#include "rlvactions.h"
#include "rlvcommon.h"
#include "rlvhandler.h"

// llfloaterconversationpreview.cpp, verbatim
const std::string LL_FCP_COMPLETE_NAME("complete_name");
const std::string LL_FCP_ACCOUNT_NAME("user_name");

// llavataractions.cpp, verbatim
bool LLAvatarActions::callbackAddFriendWithMessage(const LLSD& notification, const LLSD& response)
{
    S32 option = LLNotificationsUtil::getSelectedOption(notification, response);
    if (option == 0)
    {
        requestFriendship(notification["payload"]["id"].asUUID(),
            notification["payload"]["name"].asString(),
            response["message"].asString());
    }
    return false;
}

// llavataractions.cpp, verbatim
void LLAvatarActions::requestFriendshipDialog(const LLUUID& id, const std::string& name)
{
    if(id == gAgentID)
    {
        LLNotificationsUtil::add("AddSelfFriend");
        return;
    }

    LLSD args;
    args["NAME"] = LLSLURL("agent", id, "completename").getSLURLString();
    LLSD payload;
    payload["id"] = id;
    payload["name"] = name;

    LLNotificationsUtil::add("AddFriendWithMessage", args, payload, &callbackAddFriendWithMessage);

    // add friend to recent people list
    LLRecentPeople::instance().add(id);
}

// llavataractions.cpp, verbatim
static void on_avatar_name_friendship(const LLUUID& id, const LLAvatarName av_name)
{
    LLAvatarActions::requestFriendshipDialog(id, av_name.getCompleteName());
}

// llavataractions.cpp, verbatim
void LLAvatarActions::requestFriendshipDialog(const LLUUID& id)
{
    if(id.isNull())
    {
        return;
    }

    LLAvatarNameCache::get(id, boost::bind(&on_avatar_name_friendship, _1, _2));
}

// llavataractions.cpp, verbatim
void LLAvatarActions::removeFriendDialog(const LLUUID& id)
{
    if (id.isNull())
        return;

    uuid_vec_t ids;
    ids.push_back(id);
    removeFriendsDialog(ids);
}

// llavataractions.cpp, verbatim
void LLAvatarActions::removeFriendsDialog(const uuid_vec_t& ids)
{
    if(ids.size() == 0)
        return;

    LLSD args;
    std::string msgType;
    if(ids.size() == 1)
    {
        LLUUID agent_id = ids[0];
        LLAvatarName av_name;
        if(LLAvatarNameCache::get(agent_id, &av_name))
        {
            args["NAME"] = av_name.getCompleteName();
        }

        msgType = "RemoveFromFriends";
    }
    else
    {
        msgType = "RemoveMultipleFromFriends";
    }

    LLSD payload;
    for (uuid_vec_t::const_iterator it = ids.begin(); it != ids.end(); ++it)
    {
        payload["ids"].append(*it);
    }

    LLNotificationsUtil::add(msgType,
        args,
        payload,
        &handleRemove);
}

// llavataractions.cpp, verbatim
void LLAvatarActions::offerTeleport(const LLUUID& invitee)
{
    if (invitee.isNull())
        return;

    std::vector<LLUUID> ids;
    ids.push_back(invitee);
    offerTeleport(ids);
}

// llavataractions.cpp, verbatim
void LLAvatarActions::offerTeleport(const uuid_vec_t& ids)
{
    if (ids.size() == 0)
        return;

    // <FS:Ansariel> Fix edge case with multi-selection containing offlines
    //handle_lure(ids);
    uuid_vec_t result;
    for (uuid_vec_t::const_iterator it = ids.begin(); it != ids.end(); ++it)
    {
        if (canOfferTeleport(*it))
        {
            result.push_back(*it);
            // Maximum 250 lures
            if (result.size() == 250)
            {
                break;
            }
        }
    }
    handle_lure(result);
    // </FS:Ansariel>
}

// llavataractions.cpp, verbatim
static void on_avatar_name_cache_start_im(const LLUUID& agent_id,
                                          const LLAvatarName& av_name)
{
    std::string name = av_name.getDisplayName();
    LLUUID session_id = gIMMgr->addSession(name, IM_NOTHING_SPECIAL, agent_id);
    if (session_id != LLUUID::null)
    {
        // <FS:Ansariel> [FS communication UI]
        //LLFloaterIMContainer::getInstance()->showConversation(session_id);
        FSFloaterIM::show(session_id);
        // </FS:Ansariel> [FS communication UI]
    }
    make_ui_sound("UISndStartIM");
}

// llavataractions.cpp, verbatim
void LLAvatarActions::startIM(const LLUUID& id)
{
    if (id.isNull() || gAgent.getID() == id)
        return;

// [RLVa:KB] - Checked: 2013-05-09 (RLVa-1.4.9)
    if (!RlvActions::canStartIM(id))
    {
        make_ui_sound("UISndInvalidOp");
        RlvUtil::notifyBlocked(RlvStringKeys::Blocked::StartIm, LLSD().with("RECIPIENT", LLSLURL("agent", id, "completename").getSLURLString()));
        return;
    }
// [/RLVa:KB]

    LLAvatarNameCache::get(id, boost::bind(&on_avatar_name_cache_start_im, _1, _2));
}

// llavataractions.cpp, verbatim
static void on_avatar_name_cache_start_call(const LLUUID& agent_id,
                                            const LLAvatarName& av_name)
{
    std::string name = av_name.getDisplayName();
    LLUUID session_id = gIMMgr->addSession(name, IM_NOTHING_SPECIAL, agent_id, LLSD());
    gIMMgr->autoStartCallOnStartup(session_id);
    make_ui_sound("UISndStartIM");
}

// llavataractions.cpp, verbatim
// static
void LLAvatarActions::startCall(const LLUUID& id)
{
    if (id.isNull())
    {
        return;
    }

// [RLVa:KB] - Checked: 2013-05-09 (RLVa-1.4.9)
    if (!RlvActions::canStartIM(id))
    {
        make_ui_sound("UISndInvalidOp");
        RlvUtil::notifyBlocked(RlvStringKeys::Blocked::StartIm, LLSD().with("RECIPIENT", LLSLURL("agent", id, "completename").getSLURLString()));
        return;
    }
// [/RLVa:KB]

    LLAvatarNameCache::get(id, boost::bind(&on_avatar_name_cache_start_call, _1, _2));
}

// llavataractions.cpp, verbatim
// static
const LLUUID LLAvatarActions::startAdhocCall(const uuid_vec_t& ids, const LLUUID& floater_id)
// </FS:Ansariel>
{
    if (ids.size() == 0)
    {
        // <FS:Ansariel> [FS Communication UI]
        //return;
        return LLUUID::null;
        // </FS:Ansariel>
    }

    // convert vector into std::vector for addSession
    std::vector<LLUUID> id_array;
    id_array.reserve(ids.size());
    for (uuid_vec_t::const_iterator it = ids.begin(); it != ids.end(); ++it)
    {
// [RLVa:KB] - Checked: 2011-04-11 (RLVa-1.3.0)
        const LLUUID& idAgent = *it;
        if (!RlvActions::canStartIM(idAgent))
        {
            make_ui_sound("UISndInvalidOp");
            RlvUtil::notifyBlocked(RlvStringKeys::Blocked::StartConference);
            return LLUUID::null;
        }
        id_array.push_back(idAgent);
// [/RLVa:KB]
//      id_array.push_back(*it);
    }

    // create the new ad hoc voice session
    const std::string title = LLTrans::getString("conference-title");
    LLUUID session_id = gIMMgr->addSession(title, IM_SESSION_CONFERENCE_START, ids[0], id_array, LLSD(), floater_id);
    if (session_id == LLUUID::null)
    {
        // <FS:Ansariel> [FS Communication UI]
        //return;
        return session_id;
        // </FS:Ansariel>
    }

    gIMMgr->autoStartCallOnStartup(session_id);

    make_ui_sound("UISndStartIM");

    // <FS:Ansariel> [FS Communication UI]
    return session_id;
}

// llavataractions.cpp, verbatim
//static
bool LLAvatarActions::canCall()
{
    return LLVoiceClient::getInstance()->voiceEnabled() && LLVoiceClient::getInstance()->isVoiceWorking();
}

// llavataractions.cpp, verbatim
// static
const LLUUID LLAvatarActions::startConference(const uuid_vec_t& ids, const LLUUID& floater_id)
// </FS:Ansariel>
{
    // *HACK: Copy into dynamic array
    std::vector<LLUUID> id_array;

    id_array.reserve(ids.size());
    for (uuid_vec_t::const_iterator it = ids.begin(); it != ids.end(); ++it)
    {
// [RLVa:KB] - Checked: 2011-04-11 (RLVa-1.3.0)
        const LLUUID& idAgent = *it;
        if (!RlvActions::canStartIM(idAgent))
        {
            make_ui_sound("UISndInvalidOp");
            RlvUtil::notifyBlocked(RlvStringKeys::Blocked::StartConference);
            return LLUUID::null;
        }
        id_array.push_back(idAgent);
// [/RLVa:KB]
//      id_array.push_back(*it);
    }
    const std::string title = LLTrans::getString("conference-title");
    LLUUID  session_id = gIMMgr->addSession(title, IM_SESSION_CONFERENCE_START, ids[0], id_array, LLSD(), floater_id);

    if (session_id == LLUUID::null)
    {
        // <FS:Ansariel> [FS Communication UI]
        //return;
        return session_id;
        // </FS:Ansariel>
    }

    // <FS:Ansariel> [FS communication UI]
    //FSFloaterIMContainer::getInstance()->showConversation(session_id);
    FSFloaterIM::show(session_id);
    // </FS:Ansariel> [FS communication UI]

    make_ui_sound("UISndStartIM");

    // <FS:Ansariel> [FS Communication UI]
    return session_id;
}

// llavataractions.cpp, verbatim
// static
void LLAvatarActions::buildResidentsString(std::vector<LLAvatarName> avatar_names, std::string& residents_string, bool complete_name)
{
    llassert(avatar_names.size() > 0);

    std::sort(avatar_names.begin(), avatar_names.end());
    const std::string& separator = LLTrans::getString("words_separator");
    for (std::vector<LLAvatarName>::const_iterator it = avatar_names.begin(); ; )
    {
        // <FS:Ansariel> FIRE-7923: Always show complete name when adding people to something!
        //if(complete_name)
        //{
        //  residents_string.append((*it).getCompleteName());
        //}
        //else
        //{
        //  residents_string.append((*it).getDisplayName());
        //}
        residents_string.append((*it).getCompleteName());
        // </FS:Ansariel>

        if  (++it == avatar_names.end())
        {
            break;
        }
        residents_string.append(separator);
    }
}

// llavataractions.cpp, verbatim
// static
void LLAvatarActions::buildResidentsString(const uuid_vec_t& avatar_uuids, std::string& residents_string)
{
    std::vector<LLAvatarName> avatar_names;
    uuid_vec_t::const_iterator it = avatar_uuids.begin();
    for (; it != avatar_uuids.end(); ++it)
    {
        LLAvatarName av_name;
        if (LLAvatarNameCache::get(*it, &av_name))
        {
            avatar_names.push_back(av_name);
        }
    }

    // We should check whether the vector is not empty to pass the assertion
    // that avatar_names.size() > 0 in LLAvatarActions::buildResidentsString.
    if (!avatar_names.empty())
    {
        LLAvatarActions::buildResidentsString(avatar_names, residents_string);
    }
}

// llavataractions.cpp, verbatim but for the floater: the profile window is the renderer's
void LLAvatarActions::showProfile(const LLUUID& avatar_id)
{
    if (avatar_id.notNull())
    {
        // libcrystalfrost: LLFloaterReg::showInstance("profile", LLSD().with("id", avatar_id)); -> LLFloaterProfile's
        // model, shown by the renderer (UI model channel "profile", port/cf_profile_model.h)
        cf::profile::show(avatar_id);
    }
}

// llavataractions.cpp, verbatim but for the floater (LLFloaterProfile is port/cf_profile_model.cpp's model)
bool LLAvatarActions::myProfileVisible()
{
    // LLFloater* floaterp = getProfileFloater(gAgentID); return floaterp && floaterp->isInVisibleChain();
    return cf::profile::profileVisible(gAgentID);
}

// llavataractions.cpp, verbatim. CF-DEVIATION (in cf_profile_model.cpp): the renderer owns the profile's tab, so
// isPickTabSelected answers false; the Firestorm readers (Avatar.IsPicksTabOpen, LLAvatarTogglePicks) are the
// renderer's menu / toolbar behaviour.
bool LLAvatarActions::myPicksTabVisible()
{
    return myProfileVisible() && isPickTabSelected(gAgentID);
}

// static, llavataractions.cpp, verbatim but for the floater
void LLAvatarActions::showPicks(const LLUUID& avatar_id)
{
    if (avatar_id.notNull())
    {
        // LLFloaterProfile* profilefloater = LLFloaterReg::showInstance("profile", ...); profilefloater->showPick();
        cf::profile::showPicks(avatar_id);
    }
}

// static, llavataractions.cpp, verbatim but for the floater
void LLAvatarActions::showPick(const LLUUID& avatar_id, const LLUUID& pick_id)
{
    if (avatar_id.notNull())
    {
        cf::profile::showPick(avatar_id, pick_id);
    }
}

// static, llavataractions.cpp, verbatim but for the floater
void LLAvatarActions::createPick()
{
    // <FS:Ansariel> FIRE-7694 / BUG-932 / MAINT-1999
    if (LLAgentPicksInfo::getInstance()->isPickLimitReached())
    {
        LLNotificationsUtil::add("PickLimitReached");
        return;
    }
    // </FS:Ansariel>

    // libcrystalfrost: LLFloaterProfile* profilefloater = LLFloaterReg::showInstance("profile", gAgent's id)
    LLViewerRegion* region = gAgent.getRegion();
    if (region)
    {
        LLPickData data;
        data.pos_global = gAgent.getPositionGlobal();
        data.sim_name = region->getName();

        LLParcel* parcel = LLViewerParcelMgr::getInstance()->getAgentParcel();
        if (parcel)
        {
            data.name = parcel->getName();
            data.desc = parcel->getDesc();
            data.snapshot_id = parcel->getSnapshotID();
            data.parcel_id = parcel->getID();
        }
        else
        {
            data.name = region->getName();
        }

        cf::profile::createPick(data);  // profilefloater->createPick(data);
    }
    else
    {
        cf::profile::show(gAgent.getID());  // the floater opens even without a region (showInstance first)
    }
}

// static, llavataractions.cpp, verbatim but for the floater
bool LLAvatarActions::isPickTabSelected(const LLUUID& avatar_id)
{
    if (avatar_id.notNull())
    {
        return cf::profile::isPickTabSelected(avatar_id);
    }
    return false;
}

// static, llavataractions.cpp, verbatim but for the floater
void LLAvatarActions::showClassifieds(const LLUUID& avatar_id)
{
    if (avatar_id.notNull())
    {
        cf::profile::showClassifieds(avatar_id);
    }
}

// static, llavataractions.cpp, verbatim but for the floater
void LLAvatarActions::showClassified(const LLUUID& avatar_id, const LLUUID& classified_id, bool edit)
{
    if (avatar_id.notNull())
    {
        cf::profile::showClassified(avatar_id, classified_id, edit);
    }
}

// static, llavataractions.cpp, verbatim but for the floater
void LLAvatarActions::createClassified()
{
    cf::profile::createClassified();
}

//static, llavataractions.cpp, verbatim but for the floater
bool LLAvatarActions::profileVisible(const LLUUID& avatar_id)
{
    // LLFloater* floater = getProfileFloater(avatar_id); return floater && floater->isShown();
    return cf::profile::profileVisible(avatar_id);
}

//static, llavataractions.cpp, verbatim but for the floater
void LLAvatarActions::hideProfile(const LLUUID& avatar_id)
{
    // LLFloater* floater = getProfileFloater(avatar_id); if (floater) floater->closeFloater();
    cf::profile::hide(avatar_id);
}

// llavataractions.cpp, verbatim but for the world map floater
void LLAvatarActions::showOnMap(const LLUUID& id)
{
    LLAvatarName av_name;
    if (!LLAvatarNameCache::get(id, &av_name))
    {
        LLAvatarNameCache::get(id, boost::bind(&LLAvatarActions::showOnMap, id));
        return;
    }

    // libcrystalfrost: gFloaterWorldMap->trackAvatar(id, av_name.getDisplayName());
    // LLFloaterReg::showInstance("world_map", "center"); -> the renderer's world map (UI model channel "map").
    // The world map's model answers it (trackAvatar, then the window centred: port/cf_world_map_model.h).
    cf::chat::requestWindow("map", LLSD().with("kind", "show_avatar").with("id", id).with("name", av_name.getDisplayName()));
}

// llavataractions.cpp, verbatim
// static
void LLAvatarActions::pay(const LLUUID& id)
{
    LLNotification::Params params("DoNotDisturbModePay");
    params.functor.function(boost::bind(&LLAvatarActions::handlePay, _1, _2, id));

    if (gAgent.isDoNotDisturb())
    {
        // warn users of being in do not disturb mode during a transaction
        LLNotifications::instance().add(params);
    }
    else
    {
        LLNotifications::instance().forceResponse(params, 1);
    }
}

// llavataractions.cpp, verbatim but for the pay floater
bool LLAvatarActions::handlePay(const LLSD& notification, const LLSD& response, LLUUID avatar_id)
{
    S32 option = LLNotificationsUtil::getSelectedOption(notification, response);
    if (option == 0)
    {
        gAgent.setDoNotDisturb(false);
    }

    // libcrystalfrost: LLFloaterPay's model (port/llfloaterpay.cpp); the renderer shows it (UI model channel "pay")
    LLFloaterPayUtil::payDirectly(&give_money, avatar_id, /*is_group=*/false);
    return false;
}

// llavataractions.cpp, verbatim
bool LLAvatarActions::toggleBlock(const LLUUID& id)
{
    LLAvatarName av_name;
    LLAvatarNameCache::get(id, &av_name);

    LLMute mute(id, av_name.getUserName(), LLMute::AGENT);

    if (LLMuteList::getInstance()->isMuted(mute.mID, mute.mName))
    {
        LLMuteList::getInstance()->remove(mute);
        return false;
    }
    else
    {
        LLMuteList::getInstance()->add(mute);
        return true;
    }
}

// llavataractions.cpp, verbatim
void LLAvatarActions::teleport_request_callback(const LLSD& notification, const LLSD& response)
{
    S32 option;
    if (response.isInteger())
    {
        option = response.asInteger();
    }
    else
    {
        option = LLNotificationsUtil::getSelectedOption(notification, response);
    }

    if (0 == option)
    {
        LLMessageSystem* msg = gMessageSystem;

// [RLVa:KB] - Checked: RLVa-2.0.0
        const LLUUID idRecipient = notification["substitutions"]["uuid"];
        std::string strMessage = response["message"];

        // Filter the request message if the recipients is IM-blocked
        if ( (RlvActions::isRlvEnabled()) && ((!RlvActions::canStartIM(idRecipient)) || (!RlvActions::canSendIM(idRecipient))) )
        {
            strMessage = RlvStrings::getString(RlvStringKeys::Hidden::Generic);
        }
// [/RLVa:KB]

        msg->newMessageFast(_PREHASH_ImprovedInstantMessage);
        msg->nextBlockFast(_PREHASH_AgentData);
        msg->addUUIDFast(_PREHASH_AgentID, gAgent.getID());
        msg->addUUIDFast(_PREHASH_SessionID, gAgent.getSessionID());

        msg->nextBlockFast(_PREHASH_MessageBlock);
        msg->addBOOLFast(_PREHASH_FromGroup, false);
        msg->addUUIDFast(_PREHASH_ToAgentID, notification["substitutions"]["uuid"] );
        msg->addU8Fast(_PREHASH_Offline, IM_ONLINE);
        msg->addU8Fast(_PREHASH_Dialog, IM_TELEPORT_REQUEST);
        msg->addUUIDFast(_PREHASH_ID, LLUUID::null);
        msg->addU32Fast(_PREHASH_Timestamp, NO_TIMESTAMP); // no timestamp necessary

        std::string name;
        LLAgentUI::buildFullname(name);

        msg->addStringFast(_PREHASH_FromAgentName, name);
// [RLVa:KB] - Checked: RLVa-2.0.0
        msg->addStringFast(_PREHASH_Message, strMessage);
// [/RLVa:KB]
//      msg->addStringFast(_PREHASH_Message, response["message"]);
        msg->addU32Fast(_PREHASH_ParentEstateID, 0);
        msg->addUUIDFast(_PREHASH_RegionID, LLUUID::null);
        msg->addVector3Fast(_PREHASH_Position, gAgent.getPositionAgent());

        gMessageSystem->addBinaryDataFast(
                _PREHASH_BinaryBucket,
                EMPTY_BINARY_BUCKET,
                EMPTY_BINARY_BUCKET_SIZE);

        gAgent.sendReliableMessage();
    }
}

// llavataractions.cpp, verbatim
void LLAvatarActions::teleportRequest(const LLUUID& id)
{

    // <FS:PP> Warn if 'reject teleport offers and requests' mode is active
    if (gSavedPerAccountSettings.getBOOL("FSRejectTeleportOffersMode"))
    {
        LLNotificationsUtil::add("RejectTeleportOffersModeWarning");
        return;
    }
    // </FS:PP>

    LLSD notification;
    notification["uuid"] = id;
// [RLVa:KB] - Checked: RLVa-1.5.0
    notification["NAME"] = LLSLURL("agent", id, (RlvActions::canShowName(RlvActions::SNC_TELEPORTREQUEST, id)) ? "completename" : "rlvanonym").getSLURLString();
// [/RLVa:KB]
//  LLAvatarName av_name;
//  if (!LLAvatarNameCache::get(id, &av_name))
//  {
//      // unlikely ... they just picked this name from somewhere...
//      LLAvatarNameCache::get(id, boost::bind(&LLAvatarActions::teleportRequest, id));
//      return; // reinvoke this when the name resolves
//  }
//  notification["NAME"] = av_name.getCompleteName();

    LLSD payload;

    LLNotificationsUtil::add("TeleportRequestPrompt", notification, payload, teleport_request_callback);
}

// llavataractions.cpp, verbatim apart from the marked cut
void LLAvatarActions::viewChatHistory(const LLUUID& id)
{
    // CF-PORT-NEXT(CONVERSATION-LOG): the LLConversationLog lookup (there are no logged IM conversations yet):
    //const std::vector<LLConversation>& conversations = LLConversationLog::instance().getConversations();
    //std::vector<LLConversation>::const_iterator iter = conversations.begin();
//
    //for (; iter != conversations.end(); ++iter)
    //{
    //    if (iter->getParticipantID() == id)
    //    {
    //        // <FS:Ansariel> External chat history option
    //        //LLFloaterReg::showInstance("preview_conversation", iter->getSessionID(), true);
    //        if (gSavedSettings.getBOOL("FSUseBuiltInHistory"))
    //        {
    //            LLFloaterReg::showInstance("preview_conversation", iter->getSessionID(), true);
    //        }
    //        else
    //        {
    //            gViewerWindow->getWindow()->openFile(LLLogChat::makeLogFileName(iter->getHistoryFileName()));
    //        }
    //        // </FS:Ansariel>
    //        return;
    //    }
    //}

    if (LLLogChat::isTranscriptExist(id))
    {
        LLAvatarName avatar_name;
        LLSD extended_id(id);

        LLAvatarNameCache::get(id, &avatar_name);
        extended_id[LL_FCP_COMPLETE_NAME] = avatar_name.getCompleteName();
        // <FS:Ansariel> [Legacy IM logfile names]
        //extended_id[LL_FCP_ACCOUNT_NAME] = avatar_name.getAccountName();
        //LLFloaterReg::showInstance("preview_conversation", extended_id, true);
        if (gSavedSettings.getBOOL("UseLegacyIMLogNames"))
        {
            std::string avatar_user_name = avatar_name.getUserName();
            extended_id[LL_FCP_ACCOUNT_NAME] = avatar_user_name.substr(0, avatar_user_name.find(" Resident"));;
        }
        else
        {
            extended_id[LL_FCP_ACCOUNT_NAME] = avatar_name.getAccountName();
        }

        if (gSavedSettings.getBOOL("FSUseBuiltInHistory"))
        {
            LLFloaterReg::showInstance("preview_conversation", extended_id, true);
        }
        else
        {
            gViewerWindow->getWindow()->openFile(LLLogChat::makeLogFileName(extended_id[LL_FCP_ACCOUNT_NAME].asString()));
        }
        // </FS:Ansariel> [Legacy IM logfile names]
    }
}

// llavataractions.cpp, verbatim but for the floater: the set chooser (fs_add_contact) is the renderer's
// (UI model channel "contacts" {"kind":"add_to_set", "ids"}; it answers with "set" {"what":"add_member"})
void LLAvatarActions::addToContactSet(const LLUUID& agent_id)
{
    // libcrystalfrost: LLFloaterReg::showInstance("fs_add_contact", agent_id, true);
    LLSD ids = LLSD::emptyArray();
    ids.append(agent_id);
    cf::chat::requestWindow(cf::chat::CONTACTS_CHANNEL, LLSD().with("kind", "add_to_set").with("ids", ids));
}

// llavataractions.cpp, verbatim
void LLAvatarActions::addToContactSet(const uuid_vec_t& agent_ids)
{
    if (agent_ids.size() == 1)
    {
        LLAvatarActions::addToContactSet(agent_ids.front());
    }
    else
    {
        LLSD data;
        for (uuid_vec_t::const_iterator it = agent_ids.begin(); it != agent_ids.end(); ++it)
        {
            data.append(*it);
        }
        // libcrystalfrost: LLFloaterReg::showInstance("fs_add_contact", data, true);
        cf::chat::requestWindow(cf::chat::CONTACTS_CHANNEL, LLSD().with("kind", "add_to_set").with("ids", data));
    }
}

// llavataractions.cpp, verbatim
bool LLAvatarActions::handleRemove(const LLSD& notification, const LLSD& response)
{
    S32 option = LLNotificationsUtil::getSelectedOption(notification, response);

    const LLSD& ids = notification["payload"]["ids"];
    for (LLSD::array_const_iterator itr = ids.beginArray(); itr != ids.endArray(); ++itr)
    {
        LLUUID id = itr->asUUID();
        const LLRelationship* ip = LLAvatarTracker::instance().getBuddyInfo(id);
        if (ip)
        {
            switch (option)
            {
            case 0: // YES
                if( ip->isRightGrantedTo(LLRelationship::GRANT_MODIFY_OBJECTS))
                {
                    LLAvatarTracker::instance().empower(id, false);
                    LLAvatarTracker::instance().notifyObservers();
                }
                LLAvatarTracker::instance().terminateBuddy(id);
                LLAvatarTracker::instance().notifyObservers();
                break;

            case 1: // NO
            default:
                LL_INFOS() << "No removal performed." << LL_ENDL;
                break;
            }
        }
    }
    return false;
}

// llavataractions.cpp, verbatim
void LLAvatarActions::requestFriendship(const LLUUID& target_id, const std::string& target_name, const std::string& message)
{
    const LLUUID calling_card_folder_id = gInventory.findCategoryUUIDForType(LLFolderType::FT_CALLINGCARD);
    LLUIUsage::instance().logCommand("Agent.SendFriendRequest");

    send_improved_im(target_id,
                     target_name,
                     message,
                     IM_ONLINE,
                     IM_FRIENDSHIP_OFFERED,
                     calling_card_folder_id);

    LLSD args;
    args["TO_NAME"] = target_name;

    LLSD payload;
    payload["from_id"] = target_id;
    LLNotificationsUtil::add("FriendshipOffered", args, payload);
}

// llavataractions.cpp, verbatim
bool LLAvatarActions::isFriend(const LLUUID& id)
{
    return ( NULL != LLAvatarTracker::instance().getBuddyInfo(id) );
}

// llavataractions.cpp, verbatim
bool LLAvatarActions::canOfferTeleport(const LLUUID& id)
{
    // <FS:Ansariel> RLV support
    // Only allow offering teleports if everyone is a @tplure exception or able to map this avie under @showloc=n
    if (gRlvHandler.hasBehaviour(RLV_BHVR_SHOWLOC))
    {
        const LLRelationship* pBuddyInfo = LLAvatarTracker::instance().getBuddyInfo(id);
        if (gRlvHandler.isException(RLV_BHVR_TPLURE, id, ERlvExceptionCheck::Permissive) ||
            (pBuddyInfo && pBuddyInfo->isOnline() && pBuddyInfo->isRightGrantedTo(LLRelationship::GRANT_MAP_LOCATION)))
        {
            return true;
        }

        return false;
    }
    // </FS:Ansariel>

    // First use LLAvatarTracker::isBuddy()
    // If LLAvatarTracker::instance().isBuddyOnline function only is used
    // then for avatars that are online and not a friend it will return false.
    // But we should give an ability to offer a teleport for such avatars.
    if(LLAvatarTracker::instance().isBuddy(id))
    {
        return LLAvatarTracker::instance().isBuddyOnline(id);
    }

    return true;
}

// llavataractions.cpp, verbatim
bool LLAvatarActions::canOfferTeleport(const uuid_vec_t& ids)
{
    // We can't send more than 250 lures in a single message, so disable this
    // button when there are too many id's selected.
    // <FS:Ansariel> Fix edge case with multi-selection containing offlines
    //if(ids.size() > 250) return false;
    //
    //bool result = true;
    //for (uuid_vec_t::const_iterator it = ids.begin(); it != ids.end(); ++it)
    //{
    //  if(!canOfferTeleport(*it))
    //  {
    //      result = false;
    //      break;
    //  }
    //}
    //return result;

    if (ids.size() == 1)
    {
        return canOfferTeleport(ids.front());
    }

    S32 valid_count = 0;
    for (uuid_vec_t::const_iterator it = ids.begin(); it != ids.end(); ++it)
    {
        if (canOfferTeleport(*it))
        {
            valid_count++;
        }
    }
    return (valid_count > 0 && valid_count <= 250);
    // </FS:Ansariel>
}

// llavataractions.cpp, verbatim
bool LLAvatarActions::canRequestTeleport(const LLUUID& id)
{
    if(LLAvatarTracker::instance().isBuddy(id))
    {
        return LLAvatarTracker::instance().isBuddyOnline(id);
    }

    return true;
}

// llavataractions.cpp, verbatim
bool LLAvatarActions::canZoomIn(const LLUUID& idAgent)
{
    // <FS:Ansariel> Firestorm radar support
    //return gObjectList.findObject(idAgent);

    LLViewerObject* object = gObjectList.findObject(idAgent);
    if (object)
    {
        return true;
    }
    else
    {
        // Special case for SL since interest list changes
        auto entry = FSRadar::getInstance()->getEntry(idAgent);
#ifdef OPENSIM
        if (LLGridManager::getInstance()->isInOpenSim())
        {
            return (entry && entry->getRange() <= gSavedSettings.getF32("RenderFarClip"));
        }
        else
#endif
        {
            return (entry != nullptr);
        }
    }
    // </FS:Ansariel>
}

// llavataractions.cpp, verbatim
void LLAvatarActions::zoomIn(const LLUUID& idAgent)
{
    // <FS:Ansariel> Firestorm radar support
    //handle_zoom_to_object(idAgent);

    if (auto entry = FSRadar::getInstance()->getEntry(idAgent); entry)
    {
        handle_zoom_to_object(idAgent, entry->getGlobalPos());
    }
    else
    {
        handle_zoom_to_object(idAgent);
    }
    // </FS:Ansariel>
}

// CF-PORT-NEXT(RADAR): FSRadar::teleportToAvatar()
void LLAvatarActions::teleportTo(const LLUUID& id)
{
}

// CF-PORT-NEXT(RADAR): FSRadar::startTracking()
void LLAvatarActions::track(const LLUUID& id)
{
}

// llavataractions.cpp, verbatim (CF-PORT-NEXT(IM): there are no IM sessions to leave yet)
void LLAvatarActions::endIM(const LLUUID& id)
{
    if (id.isNull())
        return;

    LLUUID session_id = gIMMgr->computeSessionID(IM_NOTHING_SPECIAL, id);
    if (session_id != LLUUID::null)
    {
        gIMMgr->leaveSession(session_id);
    }
}

// verbatim
bool LLAvatarActions::isBlocked(const LLUUID& id)
{
    LLAvatarName av_name;
    LLAvatarNameCache::get(id, &av_name);
    return LLMuteList::getInstance()->isMuted(id, av_name.getUserName());
}

// static
bool LLAvatarActions::canBlock(const LLUUID& id)
{
    LLAvatarName av_name;
    LLAvatarNameCache::get(id, &av_name);

    std::string full_name = av_name.getUserName();
    bool is_linden = (full_name.find("Linden") != std::string::npos);
    bool is_self = id == gAgentID;
    return !is_self && !is_linden;
}

// llavataractions.cpp, verbatim but for the outfit editor's panel (CF-CUT(APPEARANCE-UI): the outfit editor is Unity's
// window over the C# port; its add-wearables folder view is not ported, so no inventory panel of it is active)
namespace action_give_inventory
{
    static LLInventoryPanel* get_active_inventory_panel()
    {
        LLInventoryPanel* active_panel = LLInventoryPanel::getActiveInventoryPanel(false);
        LLFloater* floater_appearance = LLFloaterReg::findInstance("appearance");
        if (!active_panel || (floater_appearance && floater_appearance->hasFocus()))
        {
            active_panel = NULL;    // CF-CUT(APPEARANCE-UI): get_outfit_editor_inventory_panel()
        }

        return active_panel;
    }
}

//static
std::set<LLUUID> LLAvatarActions::getInventorySelectedUUIDs(LLInventoryPanel* active_panel)
{
    std::set<LLFolderViewItem*> inventory_selected;

    if (!active_panel)
    {
        active_panel = action_give_inventory::get_active_inventory_panel();
    }
    if (active_panel)
    {
        inventory_selected= active_panel->getRootFolder()->getSelectionList();
    }

    if (inventory_selected.empty())
    {
        LLSidepanelInventory *sidepanel_inventory = LLFloaterSidePanelContainer::getPanel<LLSidepanelInventory>("inventory");
        if (sidepanel_inventory)
        {
            inventory_selected= sidepanel_inventory->getInboxSelectionList();
        }
    }

    std::set<LLUUID> inventory_selected_uuids;
    for (std::set<LLFolderViewItem*>::iterator it = inventory_selected.begin(), end_it = inventory_selected.end();
        it != end_it;
        ++it)
    {
        inventory_selected_uuids.insert(static_cast<LLFolderViewModelItemInventory*>((*it)->getViewModelItem())->getUUID());
    }
    return inventory_selected_uuids;
}

// static
bool LLAvatarActions::canShareSelectedItems(LLInventoryPanel* inv_panel /* = NULL*/)
{
    using namespace action_give_inventory;

    if (!inv_panel)
    {
        LLInventoryPanel* active_panel = get_active_inventory_panel();
        if (!active_panel) return false;
        inv_panel = active_panel;
    }

    // check selection in the panel
    LLFolderView* root_folder = inv_panel->getRootFolder();
    if (!root_folder)
    {
        return false;
    }
    const std::set<LLFolderViewItem*> inventory_selected = root_folder->getSelectionList();
    if (inventory_selected.empty()) return false; // nothing selected

    const LLUUID trash_id = gInventory.findCategoryUUIDForType(LLFolderType::FT_TRASH);
    bool can_share = true;
    std::set<LLFolderViewItem*>::const_iterator it = inventory_selected.begin();
    const std::set<LLFolderViewItem*>::const_iterator it_end = inventory_selected.end();
    for (; it != it_end; ++it)
    {
        LLUUID cat_id = static_cast<LLFolderViewModelItemInventory*>((*it)->getViewModelItem())->getUUID();
        LLViewerInventoryCategory* inv_cat = gInventory.getCategory(cat_id);
        // any category can be offered if it's not in trash.
        if (inv_cat)
        {
            if ((cat_id == trash_id) || gInventory.isObjectDescendentOf(cat_id, trash_id))
            {
                can_share = false;
                break;
            }
            continue;
        }

        // check if inventory item can be given
        LLFolderViewItem* item = *it;
        if (!item) return false;
        LLInvFVBridge* bridge = dynamic_cast<LLInvFVBridge*>(item->getViewModelItem());
        if (bridge && bridge->canShare())
        {
            continue;
        }

        // there are neither item nor category in inventory
        can_share = false;
        break;
    }

    return can_share;
}

// llavataractions.cpp, verbatim (restored with the avatar properties processor)
std::string getProfileURL(const std::string& agent_name, bool feed_only)
{
    // <FS:Ansariel> OpenSim support
    //std::string url = "[WEB_PROFILE_URL][AGENT_NAME][FEED_ONLY]";
    //LLSD subs;
    //subs["WEB_PROFILE_URL"] = LLGridManager::getInstance()->getWebProfileURL();
    //subs["AGENT_NAME"] = agent_name;
    //subs["FEED_ONLY"] = feed_only ? "/?feed_only=true" : "";
    std::string url;
    LLSD subs;

#ifdef OPENSIM
    if (LLGridManager::instance().isInOpenSim())
    {
        url = LLGridManager::getInstance()->getWebProfileURL();
        if (url.empty())
        {
            return LLStringUtil::null;
        }

        std::string match = "?name=[AGENT_NAME]";
        if (url.find(match) == std::string::npos)
        {
            url += match;
        }
    }
    else
#endif
    {
        url = "[WEB_PROFILE_URL][AGENT_NAME][FEED_ONLY]";
        subs["FEED_ONLY"] = feed_only ? "/?feed_only=true" : "";
        subs["WEB_PROFILE_URL"] = LLGridManager::getInstance()->getWebProfileURL();
    }
    // </FS:Ansariel>

    subs["AGENT_NAME"] = agent_name;
    url = LLWeb::expandURLSubstitutions(url, subs);
    LLStringUtil::toLower(url);
    return url;
}

// llavataractions.cpp, verbatim
// static
bool LLAvatarActions::isVoiceMuted(const LLUUID& id)
{
    return LLMuteList::getInstance()->isMuted(id, LLMute::flagVoiceChat);
}

// llavataractions.cpp, verbatim
// static
void LLAvatarActions::toggleMute(const LLUUID& id, U32 flags)
{
    LLAvatarName av_name;
    LLAvatarNameCache::get(id, &av_name);

    LLMuteList* mute_list = LLMuteList::getInstance();
    bool is_muted = mute_list->isMuted(id, flags);

    LLMute mute(id, av_name.getUserName(), LLMute::AGENT);
    if (!is_muted)
    {
        mute_list->add(mute, flags);
    }
    else
    {
        mute_list->remove(mute, flags);
    }
}

// llavataractions.cpp, verbatim
// static
void LLAvatarActions::toggleMuteVoice(const LLUUID& id)
{
    toggleMute(id, LLMute::flagVoiceChat);
}

// llavataractions.cpp, verbatim but for the floater
void LLAvatarActions::inviteToGroup(const LLUUID& id)
{
    // libcrystalfrost: LLFloaterReg::showTypedInstance<LLFloaterGroupPicker>("group_picker", LLSD(id)), center(),
    // setPowersMask(GP_MEMBER_INVITE), removeNoneOption(), setSelectGroupCallback(...): the renderer's group picker
    // (port/cf_group_windows.cpp)
    cf::group::showGroupPicker(id, GP_MEMBER_INVITE, true, boost::bind(callback_invite_to_group, _1, id));
}

// llavataractions.cpp, verbatim
// static
void LLAvatarActions::callback_invite_to_group(LLUUID group_id, LLUUID id)
{
    uuid_vec_t agent_ids;
    agent_ids.push_back(id);

    LLFloaterGroupInvite::showForGroup(group_id, &agent_ids);
}
