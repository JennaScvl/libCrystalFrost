/**
 * @file fsfloaternearbychat.cpp
 * @brief Nearby chat history scrolling panel implementation
 *
 * $LicenseInfo:firstyear=2009&license=viewerlgpl$
 * Second Life Viewer Source Code
 * Copyright (C) 2010, Linden Research, Inc.
 * Copyright (C) 2012, Zi Ree @ Second Life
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
 * http://www.firestormviewer.org
 * $/LicenseInfo$
 */

// Original file: LLFloaterNearbyChat.cpp
// libcrystalfrost: a seam (see fsfloaternearbychat.h). The bodies are Firestorm's; widget calls are replaced by the
// published lines and the renderer's tab state, marked "libcrystalfrost:"; cut widget code is marked CF-CUT(UI).

#include "llviewerprecompiledheaders.h"

#include "fsfloaternearbychat.h"

#include "chatbar_as_cmdline.h"
#include "cf_chat_model.h"
#include "fscommon.h"
#include "fsfloaterim.h"
#include "fsfloaterimcontainer.h"
#include "fsnearbychathub.h"
#include "llagent.h"            // gAgent
#include "llagentcamera.h"  // gAgentCamera
#include "llanimationstates.h"  // ANIM_AGENT_WHISPER, ANIM_AGENT_TALK, ANIM_AGENT_SHOUT
#include "llavatarnamecache.h"
#include "llcachename.h"
#include "llfloaterreg.h"
#include "llgesturemgr.h"
#include "lllogchat.h"
#include "llmultigesture.h"
#include "lltrans.h"
#include "llviewercontrol.h"
#include "llworld.h"
#include "rlvhandler.h"
// <FS:TS> FIRE-23123: Don't log newline spam even from own objects
#include "NACLantispam.h"
// </FS:TS> FIRE-23123
#include "lfsimfeaturehandler.h"
#include "llvoavatarself.h" // libcrystalfrost: upstream reaches isAgentAvatarValid through other viewer headers

S32 FSFloaterNearbyChat::sLastSpecialChatChannel = 0;

namespace
{
    // libcrystalfrost: reloadMessages() / loadHistory() send the session's content as one "history"; while they run,
    // addMessage() collects its lines here instead of publishing each
    LLSD* sCollectedLines = nullptr;
}

FSFloaterNearbyChat::FSFloaterNearbyChat()
    : mNextLineId(0),
      mSpinnerChannel(0)
{
    // CF-CUT(UI): the chat options menu registrars, postBuild()'s widgets and callbacks (the chat box, the emoji
    // panel and picker, the history and search buttons, the chat type combo, the unread messages panel), the
    // FSUseNearbyChatConsole / FSShowMutedChatHistory listeners (the renderer claims those settings), the RLVa
    // @shownames mention picker switch (the renderer's mention helper asks "mention_query")
}

FSFloaterNearbyChat::~FSFloaterNearbyChat()
{
}

static std::string appendTime()
{
    time_t utc_time = time_corrected();
    std::string timeStr{};

    if (gSavedSettings.getBOOL("Use24HourClock"))
    {
        timeStr = "[" + LLTrans::getString("TimeHour") + "]:[" + LLTrans::getString("TimeMin") + "]";
        if (gSavedSettings.getBOOL("FSSecondsinChatTimestamps"))
        {
            timeStr += ":[" + LLTrans::getString("TimeSec") + "]";
        }
    }
    else
    {
        timeStr += "[" + LLTrans::getString("TimeHour12") + "]:["
            + LLTrans::getString("TimeMin") + "]"
            + (gSavedSettings.getBOOL("FSSecondsinChatTimestamps") ? ":[" + LLTrans::getString("TimeSec") + "] [" : " [")
            + LLTrans::getString("TimeAMPM") + "]";
    }

    LLSD substitution;

    substitution["datetime"] = (S32) utc_time;
    LLStringUtil::format (timeStr, substitution);

    return timeStr;
}

void FSFloaterNearbyChat::addMessage(const LLChat& chat,bool archive,const LLSD &args)
{
    LLChat& tmp_chat = const_cast<LLChat&>(chat);
    bool use_plain_text_chat_history = gSavedSettings.getBOOL("PlainTextChatHistory");
    bool show_timestamps_nearby_chat = gSavedSettings.getBOOL("FSShowTimestampsNearbyChat");
    // [FIRE-1641 : SJ]: Option to hide timestamps in nearby chat - add Timestamp when show_timestamps_nearby_chat is true
    if (show_timestamps_nearby_chat)
    {
        if (tmp_chat.mTimeStr.empty())
        {
            tmp_chat.mTimeStr = appendTime();
        }
    }

    tmp_chat.mFromName = chat.mFromName;
    LLSD chat_args = args;
    chat_args["use_plain_text_chat_history"] = use_plain_text_chat_history;
    chat_args["show_time"] = show_timestamps_nearby_chat;
    chat_args["is_local"] = true;
    // libcrystalfrost: mChatHistoryMuted->appendMessage(chat, chat_args, input_append_params); and, when not muted,
    // mChatHistory->appendMessage(): one line for the renderer, "muted" marks the lines only the muted history
    // (FSShowMutedChatHistory) shows
    {
        LLSD line = cf::chat::lineFromChat(chat, mNextLineId++, chat_args);
        if (sCollectedLines)
        {
            sCollectedLines->append(line);
        }
        else
        {
            cf::chat::publishLine(LLUUID::null, line, chat.mText,
                                  !(chat.mSourceType == CHAT_SOURCE_OBJECT || chat.mSourceType == CHAT_SOURCE_UNKNOWN));
        }
    }

    if (archive)
    {
        mMessageArchive.push_back(chat);
        if (mMessageArchive.size() > 200)
        {
            mMessageArchive.erase(mMessageArchive.begin());
        }
    }

    if (args["do_not_log"].asBoolean() || chat.mMuted)
    {
        return;
    }

    // AO: IF tab mode active, flash our tab
    if (isChatMultiTab())
    {
        // KC: Don't flash tab on system messages
        // libcrystalfrost: the nearby tab is hosted in the conversations window (no tear-off)
        if (FSFloaterIMContainer* container = FSFloaterIMContainer::getInstance();
            !isInVisibleChain() && container && (chat.mSourceType == CHAT_SOURCE_AGENT || chat.mSourceType == CHAT_SOURCE_OBJECT))
        {
            container->startFlashingTab(cf::chat::TARGET_NEARBY, chat.mText);
        }
    }

    if (gSavedPerAccountSettings.getBOOL("LogNearbyChat"))
    {
        std::string from_name = chat.mFromName;

        if (chat.mSourceType == CHAT_SOURCE_AGENT)
        {
            // if the chat is coming from an agent, log the complete name
            LLAvatarName av_name;
            LLAvatarNameCache::get(chat.mFromID, &av_name);

            if (!av_name.isDisplayNameDefault() && (!gRlvHandler.hasBehaviour(RLV_BHVR_SHOWNAMES) || chat.mChatType == CHAT_TYPE_IM || chat.mChatType == CHAT_TYPE_IM_GROUP))
            {
                from_name = av_name.getCompleteName();
            }

            // Ansariel: Handle IMs in nearby chat
            // FS:LO FIRE-5230 - Chat Console Improvement: Replacing the "IM" in front of group chat messages with the actual group name
            if (gSavedSettings.getBOOL("FSShowIMInChatHistory"))
            {
                if (chat.mChatType == CHAT_TYPE_IM_GROUP && !chat.mFromNameGroup.empty())
                {
                    from_name = "IM: " + chat.mFromNameGroup + from_name;
                }
                else if (chat.mChatType == CHAT_TYPE_IM)
                {
                    from_name = "IM: " + from_name;
                }

                // <FS:LO> hack to prevent chat logs from containing lines like "TIMESTANMP IM:: friend is on/offline" (aka the double ":" )
                if (from_name == "IM:")
                {
                    from_name = "IM";
                }
                // </FS:LO>
            }
            // FS:LO FIRE-5230 - Chat Console Improvement: Replacing the "IM" in front of group chat messages with the actual group name
        }
        // <FS:LO> Make logging IMs to the chat history file toggleable again
        if (!(chat.mChatType == CHAT_TYPE_IM || chat.mChatType == CHAT_TYPE_IM_GROUP) ||
            (chat.mChatType == CHAT_TYPE_IM && chat.mSourceType == CHAT_SOURCE_OBJECT) ||
            gSavedSettings.getBOOL("FSLogIMInChatHistory"))
        {
            // <FS:TS> FIRE-23123: Don't log newline flood even from own objects
            static LLCachedControl<bool> useAntiSpam(gSavedSettings, "UseAntiSpam");
            if (useAntiSpam && NACLAntiSpamRegistry::instance().checkNewlineFlood(ANTISPAM_QUEUE_CHAT, chat.mFromID, chat.mText))
            {
                return;
            }
            // </FS:TS> FIRE-23123
            LLLogChat::saveHistory("chat", from_name, chat.mFromID, chat.mText);
        }
    }
}

void FSFloaterNearbyChat::onHistoryButtonClicked()
{
    if (gSavedSettings.getBOOL("FSUseBuiltInHistory"))
    {
        // libcrystalfrost: LLFloaterReg::showInstance("preview_conversation", LLSD(LLUUID::null), true); the renderer's
        // history viewer (CF-PORT-NEXT(UI): preview_conversation)
        cf::chat::requestWindow("conversation_log", LLSD().with("kind", "open").with("file", "chat"));
    }
    else
    {
        // libcrystalfrost: gViewerWindow->getWindow()->openFile(): the renderer opens the file with the system
        cf::chat::requestWindow("file", LLSD().with("kind", "open").with("path", LLLogChat::makeLogFileName("chat")));
    }
}

void FSFloaterNearbyChat::openFloater(const LLSD& key)
{
    // We override this to put nearbychat in the IM floater. -AO
    if (isChatMultiTab())
    {
        // libcrystalfrost: the renderer shows the conversations window with the nearby tab (CF-CUT(UI): tear-off)
        cf::chat::requestOpen(cf::chat::TARGET_NEARBY, false, false);
    }
}

void FSFloaterNearbyChat::removeScreenChat()
{
    // libcrystalfrost: the nearby chat toasts are the renderer's (LLChannelManager's NEARBY_CHAT_CHANNEL_UUID channel
    // removeToastsFromChannel())
    LLSD message;
    message["kind"] = "onscreen_clear";
    message["mode"] = "toast";
    cf::chat::requestWindow(cf::chat::CHANNEL, message);
}

void FSFloaterNearbyChat::setVisible(bool visible)
{
    // libcrystalfrost: the renderer reported the tab shown or hidden
    if (visible)
    {
        removeScreenChat();
    }
    // CF-CUT(UI): focusing the input editor (the renderer's), gConsole->addSession / removeSession(LLUUID::null)
    // (the renderer hides nearby console lines while the tab shows)
}

void FSFloaterNearbyChat::onFocusReceived()
{
    // CF-CUT(UI): LLFloaterChatMentionPicker::updateParticipantSource(this);
}

void FSFloaterNearbyChat::onFocusLost()
{
    // CF-CUT(UI): LLFloaterChatMentionPicker::removeParticipantSource(this);
    // libcrystalfrost: the input editor lost focus with the tab
    onChatBoxFocusLost();
}

// exported here for "clrchat" command line -Zi
void FSFloaterNearbyChat::clearChatHistory()
{
    // libcrystalfrost: mChatHistory->clear(); mChatHistoryMuted->clear();
    cf::chat::publishClear(LLUUID::null);
}

void FSFloaterNearbyChat::updateChatHistoryStyle()
{
    clearChatHistory();

    LLSD do_not_log;
    do_not_log["do_not_log"] = true;
    // libcrystalfrost: the archive goes out as one "history" (see sCollectedLines)
    LLSD lines = LLSD::emptyArray();
    sCollectedLines = &lines;
    for(std::vector<LLChat>::iterator it = mMessageArchive.begin();it!=mMessageArchive.end();++it)
    {
        // Update the messages without re-writing them to a log file.
        addMessage(*it,false, do_not_log);
    }
    sCollectedLines = nullptr;
    cf::chat::publishHistory(LLUUID::null, lines);
}

//static
void FSFloaterNearbyChat::handleChatHistoryStyleChanged(const LLSD& newvalue)
{
    if (auto nearby_chat = findInstance())  // libcrystalfrost: the seam
    {
        nearby_chat->updateChatHistoryStyle();
        // CF-CUT(UI): the input editor's font and text refresh (the renderer's)
    }
}

//static
bool FSFloaterNearbyChat::isWordsName(const std::string& name)
{
    // checking to see if it's display name plus username in parentheses
    auto open_paren = name.find(" (", 0);
    auto close_paren = name.find(')', 0);

    if (open_paren != std::string::npos &&
        close_paren == name.length() - 1)
    {
        return true;
    }
    else
    {
        //checking for a single space
        auto pos = name.find(' ', 0);
        return std::string::npos != pos && name.rfind(' ', name.length()) == pos && 0 != pos && name.length()-1 != pos;
    }
}

void FSFloaterNearbyChat::reloadMessages(bool clean_messages/* = false*/)
{
    if (clean_messages)
    {
        mMessageArchive.clear();
        // libcrystalfrost: the loaded lines go out with the archive below (one "history"), not on their own
        LLSD loaded = LLSD::emptyArray();
        sCollectedLines = &loaded;
        loadHistory();
        sCollectedLines = nullptr;
    }

    // libcrystalfrost: mChatHistory->clear(); mChatHistoryMuted->clear(); then the archive, as one "history"
    LLSD do_not_log;
    do_not_log["do_not_log"] = true;
    LLSD lines = LLSD::emptyArray();
    sCollectedLines = &lines;
    for(std::vector<LLChat>::iterator it = mMessageArchive.begin();it!=mMessageArchive.end();++it)
    {
        // Update the messages without re-writing them to a log file.
        addMessage(*it,false, do_not_log);
    }
    sCollectedLines = nullptr;
    cf::chat::publishHistory(LLUUID::null, lines);
}

void FSFloaterNearbyChat::loadHistory()
{
    LLSD do_not_log;
    do_not_log["do_not_log"] = true;

    std::list<LLSD> history;
    LLLogChat::loadChatHistory("chat", history);

    // libcrystalfrost: the loaded lines go out as one "history" (with the lines already shown, as FSChatHistory
    // appends them)
    LLSD lines = LLSD::emptyArray();
    const bool collecting = sCollectedLines != nullptr;
    if (!collecting)
    {
        sCollectedLines = &lines;
    }

    std::list<LLSD>::const_iterator it = history.begin();
    // FS:LO FIRE-5230 - Chat Console Improvement: Replacing the "IM" in front of group chat messages with the actual group name
    typedef enum e_im_type
    {
        IM_TYPE_NONE = 0,
        IM_TYPE_NORMAL,
        IM_TYPE_GROUP
    } EIMType;
    // FS:LO FIRE-5230 - Chat Console Improvement: Replacing the "IM" in front of group chat messages with the actual group name
    while (it != history.end())
    {
        EIMType im_type = IM_TYPE_NONE; // FS:LO FIRE-5230 - Chat Console Improvement: Replacing the "IM" in front of group chat messages with the actual group name
        const LLSD& msg = *it;

        std::string from = msg[LL_IM_FROM];
        std::string fromGroup = ""; // FS:LO FIRE-5230 - Chat Console Improvement: Replacing the "IM" in front of group chat messages with the actual group name
        LLUUID from_id;
        if (msg[LL_IM_FROM_ID].isDefined())
        {
            from_id = msg[LL_IM_FROM_ID].asUUID();
        }
        else
        {
            // Ansariel: Strip IM prefix so we can properly
            //           retrieve the UUID in case we got a
            //           saved IM in nearby chat history.
            std::string im_prefix = "IM: ";
            size_t im_prefix_found = from.find(im_prefix);
            if (im_prefix_found != std::string::npos)
            {
                from = from.substr(im_prefix.length());
                // FS:LO FIRE-5230 - Chat Console Improvement: Replacing the "IM" in front of group chat messages with the actual group name
                //im_type = true;
                size_t group_im_prefix_start = from.find("[");
                size_t group_im_prefix_end = from.find("] ");
                if((group_im_prefix_start != std::string::npos) && (group_im_prefix_end != std::string::npos))
                {
                    fromGroup = from.substr(group_im_prefix_start,group_im_prefix_end+2);
                    from = from.substr(fromGroup.length());
                    im_type = IM_TYPE_GROUP;
                }
                else
                {
                    im_type = IM_TYPE_NORMAL;
                }
                // FS:LO FIRE-5230 - Chat Console Improvement: Replacing the "IM" in front of group chat messages with the actual group name
            }

            // libcrystalfrost: guard (gCacheName exists from login on; a test harness may load history without one)
            std::string legacy_name = gCacheName ? gCacheName->buildLegacyName(from) : from;
            from_id = LLAvatarNameCache::getInstance()->findIdByName(legacy_name);
        }

        LLChat chat;
        chat.mFromName = from;
        chat.mFromID = from_id;
        chat.mText = msg[LL_IM_TEXT].asString();
        chat.mTimeStr = msg[LL_IM_TIME].asString();
        chat.mChatStyle = CHAT_STYLE_HISTORY;

        // FS:LO FIRE-5230 - Chat Console Improvement: Replacing the "IM" in front of group chat messages with the actual group name
        //if (im_type) chat.mChatType = CHAT_TYPE_IM;
        if (im_type == IM_TYPE_NORMAL)
        {
            chat.mChatType = CHAT_TYPE_IM;
        }
        else if(im_type == IM_TYPE_GROUP)
        {
            chat.mChatType = CHAT_TYPE_IM_GROUP;
            chat.mFromNameGroup = fromGroup;
        }
        // FS:LO FIRE-5230 - Chat Console Improvement: Replacing the "IM" in front of group chat messages with the actual group name

        chat.mSourceType = CHAT_SOURCE_AGENT;
        if (from_id.isNull() && SYSTEM_FROM == from)
        {
            chat.mSourceType = CHAT_SOURCE_SYSTEM;

        }
        else if (from_id.isNull())
        {
            chat.mSourceType = isWordsName(from) ? CHAT_SOURCE_UNKNOWN : CHAT_SOURCE_OBJECT;
        }

        addMessage(chat, true, do_not_log);

        it++;
    }

    if (!collecting)
    {
        sCollectedLines = nullptr;
        cf::chat::publishHistory(LLUUID::null, lines);
    }
}

//static
FSFloaterNearbyChat* FSFloaterNearbyChat::findInstance()
{
    // libcrystalfrost: the seam singleton (was LLFloaterReg::findTypedInstance("fs_nearby_chat"))
    return getInstance();
}

//static
FSFloaterNearbyChat* FSFloaterNearbyChat::getInstance()
{
    static FSFloaterNearbyChat sInstance;
    return &sInstance;
}

bool FSFloaterNearbyChat::isChatMultiTab()
{
    // libcrystalfrost: the renderer's conversations window is tabbed (FSChatWindow 1, see FSFloaterIM::isChatMultiTab())
    return FSFloaterIM::isChatMultiTab();
}

bool FSFloaterNearbyChat::getVisible()
{
    // libcrystalfrost: the renderer's tab state: the nearby tab is shown in an open, not minimized window
    return cf::chat::isVisible(cf::chat::TARGET_NEARBY);
}

bool FSFloaterNearbyChat::hasFocus() const
{
    return cf::chat::hasFocus(cf::chat::TARGET_NEARBY);
}

void FSFloaterNearbyChat::setFocus(bool focus)
{
    if (focus)
    {
        cf::chat::requestFocus(cf::chat::TARGET_NEARBY);
    }
}

// libcrystalfrost: FSFloaterNearbyChat::onChatBoxKeystroke() with the renderer's editor: the channel spinner
// (FSNearbyChatbar && FSShowChatChannel) and FSNearbyChat::handleChatBarKeystroke()
void FSFloaterNearbyChat::onChatBoxKeystroke(const LLSD& in)
{
    S32 channel = 0;
    if (gSavedSettings.getBOOL("FSNearbyChatbar") &&
        gSavedSettings.getBOOL("FSShowChatChannel"))
    {
        channel = in.has("channel") ? in["channel"].asInteger() : mSpinnerChannel;
        mSpinnerChannel = channel;
    }

    FSNearbyChat::handleRendererKeystroke(in, channel);
}

// static
void FSFloaterNearbyChat::onChatBoxFocusLost()
{
    // stop typing animation
    gAgent.stopTyping();
}

// libcrystalfrost: FSFloaterNearbyChat::sendChat(EChatType) with the renderer's text and channel spinner
void FSFloaterNearbyChat::sendChat(const std::string& input_text, EChatType type, S32 spinner_channel)
{
    mSpinnerChannel = spinner_channel;
    {
        LLWString text = utf8str_to_wstring(input_text);
        LLWStringUtil::trim(text);
        LLWStringUtil::replaceChar(text,182,'\n'); // Convert paragraph symbols back into newlines.
        if (!text.empty())
        {
            FSCommon::updateUsedEmojis(text);

            if(type == CHAT_TYPE_OOC)
            {
                std::string tempText = wstring_to_utf8str( text );
                tempText = gSavedSettings.getString("FSOOCPrefix") + " " + tempText + " " + gSavedSettings.getString("FSOOCPostfix");
                text = utf8str_to_wstring(tempText);
            }

            // Check if this is destined for another channel
            S32 channel = 0;
            bool is_set = false;
            FSNearbyChat::stripChannelNumber(text, &channel, &sLastSpecialChatChannel, &is_set);
            // If "/<number>" is not specified, see if a channel has been set in
            //  the spinner.
            if (!is_set &&
                gSavedSettings.getBOOL("FSNearbyChatbar") &&
                gSavedSettings.getBOOL("FSShowChatChannel"))
            {
                channel = mSpinnerChannel;  // libcrystalfrost: getChild<LLSpinCtrl>("ChatChannel")->get()
            }

            std::string utf8text = wstring_to_utf8str(text);
            // Try to trigger a gesture, if not chat to a script.
            std::string utf8_revised_text;
            if (0 == channel)
            {
                // Convert OOC and MU* style poses
                utf8text = FSCommon::applyAutoCloseOoc(utf8text);
                utf8text = FSCommon::applyMuPose(utf8text);

                // discard returned "found" boolean
                if(!LLGestureMgr::instance().triggerAndReviseString(utf8text, &utf8_revised_text))
                {
                    utf8_revised_text = utf8text;
                }
            }
            else
            {
                utf8_revised_text = utf8text;
            }

            utf8_revised_text = utf8str_trim(utf8_revised_text);

            EChatType nType;
            if (type == CHAT_TYPE_OOC)
            {
                nType = CHAT_TYPE_NORMAL;
            }
            else
            {
                nType = type;
            }

            type = FSNearbyChat::processChatTypeTriggers(nType, utf8_revised_text);

            if (!utf8_revised_text.empty() && cmd_line_chat(utf8_revised_text, type))
            {
                // Chat with animation
                sendChatFromViewer(utf8_revised_text, type, gSavedSettings.getBOOL("PlayChatAnim"));
            }
        }

        // CF-CUT(UI): mInputEditor->setText(LLStringExplicit("")); (the renderer clears its editor on send)
    }

    gAgent.stopTyping();

    // If the user wants to stop chatting on hitting return, lose focus
    // and go out of chat mode.
    const bool in_mouselook = gAgentCamera.cameraMouselook();
    const bool closeChatOnReturn = gSavedSettings.getBOOL("CloseChatOnReturn")
                         && !(!in_mouselook && gSavedSettings.getBOOL("FSCloseChatOnReturnInMouselook"))
                         && !gSavedSettings.getBOOL("FSCloseChatOnReturnOnlyBar");
    if (closeChatOnReturn && gSavedSettings.getBOOL("FSUnfocusChatHistoryOnReturn"))
    {
        stopChat();
    }
}

void FSFloaterNearbyChat::sendChatFromViewer(const std::string &utf8text, EChatType type, bool animate)
{
    LLWString wtext = utf8string_to_wstring(utf8text);
    S32 channel = 0;
    bool is_set = false;
    LLWString out_text = FSNearbyChat::stripChannelNumber(wtext, &channel, &sLastSpecialChatChannel, &is_set);
    // If "/<number>" is not specified, see if a channel has been set in the spinner.
    if (!is_set &&
        gSavedSettings.getBOOL("FSNearbyChatbar") &&
        gSavedSettings.getBOOL("FSShowChatChannel"))
    {
        channel = mSpinnerChannel;  // libcrystalfrost: getChild<LLSpinCtrl>("ChatChannel")->get()
    }

    FSNearbyChat::sendChatFromViewer(wtext, out_text, type, animate, channel);
}

// Exit "chat mode" and do the appropriate focus changes
// static
void FSFloaterNearbyChat::stopChat()
{
    FSFloaterNearbyChat* nearby_chat = getInstance();   // libcrystalfrost: the seam
    if (nearby_chat)
    {
        // libcrystalfrost: nearby_chat->mInputEditor->setFocus(false); -> the renderer unfocuses the tab's input
        LLSD message;
        message["kind"] = "unfocus";
        message["target"] = cf::chat::TARGET_NEARBY;
        cf::chat::requestWindow(cf::chat::CHANNEL, message);
        gAgent.stopTyping();
    }
}

void FSFloaterNearbyChat::handleMinimized(bool minimized)
{
    // CF-CUT(UI): gConsole->removeSession / addSession(LLUUID::null) (the renderer's console)
}

uuid_vec_t FSFloaterNearbyChat::getSessionParticipants() const
{
    if (!isAgentAvatarValid() || !LLWorld::instanceExists() || !LFSimFeatureHandler::instanceExists())
        return{};

    // Copy LL behavior and limit to avatars in say range
    uuid_vec_t avatarIds;
    LLWorld::instance().getAvatars(&avatarIds, nullptr, gAgent.getPositionGlobal(), (F32)LFSimFeatureHandler::instance().sayRange());

    return avatarIds;
}

void FSFloaterNearbyChat::reset()
{
    mMessageArchive.clear();
    mNextLineId = 0;
}
