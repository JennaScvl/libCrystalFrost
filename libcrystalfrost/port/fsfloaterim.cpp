/**
 * @file fsfloaterim.cpp
 * @brief FSFloaterIM class definition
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
 * http://www.firestormviewer.org
 * $/LicenseInfo$
 */

// Original file: llimfloater.cpp
// libcrystalfrost: a seam (see fsfloaterim.h). The bodies are Firestorm's; widget calls are replaced by the seam's
// state (published to the renderer, port/cf_chat_model.h) and marked "libcrystalfrost:"; cut widget code is marked
// CF-CUT(UI).

#include "llviewerprecompiledheaders.h"

#include "fsfloaterim.h"

#include "cf_chat_model.h"
#include "cf_ui_model.h"
#include "fscommon.h"
#include "fsdata.h"
#include "fsfloaterimcontainer.h" // to replace separate IM Floaters with multifloater container
#include "fsfloaternearbychat.h"
#include "fsnearbychathub.h"    // <FS:Zi> FIRE-24133 - Redirect chat channel messages
#include "llagent.h"
#include "llappviewer.h"
#include "llavataractions.h"
#include "llavatarnamecache.h"
#include "llchannelmanager.h"
#include "llchiclet.h"
#include "llchicletbar.h"
#include "llcorehttputil.h"
#include "llfloateravatarpicker.h"
#include "llfloaterreg.h"
#include "llgroupactions.h"
#include "llimview.h"
#include "llinventoryfunctions.h"
#include "lltooldraganddrop.h"   // libcrystalfrost: the drops (handleDragAndDrop)
#include "llinventorymodel.h"
#include "lllogchat.h"
#include "llnotifications.h"
#include "llnotificationsutil.h"
#include "llnotificationtemplate.h"     // <FS:Zi> Viewer version popup
#include "llscreenchannel.h"
#include "llsdutil.h"
#include "llspeakers.h"
#include "lltrans.h"
#include "llversioninfo.h"
#include "llviewercontrol.h"
#include "llviewerchat.h"
#include "llviewerregion.h"
#include "llviewerwindow.h"
#include "llvoicechannel.h"
#include "llvoiceclient.h"
#include "rlvactions.h"
#include "rlvhandler.h"

#include <boost/regex.hpp>  // <FS:Zi> FIRE-24133 - Redirect chat channel messages

constexpr F32 ME_TYPING_TIMEOUT = 4.0f;
constexpr F32 OTHER_TYPING_TIMEOUT = 9.0f;
constexpr F32 NAME_REFRESH_TIMEOUT = 300.0f;
constexpr F32 PARTICIPANTS_INTERVAL = 1.0f;     // libcrystalfrost: "participants" at most once a second

floater_showed_signal_t FSFloaterIM::sIMFloaterShowedSignal;
FSFloaterIM::instance_map_t FSFloaterIM::sInstances;
std::vector<FSFloaterIM*> FSFloaterIM::sDestroyed;

FSFloaterIMTimer::FSFloaterIMTimer(FSFloaterIMTimer::callback_t callback) :
    LLEventTimer(0.1f),
    mCallback(callback)
{ }

bool FSFloaterIMTimer::tick()
{
    if (mCallback)
    {
        mCallback();
    }

    return false;
}


FSFloaterIM::FSFloaterIM(const LLUUID& session_id)
  : mSessionID(session_id),
    mLastMessageIndex(-1),
    mPendingMessages(0),
    mDialog(IM_NOTHING_SPECIAL),
    mSavedTitle(),
    mInputEnabled(true),
    mTextMuted(false),
    mTypingStart(),
    mShouldSendTypingState(false),
    mMeTyping(false),
    mOtherTyping(false),
    mTypingTimer(),
    mTypingTimeoutTimer(),
    mSessionInitialized(false),
    mIsP2PChat(false),
    mAvatarNameCacheConnection(),
    mVoiceChannel(NULL),
    mCallStarted(false),
    mCallEnabled(false),
    mTeleportEnabled(true),
    mAddFriendEnabled(true),
    mSysinfoVisible(false),
    mMeTypingTimer(),
    mOtherTypingTimer(),
    mRefreshNameTimer(),
    mIMFloaterTimer(NULL),
    mClosing(false),
    mParticipantsHash(0)
{
    initIMSession(session_id);

    // CF-CUT(UI): the control panel factories (FSPanelIMControlPanel / FSPanelGroupControlPanel /
    // FSPanelAdHocControlPanel), the menu and chat options registrars, the transient floater and docking setup:
    // the renderer builds the tab. setCanSnooze(true) for group sessions is "can_snooze" in the description.

    mRefreshNameTimer.setTimerExpirySec(NAME_REFRESH_TIMEOUT);

    mIMFloaterTimer = new FSFloaterIMTimer(boost::bind(&FSFloaterIM::timedUpdate, this));

    // libcrystalfrost: the seam's registry (LLFloaterReg::getTypedInstance<FSFloaterIM>("fs_impanel", id) built
    // the floater; postBuild() ran when it was built from XUI)
    sInstances[mSessionID] = this;
    postBuild();
}

void FSFloaterIM::onFocusLost()
{
    LLIMModel::getInstance()->resetActiveSessionID();

    LLChicletBar::getInstance()->getChicletPanel()->setChicletToggleState(mSessionID, false);

    // CF-CUT(UI): LLFloaterChatMentionPicker::removeParticipantSource(this); (the renderer's mention helper asks
    // "mention_query")

    // libcrystalfrost: the input editor lost focus with the tab (onInputEditorFocusLost)
    onInputEditorFocusLost();
}

void FSFloaterIM::onFocusReceived()
{
    LLIMModel::getInstance()->setActiveSessionID(mSessionID);

    LLChicletBar::getInstance()->getChicletPanel()->setChicletToggleState(mSessionID, true);

    if (getVisible())
    {
        LLIMModel::instance().sendNoUnreadMessages(mSessionID);
    }

    // CF-CUT(UI): LLFloaterChatMentionPicker::updateParticipantSource(this);
}

// virtual
void FSFloaterIM::onClose(bool app_quitting)
{
    // CF-CUT(UI): mEventTimer.stop(); (the drop timer is gone with drag and drop)

    setTyping(false);

    // The source of much argument and design thrashing
    // Should the window hide or the session close when the X is clicked?
    //
    // Last change:
    // EXT-3516 X Button should end IM session, _ button should hide


    // AO: Make sure observers are removed on close
    mVoiceChannelStateChangeConnection.disconnect();
    LLVoiceClient::removeObserver((LLVoiceClientStatusObserver*)this);

    //<FS:ND> FIRE-6077 et al: Always clean up observers when the floater dies
    LLAvatarTracker::instance().removeParticularFriendObserver(mOtherParticipantUUID, this);
    //</FS:ND> FIRE-6077 et al

    gIMMgr->leaveSession(mSessionID);
}

void FSFloaterIM::onSnooze()
{
    LLIMModel::LLIMSession* session = LLIMModel::instance().findIMSession(mSessionID);

    if (!session)
    {
        LL_WARNS("FSFloaterIM") << "Empty session." << LL_ENDL;
        return;
    }

    bool is_call_with_chat = session->isGroupSessionType()
            || session->isAdHocSessionType() || session->isP2PSessionType();

    LLVoiceChannel* voice_channel = LLIMModel::getInstance()->getVoiceChannel(mSessionID);

    if (is_call_with_chat && voice_channel && voice_channel->isActive())
    {
        LLSD payload;
        payload["session_id"] = mSessionID;
        payload["snooze"] = true;
        LLNotificationsUtil::add("ConfirmLeaveCall", LLSD(), payload, confirmLeaveCallCallback);
        return;
    }

    confirmSnooze();
}

void FSFloaterIM::confirmSnooze()
{
    if (gSavedSettings.getBOOL("FSEnablePerGroupSnoozeDuration"))
    {
        LLSD args;
        args["DURATION"] = gSavedSettings.getS32("GroupSnoozeTime");

        LLNotificationsUtil::add("SnoozeDuration", args, LLSD(), boost::bind(&FSFloaterIM::snoozeDurationCallback, this, _1, _2));
        return;
    }

    snooze();
}

void FSFloaterIM::snoozeDurationCallback(const LLSD& notification, const LLSD& response)
{
    if (S32 option = LLNotificationsUtil::getSelectedOption(notification, response); 0 == option)
    {
        std::istringstream duration_str(response["duration"].asString());
        S32 duration(-1);
        if (duration_str >> duration && duration >= 0)
        {
            snooze(duration);
        }
        else
        {
            LLNotificationsUtil::add("SnoozeDurationInvalidInput");
        }
    }
}

void FSFloaterIM::snooze(S32 duration /*= -1*/)
{
    LLIMModel::LLIMSession* session = LLIMModel::instance().findIMSession(mSessionID);

    if (!session)
    {
        LL_WARNS("FSFloaterIM") << "Empty session." << LL_ENDL;
        return;
    }

    session->mSnoozeTime = duration;
    session->mCloseAction = LLIMModel::LLIMSession::CLOSE_SNOOZE;

    // libcrystalfrost: LLFloater::onClickCloseBtn() -> closeFloater() -> onClose()
    closeFloater();
}

/* static */
void FSFloaterIM::newIMCallback(const LLSD& data){

    if (data["num_unread"].asInteger() > 0 || data["from_id"].asUUID().isNull())
    {
        LLUUID session_id = data["session_id"].asUUID();

        FSFloaterIM* floater = findInstance(session_id);   // libcrystalfrost: the seam (was LLFloaterReg "fs_impanel")
        if (!floater)
            return;

        // update if visible or max pending messages exceeded, otherwise will be updated when opened
        static LLCachedControl<S32> fsMaxPendingIMMessages(gSavedSettings, "FSMaxPendingIMMessages");
        floater->mPendingMessages++;
        // libcrystalfrost: the renderer keeps the tab's content, so the lines go out as they arrive (Firestorm pulls
        // them when the floater becomes visible). getMessages() still resets the unread counts only while the tab
        // has focus.
        // if (floater->getVisible() || floater->mPendingMessages > fsMaxPendingIMMessages)
        {
            floater->updateMessages();
        }
    }
}

void FSFloaterIM::onVisibilityChange(bool new_visibility)
{
    LLVoiceChannel* voice_channel = LLIMModel::getInstance()->getVoiceChannel(mSessionID);

    if (new_visibility && voice_channel &&
        voice_channel->getState() == LLVoiceChannel::STATE_CONNECTED)
    {
        LLFloaterReg::showInstance("voice_call", mSessionID);
    }
    else
    {
        LLFloaterReg::hideInstance("voice_call", mSessionID);
    }
}

void FSFloaterIM::sendMsgFromInputEditor(EChatType type, const std::string& input_text)
{
    if (gAgent.isGodlike()
        || (mDialog != IM_NOTHING_SPECIAL)
        || !mOtherParticipantUUID.isNull())
    {
        // <FS:Techwolf Lupindo> fsdata support
        if (mDialog == IM_NOTHING_SPECIAL && FSData::instance().isSupport(mOtherParticipantUUID) && FSData::instance().isAgentFlag(gAgentID, FSData::NO_SUPPORT))
        {
            return;
        }
        // </FS:Techwolf Lupindo>

        // libcrystalfrost: the renderer's editor text (was mInputEditor->getConvertedText())
        if (mInputEnabled)
        {
            LLWString text = utf8str_to_wstring(input_text);
            LLWStringUtil::trim(text);
            LLWStringUtil::replaceChar(text,182,'\n'); // Convert paragraph symbols back into newlines.
            if (!text.empty())
            {
                FSCommon::updateUsedEmojis(text);

                if (type == CHAT_TYPE_OOC)
                {
                    std::string tempText = wstring_to_utf8str( text );
                    tempText = gSavedSettings.getString("FSOOCPrefix") + " " + tempText + " " + gSavedSettings.getString("FSOOCPostfix");
                    text = utf8str_to_wstring(tempText);
                }

                // Truncate and convert to UTF8 for transport
                std::string utf8_text = wstring_to_utf8str(text);

                // <FS:Zi> FIRE-24133 - Redirect chat channel messages
                if (boost::regex_match(utf8_text.c_str(), boost::regex("/-{0,1}[0-9].*")))
                {
                    // message starts with a / and a valid channel number, so redirect it to a chat channel
                    FSNearbyChat::instance().sendChatFromViewer(text, CHAT_TYPE_NORMAL, false);

                    // clean out the text box and typing indicator, which we wouldn't reach otherwise
                    mInputText.clear();     // libcrystalfrost: mInputEditor->setText(LLStringUtil::null); (the renderer clears its editor on send)
                    setTyping(false);

                    return;
                }

                // Convert OOC and MU* style poses
                utf8_text = FSCommon::applyAutoCloseOoc(utf8_text);
                utf8_text = FSCommon::applyMuPose(utf8_text);

                // <FS:Techwolf Lupindo> Support group chat prefix
                static LLCachedControl<bool> chat_prefix_support(gSavedSettings, "FSSupportGroupChatPrefix3");
                static LLCachedControl<bool> chat_prefix_testing(gSavedSettings, "FSSupportGroupChatPrefixTesting");
                if ((chat_prefix_support || chat_prefix_testing) && FSData::getInstance()->isFirestormGroup(mSessionID))
                {
                    // <FS:PP> FIRE-7075: Skin indicator
                    static LLCachedControl<std::string> FSInternalSkinCurrent(gSavedSettings, "FSInternalSkinCurrent");
                    std::string skin_indicator(FSInternalSkinCurrent);
                    LLStringUtil::toLower(skin_indicator);
                    if (skin_indicator == "starlight cui")
                    {
                        skin_indicator = "sc"; // Separate "s" (StarLight) from "sc" (StarLight CUI)
                    }
                    else
                    {
                        skin_indicator = skin_indicator.substr(0, 1); // "FS 4.4.1f os", "FS 4.4.1v", "FS 4.4.1a", "FS 4.4.1s os", "FS 4.4.1m os" etc.
                    }
                    // </FS:PP>

                    //Address size check
#if ADDRESS_SIZE == 32
                    std::string str_address_size_tag = "32";
#else
                    std::string str_address_size_tag = "";
#endif
#ifdef USE_AVX2_OPTIMIZATION
                    std::string str_optimization_tag = "+";
#else
                    std::string str_optimization_tag = "-";
#endif
                    //OpenSim check
                    std::string str_opensim_tag;
#ifdef OPENSIM
                    str_opensim_tag = " os";
#endif

                    //Operating System check
#if LL_WINDOWS
                    std::string str_operating_system_tag = "W";
#elif LL_LINUX
                    std::string str_operating_system_tag = "L";
#elif LL_DARWIN
                    std::string str_operating_system_tag = "M";
#endif

                    //RLV check
                    std::string str_rlv_enabled = "";
                    if (RlvHandler::isEnabled())
                        str_rlv_enabled = "*";

                    // Text mode check
                    std::string str_viewer_mode = "";

                    // Unfortunately, we have to cheat a little here. Ideally we'd have
                    // a method defined to check if the viewer is running in Text Mode.
                    // For now, we will use the same method as used in llappviewer.cpp(LLAppViewer::getViewerInfo())
                    static LLCachedControl<std::string> FSViewerMode(gSavedSettings, "SessionSettingsFile");
                    std::string viewer_mode(FSViewerMode);
                    LLStringUtil::toLower(viewer_mode);
                    if (viewer_mode == "settings_text.xml")
                        str_viewer_mode = "T";

                    //Build it up
                    size_t insert_pos = FSCommon::is_irc_me_prefix(utf8_text) ? 4 : 0;

                    //For testing/beta groups, we display the build version since it doesn't speed by and this might change often
                    if (FSData::getInstance()->isTestingGroup(mSessionID))
                    {
                        if(chat_prefix_testing)
                        {
                            auto viewer_maturity = LLVersionInfo::getInstance()->getFSViewerMaturity();
                            std::string str_version_tag;
                            if( viewer_maturity == LLVersionInfo::FSViewerMaturity::RELEASE_VIEWER )
                            {
                                str_version_tag = "Release";
                            }
                            else if( viewer_maturity == LLVersionInfo::FSViewerMaturity::STREAMING_VIEWER )
                            {
                                str_version_tag = "Streaming";
                            }
                            else if( viewer_maturity == LLVersionInfo::FSViewerMaturity::UNOFFICIAL_VIEWER )
                            {
                                str_version_tag = "Unofficial";
                            }
                            else// In testing groups we'll allow all non-release recognised channels.
                            {
                                str_version_tag = LLVersionInfo::getInstance()->getBuildVersion();
                            }
                            utf8_text.insert(insert_pos, ("(" + str_address_size_tag + str_operating_system_tag + str_optimization_tag + " " + str_version_tag + " " + skin_indicator + str_viewer_mode + str_rlv_enabled + str_opensim_tag + ") "));
                        }

                    }
                    //For release support groups, only display the short version(Major.Minor.Patch) since chat can speed by. This makes it easier on Support's eyes.
                    else if(FSData::getInstance()->isSupportGroup(mSessionID))
                    {
                        if(chat_prefix_support)
                        {
                            std::string str_version_tag;
                            auto viewer_maturity = LLVersionInfo::getInstance()->getFSViewerMaturity();
                            if( viewer_maturity == LLVersionInfo::FSViewerMaturity::UNOFFICIAL_VIEWER )
                            {
                                str_version_tag = "Unofficial";
                            }
                            if( viewer_maturity == LLVersionInfo::FSViewerMaturity::STREAMING_VIEWER )
                            {
                                str_version_tag = "Streaming";
                            }
                            else if( viewer_maturity != LLVersionInfo::FSViewerMaturity::RELEASE_VIEWER )
                            {
                                str_version_tag = "pre-Release";
                            }
                            else
                            {
                                str_version_tag = LLVersionInfo::getInstance()->getShortVersion();
                            }
                            utf8_text.insert(insert_pos, ("(" + str_address_size_tag + str_operating_system_tag + str_optimization_tag + " " + str_version_tag + " " + skin_indicator + str_viewer_mode + str_rlv_enabled + str_opensim_tag + ") "));
                        }
                    }
                }

                // <FS:Techwolf Lupindo> Allow user to send system info.
                if (mDialog == IM_NOTHING_SPECIAL && utf8_text.find("/sysinfo") == 0)
                {
                    LLSD system_info = FSData::getSystemInfo();
                    utf8_text = system_info["Part1"].asString() + system_info["Part2"].asString();
                }
                // </FS:Techwolf Lupindo>

                sendMsg(utf8_text);

                mInputText.clear();     // libcrystalfrost: mInputEditor->setText(LLStringUtil::null);
            }
        }
    }
    else
    {
        LL_INFOS("FSFloaterIM") << "Cannot send IM to everyone unless you're a god." << LL_ENDL;
    }

    setTyping(false);
}

void FSFloaterIM::sendMsg(const std::string& msg)
{
    //  const std::string utf8_text = utf8str_truncate(msg, MAX_MSG_BUF_SIZE - 1);
    // [RLVa:KB] - Checked: 2010-11-30 (RLVa-1.3.0)
    // <FS:CR> Don't truncate our messages, they're broken up as part of FIRE-787
    //std::string utf8_text = utf8str_truncate(msg, MAX_MSG_BUF_SIZE - 1);
    std::string utf8_text = msg;
    // </FS:CR>

    if ( (RlvActions::hasBehaviour(RLV_BHVR_SENDIM)) || (RlvActions::hasBehaviour(RLV_BHVR_SENDIMTO)) )
    {
        const LLIMModel::LLIMSession* pIMSession = LLIMModel::instance().findIMSession(mSessionID);
        RLV_ASSERT(pIMSession);

        bool fRlvFilter = !pIMSession;
        if (pIMSession)
        {
            switch (pIMSession->mSessionType)
            {
                case LLIMModel::LLIMSession::P2P_SESSION:   // One-on-one IM
                    fRlvFilter = !RlvActions::canSendIM(mOtherParticipantUUID);
                    break;
                case LLIMModel::LLIMSession::GROUP_SESSION: // Group chat
                    fRlvFilter = !RlvActions::canSendIM(mSessionID);
                    break;
                case LLIMModel::LLIMSession::ADHOC_SESSION: // Conference chat: allow if all participants can be sent an IM
                {
                    if (!pIMSession->mSpeakers)
                    {
                        fRlvFilter = true;
                        break;
                    }

                    LLSpeakerMgr::speaker_list_t speakers;
                    pIMSession->mSpeakers->getSpeakerList(&speakers, true);
                    for (const auto& pSpeaker : speakers)
                    {
                        if ( (gAgent.getID() != pSpeaker->mID) && (!RlvActions::canSendIM(pSpeaker->mID)) )
                        {
                            fRlvFilter = true;
                            break;
                        }
                    }
                }
                    break;
                default:
                    fRlvFilter = true;
                    break;
            }
        }

        if (fRlvFilter)
        {
            utf8_text = RlvStrings::getString(RlvStringKeys::Blocked::SendIm);
        }
    }
    // [/RLVa:KB]

    if (mSessionInitialized)
    {
        LLIMModel::sendMessage(utf8_text, mSessionID, mOtherParticipantUUID, mDialog);
    }
    else
    {
        //queue up the message to send once the session is initialized
        mQueuedMsgsForInit.append(utf8_text);
    }

    updateMessages();
}

FSFloaterIM::~FSFloaterIM()
{
    delete mIMFloaterTimer;

    // CF-CUT(UI): mEventTimer.stop(); LLTransientFloaterMgr::removeControlView (no drop timer, no transient group)
    mVoiceChannelStateChangeConnection.disconnect();
    LLVoiceClient::removeObserver((LLVoiceClientStatusObserver*)this);

    LLIMModel::LLIMSession* pIMSession = LLIMModel::instance().findIMSession(mSessionID);
    if ((pIMSession) && (pIMSession->mSessionType == LLIMModel::LLIMSession::P2P_SESSION))
    {
        LLAvatarTracker::instance().removeParticularFriendObserver(mOtherParticipantUUID, this);
    }

    // Clean up any stray name cache connections
    if (mAvatarNameCacheConnection.connected())
    {
        mAvatarNameCacheConnection.disconnect();
    }

    mSysinfoSettingConnection.disconnect();

    // CF-CUT(UI): the emoji panel connections, LLFloaterChatMentionPicker::removeParticipantSource(this);

    // libcrystalfrost: the seam's registry (LLFloaterReg's instance list)
    auto it = sInstances.find(mSessionID);
    if (it != sInstances.end() && it->second == this)
    {
        sInstances.erase(it);
    }
}

void FSFloaterIM::onVoiceChannelStateChanged(const LLVoiceChannel::EState& old_state, const LLVoiceChannel::EState& new_state)
{
    LL_DEBUGS("FSFloaterIM") << "FSFloaterIM::onVoiceChannelStateChanged" << LL_ENDL;
    updateButtons(new_state >= LLVoiceChannel::STATE_CALL_STARTED);
}

void FSFloaterIM::doToSelected(const LLSD& userdata)
{
    const std::string command = userdata.asString();

    if (command == "offer_tp")
    {
        LLAvatarActions::offerTeleport(mOtherParticipantUUID);
    }
    else if (command == "request_tp")
    {
        LLAvatarActions::teleportRequest(mOtherParticipantUUID);
    }
    else if (command == "share")
    {
        LLAvatarActions::share(mOtherParticipantUUID);
    }
    else if (command == "add_participant")
    {
        onAddButtonClicked();
    }
    else if (command == "pay")
    {
        LLAvatarActions::pay(mOtherParticipantUUID);
    }
    else if (command == "show_profile")
    {
        LLAvatarActions::showProfile(mOtherParticipantUUID);
    }
    else if (command == "group_info")
    {
        LLGroupActions::show(mSessionID);
    }
    else if (command == "call")
    {
        gIMMgr->startCall(mSessionID);
    }
    else if (command == "end_call")
    {
        gIMMgr->endCall(mSessionID);
    }
    else if (command == "volume")
    {
        LLFloaterReg::showInstance("fs_voice_controls");
    }
    else if (command == "add_friend")
    {
        LLAvatarActions::requestFriendshipDialog(mOtherParticipantUUID);
    }
    else if (command == "history")
    {
        if (gSavedSettings.getBOOL("FSUseBuiltInHistory"))
        {
            // libcrystalfrost: LLFloaterReg::showInstance("preview_conversation", mSessionID, true); the renderer's
            // history viewer (CF-PORT-NEXT(UI): preview_conversation)
            cf::chat::requestWindow("conversation_log", LLSD().with("kind", "open").with("session", mSessionID)
                .with("file", LLIMModel::instance().getHistoryFileName(mSessionID)));
        }
        else
        {
            // libcrystalfrost: gViewerWindow->getWindow()->openFile(): the renderer opens the file with the system
            cf::chat::requestWindow("file", LLSD().with("kind", "open")
                .with("path", LLLogChat::makeLogFileName(LLIMModel::instance().getHistoryFileName(mSessionID))));
        }
    }
    // libcrystalfrost: the support sysinfo button (onSysinfoButtonClicked is its click callback)
    else if (command == "sysinfo")
    {
        onSysinfoButtonClicked();
    }
    else
    {
        LL_WARNS("FSFloaterIM") << "Unhandled command '" << command << "'. Ignoring." << LL_ENDL;
    }
}

bool FSFloaterIM::checkEnabled(const LLSD& userdata)
{
    const std::string command = userdata.asString();

    if (command == "enable_offer_tp")
    {
        return LLAvatarActions::canOfferTeleport(mOtherParticipantUUID);
    }
    return false;
}

// support sysinfo button -Zi
void FSFloaterIM::onSysinfoButtonClicked()
{
    LLSD system_info = FSData::getSystemInfo();
    LLSD args;
    args["SYSINFO"] = system_info["Part1"].asString() + system_info["Part2"].asString();
    args["Part1"] = system_info["Part1"];
    args["Part2"] = system_info["Part2"];
    LLNotificationsUtil::add("SendSysinfoToIM",args,LLSD(),boost::bind(&FSFloaterIM::onSendSysinfo,this,_1,_2));
}

bool FSFloaterIM::onSendSysinfo(const LLSD& notification, const LLSD& response)
{
    S32 option = LLNotificationsUtil::getSelectedOption(notification,response);

    if (option == 0)
    {
        std::string part1 = notification["substitutions"]["Part1"];
        std::string part2 = notification["substitutions"]["Part2"];
        if (mSessionInitialized)
        {
            LLIMModel::sendMessage(part1, mSessionID, mOtherParticipantUUID, mDialog);
            LLIMModel::sendMessage(part2, mSessionID, mOtherParticipantUUID, mDialog);
        }
        else
        {
            //queue up the message to send once the session is initialized
            mQueuedMsgsForInit.append(part1);
            mQueuedMsgsForInit.append(part2);
        }
        return true;
    }
    return false;
}
// support sysinfo button -Zi

void FSFloaterIM::onChange(EStatusType status, const LLSD& channelInfo, bool proximal)
{
    if(status == STATUS_JOINING || status == STATUS_LEFT_CHANNEL)
    {
        return;
    }

    updateCallButton();
}

void FSFloaterIM::updateCallButton()
{
    // hide/show call button
    bool voice_enabled = LLVoiceClient::getInstance()->voiceEnabled() && LLVoiceClient::getInstance()->isVoiceWorking();
    LLIMModel::LLIMSession* session = LLIMModel::instance().findIMSession(mSessionID);

    if (!session)
    {
        mCallEnabled = false;  // libcrystalfrost: getChild<LLButton>("call_btn")->setEnabled(false);
        publishSession();
        return;
    }

    bool session_initialized = session->mSessionInitialized;
    bool callback_enabled = session->mCallBackEnabled;

    bool enable_connect = session_initialized
    && voice_enabled
    && callback_enabled;

    mCallEnabled = enable_connect;     // libcrystalfrost: getChild<LLButton>("call_btn")->setEnabled(enable_connect);
    publishSession();
}

void FSFloaterIM::updateButtons(bool is_call_started)
{
    LL_DEBUGS("FSFloaterIM") << "FSFloaterIM::updateButtons" << LL_ENDL;
    // libcrystalfrost: end_call_btn_panel / voice_ctrls_btn_panel shown while a call runs, call_btn_panel otherwise
    mCallStarted = is_call_started;
    updateCallButton();
}

void FSFloaterIM::changed(U32 mask)
{
    LL_DEBUGS("FSFloaterIM") << "FSFloaterIM::changed(U32 mask)" << LL_ENDL;

    // libcrystalfrost: the buttons' enabled states are published ("can_offer_tp", "can_call", "can_add_friend")
    if(LLAvatarActions::isFriend(mOtherParticipantUUID))
    {
        bool is_online = LLAvatarTracker::instance().isBuddyOnline(mOtherParticipantUUID);
        mTeleportEnabled = is_online;
        mCallEnabled = is_online;
        mAddFriendEnabled = false;
    }
    else
    {
        // If friendship dissolved, enable buttons by default because we don't
        // know about their online status anymore
        mTeleportEnabled = true;
        mCallEnabled = true;
        mAddFriendEnabled = true;
    }
    publishSession();
}

// </AO> Callbacks for llimcontrol panel, merged into this floater

// libcrystalfrost: FSFloaterIM::postBuild() without the widgets
void FSFloaterIM::postBuild()
{
    const LLUUID& other_party_id = LLIMModel::getInstance()->getOtherParticipantID(mSessionID);
    if (other_party_id.notNull())
    {
        mOtherParticipantUUID = other_party_id;
    }

    // CF-CUT(UI): the control panel (FSPanelChatControlPanel: the participant list is "participants"), the slide
    // buttons

    // support sysinfo button -Zi
    mSysinfoVisible = false;  // onSysinfoButtonVisibilityChanged(false);

    // type-specfic controls
    LLIMModel::LLIMSession* pIMSession = LLIMModel::instance().findIMSession(mSessionID);
    if (pIMSession)
    {
        switch (pIMSession->mSessionType)
        {
            case LLIMModel::LLIMSession::P2P_SESSION:   // One-on-one IM
            {
                LL_DEBUGS("FSFloaterIM") << "LLIMModel::LLIMSession::P2P_SESSION" << LL_ENDL;

                LL_DEBUGS("FSFloaterIM") << "adding FSFloaterIM removing/adding particularfriendobserver" << LL_ENDL;
                LLAvatarTracker::instance().removeParticularFriendObserver(mOtherParticipantUUID, this);
                LLAvatarTracker::instance().addParticularFriendObserver(mOtherParticipantUUID, this);

                // Disable "Add friend" button for friends.
                mAddFriendEnabled = !LLAvatarActions::isFriend(mOtherParticipantUUID);

                // Disable "Teleport" button if friend is offline
                if(LLAvatarActions::isFriend(mOtherParticipantUUID))
                {
                    mTeleportEnabled = LLAvatarTracker::instance().isBuddyOnline(mOtherParticipantUUID);
                }

                // support sysinfo button -Zi
                // this needs to be extended to fsdata awareness, once we have it. -Zi
                mSysinfoVisible = gSavedSettings.getBOOL("SysinfoButtonInIM");
                mSysinfoSettingConnection = gSavedSettings.getControl("SysinfoButtonInIM")->getCommitSignal()->connect(
                    [this](LLControlVariable*, const LLSD& yes, const LLSD&) { mSysinfoVisible = yes.asBoolean(); publishSession(); });
                // support sysinfo button -Zi

                break;
            }
            default:
                // CF-CUT(UI): the group / ad-hoc panels' visibility (the description's "type" tells the renderer)
                break;
        }
    }
    mVoiceChannel = LLIMModel::getInstance()->getVoiceChannel(mSessionID);
    if(mVoiceChannel)
    {
        LL_DEBUGS("FSFloaterIM") << "voice_channel start" << LL_ENDL;
        mVoiceChannelStateChangeConnection = mVoiceChannel->setStateChangedCallback(boost::bind(&FSFloaterIM::onVoiceChannelStateChanged, this, _1, _2));

        //call (either p2p, group or ad-hoc) can be already in started state
        mCallStarted = mVoiceChannel->getState() >= LLVoiceChannel::STATE_CALL_STARTED;
        LL_DEBUGS("FSFloaterIM") << "voice_channel end" << LL_ENDL;
    }
    LLVoiceClient::addObserver((LLVoiceClientStatusObserver*)this);

    // </AO>

    // CF-CUT(UI): the input editor, chat history and emoji widgets and their callbacks: the renderer's editor sends
    // "send" / "keystroke" / "focus" (port/cf_chat_model.h)

    const bool isFSSupportGroup = FSData::getInstance()->isFirestormGroup(mSessionID);
    const bool isFSTestingGroup = FSData::getInstance()->isTestingGroup(mSessionID);

    // <FS:Zi> Viewer version popup
    if (isFSSupportGroup || isFSTestingGroup)
    {
        // check if the dialog was set to ignore
        LLNotificationTemplatePtr templatep = LLNotifications::instance().getTemplate("FirstJoinSupportGroup2");
        if (!templatep.get()->mForm->getIgnored())
        {
            // if not, give the user a choice, whether to enable the version prefix or not
            LLSD args;
            LLNotificationsUtil::add("FirstJoinSupportGroup2", args, LLSD(), boost::bind(&FSFloaterIM::enableViewerVersionCallback, this, _1, _2));
        }
    }
    // </FS:Zi> Viewer version popup

    mTypingStart = LLTrans::getString("IM_typing_start_string");

    // Disable input editor if session cannot accept text
    LLIMModel::LLIMSession* im_session =
        LLIMModel::instance().findIMSession(mSessionID);
    if (im_session && !im_session->mTextIMPossible)
    {
        mInputEnabled = false;
        mInputLabel = LLTrans::getString("IM_unavailable_text_label");
    }

    if (im_session && im_session->isP2PSessionType())
    {
        mTypingStart.setArg("[NAME]", im_session->mName);
        updateSessionName(im_session->mName, im_session->mName);
        fetchAvatarName(im_session->mOtherParticipantID);
    }
    else
    {
        std::string session_name(LLIMModel::instance().getName(mSessionID));
        updateSessionName(session_name, session_name);
    }

    //*TODO if session is not initialized yet, add some sort of a warning message like "starting session...blablabla"
    //see LLFloaterIMPanel for how it is done (IB)

    // CF-CUT(UI): LLDockableFloater::postBuild() / LLFloater::postBuild()
}

void FSFloaterIM::updateSessionName(const std::string& ui_title,
                                    const std::string& ui_label)
{
    // <FS:Ansariel> FIRE-7874: Name is missing on tab if announcing incoming IMs is enabled and sender's name is not in name cache
    mSavedTitle = ui_title;

    // libcrystalfrost: the input label (mInputEditor->setLabel) and title (setTitle) are published
    if (mInputEnabled)
    {
        mInputLabel = LLTrans::getString("IM_to_label") + " " + ui_label;
    }
    mTitle = ui_title;
    publishSession();
}

void FSFloaterIM::fetchAvatarName(LLUUID& agent_id)
{
    if (agent_id.notNull())
    {
        if (mAvatarNameCacheConnection.connected())
        {
            mAvatarNameCacheConnection.disconnect();
        }
        mAvatarNameCacheConnection = LLAvatarNameCache::get(agent_id,
                                                            boost::bind(&FSFloaterIM::onAvatarNameCache, this, _1, _2));
    }
}

void FSFloaterIM::onAvatarNameCache(const LLUUID& agent_id,
                                    const LLAvatarName& av_name)
{
    mAvatarNameCacheConnection.disconnect();

    std::string name = av_name.getCompleteName();
    if (LLAvatarName::useDisplayNames())
    {
        switch (gSavedSettings.getS32("FSIMTabNameFormat"))
        {
            // Display name
            case 0:
                name = av_name.getDisplayName();
                break;
            // Username
            case 1:
                name = av_name.getUserNameForDisplay();
                break;
            // Display name (username)
            case 2:
                // Do nothing - we already set the complete name as default
                break;
            // Username (display name)
            case 3:
                if (av_name.isDisplayNameDefault())
                {
                    name = av_name.getUserNameForDisplay();
                }
                else
                {
                    name = av_name.getUserNameForDisplay() + " (" + av_name.getDisplayName() + ")";
                }
                break;
            default:
                // Do nothing - we already set the complete name as default
                break;
        }
    }

    updateSessionName(name, name);
    mTypingStart.setArg("[NAME]", name);
    if (mOtherTyping)
    {
        mTitle = (gSavedSettings.getBOOL("FSTypingChevronPrefix") ? "> " : "") + mTypingStart.getString();
        publishSession();
    }
    LL_DEBUGS("FSFloaterIM") << "Setting IM tab name to '" << name << "'" << LL_ENDL;
}

void FSFloaterIM::timedUpdate()
{
    if (mMeTyping)
    {
        // Send an additional Start Typing packet every ME_TYPING_TIMEOUT seconds
        if (mMeTypingTimer.getElapsedTimeF32() > ME_TYPING_TIMEOUT && false == mShouldSendTypingState && mDialog == IM_NOTHING_SPECIAL)
        {
            LL_DEBUGS("TypingMsgs") << "Send additional Start Typing packet" << LL_ENDL;
            LLIMModel::instance().sendTypingState(mSessionID, mOtherParticipantUUID, true);
            mMeTypingTimer.reset();
        }

        // Time out if user hasn't typed for a while.
        if (mTypingTimeoutTimer.getElapsedTimeF32() > LLAgent::TYPING_TIMEOUT_SECS)
        {
            setTyping(false);
            LL_DEBUGS("TypingMsgs") << "Send stop typing due to timeout" << LL_ENDL;
        }
    }

    // Clear <name is typing> message if no data received for OTHER_TYPING_TIMEOUT seconds
    if (mOtherTyping && mOtherTypingTimer.getElapsedTimeF32() > OTHER_TYPING_TIMEOUT)
    {
        LL_DEBUGS("TypingMsgs") << "Received: is typing cleared due to timeout" << LL_ENDL;
        removeTypingIndicator();
        mOtherTyping = false;
    }

    if (mRefreshNameTimer.checkExpirationAndReset(NAME_REFRESH_TIMEOUT))
    {
        LLIMModel::LLIMSession* im_session = LLIMModel::instance().findIMSession(mSessionID);
        if (im_session && im_session->isP2PSessionType())
        {
            fetchAvatarName(im_session->mOtherParticipantID);
        }
    }

    // libcrystalfrost: the participant list the renderer shows (FSParticipantList listened to the speaker manager)
    if (mParticipantsTimer.getElapsedTimeF32() > PARTICIPANTS_INTERVAL)
    {
        mParticipantsTimer.reset();
        publishParticipants(false);
    }
}

//static
FSFloaterIM* FSFloaterIM::show(const LLUUID& session_id)
{
    closeHiddenIMToasts();

    if (!gIMMgr->hasSession(session_id))
        return nullptr;

    // <AS:chanayane> [FIRE-34494] fixes unable to open an IM with someone who started a group chat
    // Prevent showing non-IM sessions in FSFloaterIM::show()
    LLIMModel::LLIMSession* session = LLIMModel::getInstance()->findIMSession(session_id);
    if (!session || (
           IM_NOTHING_SPECIAL          != session->mType
        && IM_SESSION_P2P_INVITE       != session->mType
        && IM_SESSION_INVITE           != session->mType
        && IM_SESSION_CONFERENCE_START != session->mType
        && IM_SESSION_GROUP_START      != session->mType))
    {
        LL_WARNS("IMVIEW") << "Attempted to show FSFloaterIM for non-IM session: "
                        << (session ? std::to_string(session->mType) : "null") << LL_ENDL;
        return nullptr;
    }
    // </AS:chanayane>

    // CF-CUT(UI): the separate-windows mode (!isChatMultiTab(): hide the docked floaters, the chiclet dock): the
    // renderer's conversations window is tabbed

    bool exist = findInstance(session_id);

    FSFloaterIM* floater = getInstance(session_id);
    if (!floater)
    {
        return nullptr;
    }

    if (isChatMultiTab())
    {
        FSFloaterIMContainer* floater_container = FSFloaterIMContainer::getInstance();

        // do not add existed floaters to avoid adding torn off instances
        if (!exist)
        {
            if (floater_container)
            {
                floater_container->addFloater(floater, true, session->mType);
            }
        }

        // libcrystalfrost: floater->openFloater(floater->getKey()); floater->setFocus(true); -> the renderer opens the
        // session's tab in the conversations window and focuses it
        cf::chat::requestOpen(cf::chat::targetOf(session_id), false, true);
    }

    return floater;
}

void FSFloaterIM::setVisible(bool visible)
{
    // libcrystalfrost: the renderer reported the tab shown or hidden (LLTransientDockableFloater::setVisible())
    LLNotificationsUI::LLScreenChannel* channel = static_cast<LLNotificationsUI::LLScreenChannel*>
        (LLNotificationsUI::LLChannelManager::getInstance()->findChannelByID(LLNotificationsUI::NOTIFICATION_CHANNEL_UUID));

    // update notification channel state
    if (channel)
    {
        channel->updateShowToastsState();
        channel->redrawToasts();
    }

    bool is_minimized = visible && isChatMultiTab()
        ? FSFloaterIMContainer::getInstance()->isMinimized()
        : !visible;

    if (!is_minimized)
    {
        //only if floater was construced and initialized from xml
        updateMessages();
        // CF-CUT(UI): focusing the input editor (the renderer focuses its own editor)
    }

    if (!visible)
    {
        if (LLIMChiclet* chiclet = LLChicletBar::getInstance()->getChicletPanel()->findChiclet<LLIMChiclet>(mSessionID); chiclet)
        {
            chiclet->setToggleState(false);
        }
    }

    if (visible && isInVisibleChain())
    {
        sIMFloaterShowedSignal(mSessionID);
        // CF-CUT(UI): gConsole->addSession(mSessionID); (the renderer hides this session's console lines itself)
    }
    // CF-CUT(UI): else gConsole->removeSession(mSessionID);

    onVisibilityChange(visible);
}

bool FSFloaterIM::getVisible()
{
    // libcrystalfrost: the renderer's tab state ("visible": the tab's content is on screen; the conversations window
    // is open and not minimized, as FSFloaterIM::getVisible() checks)
    return cf::chat::isVisible(cf::chat::targetOf(mSessionID));
}

bool FSFloaterIM::hasFocus() const
{
    return cf::chat::hasFocus(cf::chat::targetOf(mSessionID));
}

bool FSFloaterIM::isMinimized() const
{
    return cf::chat::isMinimized(cf::chat::TARGET_CONVERSATIONS);
}

// static
bool FSFloaterIM::isVisible(const FSFloaterIM* floater)
{
    return floater && const_cast<FSFloaterIM*>(floater)->getVisible();
}

void FSFloaterIM::setFocus(bool focus)
{
    if (focus)
    {
        cf::chat::requestFocus(cf::chat::targetOf(mSessionID));
    }
}

void FSFloaterIM::closeFloater(bool app_quitting)
{
    // libcrystalfrost: LLFloater::closeFloater() -> onClose(); the renderer's tab goes when the session is removed
    // ("session_removed"). A closing floater is not closed again.
    if (mClosing)
    {
        return;
    }
    mClosing = true;
    onClose(app_quitting);
}

void FSFloaterIM::destroyLater()
{
    auto it = sInstances.find(mSessionID);
    if (it != sInstances.end() && it->second == this)
    {
        sInstances.erase(it);
    }
    if (std::find(sDestroyed.begin(), sDestroyed.end(), this) == sDestroyed.end())
    {
        sDestroyed.push_back(this);
    }
}

// static
void FSFloaterIM::flushDestroyed()
{
    std::vector<FSFloaterIM*> destroyed;
    destroyed.swap(sDestroyed);
    for (FSFloaterIM* floater : destroyed)
    {
        delete floater;
    }
}

//static
bool FSFloaterIM::toggle(const LLUUID& session_id)
{
    // CF-CUT(UI): the separate-windows mode (see show())
    // ensure the list of messages is updated when floater is made visible
    FSFloaterIM* floater = findInstance(session_id);
    if (floater && floater->getVisible() && floater->hasFocus())
    {
        // libcrystalfrost: the tab is shown and focused: the renderer toggles it away
        cf::chat::requestOpen(cf::chat::targetOf(session_id), true, false);
        return false;
    }
    show(session_id);
    return true;
}

//static
FSFloaterIM* FSFloaterIM::findInstance(const LLUUID& session_id)
{
    // libcrystalfrost: the seam's registry (was LLFloaterReg::findTypedInstance<FSFloaterIM>("fs_impanel", session_id))
    auto it = sInstances.find(session_id);
    return it != sInstances.end() ? it->second : nullptr;
}

FSFloaterIM* FSFloaterIM::getInstance(const LLUUID& session_id)
{
    // libcrystalfrost: LLFloaterReg::getTypedInstance<FSFloaterIM>("fs_impanel", session_id) builds it when missing
    if (FSFloaterIM* floater = findInstance(session_id))
    {
        return floater;
    }
    if (!LLIMModel::instance().findIMSession(session_id))
    {
        return nullptr;
    }
    return new FSFloaterIM(session_id);
}

// static
void FSFloaterIM::destroyAll()
{
    while (!sInstances.empty())
    {
        delete sInstances.begin()->second;
    }
    flushDestroyed();
}

void FSFloaterIM::sessionInitReplyReceived(const LLUUID& im_session_id)
{
    mSessionInitialized = true;

    //will be different only for an ad-hoc im session
    if (mSessionID != im_session_id)
    {
        // libcrystalfrost: setKey(im_session_id) re-keys the seam's registry; the renderer re-keys the tab with the
        // "session" for the new id (FSFloaterIMContainer::sessionIDUpdated publishes the removal of the old one)
        sInstances.erase(mSessionID);
        mSessionID = im_session_id;
        sInstances[mSessionID] = this;
        // CF-CUT(UI): mControlPanel->setSessionId(im_session_id);
    }

    // updating "Call" button from group/ad-hoc control panel here to enable it without placing into draw() (EXT-4796)
    if (LLIMModel::LLIMSession* session = LLIMModel::instance().findIMSession(im_session_id); session)
    {
        if ((session->isGroupSessionType() && gAgent.isInGroup(im_session_id)) || session->isAdHocSessionType() || session->isP2PSessionType())
        {
            updateCallButton();
        }
    }

    //*TODO here we should remove "starting session..." warning message if we added it in postBuild() (IB)

    //need to send delayed messaged collected while waiting for session initialization
    if (mQueuedMsgsForInit.size())
    {
        LLSD::array_iterator iter;
        for ( iter = mQueuedMsgsForInit.beginArray();
                    iter != mQueuedMsgsForInit.endArray(); ++iter)
        {
            LLIMModel::sendMessage(iter->asString(), mSessionID,
                mOtherParticipantUUID, mDialog);
        }

        mQueuedMsgsForInit.clear();
    }
    publishSession();
}

void FSFloaterIM::updateMessages()
{
    //<FS:HG> FS-1734 seperate name and text styles for moderator
    bool highlight_mods_chat = gSavedSettings.getBOOL("FSHighlightGroupMods");

    std::list<LLSD> messages;

    // we shouldn't reset unread message counters if IM floater doesn't have focus
    LLIMModel::instance().getMessages(mSessionID, messages, mLastMessageIndex + 1, hasFocus());

    if (messages.size())
    {
        LLSD chat_args;
        chat_args["use_plain_text_chat_history"] = gSavedSettings.getBOOL("PlainTextChatHistory");
        chat_args["show_names_for_p2p_conv"] = gSavedSettings.getBOOL("IMShowNamesForP2PConv");
        chat_args["show_time"] = gSavedSettings.getBOOL("FSShowTimestampsIM");

        LLIMModel::LLIMSession* pIMSession = LLIMModel::instance().findIMSession(mSessionID);
        RLV_ASSERT(pIMSession);
        // libcrystalfrost: guard (the floater is built only for existing sessions in Firestorm)
        if (!pIMSession)
        {
            return;
        }

        chat_args["is_p2p"] = pIMSession->isP2PSessionType();
        chat_args["is_local"] = false;  // libcrystalfrost: FSChatHistory's default for IM windows

        std::ostringstream message;
        std::list<LLSD>::const_reverse_iterator iter = messages.rbegin();
        std::list<LLSD>::const_reverse_iterator iter_end = messages.rend();
        for (; iter != iter_end; ++iter)
        {
            LLSD msg = *iter;

            std::string time = msg["time"].asString();
            LLUUID from_id = msg["from_id"].asUUID();
            std::string from = msg["from"].asString();
            std::string message = msg["message"].asString();
            S32 is_history = msg["is_history"].asInteger();
            bool is_region_msg = msg["is_region_msg"].asBoolean();

            // LL removed updates to the participants list on bigger groups, so at least keep track of
            // users who chatted in the group, so mentions and moderatoin tools can work better. This can
            // be removed once participants lists work as designed once again.
            // See also LLSpeakers::updateSpeakers() for own "has_spoken" extension. -Zi
            if (!is_history && pIMSession->mSpeakers && !pIMSession->mSpeakers->findSpeaker(from_id))
            {
                const std::string from_id_str = from_id.asString();
                LLSD new_speaker;
                new_speaker["session_id"] = mSessionID;
                new_speaker["agent_updates"][from_id_str]["transition"] = "ENTER";

                // add our own flag so the sorting by last chatters works
                new_speaker["agent_updates"][from_id_str]["has_spoken"] = true;

                pIMSession->mSpeakers->updateSpeakers(new_speaker);
            }

            LLChat chat;
            chat.mFromID = from_id;
            chat.mSessionID = mSessionID;
            chat.mFromName = from;
            chat.mTimeStr = time;
            if (is_history)
            {
                chat.mChatStyle = (EChatStyle) is_history;
            }
            if (is_region_msg)
            {
                chat.mSourceType = CHAT_SOURCE_REGION;
            }

            // Bold group moderators' chat -KC
            //<FS:HG> FS-1734 seperate name and text styles for moderator
            //if (!is_history && bold_mods_chat && pIMSession && pIMSession->mSpeakers)
            if (!is_history && highlight_mods_chat && pIMSession && pIMSession->mSpeakers)
            {
                LLPointer<LLSpeaker> speakerp = pIMSession->mSpeakers->findSpeaker(from_id);
                if (speakerp && speakerp->mIsModerator)
                {
                    chat.mChatStyle = CHAT_STYLE_MODERATOR;
                }
            }

            // process offer notification
            if (msg.has("notification_id"))
            {
                chat.mNotifId = msg["notification_id"].asUUID();
                // if notification exists - embed it
                if (LLNotificationsUtil::find(chat.mNotifId) != NULL)
                {
                    // remove embedded notification from channel
                    LLNotificationsUI::LLScreenChannel* channel = static_cast<LLNotificationsUI::LLScreenChannel*>
                            (LLNotificationsUI::LLChannelManager::getInstance()->findChannelByID(LLNotificationsUI::NOTIFICATION_CHANNEL_UUID));
                    if (channel && getVisible())
                    {
                        // toast will be automatically closed since it is not storable toast
                        channel->hideToast(chat.mNotifId);
                    }
                }
                // if notification doesn't exist - try to use next message which should be log entry
                else
                {
                    continue;
                }
            }
            //process text message
            else
            {
                chat.mText = message;
            }

            // libcrystalfrost: mChatHistory->appendMessage(chat, chat_args, input_append_params); -> the line for the
            // renderer (it formats it)
            LLSD line = cf::chat::lineFromChat(chat, msg["index"].asInteger(), chat_args);
            if (msg.has("timestamp") && msg["timestamp"].asInteger() > 0)
            {
                line["time"] = msg["timestamp"].asInteger();
            }
            cf::chat::publishLine(mSessionID, line, chat.mText);
            mLastMessageIndex = msg["index"].asInteger();

            // if it is a notification - next message is a notification history log, so skip it
            if (chat.mNotifId.notNull() && LLNotificationsUtil::find(chat.mNotifId) != NULL)
            {
                if (++iter == iter_end)
                {
                    break;
                }
                else
                {
                    mLastMessageIndex++;
                }
            }
        }
    }

    mPendingMessages = 0;
    publishSession();   // libcrystalfrost: the unread counts may have changed
}

void FSFloaterIM::reloadMessages(bool clean_messages/* = false*/)
{
    if (clean_messages)
    {
        LLIMModel::LLIMSession * sessionp = LLIMModel::instance().findIMSession(mSessionID);

        if (NULL != sessionp)
        {
            sessionp->loadHistory();
        }
    }

    // libcrystalfrost: mChatHistory->clear(); -> the renderer clears the tab ("history" with no lines), then the
    // lines follow
    cf::chat::publishHistory(mSessionID, LLSD::emptyArray());
    mLastMessageIndex = -1;
    updateMessages();
}

void FSFloaterIM::onInputEditorFocusLost()
{
    setTyping(false);
}

void FSFloaterIM::onInputEditorKeystroke(const std::string& text)
{
    mInputText = text;  // libcrystalfrost: the renderer's editor text
    if (!text.empty())
    {
        setTyping(true);
    }
    else
    {
        // Deleting all text counts as stopping typing.
        setTyping(false);
    }
}

void FSFloaterIM::setTyping(bool typing)
{
    if (typing)
    {
        // Started or proceeded typing, reset the typing timeout timer
        mTypingTimeoutTimer.reset();
    }

    if (mMeTyping != typing)
    {
        // Typing state is changed
        mMeTyping = typing;
        // So, should send current state
        mShouldSendTypingState = true;
        // In case typing is started, send state after some delay
        mTypingTimer.reset();
    }

    // Don't want to send typing indicators to multiple people, potentially too
    // much network traffic. Only send in person-to-person IMs.
    // <FS:Techwolf Lupindo> fsdata support
    //if ( mShouldSendTypingState && mDialog == IM_NOTHING_SPECIAL )
    if ( mShouldSendTypingState && mDialog == IM_NOTHING_SPECIAL && !(FSData::instance().isSupport(mOtherParticipantUUID) && FSData::instance().isAgentFlag(gAgentID, FSData::NO_SUPPORT)))
    // </FS:Techwolf Lupindo>
    {
        if (mMeTyping)
        {
            if ( mTypingTimer.getElapsedTimeF32() > 1.f )
            {
                // Still typing, send 'start typing' notification
                LLIMModel::instance().sendTypingState(mSessionID, mOtherParticipantUUID, true);
                mShouldSendTypingState = false;
                mMeTypingTimer.reset();
            }
        }
        else
        {
            // Send 'stop typing' notification immediately
            LLIMModel::instance().sendTypingState(mSessionID, mOtherParticipantUUID, false);
            mShouldSendTypingState = false;
        }
    }

    LLIMSpeakerMgr* speaker_mgr = LLIMModel::getInstance()->getSpeakerManager(mSessionID);
    if (speaker_mgr)
        speaker_mgr->setSpeakerTyping(gAgent.getID(), false);
}

void FSFloaterIM::processIMTyping(const LLUUID& from_id, bool typing)
{
    if (typing)
    {
        // other user started typing
        addTypingIndicator(from_id);
        mOtherTypingTimer.reset();
    }
    else
    {
        // other user stopped typing
        removeTypingIndicator(from_id);
    }
}

void FSFloaterIM::processAgentListUpdates(const LLSD& body)
{
    loadInitialInvitedIDs();

    uuid_vec_t joined_uuids;

    if (body.isMap() && body.has("agent_updates") && body["agent_updates"].isMap())
    {
        LLSD::map_const_iterator update_it;
        for (update_it = body["agent_updates"].beginMap();
            update_it != body["agent_updates"].endMap();
            ++update_it)
        {
            LLUUID agent_id(update_it->first);
            LLSD agent_data = update_it->second;

            if (agent_data.isMap())
            {
                // store the new participants in joined_uuids
                if (agent_data.has("transition") && agent_data["transition"].asString() == "ENTER")
                {
                    joined_uuids.push_back(agent_id);
                }

                // process the moderator mutes
                if (agent_id == gAgentID && agent_data.has("info") && agent_data["info"].has("mutes"))
                {
                    bool moderator_muted_text = agent_data["info"]["mutes"]["text"].asBoolean();
                    // libcrystalfrost: the input editor's state and label are published
                    mInputEnabled = !moderator_muted_text;
                    mTextMuted = moderator_muted_text;
                    std::string label;
                    if (moderator_muted_text)
                        label = LLTrans::getString("IM_muted_text_label");
                    else
                        label = LLTrans::getString("IM_to_label") + " " + LLIMModel::instance().getName(mSessionID);
                    mInputLabel = label;
                    publishSession();

                    if (moderator_muted_text)
                        LLNotificationsUtil::add("TextChatIsMutedByModerator");
                }
            }
        }
    }

    // the vectors need to be sorted for computing the intersection and difference
    std::sort(mInvitedParticipants.begin(), mInvitedParticipants.end());
    std::sort(joined_uuids.begin(), joined_uuids.end());

    uuid_vec_t intersection; // uuids of invited residents who have joined the conversation
    std::set_intersection(mInvitedParticipants.begin(), mInvitedParticipants.end(),
                          joined_uuids.begin(), joined_uuids.end(),
                          std::back_inserter(intersection));

    if (!intersection.empty())
    {
        sendParticipantsAddedNotification(intersection);
    }

    // Remove all joined participants from invited array.
    // The difference between the two vectors (the elements in mInvitedParticipants which are not in joined_uuids)
    // is placed at the beginning of mInvitedParticipants, then all other elements are erased.
    mInvitedParticipants.erase(std::set_difference(mInvitedParticipants.begin(), mInvitedParticipants.end(),
                                                   joined_uuids.begin(), joined_uuids.end(),
                                                   mInvitedParticipants.begin()),
                               mInvitedParticipants.end());
    publishParticipants(true);  // libcrystalfrost
}

void FSFloaterIM::sendParticipantsAddedNotification(const uuid_vec_t& uuids)
{
    std::string names_string;
    LLAvatarActions::buildResidentsString(uuids, names_string);
    LLStringUtil::format_map_t args;
    args["[NAME]"] = names_string;

    // libcrystalfrost: getString() reads floater_fs_im_session.xml's strings (the floater is not built)
    std::string text = cf::chat::floaterString("floater_fs_im_session.xml",
                                               uuids.size() > 1 ? "multiple_participants_added" : "participant_added");
    LLStringUtil::format(text, args);
    sendMsg(text);
}

void FSFloaterIM::updateChatHistoryStyle()
{
    // libcrystalfrost: mChatHistory->clear(); the renderer formats with the claimed settings, the lines are resent
    cf::chat::publishHistory(mSessionID, LLSD::emptyArray());
    mLastMessageIndex = -1;
    updateMessages();
}

void FSFloaterIM::handleChatHistoryStyleChanged(const LLSD& newvalue)
{
    // libcrystalfrost: every session (was LLFloaterReg::getFloaterList("fs_impanel")); CF-CUT(UI): the input editors'
    // fonts (the renderer's)
    for (auto& [id, imfloater] : sInstances)
    {
        imfloater->updateChatHistoryStyle();
    }
}

bool FSFloaterIM::isInviteAllowed() const
{
    return ( (IM_SESSION_CONFERENCE_START == mDialog)
             || (IM_SESSION_INVITE == mDialog && !gAgent.isInGroup(mSessionID))
             || mIsP2PChat);
}

bool FSFloaterIM::inviteToSession(const uuid_vec_t& ids)
{
    LLViewerRegion* region = gAgent.getRegion();
    bool is_region_exist = region != NULL;

    if (is_region_exist)
    {
        size_t count = ids.size();

        if (isInviteAllowed() && (count > 0))
        {
            LL_DEBUGS("FSFloaterIM") << "FSFloaterIM::inviteToSession() - inviting participants" << LL_ENDL;

            std::string url = region->getCapability("ChatSessionRequest");

            LLSD data;
            data["params"] = LLSD::emptyArray();
            for (size_t i = 0; i < count; ++i)
            {
                data["params"].append(ids[i]);
            }
            data["method"] = "invite";
            data["session-id"] = mSessionID;

            LLCoreHttpUtil::HttpCoroutineAdapter::callbackHttpPost( url, data );
        }
        else
        {
            LL_DEBUGS("FSFloaterIM") << "LLFloaterIMSession::inviteToSession -"
                                     << " no need to invite agents for "
                                     << mDialog << LL_ENDL;
            // successful add, because everyone that needed to get added
            // was added.
        }
    }

    return is_region_exist;
}

void FSFloaterIM::addTypingIndicator(const LLUUID& from_id)
{
    // We may have lost a "stop-typing" packet, don't add it twice
    if (from_id.notNull() && !mOtherTyping)
    {
        mOtherTyping = true;

        // Save and set new title
        mSavedTitle = mTitle;   // libcrystalfrost: getTitle()
        mTitle = (gSavedSettings.getBOOL("FSTypingChevronPrefix") ? "> " : "") + mTypingStart.getString();

        // Update speaker
        LLIMSpeakerMgr* speaker_mgr = LLIMModel::getInstance()->getSpeakerManager(mSessionID);
        if ( speaker_mgr )
        {
            speaker_mgr->setSpeakerTyping(from_id, true);
        }
        cf::chat::publishTyping(mSessionID, from_id, true);     // libcrystalfrost
        publishSession();
    }
}

void FSFloaterIM::removeTypingIndicator(const LLUUID& from_id)
{
    if (mOtherTyping)
    {
        mOtherTyping = false;

        // Revert the title to saved one
        mTitle = mSavedTitle;   // libcrystalfrost: setTitle(mSavedTitle);

        if (from_id.notNull())
        {
            // Update speaker
            LLIMSpeakerMgr* speaker_mgr = LLIMModel::getInstance()->getSpeakerManager(mSessionID);
            if ( speaker_mgr )
            {
                speaker_mgr->setSpeakerTyping(from_id, false);
            }
        }
        // Ansariel: Transplant of STORM-1975; Typing notifications are only sent in P2P sessions,
        //           so we can use mOtherParticipantUUID here and don't need LLIMInfo (Kitty said
        //           it's dangerous to use the stored LLIMInfo in LL's version!)
        else if (mDialog == IM_NOTHING_SPECIAL && mOtherParticipantUUID.notNull())
        {
            // Update speaker
            LLIMSpeakerMgr* speaker_mgr = LLIMModel::getInstance()->getSpeakerManager(mSessionID);
            if ( speaker_mgr )
            {
                speaker_mgr->setSpeakerTyping(mOtherParticipantUUID, false);
            }
        }
        cf::chat::publishTyping(mSessionID, from_id.notNull() ? from_id : mOtherParticipantUUID, false);  // libcrystalfrost
        publishSession();
    }
}

// static
void FSFloaterIM::closeHiddenIMToasts()
{
    class IMToastMatcher: public LLNotificationsUI::LLScreenChannel::Matcher
    {
    public:
        bool matches(const LLNotificationPtr notification) const
        {
            // "notifytoast" type of notifications is reserved for IM notifications
            return "notifytoast" == notification->getType();
        }
    };

    LLNotificationsUI::LLScreenChannel* channel = LLNotificationsUI::LLChannelManager::getNotificationScreenChannel();
    if (channel)
    {
        channel->closeHiddenToasts(IMToastMatcher());
    }
}
// static
void FSFloaterIM::confirmLeaveCallCallback(const LLSD& notification, const LLSD& response)
{
    S32 option = LLNotificationsUtil::getSelectedOption(notification, response);
    const LLSD& payload = notification["payload"];
    LLUUID session_id = payload["session_id"];
    bool snooze = payload["snooze"].asBoolean();

    FSFloaterIM* im_floater = findInstance(session_id);     // libcrystalfrost: the seam
    if (option == 0 && im_floater)
    {
        LLIMModel::LLIMSession* session = LLIMModel::instance().findIMSession(session_id);
        if (session)
        {
            if (snooze)
            {
                im_floater->confirmSnooze();
                return;
            }

            session->mCloseAction = LLIMModel::LLIMSession::CLOSE_DEFAULT;
        }
        im_floater->closeFloater();
    }

    return;
}

// static
bool FSFloaterIM::isChatMultiTab()
{
    // libcrystalfrost: the renderer's conversations window is always tabbed (FSChatWindow 1); Firestorm reads
    // FSChatWindow == 1 once per run here
    return true;
}

// static
void FSFloaterIM::initIMFloater()
{
    // This is called on viewer start up
    // init chat window type before user changed it in preferences
    isChatMultiTab();
}

//static
void FSFloaterIM::sRemoveTypingIndicator(const LLSD& data)
{
    LLUUID session_id = data["session_id"];
    if (session_id.isNull())
        return;

    LLUUID from_id = data["from_id"];
    if (gAgentID == from_id || LLUUID::null == from_id)
        return;

    FSFloaterIM* floater = FSFloaterIM::findInstance(session_id);
    if (!floater)
        return;

    if (IM_NOTHING_SPECIAL != floater->mDialog)
        return;

    floater->removeTypingIndicator();
}

void FSFloaterIM::onNewIMReceived(const LLUUID& session_id)
{
    if (isChatMultiTab())
    {
        if (FSFloaterIM::findInstance(session_id))
        {
            return;
        }

        FSFloaterIM* new_tab = FSFloaterIM::getInstance(session_id);

        EInstantMessage type{ IM_NOTHING_SPECIAL };
        LLIMModel::LLIMSession* session = LLIMModel::getInstance()->findIMSession(session_id);
        if (session)
        {
            type = session->mType;
        }

        FSFloaterIMContainer::getInstance()->addNewSession(new_tab, type);
    }
}

void FSFloaterIM::onClickCloseBtn(bool app_quitting)
{
    LLIMModel::LLIMSession* session = LLIMModel::instance().findIMSession(
                mSessionID);

    if (!session)
    {
        LL_WARNS("FSFloaterIM") << "Empty session." << LL_ENDL;
        return;
    }

    bool is_call_with_chat = session->isGroupSessionType()
            || session->isAdHocSessionType() || session->isP2PSessionType();

    LLVoiceChannel* voice_channel = LLIMModel::getInstance()->getVoiceChannel(mSessionID);

    if (is_call_with_chat && voice_channel != NULL && voice_channel->isActive())
    {
        LLSD payload;
        payload["session_id"] = mSessionID;
        payload["snooze"] = false;
        LLNotificationsUtil::add("ConfirmLeaveCall", LLSD(), payload, confirmLeaveCallCallback);
        return;
    }

    session->mCloseAction = LLIMModel::LLIMSession::CLOSE_DEFAULT;

    // libcrystalfrost: LLFloater::onClickCloseBtn() -> closeFloater()
    closeFloater(app_quitting);
}

// <FS:Zi> Viewer version popup
bool FSFloaterIM::enableViewerVersionCallback(const LLSD& notification,const LLSD& response)
{
    S32 option = LLNotificationsUtil::getSelectedOption(notification,response);

    bool result = false;
    if (option == 0)        // "yes"
    {
        result = true;
    }

    gSavedSettings.setBOOL("FSSupportGroupChatPrefix3", result);
    gSavedSettings.setBOOL("FSSupportGroupChatPrefixTesting", result);
    return result;
}
// </FS:Zi>

// <FS:CR> FIRE-11734
//static
void FSFloaterIM::processChatHistoryStyleUpdate(bool clean_messages /*= false*/)
{
    // libcrystalfrost: the seams (was LLFloaterReg::getFloaterList("fs_impanel") and "fs_nearby_chat")
    for (auto& [id, floater] : sInstances)
    {
        floater->reloadMessages(clean_messages);
    }

    FSFloaterNearbyChat* nearby_chat = FSFloaterNearbyChat::getInstance();
    if (nearby_chat)
    {
        nearby_chat->reloadMessages(clean_messages);
    }
}

void FSFloaterIM::initIMSession(const LLUUID& session_id)
{
    // Change the floater key to bind it to a new session.
    // libcrystalfrost: setKey(session_id) -> the seam's registry
    if (mSessionID != session_id)
    {
        auto it = sInstances.find(mSessionID);
        if (it != sInstances.end() && it->second == this)
        {
            sInstances.erase(it);
            sInstances[session_id] = this;
        }
    }

    mSessionID = session_id;
    LLIMModel::LLIMSession* session = LLIMModel::instance().findIMSession(mSessionID);

    if (session)
    {
        mIsP2PChat = session->isP2PSessionType();
        mSessionInitialized = session->mSessionInitialized;
        mDialog = session->mType;
    }
}

boost::signals2::connection FSFloaterIM::setIMFloaterShowedCallback(const floater_showed_signal_t::slot_type& cb)
{
    return FSFloaterIM::sIMFloaterShowedSignal.connect(cb);
}

void FSFloaterIM::onAddButtonClicked()
{
    // libcrystalfrost: the avatar picker is the renderer's (channel "avatar_picker"); CF-CUT(UI): its frustum origin,
    // the dependent floater and the transient group
    // libcrystalfrost: the picker is not a dependent floater that closes with this one (CF-CUT(UI) above): its callbacks
    // find this floater again by its session (it may be gone meanwhile) instead of binding `this`
    const LLUUID session_id = mSessionID;
    LLFloaterAvatarPicker* picker = LLFloaterAvatarPicker::show([session_id](const uuid_vec_t& uuids, const std::vector<LLAvatarName>&)
    {
        if (FSFloaterIM* floater = FSFloaterIM::findInstance(session_id))
        {
            floater->addSessionParticipants(uuids);
        }
    }, true, true, false, "fs_impanel");
    if (!picker)
    {
        return;
    }

    // Need to disable 'ok' button when selected users are already in conversation.
    picker->setOkBtnEnableCb([session_id](const uuid_vec_t& uuids) -> bool
    {
        FSFloaterIM* floater = FSFloaterIM::findInstance(session_id);
        return floater && floater->canAddSelectedToChat(uuids);
    });
}

bool FSFloaterIM::canAddSelectedToChat(const uuid_vec_t& uuids)
{
    if (!LLIMModel::instance().findIMSession(mSessionID)
        || mDialog == IM_SESSION_GROUP_START
        || (mDialog == IM_SESSION_INVITE && gAgent.isInGroup(mSessionID)))
    {
        return false;
    }

    if (mIsP2PChat)
    {
        // For a P2P session just check if we are not adding the other participant.

        for (const auto& uuid : uuids)
        {
            if (uuid == mOtherParticipantUUID)
            {
                return false;
            }
        }
    }

    return true;
}

void FSFloaterIM::addSessionParticipants(const uuid_vec_t& uuids)
{
    // libcrystalfrost: the picker's OK button would have been disabled (setOkBtnEnableCb) for these
    if (!canAddSelectedToChat(uuids))
    {
        return;
    }

    if (mIsP2PChat)
    {
        LLSD payload;
        LLSD args;

        LLNotificationsUtil::add("ConfirmAddingChatParticipants", args, payload,
                boost::bind(&FSFloaterIM::addP2PSessionParticipants, this, _1, _2, uuids));
    }
    else
    {
        if (findInstance(mSessionID))
        {
            // remember whom we have invited, to notify others later, when the invited ones actually join
            mInvitedParticipants.insert(mInvitedParticipants.end(), uuids.begin(), uuids.end());
        }

        inviteToSession(uuids);
    }
}

void FSFloaterIM::addP2PSessionParticipants(const LLSD& notification, const LLSD& response, const uuid_vec_t& uuids)
{
    S32 option = LLNotificationsUtil::getSelectedOption(notification, response);
    if (option != 0)
    {
        return;
    }

    LLVoiceChannel* voice_channel = LLIMModel::getInstance()->getVoiceChannel(mSessionID);

    // first check whether this is a voice session
    bool is_voice_call = voice_channel && voice_channel->isActive();

    uuid_vec_t temp_ids;
    uuid_vec_t invited_ids;

    // Add the initial participant of a P2P session
    temp_ids.push_back(mOtherParticipantUUID);
    temp_ids.insert(temp_ids.end(), uuids.begin(), uuids.end());

    LLUUID session_id = mSessionID;

    // then we can close the current session
    if (findInstance(mSessionID))
    {
        // remember whom we have invited, to notify others later, when the invited ones actually join
        std::copy(uuids.begin(), uuids.end(), std::back_inserter(mInvitedParticipants));
        std::copy(mInvitedParticipants.begin(), mInvitedParticipants.end(), std::back_inserter(invited_ids));

        // Ansariel: This will result in the floater actually being closed as opposed in CHUI!
        onClose(false);
    }

    // Start a new ad hoc voice call if we invite new participants to a P2P call,
    // or start a text chat otherwise.
    if (is_voice_call)
    {
        session_id = LLAvatarActions::startAdhocCall(temp_ids, session_id);
    }
    else
    {
        session_id = LLAvatarActions::startConference(temp_ids, session_id);
    }

    LLIMModel::LLIMSession* session = LLIMModel::instance().findIMSession(session_id);
    if (session)
    {
        session->mInitialInvitedIDs = invited_ids;
    }
}

void FSFloaterIM::loadInitialInvitedIDs()
{
    LLIMModel::LLIMSession* session = LLIMModel::instance().findIMSession(mSessionID);
    if (session && !session->mInitialInvitedIDs.empty())
    {
        mInvitedParticipants = session->mInitialInvitedIDs;
        session->mInitialInvitedIDs.clear();
    }
}

void FSFloaterIM::handleMinimized(bool minimized)
{
    // CF-CUT(UI): gConsole->removeSession / addSession (the renderer's console)
    if (!minimized)
    {
        updateMessages();
    }
}

uuid_vec_t FSFloaterIM::getSessionParticipants() const
{
    // libcrystalfrost: FSPanelChatControlPanel::getParticipants(): the session's speakers
    uuid_vec_t ids;
    if (LLIMSpeakerMgr* speaker_mgr = LLIMModel::getInstance()->getSpeakerManager(mSessionID))
    {
        LLSpeakerMgr::speaker_list_t speakers;
        speaker_mgr->getSpeakerList(&speakers, true);
        for (const auto& speaker : speakers)
        {
            if (speaker->mID != gAgentID && speaker->mType == LLSpeaker::SPEAKER_AGENT)
            {
                ids.push_back(speaker->mID);
            }
        }
    }
    else if (mOtherParticipantUUID.notNull())
    {
        ids.push_back(mOtherParticipantUUID);
    }
    return ids;
}

// libcrystalfrost: the session's description for the renderer (port/cf_chat_model.h "session")
LLSD FSFloaterIM::describe() const
{
    LLSD info;
    const LLIMModel::LLIMSession* session = LLIMModel::instance().findIMSession(mSessionID);
    if (session)
    {
        switch (session->mSessionType)
        {
            case LLIMModel::LLIMSession::P2P_SESSION:   info["type"] = "p2p"; break;
            case LLIMModel::LLIMSession::GROUP_SESSION: info["type"] = "group"; break;
            case LLIMModel::LLIMSession::ADHOC_SESSION: info["type"] = "adhoc"; break;
            default:                                    info["type"] = "none"; break;
        }
        info["dialog"] = (S32)session->mType;
        info["other_id"] = session->mOtherParticipantID;
        if (session->isGroupSessionType())
        {
            info["group_id"] = session->mOtherParticipantID.notNull() ? session->mOtherParticipantID : mSessionID;
        }
        info["unread"] = session->mNumUnread;
        info["participant_unread"] = session->mParticipantUnreadMessageCount;
        info["offline_msgs"] = session->mHasOfflineMessage;
        info["initialized"] = session->mSessionInitialized;
        info["text_possible"] = session->mTextIMPossible;
        info["session_name"] = session->mName;
    }
    info["name"] = mTitle;
    info["input_label"] = mInputLabel;
    info["input_enabled"] = mInputEnabled;
    info["text_muted"] = mTextMuted;
    const bool is_friend = LLAvatarActions::isFriend(mOtherParticipantUUID);
    info["is_friend"] = is_friend;
    info["online"] = is_friend && LLAvatarTracker::instance().isBuddyOnline(mOtherParticipantUUID);
    info["can_offer_tp"] = mIsP2PChat && mTeleportEnabled && LLAvatarActions::canOfferTeleport(mOtherParticipantUUID);
    info["can_request_tp"] = mIsP2PChat && LLAvatarActions::canRequestTeleport(mOtherParticipantUUID);
    info["can_add_friend"] = mIsP2PChat && mAddFriendEnabled;
    info["can_call"] = mCallEnabled;
    info["call_started"] = mCallStarted;
    info["can_snooze"] = mDialog == IM_SESSION_GROUP_START || (mDialog == IM_SESSION_INVITE && gAgent.isInGroup(mSessionID));
    info["can_invite"] = const_cast<FSFloaterIM*>(this)->canAddSelectedToChat(uuid_vec_t()) && isInviteAllowed();
    info["is_support_group"] = FSData::getInstance()->isFirestormGroup(mSessionID) && !FSData::getInstance()->isTestingGroup(mSessionID);
    info["is_testing_group"] = FSData::getInstance()->isTestingGroup(mSessionID);
    info["sysinfo_button"] = mSysinfoVisible;
    info["typing"] = mOtherTyping;
    info["typing_text"] = mOtherTyping ? mTypingStart.getString() : std::string();
    // FSFloaterIMContainer::draw()'s voice state indicator
    std::string voice_state = "none";
    if (mVoiceChannel && mVoiceChannel == LLVoiceChannel::getCurrentVoiceChannel())
    {
        if (mVoiceChannel->isActive())
        {
            voice_state = "connected";
        }
        else if (mVoiceChannel->getState() == LLVoiceChannel::STATE_ERROR)
        {
            voice_state = "error";
        }
        else
        {
            voice_state = "not_connected";
        }
    }
    info["voice_state"] = voice_state;
    return info;
}

void FSFloaterIM::publishSession()
{
    LLSD message;
    message["kind"] = "session";
    message["session"] = cf::chat::sessionKey(mSessionID);
    message["info"] = describe();
    cf::uimodel::publish(cf::chat::CHANNEL, message);
}

void FSFloaterIM::publishParticipants(bool force)
{
    LLIMSpeakerMgr* speaker_mgr = LLIMModel::getInstance()->getSpeakerManager(mSessionID);
    if (!speaker_mgr)
    {
        return;
    }
    LLSpeakerMgr::speaker_list_t speakers;
    speaker_mgr->getSpeakerList(&speakers, true);
    LLSD list = LLSD::emptyArray();
    for (const auto& speaker : speakers)
    {
        LLSD p;
        p["id"] = speaker->mID;
        p["name"] = speaker->mDisplayName;
        p["moderator"] = speaker->mIsModerator;
        p["typing"] = speaker->mTyping;
        p["text_muted"] = speaker->mModeratorMutedText;
        p["voice_muted"] = speaker->mModeratorMutedVoice;
        p["status"] = (S32)speaker->mStatus;
        p["has_spoken"] = speaker->mHasSpoken;
        p["type"] = (S32)speaker->mType;
        list.append(p);
    }
    const size_t hash = std::hash<std::string>()(ll_pretty_print_sd(list));
    if (!force && hash == mParticipantsHash)
    {
        return;
    }
    mParticipantsHash = hash;
    LLSD message;
    message["kind"] = "participants";
    message["session"] = cf::chat::sessionKey(mSessionID);
    message["list"] = list;
    cf::uimodel::publish(cf::chat::CHANNEL, message);
}

// fsfloaterim.cpp, verbatim but for the timer (see the header)
bool FSFloaterIM::handleDragAndDrop(S32 x, S32 y, MASK mask,
                           bool drop, EDragAndDropType cargo_type,
                           void *cargo_data, EAcceptance *accept,
                           std::string& tooltip_msg)
{
    if (cargo_type == DAD_PERSON)
    {
        if (dropPerson(static_cast<LLUUID*>(cargo_data), drop))
        {
            *accept = ACCEPT_YES_MULTI;
        }
        else
        {
            *accept = ACCEPT_NO;
        }
    }

    else if (mDialog == IM_NOTHING_SPECIAL)
    {
        LLToolDragAndDrop::handleGiveDragAndDrop(mOtherParticipantUUID, mSessionID, drop,
                                                 cargo_type, cargo_data, accept);
    }

    // handle case for dropping calling cards (and folders of calling cards) onto invitation panel for invites
    else if (isInviteAllowed() && !mIsP2PChat)
    {
        *accept = ACCEPT_NO;

        if (cargo_type == DAD_CALLINGCARD)
        {
            if (dropCallingCard((LLInventoryItem*)cargo_data, drop))
            {
                *accept = ACCEPT_YES_MULTI;
            }
        }
        else if (cargo_type == DAD_CATEGORY)
        {
            if (dropCategory((LLInventoryCategory*)cargo_data, drop))
            {
                *accept = ACCEPT_YES_MULTI;
            }
        }
    }
    return true;
}

bool FSFloaterIM::dropCallingCard(LLInventoryItem* item, bool drop)
{
    bool rv = true;
    if (item && item->getCreatorUUID().notNull())
    {
        uuid_vec_t ids;
        ids.push_back(item->getCreatorUUID());
        if (canAddSelectedToChat(ids))
        {
            if (drop)
            {
                mPendingParticipants.push_back(item->getCreatorUUID());
                // libcrystalfrost: no draw-time timer (FSFloaterIMTimer::tick): added at once
                addSessionParticipants(mPendingParticipants);
                mPendingParticipants.clear();
            }
        }
        else
        {
            rv = false;
        }
    }
    else
    {
        // set to false if creator uuid is null.
        rv = false;
    }
    return rv;
}

bool FSFloaterIM::dropCategory(LLInventoryCategory* category, bool drop)
{
    bool rv = true;
    if (category)
    {
        LLInventoryModel::cat_array_t cats;
        LLInventoryModel::item_array_t items;
        LLUniqueBuddyCollector buddies;
        gInventory.collectDescendentsIf(category->getUUID(),
                                        cats,
                                        items,
                                        LLInventoryModel::EXCLUDE_TRASH,
                                        buddies);
        auto count = items.size();
        if (count == 0)
        {
            rv = false;
        }
        else
        {
            uuid_vec_t ids;
            ids.reserve(count);
            for(S32 i = 0; i < count; ++i)
            {
                ids.push_back(items.at(i)->getCreatorUUID());
            }

            if (canAddSelectedToChat(ids))
            {
                if (drop)
                {
                    mPendingParticipants.insert(mPendingParticipants.end(), ids.begin(), ids.end());
                    // libcrystalfrost: no draw-time timer (FSFloaterIMTimer::tick): added at once
                    addSessionParticipants(mPendingParticipants);
                    mPendingParticipants.clear();
                }
            }
            else
            {
                rv = false;
            }
        }
    }
    return rv;
}

bool FSFloaterIM::dropPerson(LLUUID* person_id, bool drop)
{
    bool res = person_id && person_id->notNull();
    if (res)
    {
        uuid_vec_t ids;
        ids.push_back(*person_id);

        res = canAddSelectedToChat(ids);
        if (res && drop)
        {
            // these people will be added during the next draw() call
            // (so they can be added all at once)
            mPendingParticipants.push_back(*person_id);
            // libcrystalfrost: no draw-time timer (FSFloaterIMTimer::tick): added at once
            addSessionParticipants(mPendingParticipants);
            mPendingParticipants.clear();
        }
    }

    return res;
}
