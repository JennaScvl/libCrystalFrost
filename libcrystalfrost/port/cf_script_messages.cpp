/**
 * @file cf_script_messages.cpp
 * @brief The script interaction functions from newview/llviewermessage.cpp: permission questions
 *        (process_script_question, script_question_cb), script dialogs (process_script_dialog,
 *        callback_script_dialog: llDialog, llTextBox) and llLoadURL (process_load_url, callback_load_url).
 *
 * libcrystalfrost port: bodies are copied verbatim from Firestorm's llviewermessage.cpp; removed code is marked
 * CF-CUT, gaps CF-PORT-NEXT. They are declared in seams/llviewermessage.h. The notifications they add are shown by
 * the renderer (port/cf_notify_bridge.h).
 *
 * $LicenseInfo:firstyear=2002&license=viewerlgpl$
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
#include "llviewermessage.h"

#include "fsfloaternearbychat.h"
#include "llagent.h"
#include "llagentui.h"
#include "llavatarnamecache.h"
#include "llcachename.h"
#include "llchannelmanager.h"
#include "llchat.h"
#include "llexperiencecache.h"
#include "llkeythrottle.h"
#include "lllslconstants.h"
#include "llmutelist.h"
#include "llnotifications.h"
#include "llnotificationsutil.h"
#include "llscreenchannel.h"
#include "llscriptruntimeperms.h"
#include "llslurl.h"
#include "lltrans.h"
#include "llui.h"
#include "lluistring.h"
#include "llviewercontrol.h"
#include "llviewerobjectlist.h"
#include "llviewerregion.h"
#include "llweb.h"
#include "message.h"
#include "NACLantispam.h"
#include "rlvactions.h"
#include "rlvcommon.h"
#include "rlvhandler.h"

// llviewermessage.cpp, verbatim
static const U32 LLREQUEST_PERMISSION_THROTTLE_LIMIT    = 5;     // requests
static const F32 LLREQUEST_PERMISSION_THROTTLE_INTERVAL = 10.0f; // seconds


void notify_cautioned_script_question(const LLSD& notification, const LLSD& response, S32 orig_questions, bool granted)
{
    // only continue if at least some permissions were requested
    if (orig_questions)
    {
        // check to see if the person we are asking

        // "'[OBJECTNAME]', an object owned by '[OWNERNAME]',
        // located in [REGIONNAME] at [REGIONPOS],
        // has been <granted|denied> permission to: [PERMISSIONS]."

        LLUIString notice(LLTrans::getString(granted ? "ScriptQuestionCautionChatGranted" : "ScriptQuestionCautionChatDenied"));

        // always include the object name and owner name
        notice.setArg("[OBJECTNAME]", notification["payload"]["object_name"].asString());
        notice.setArg("[OWNERNAME]", notification["payload"]["owner_name"].asString());

        // try to lookup viewerobject that corresponds to the object that
        // requested permissions (here, taskid->requesting object id)
        bool foundpos = false;
        LLViewerObject* viewobj = gObjectList.findObject(notification["payload"]["task_id"].asUUID());
        if (viewobj)
        {
            // found the viewerobject, get it's position in its region
            LLVector3 objpos(viewobj->getPosition());

            // try to lookup the name of the region the object is in
            LLViewerRegion* viewregion = viewobj->getRegion();
            if (viewregion)
            {
                // got the region, so include the region and 3d coordinates of the object
                notice.setArg("[REGIONNAME]", viewregion->getName());
                std::string formatpos = llformat("%.1f, %.1f,%.1f", objpos[VX], objpos[VY], objpos[VZ]);
                notice.setArg("[REGIONPOS]", formatpos);

                foundpos = true;
            }
        }

// [RLVa:KB] - Checked: 2010-04-23 (RLVa-1.2.0g) | Modified: RLVa-1.0.0a
        if (gRlvHandler.hasBehaviour(RLV_BHVR_SHOWLOC))
        {
            notice.setArg("[REGIONNAME]", RlvStrings::getString(RlvStringKeys::Hidden::Region));
            notice.setArg("[REGIONPOS]", RlvStrings::getString(RlvStringKeys::Hidden::Generic));
        }
        else if (!foundpos)
// [/RLVa:KB]
//      if (!foundpos)
        {
            // unable to determine location of the object
            // <FS:Ansariel> Made hardcoded strings localizable
            //notice.setArg("[REGIONNAME]", "(unknown region)");
            //notice.setArg("[REGIONPOS]", "(unknown position)");
            notice.setArg("[REGIONNAME]", LLTrans::getString("UnknownRegion"));
            notice.setArg("[REGIONPOS]", LLTrans::getString("UnknownPosition"));
            // </FS:Ansariel>
        }

        // check each permission that was requested, and list each
        // permission that has been flagged as a caution permission
        bool caution = false;
        S32 count = 0;
        std::string perms;
        for (const script_perm_t& script_perm : SCRIPT_PERMISSIONS)
        {
//          if ((orig_questions & script_perm.permbit)
//              && script_perm.caution)
// [RLVa:KB] - Checked: 2012-07-28 (RLVa-1.4.7)
            if ((orig_questions & script_perm.permbit)
                && ((script_perm.caution) || (notification["payload"]["rlv_notify"].asBoolean())) )
// [/RLVa:KB]
            {
                count++;
                caution = true;

                // add a comma before the permission description if it is not the first permission
                // added to the list or the last permission to check
                if (count > 1)
                {
                    perms.append(", ");
                }

                perms.append(LLTrans::getString(script_perm.question));
            }
        }

        notice.setArg("[PERMISSIONS]", perms);

        // log a chat message as long as at least one requested permission
        // is a caution permission
// [RLVa:KB] - Checked: 2012-07-28 (RLVa-1.4.7)
        if (caution)
        {
            // <FS:Ansariel> [FS communication UI]
            //LLFloaterIMNearbyChat* nearby_chat = LLFloaterReg::getTypedInstance<LLFloaterIMNearbyChat>("nearby_chat");
            FSFloaterNearbyChat* nearby_chat = FSFloaterNearbyChat::getInstance();
            // </FS:Ansariel> [FS communication UI]
            if(nearby_chat)
            {
                LLChat chat_msg(notice.getString());
                chat_msg.mFromName = SYSTEM_FROM;
                chat_msg.mFromID = LLUUID::null;
                chat_msg.mSourceType = CHAT_SOURCE_SYSTEM;
                nearby_chat->addMessage(chat_msg);
            }
        }
// [/RLVa:KB]
//      if (caution)
//      {
//          LLChat chat(notice.getString());
//  //      LLFloaterChat::addChat(chat, false, false);
//      }
    }
}

void script_question_mute(const LLUUID& item_id, const std::string& object_name);

void experiencePermissionBlock(LLUUID experience, LLSD result)
{
    LLSD permission;
    LLSD data;
    permission["permission"] = "Block";
    data[experience.asString()] = permission;
    data["experience"] = experience;
    LLEventPumps::instance().obtain("experience_permission").post(data);
}

bool script_question_cb(const LLSD& notification, const LLSD& response)
{
    S32 option = LLNotificationsUtil::getSelectedOption(notification, response);
    LLMessageSystem *msg = gMessageSystem;
    S32 orig = notification["payload"]["questions"].asInteger();
    S32 new_questions = orig;

    if (response["Details"])
    {
        // respawn notification...
        LLNotificationsUtil::add(notification["name"], notification["substitutions"], notification["payload"]);

        // ...with description on top
        LLNotificationsUtil::add("DebitPermissionDetails");
        return false;
    }

    LLUUID experience;
    if(notification["payload"].has("experience"))
    {
        experience = notification["payload"]["experience"].asUUID();
    }

    // check whether permissions were granted or denied
    bool allowed = true;
    // the "yes/accept" button is the first button in the template, making it button 0
    // if any other button was clicked, the permissions were denied
    if (option != 0)
    {
        new_questions = 0;
        allowed = false;
    }
    else if(experience.notNull())
    {
        LLSD permission;
        LLSD data;
        permission["permission"]="Allow";

        data[experience.asString()]=permission;
        data["experience"]=experience;
        LLEventPumps::instance().obtain("experience_permission").post(data);
    }

    LLUUID task_id = notification["payload"]["task_id"].asUUID();
    LLUUID item_id = notification["payload"]["item_id"].asUUID();

    // reply with the permissions granted or denied
    msg->newMessageFast(_PREHASH_ScriptAnswerYes);
    msg->nextBlockFast(_PREHASH_AgentData);
    msg->addUUIDFast(_PREHASH_AgentID, gAgent.getID());
    msg->addUUIDFast(_PREHASH_SessionID, gAgent.getSessionID());
    msg->nextBlockFast(_PREHASH_Data);
    msg->addUUIDFast(_PREHASH_TaskID, task_id);
    msg->addUUIDFast(_PREHASH_ItemID, item_id);
    msg->addS32Fast(_PREHASH_Questions, new_questions);
    msg->sendReliable(LLHost(notification["payload"]["sender"].asString()));

    // only log a chat message if caution prompts are enabled
//  if (gSavedSettings.getBOOL("PermissionsCautionEnabled"))
// [RLVa:KB] - Checked: 2012-07-28 (RLVa-1.4.7)
    if ( (gSavedSettings.getBOOL("PermissionsCautionEnabled")) || (notification["payload"]["rlv_notify"].asBoolean()) )
// [/RLVa:KB]
    {
        // log a chat message, if appropriate
        notify_cautioned_script_question(notification, response, orig, allowed);
    }

// [RLVa:KB] - Checked: 2012-07-28 (RLVa-1.4.7)
    if ( (allowed) && (notification["payload"].has("rlv_blocked")) )
    {
        RlvUtil::notifyBlocked(notification["payload"]["rlv_blocked"].asString(), LLSD().with("OBJECT", notification["payload"]["object_name"]));
    }
// [/RLVa:KB]

    if ( response["Mute"] ) // mute
    {
        script_question_mute(task_id,notification["payload"]["object_name"].asString());
    }
    if ( response["BlockExperience"] )
    {
        if(experience.notNull())
        {
            LLViewerRegion* region = gAgent.getRegion();
            if (!region)
                return false;

            LLExperienceCache::instance().setExperiencePermission(experience, std::string("Block"), boost::bind(&experiencePermissionBlock, experience, _1));

        }
}
    return false;
}

void script_question_mute(const LLUUID& task_id, const std::string& object_name)
{
    LLMuteList::getInstance()->add(LLMute(task_id, object_name, LLMute::OBJECT));

    // purge the message queue of any previously queued requests from the same source. DEV-4879
    class OfferMatcher : public LLNotificationsUI::LLScreenChannel::Matcher
    {
    public:
        OfferMatcher(const LLUUID& to_block) : blocked_id(to_block) {}
        bool matches(const LLNotificationPtr notification) const
        {
            if (notification->getName() == "ScriptQuestionCaution"
                || notification->getName() == "ScriptQuestion")
            {
                return (notification->getPayload()["task_id"].asUUID() == blocked_id);
            }
            return false;
        }
    private:
        const LLUUID& blocked_id;
    };

    LLNotificationsUI::LLChannelManager::getInstance()->killToastsFromChannel(
        LLNotificationsUI::NOTIFICATION_CHANNEL_UUID,
        OfferMatcher(task_id));
}

static LLNotificationFunctorRegistration script_question_cb_reg_1("ScriptQuestion", script_question_cb);
static LLNotificationFunctorRegistration script_question_cb_reg_2("ScriptQuestionCaution", script_question_cb);
static LLNotificationFunctorRegistration script_question_cb_reg_3("ScriptQuestionExperience", script_question_cb);

void process_script_experience_details(const LLSD& experience_details, LLSD args, LLSD payload)
{
    if(experience_details[LLExperienceCache::PROPERTIES].asInteger() & LLExperienceCache::PROPERTY_GRID)
    {
        args["GRID_WIDE"] = LLTrans::getString("Grid-Scope");
    }
    else
    {
        args["GRID_WIDE"] = LLTrans::getString("Land-Scope");
    }
    args["EXPERIENCE"] = LLSLURL("experience", experience_details[LLExperienceCache::EXPERIENCE_ID].asUUID(), "profile").getSLURLString();

    LLNotificationsUtil::add("ScriptQuestionExperience", args, payload);
    make_ui_sound("UISndQuestionExperience"); // <FS:PP> New Experience notification sound
}

void process_script_question(LLMessageSystem *msg, void **user_data)
{
    LL_PROFILE_ZONE_SCOPED_CATEGORY_NETWORK;
    // *TODO: Translate owner name -> [FIRST] [LAST]

    LLHost sender = msg->getSender();

    LLUUID taskid;
    LLUUID itemid;
    S32     questions;
    std::string object_name;
    std::string owner_name;
    LLUUID experienceid;

    // taskid -> object key of object requesting permissions
    msg->getUUIDFast(_PREHASH_Data, _PREHASH_TaskID, taskid );
    // itemid -> script asset key of script requesting permissions
    msg->getUUIDFast(_PREHASH_Data, _PREHASH_ItemID, itemid );
    msg->getStringFast(_PREHASH_Data, _PREHASH_ObjectName, object_name);
    msg->getStringFast(_PREHASH_Data, _PREHASH_ObjectOwner, owner_name);
    msg->getS32Fast(_PREHASH_Data, _PREHASH_Questions, questions );

    if(msg->has(_PREHASH_Experience))
    {
        msg->getUUIDFast(_PREHASH_Experience, _PREHASH_ExperienceID, experienceid);
    }

    // Special case. If the objects are owned by this agent, throttle per-object instead
    // of per-owner. It's common for residents to reset a ton of scripts that re-request
    // permissions, as with tier boxes. UUIDs can't be valid agent names and vice-versa,
    // so we'll reuse the same namespace for both throttle types.
    std::string throttle_name = owner_name;
    std::string self_name;
    LLAgentUI::buildFullname( self_name ); // does not include ' Resident'
    std::string clean_owner_name = LLCacheName::cleanFullName(owner_name); // removes ' Resident'
    if( clean_owner_name == self_name )
    {
        throttle_name = taskid.getString();
    }

    // don't display permission requests if this object is muted
    if (LLMuteList::getInstance()->isMuted(taskid)) return;

    // throttle excessive requests from any specific user's scripts
    typedef LLKeyThrottle<std::string> LLStringThrottle;
    static LLStringThrottle question_throttle( LLREQUEST_PERMISSION_THROTTLE_LIMIT, LLREQUEST_PERMISSION_THROTTLE_INTERVAL );

    // <FS:Ansariel> FIRE-7374: Moved spam/throttle check after RLVa check
    //switch (question_throttle.noteAction(throttle_name))
    //{
    //  case LLStringThrottle::THROTTLE_NEWLY_BLOCKED:
    //      LL_INFOS("Messaging") << "process_script_question throttled"
    //              << " owner_name:" << owner_name
    //              << LL_ENDL;
    //      // Fall through

    //  case LLStringThrottle::THROTTLE_BLOCKED:
    //      // Escape altogether until we recover
    //      return;

    //  case LLStringThrottle::THROTTLE_OK:
    //      break;
    //}
    // </FS:Ansariel>

    std::string script_question;
    if (questions)
    {
        bool caution = false;
        S32 count = 0;
        LLSD args;
        args["OBJECTNAME"] = object_name;
        args["NAME"] = clean_owner_name;
        S32 known_questions = 0;
        bool has_not_only_debit = questions ^ SCRIPT_PERMISSIONS[SCRIPT_PERMISSION_DEBIT].permbit;
        bool caution_enabled    = gSavedSettings.getBOOL("PermissionsCautionEnabled");
        // check the received permission flags against each permission
        std::string warning_msg;
        for (const script_perm_t& script_perm : SCRIPT_PERMISSIONS)
        {
            if (questions & script_perm.permbit)
            {
                known_questions |= script_perm.permbit;
                // check whether permission question should cause special caution dialog
                caution |= (script_perm.caution);

                // Cautions go into top part of the dialog, questions go into the footer
                if (caution_enabled && script_perm.caution)
                {
                    warning_msg += "\n" + LLTrans::getString(script_perm.question + "Caution") + "\n";
                    continue;
                }

                if (LLTrans::getString(script_perm.question).empty())
                {
                    continue;
                }

                count++;
                script_question += "\n    " + LLTrans::getString(script_perm.question);
            }
        }

        if (!warning_msg.empty())
        {
            LLStringUtil::format(warning_msg, args);
            args["WARNINGS"] = warning_msg;
        }

        args["QUESTIONS"] = script_question;

        if (known_questions != questions)
        {
            // This is in addition to the normal dialog.
            // Viewer got a request for not supported/implemented permission
            LL_WARNS("Messaging") << "Object \"" << object_name << "\" requested " << script_question
                                << " permission. Permission is unknown and can't be granted. Item id: " << itemid
                                << " taskid:" << taskid << LL_ENDL;
        }

        if (known_questions)
        {
            LLSD payload;
            payload["task_id"] = taskid;
            payload["item_id"] = itemid;
            payload["sender"] = sender.getIPandPort();
            payload["questions"] = known_questions;
            payload["object_name"] = object_name;
            payload["owner_name"] = owner_name;

// [RLVa:KB] - Checked: 2012-07-28 (RLVa-1.4.7)
            if (rlv_handler_t::isEnabled())
            {
                RlvUtil::filterScriptQuestions(questions, payload);

                if ( (questions) && (gRlvHandler.hasBehaviour(RLV_BHVR_ACCEPTPERMISSION)) )
                {
                    const LLViewerObject* pObj = gObjectList.findObject(taskid);
                    if (pObj)
                    {
                        if ( (pObj->permYouOwner()) && (!pObj->isAttachment()) )
                        {
                            questions &= ~(SCRIPT_PERMISSIONS[SCRIPT_PERMISSION_TAKE_CONTROLS].permbit |
                                SCRIPT_PERMISSIONS[SCRIPT_PERMISSION_ATTACH].permbit);
                        }
                        else
                        {
                            questions &= ~(SCRIPT_PERMISSIONS[SCRIPT_PERMISSION_TAKE_CONTROLS].permbit);
                        }
                        payload["rlv_notify"] = !pObj->permYouOwner();
                    }
                }
            }

            if ( (!caution) && (!questions) && (experienceid.isNull()) )
            {
                LLNotifications::instance().forceResponse(
                    LLNotification::Params("ScriptQuestion").substitutions(args).payload(payload), 0/*YES*/);
                return;
            }

            // <FS:Ansariel> FIRE-7374: Moved spam/throttle check after RLVa check
            // NaCl - Antispam Registry
            if (NACLAntiSpamRegistry::instance().checkQueue(ANTISPAM_QUEUE_SCRIPT_DIALOG, taskid, ANTISPAM_SOURCE_OBJECT))
            {
                return;
            }
            // NaCl End

            switch (question_throttle.noteAction(throttle_name))
            {
                case LLStringThrottle::THROTTLE_NEWLY_BLOCKED:
                    LL_INFOS("Messaging") << "process_script_question throttled"
                            << " owner_name:" << owner_name
                            << LL_ENDL;
                    // Fall through

                case LLStringThrottle::THROTTLE_BLOCKED:
                    // Escape altogether until we recover
                    return;

                case LLStringThrottle::THROTTLE_OK:
                    break;
            }
            // </FS:Ansariel>
// [/RLVa:KB]

            // check whether cautions are even enabled or not
            const char* notification = "ScriptQuestion";

            if(caution && caution_enabled)
            {
                args["FOOTERTEXT"] = (count > 0) ? LLTrans::getString("AdditionalPermissionsRequestHeader") + "\n" + script_question : "";
                notification = "ScriptQuestionCaution";
            }
            else if (experienceid.notNull())
            {
                payload["experience"]=experienceid;
                LLExperienceCache::instance().get(experienceid, boost::bind(process_script_experience_details, _1, args, payload));
                return;
            }

            LLNotificationsUtil::add(notification, args, payload);
            make_ui_sound("UISndScriptFloaterOpen"); // <FS:PP> FIRE-16958: Incoming script permission request doesn't trigger a sound
        }
    }
    // <FS:Ansariel> FIRE-7374: Moved spam/throttle check after RLVa check
    else
    {
        // Throttle permission requests from scripts requesting no permission at all!?!?

        // NaCl - Antispam Registry
        if (NACLAntiSpamRegistry::instance().checkQueue(ANTISPAM_QUEUE_SCRIPT_DIALOG, taskid, ANTISPAM_SOURCE_OBJECT))
        {
            return;
        }
        // NaCl End

        switch (question_throttle.noteAction(throttle_name))
        {
            case LLStringThrottle::THROTTLE_NEWLY_BLOCKED:
                LL_INFOS("Messaging") << "process_script_question throttled"
                        << " owner_name:" << owner_name
                        << LL_ENDL;
                // Fall through

            case LLStringThrottle::THROTTLE_BLOCKED:
                // Escape altogether until we recover
                return;

            case LLStringThrottle::THROTTLE_OK:
                break;
        }
    }
    // </FS:Ansariel>
}


//---------------------------------------------------------------------------
// Script Dialog
//---------------------------------------------------------------------------

const S32 SCRIPT_DIALOG_MAX_BUTTONS = 12;
const char* SCRIPT_DIALOG_HEADER = "Script Dialog:\n";

bool callback_script_dialog(const LLSD& notification, const LLSD& response)
{
    LLNotificationForm form(notification["form"]);

    std::string rtn_text;
    S32 button_idx;
    button_idx = LLNotification::getSelectedOption(notification, response);
    if (response[TEXTBOX_MAGIC_TOKEN].isDefined())
    {
        if (response[TEXTBOX_MAGIC_TOKEN].isString())
            rtn_text = response[TEXTBOX_MAGIC_TOKEN].asString();
        else
            rtn_text.clear(); // bool marks empty string
    }
    else
    {
        rtn_text = LLNotification::getSelectedOptionName(response);
    }

    // Button -2 = Mute
    // Button -1 = Ignore - no processing needed for this button
    // Buttons 0 and above = dialog choices

    if (-2 == button_idx)
    {
        std::string object_name = notification["payload"]["object_name"].asString();
        LLUUID object_id = notification["payload"]["object_id"].asUUID();
        LLMute mute(object_id, object_name, LLMute::OBJECT);
        if (LLMuteList::getInstance()->add(mute))
        {
            // This call opens the sidebar, displays the block list, and highlights the newly blocked
            // object in the list so the user can see that their block click has taken effect.
            // CF-PORT-NEXT(UI): LLPanelBlockedList::showPanelAndSelect(object_id);
        }
    }

// [RLVa:KB] - @sendchat and @sendchannel/sendchannelexcept
    if ( (RlvActions::isRlvEnabled()) && (0 <= button_idx) )
    {
        const S32 nChannel = notification["payload"]["chat_channel"].asInteger();

        // *TODO-RLVa: it's too late into the release cycle to block all script interactions so just take care of the nearby chat loophole for now
        bool fBlock = (0 == nChannel) ? RlvActions::hasBehaviour(RLV_BHVR_SENDCHAT) : /*!RlvActions::canSendChannel(nChannel)*/false;
        if (fBlock)
        {
            button_idx = -1;
        }
    }
// [/RLVa:KB]

    if (0 <= button_idx)
    {
        LLMessageSystem* msg = gMessageSystem;
        msg->newMessage("ScriptDialogReply");
        msg->nextBlock("AgentData");
        msg->addUUID("AgentID", gAgent.getID());
        msg->addUUID("SessionID", gAgent.getSessionID());
        msg->nextBlock("Data");
        msg->addUUID("ObjectID", notification["payload"]["object_id"].asUUID());
        msg->addS32("ChatChannel", notification["payload"]["chat_channel"].asInteger());
        msg->addS32("ButtonIndex", button_idx);
        msg->addString("ButtonLabel", rtn_text);
        msg->sendReliable(LLHost(notification["payload"]["sender"].asString()));
    }

    return false;
}
static LLNotificationFunctorRegistration callback_script_dialog_reg_1("ScriptDialog", callback_script_dialog);
static LLNotificationFunctorRegistration callback_script_dialog_reg_2("ScriptDialogGroup", callback_script_dialog);

void process_script_dialog(LLMessageSystem* msg, void**)
{
    S32 i;
    LLSD payload;

    LLUUID object_id;
    msg->getUUID("Data", "ObjectID", object_id);

    // NaCl - Antispam Registry
    if (NACLAntiSpamRegistry::instance().checkQueue(ANTISPAM_QUEUE_SCRIPT_DIALOG, object_id, ANTISPAM_SOURCE_OBJECT))
    {
        return;
    }
    // NaCl End

//  For compability with OS grids first check for presence of extended packet before fetching data.
    LLUUID owner_id;
    if (gMessageSystem->getNumberOfBlocks("OwnerData") > 0)
    {
    msg->getUUID("OwnerData", "OwnerID", owner_id);
    }

    if (LLMuteList::getInstance()->isMuted(object_id) || LLMuteList::getInstance()->isMuted(owner_id))
    {
        return;
    }

    std::string message;
    std::string first_name;
    std::string last_name;
    std::string object_name;

    S32 chat_channel;
    msg->getString("Data", "FirstName", first_name);
    msg->getString("Data", "LastName", last_name);
    msg->getString("Data", "ObjectName", object_name);
    msg->getString("Data", "Message", message);
    msg->getS32("Data", "ChatChannel", chat_channel);

        // unused for now
    LLUUID image_id;
    msg->getUUID("Data", "ImageID", image_id);

    payload["sender"] = msg->getSender().getIPandPort();
    payload["object_id"] = object_id;
    payload["chat_channel"] = chat_channel;
    payload["object_name"] = object_name;
    payload["owner_id"] = owner_id;    // <FS:Zi> Omnifilter support

    // <FS:Ansariel> FIRE-17158: Remove "block" button for script dialog of own objects
    bool own_object = false;
    std::string self_name;
    LLAgentUI::buildFullname(self_name);
    if (LLCacheName::buildFullName(first_name, last_name) == self_name)
    {
        own_object = true;
    }
    payload["own_object"] = own_object;
    // </FS:Ansariel>

    // build up custom form
    S32 button_count = msg->getNumberOfBlocks("Buttons");
    if (button_count > SCRIPT_DIALOG_MAX_BUTTONS)
    {
        LL_WARNS() << "Too many script dialog buttons - omitting some" << LL_ENDL;
        button_count = SCRIPT_DIALOG_MAX_BUTTONS;
    }

    LLNotificationForm form;
    for (i = 0; i < button_count; i++)
    {
        std::string tdesc;
        msg->getString("Buttons", "ButtonLabel", tdesc, i);
        form.addElement("button", std::string(tdesc));
    }

    LLSD args;
    args["TITLE"] = object_name;
    args["MESSAGE"] = message;
    LLNotificationPtr notification;
    if (!first_name.empty())
    {
        args["NAME"] = LLCacheName::buildFullName(first_name, last_name);
        notification = LLNotifications::instance().add(
            LLNotification::Params("ScriptDialog").substitutions(args).payload(payload).form_elements(form.asLLSD()));
    }
    else
    {
        args["GROUPNAME"] = last_name;
        notification = LLNotifications::instance().add(
            LLNotification::Params("ScriptDialogGroup").substitutions(args).payload(payload).form_elements(form.asLLSD()));
    }
}

//---------------------------------------------------------------------------


std::vector<LLSD> gLoadUrlList;

bool callback_load_url(const LLSD& notification, const LLSD& response)
{
    S32 option = LLNotificationsUtil::getSelectedOption(notification, response);

    if (0 == option)
    {
        LLWeb::loadURL(notification["payload"]["url"].asString());
    }

    return false;
}
static LLNotificationFunctorRegistration callback_load_url_reg("LoadWebPage", callback_load_url);

// We've got the name of the person or group that owns the object hurling the url.
// Display confirmation dialog.
void callback_load_url_name(const LLUUID& id, const std::string& full_name, bool is_group)
{
    std::vector<LLSD>::iterator it;
    for (it = gLoadUrlList.begin(); it != gLoadUrlList.end(); )
    {
        LLSD load_url_info = *it;
        if (load_url_info["owner_id"].asUUID() == id)
        {
            it = gLoadUrlList.erase(it);

            std::string owner_name;
            if (is_group)
            {
                owner_name = full_name + LLTrans::getString("Group");
            }
            else
            {
                owner_name = full_name;
            }

            // For legacy name-only mutes.
            if (LLMuteList::getInstance()->isMuted(LLUUID::null, owner_name))
            {
                continue;
            }
            LLSD args;
            args["URL"] = load_url_info["url"].asString();
            args["MESSAGE"] = load_url_info["message"].asString();
            args["OBJECTNAME"] = load_url_info["object_name"].asString();
            args["NAME_SLURL"] = LLSLURL(is_group ? "group" : "agent", id, "about").getSLURLString();

            LLNotificationsUtil::add("LoadWebPage", args, load_url_info);
        }
        else
        {
            ++it;
        }
    }
}

// We've got the name of the person who owns the object hurling the url.
void callback_load_url_avatar_name(const LLUUID& id, const LLAvatarName& av_name)
{
    callback_load_url_name(id, av_name.getUserName(), false);
}

void process_load_url(LLMessageSystem* msg, void**)
{
    LLUUID object_id;
    LLUUID owner_id;
    bool owner_is_group;
    char object_name[256];      /* Flawfinder: ignore */
    char message[256];      /* Flawfinder: ignore */
    char url[256];      /* Flawfinder: ignore */

    msg->getString("Data", "ObjectName", 256, object_name);
    msg->getUUID(  "Data", "ObjectID", object_id);
    msg->getUUID(  "Data", "OwnerID", owner_id);
    msg->getBOOL(  "Data", "OwnerIsGroup", owner_is_group);
    msg->getString("Data", "Message", 256, message);
    msg->getString("Data", "URL", 256, url);

    // NaCl - Antispam Registry
    if (NACLAntiSpamRegistry::instance().checkQueue(ANTISPAM_QUEUE_SCRIPT_DIALOG, object_id, ANTISPAM_SOURCE_OBJECT))
    {
        return;
    }
    // NaCl End

    LLSD payload;
    payload["object_id"] = object_id;
    payload["owner_id"] = owner_id;
    payload["owner_is_group"] = owner_is_group;
    payload["object_name"] = object_name;
    payload["message"] = message;
    payload["url"] = url;

    // URL is safety checked in load_url above

    // Check if object or owner is muted
    if (LLMuteList::getInstance()->isMuted(object_id, object_name) ||
        LLMuteList::getInstance()->isMuted(owner_id))
    {
        LL_INFOS("Messaging")<<"Ignoring load_url from muted object/owner."<<LL_ENDL;
        return;
    }

    // Add to list of pending name lookups
    gLoadUrlList.push_back(payload);

    if (owner_is_group)
    {
        gCacheName->getGroup(owner_id, boost::bind(&callback_load_url_name, _1, _2, _3));
    }
    else
    {
        LLAvatarNameCache::get(owner_id, boost::bind(&callback_load_url_avatar_name, _1, _2));
    }
}


