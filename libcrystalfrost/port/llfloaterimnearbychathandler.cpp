/**
 * @file LLFloaterIMNearbyChatHandler.cpp
 * @brief Nearby chat chat managment
 *
 * $LicenseInfo:firstyear=2009&license=viewerlgpl$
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

#include "llagent.h"
#include "llagentdata.h" // for gAgentID
#include "llfloaterimnearbychathandler.h"

#include "llfirstuse.h"
#include "llfloaterscriptdebug.h"
#include "llrecentpeople.h"

#include "llviewercontrol.h"

#include "llfloaterreg.h"//for LLFloaterReg::getTypedInstance
#include "llrootview.h"
#include "lllayoutstack.h"
#include "llscripteditorws.h"

// [RLVa:KB] - Checked: RLVa-2.0.0
#include "rlvactions.h"
#include "rlvcommon.h"
// [/RLVa:KB]

#include "fsconsoleutils.h"
#include "fsfloaternearbychat.h"
#include "cf_chat_model.h"
#include "llviewerchat.h"
#include "llviewernetwork.h"

//add LLFloaterIMNearbyChatHandler to LLNotificationsUI namespace

using namespace LLNotificationsUI;


//LLFloaterIMNearbyChatHandler
//-----------------------------------------------------------------------------------------------
std::unique_ptr<LLEventPump> LLFloaterIMNearbyChatHandler::sChatWatcher(new LLEventStream("LLChat"));

LLFloaterIMNearbyChatHandler::LLFloaterIMNearbyChatHandler()
{
    // Getting a Channel for our notifications
}

LLFloaterIMNearbyChatHandler::~LLFloaterIMNearbyChatHandler()
{
}


void LLFloaterIMNearbyChatHandler::initChannel()
{
    //LLRect snap_rect = gFloaterView->getSnapRect();
    //mChannel->init(snap_rect.mLeft, snap_rect.mLeft + 200);
}



void LLFloaterIMNearbyChatHandler::processChat(const LLChat& chat_msg,
                                      const LLSD &args)
{
    if (chat_msg.mMuted)
    // <FS:Ansariel> Optional muted chat history
        //return;
    {
        FSFloaterNearbyChat* nearby_chat = FSFloaterNearbyChat::getInstance();
        nearby_chat->addMessage(chat_msg, true, args);
        return;
    }
    // </FS:Ansariel> Optional muted chat history

    if (chat_msg.mText.empty())
        return; // don't process empty messages

    LLChat& tmp_chat = const_cast<LLChat&>(chat_msg);
// [RLVa:KB] - Checked: 2010-04-20 (RLVa-1.2.0f) | Modified: RLVa-1.2.0f
    if (RlvActions::isRlvEnabled())
    {
        // NOTE-RLVa: we can only filter the *message* here since most everything else will already be part of "args" as well
        LLChat& tmp_chat = const_cast<LLChat&>(chat_msg);
        if ( (!RlvActions::canShowLocation()) && (!tmp_chat.mRlvLocFiltered) && (CHAT_SOURCE_AGENT != tmp_chat.mSourceType) )
        {
            RlvUtil::filterLocation(tmp_chat.mText);
            tmp_chat.mRlvLocFiltered = true;
        }
        if ( (!RlvActions::canShowName(RlvActions::SNC_DEFAULT)) && (!tmp_chat.mRlvNamesFiltered) && (CHAT_SOURCE_AGENT != tmp_chat.mSourceType) && (!args.has("ONLINE_STATUS") || !args["ONLINE_STATUS"].asBoolean()) )
        {
            RlvUtil::filterNames(tmp_chat.mText);
            tmp_chat.mRlvNamesFiltered = true;
        }
        RlvUtil::filterMentions(tmp_chat.mText);
    }
// [/RLVa:KB]

    // <FS:Ansariel> [FS communication UI]
    //LLFloaterReg::getInstance("im_container");
    //LLFloaterIMNearbyChat* nearby_chat = LLFloaterReg::getTypedInstance<LLFloaterIMNearbyChat>("nearby_chat");
    FSFloaterNearbyChat* nearby_chat = FSFloaterNearbyChat::getInstance();
    // </FS:Ansariel> [FS communication UI]

    // Build notification data
    LLSD chat;
    chat["message"] = chat_msg.mText;
    chat["from"] = chat_msg.mFromName;
    chat["from_id"] = chat_msg.mFromID;
    chat["time"] = chat_msg.mTime;
    chat["source"] = (S32)chat_msg.mSourceType;
    chat["chat_type"] = (S32)chat_msg.mChatType;
    chat["chat_style"] = (S32)chat_msg.mChatStyle;
    // Pass sender info so that it can be rendered properly (STORM-1021).
//  chat["sender_slurl"] = LLViewerChat::getSenderSLURL(chat_msg, args);
// [RLVa:KB] - Checked: 2011-12-13 (RLVa-1.4.6) | Added: RLVa-1.4.6
    if ((CHAT_SOURCE_AGENT != chat_msg.mSourceType) || (!chat_msg.mRlvNamesFiltered))
        chat["sender_slurl"] = LLViewerChat::getSenderSLURL(chat_msg, args);
// [/RLVa:KB]

    if (chat_msg.mChatType == CHAT_TYPE_DIRECT &&
        chat_msg.mText.length() > 0 &&
        chat_msg.mText[0] == '@')
    {
        // Send event on to LLEventStream and exit
        sChatWatcher->post(chat);
        return;
    }

    // <FS:Ansariel> Add notification callback for new chat
    mNewChatSignal(chat);

    if (LLScriptEditorWSServer::isEnabled() &&
        gSavedSettings.getBOOL("ExternalWebsocketForwardDebug") &&
        (chat_msg.mChatType == CHAT_TYPE_DEBUG_MSG ||
         chat_msg.mChatType == CHAT_TYPE_OWNER))
    {
        LLScriptEditorWSServer::ptr_t server =
            LLScriptEditorWSServer::getServer();
        if (server)
        {
            const auto channel =
                chat_msg.mChatType == CHAT_TYPE_OWNER
                    ? LLPublishedObjectMgr::RuntimeEventAggregator::Channel::OWNER_SAY
                    : LLPublishedObjectMgr::RuntimeEventAggregator::Channel::DEBUG;
            server->forwardChatToIDE(chat_msg, channel);
        }
    }

    // don't show toast and add message to chat history on receive debug message
    // with disabled setting showing script errors or enabled setting to show script
    // errors in separate window.
    // <FS:Kadah> [FSllOwnerSayToScriptDebugWindow]
    // if (chat_msg.mChatType == CHAT_TYPE_DEBUG_MSG)
    static LLCachedControl<bool> FSllOwnerSayToScriptDebugWindow(gSavedPerAccountSettings, "FSllOwnerSayToScriptDebugWindow");
    if (chat_msg.mChatType == CHAT_TYPE_DEBUG_MSG || (chat_msg.mChatType == CHAT_TYPE_OWNER && FSllOwnerSayToScriptDebugWindow))
    {
        if (LLFloater::isQuitRequested())
            return;

        // <FS:Kadah> [FSllOwnerSayToScriptDebugWindow] Show llOwnerSays in the script debug window instead of local chat
        // if (!gSavedSettings.getBOOL("ShowScriptErrors"))
        if (!gSavedSettings.getBOOL("ShowScriptErrors") && chat_msg.mChatType == CHAT_TYPE_DEBUG_MSG)
            return;

        // don't process debug messages from not owned objects, see EXT-7762
        // <FS:Ansariel> FIRE-15014: [OpenSim] osMessageObject(target, message) fails silently
        //if (gAgentID != chat_msg.mOwnerID)
#ifdef OPENSIM
        if (LLGridManager::getInstance()->isInSecondLife() && gAgentID != chat_msg.mOwnerID)
#else
        if (gAgentID != chat_msg.mOwnerID)
#endif
        // </FS:Ansariel>
        {
            return;
        }

        // <FS:Ansariel> Script debug icon
        //if (gSavedSettings.getS32("ShowScriptErrorsLocation") == 1)// show error in window //("ScriptErrorsAsChat"))
        {
            // <FS:Kadah> [FSllOwnerSayToScriptDebugWindow]
            //LLUIColor txt_color;
            //F32 alpha = 1.f;
            //LLViewerChat::getChatColor(chat_msg, txt_color, alpha);

            // LLFloaterScriptDebug::addScriptLine(chat_msg.mText,
                                                // chat_msg.mFromName,
                                                // txt_color % alpha,
                                                // chat_msg.mFromID);
            LLFloaterScriptDebug::addScriptLine(chat_msg);
            // <FS:Ansariel> Script debug icon
            //return;
            // <FS:Kadah> [FSllOwnerSayToScriptDebugWindow]
            // if (gSavedSettings.getS32("ShowScriptErrorsLocation") == 1)
            if (gSavedSettings.getS32("ShowScriptErrorsLocation") == 1 || chat_msg.mChatType == CHAT_TYPE_OWNER)
            {
                return;
            }
            // </FS:Ansariel> Script debug icon

        }
    }
    // <FS:Beq> Hide Primfeed OAuth message from chat to prevent accidental leak of secret.
    const std::string primfeed_oauth = "#PRIMFEED_OAUTH: ";
    if( chat_msg.mText.compare(0, primfeed_oauth.length(), primfeed_oauth) == 0 && chat_msg.mChatType == CHAT_TYPE_IM && chat_msg.mSourceType == CHAT_SOURCE_OBJECT )
    {
        // Don't show the message in chat.
        return;
    }
    // </FS:Beq>
    nearby_chat->addMessage(chat_msg, true, args);

    if (chat_msg.mSourceType == CHAT_SOURCE_AGENT
        && chat_msg.mFromID.notNull()
        && chat_msg.mFromID != gAgentID)
    {
        LLFirstUse::otherAvatarChatFirst();

        // Add sender to the recent people list.
// [RLVa:KB] - Checked: RLVa-2.0.0
        if ( (!RlvActions::isRlvEnabled()) || (RlvActions::canShowName(RlvActions::SNC_DEFAULT, chat_msg.mFromID)) )
            LLRecentPeople::instance().add(chat_msg.mFromID);
// [/RLVa:KB]
//      LLRecentPeople::instance().add(chat_msg.mFromID);
    }

    // Send event on to LLEventStream
    sChatWatcher->post(chat);

    // <FS:Ansariel> [FS communication UI]
    //LLFloaterIMContainer* im_box = LLFloaterReg::getTypedInstance<LLFloaterIMContainer>("im_container");
    // </FS:Ansariel> [FS communication UI]

    // <FS:Ansariel> Nearby chat in console
    if (FSConsoleUtils::ProcessChatMessage(chat_msg, args))
    {
        return;
    }
    // </FS:Ansariel>

    // <FS:darl> [FIRE-35039 > FIRE-35294] Add flag to show/hide the on-screen console
    static LLUICachedControl<bool> showOnscreenConsole("FSShowOnscreenConsole");
    if (!showOnscreenConsole)
    {
        return;
    }
    // </FS:darl> [FIRE-35039 > FIRE-35294]

    static LLCachedControl<bool> useChatBubbles(gSavedSettings, "UseChatBubbles");
    static LLCachedControl<bool> fsBubblesHideConsoleAndToasts(gSavedSettings, "FSBubblesHideConsoleAndToasts");
    // <FS:Ansariel> [FS communication UI]
    //if((  ( chat_msg.mSourceType == CHAT_SOURCE_AGENT
    //      && useChatBubbles )
    if(  ( chat_msg.mSourceType == CHAT_SOURCE_AGENT
            && useChatBubbles && fsBubblesHideConsoleAndToasts )
    // </FS:Ansariel> [FS communication UI]
        || gAgent.isDoNotDisturb() )
    // <FS:Ansariel> [FS communication UI]
    //  && nearby_chat->isMessagePaneExpanded())
    // </FS:Ansariel> [FS communication UI]
        // to prevent toasts in Do Not Disturb mode
        return;//no need in toast if chat is visible or if bubble chat is enabled

    {
        // Handle IRC styled messages.
        std::string toast_msg;
        if (tmp_chat.mChatStyle == CHAT_STYLE_IRC)
        {
            if (!tmp_chat.mFromName.empty())
            {
                toast_msg += tmp_chat.mFromName;
            }
            toast_msg += tmp_chat.mText.substr(3);
        }
        else
        {
            toast_msg = tmp_chat.mText;
        }

        if (nearby_chat->getVisible())
        {
            return;
        }

        if (gSavedSettings.getS32("NearbyToastLifeTime") > 0 || gSavedSettings.getS32("NearbyToastFadingTime")) // Ansa: only create toast if it should be visible at all
        {
            // Add a nearby chat toast.
            LLSD line = cf::chat::lineFromChat(chat_msg, 0, args);
            line["toast_text"] = toast_msg;
// [RLVa:KB] - Checked: RLVa-1.2.0
            if (RlvActions::isRlvEnabled())
                line["show_icon_tooltip"] = !chat_msg.mRlvNamesFiltered;
// [/RLVa:KB]
            line["font_size"] = (S32)LLViewerChat::getChatFontSize();
            if (chat.has("sender_slurl"))
            {
                line["sender_slurl"] = chat["sender_slurl"];
            }
            cf::chat::onscreen("toast", LLUUID::null, line);
        }
    }





//        else

//            return;

//        //else

//// [RLVa:KB] - Checked: RLVa-1.2.0
//// [/RLVa:KB]


}


//-----------------------------------------------------------------------------------------------
// LLFloaterIMNearbyChatToast
//-----------------------------------------------------------------------------------------------


// EOF
