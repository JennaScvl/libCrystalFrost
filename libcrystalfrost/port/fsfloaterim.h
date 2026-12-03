/**
 * @file fsfloaterim.h
 * @brief LLIMFloater class definition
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

// Original file: llimfloater.h


#ifndef FS_FLOATERIM_H
#define FS_FLOATERIM_H

#include "llchat.h"
#include "llinventorytype.h"
#include "llui.h"
#include "llinstantmessage.h"
#include "lllogchat.h"
#include "llvoicechannel.h"
#include "llcallingcard.h"
#include "lleventtimer.h"
#include "fschatparticipants.h"

#include <map>

class FSFloaterIMTimer;
class LLInventoryItem;
class LLInventoryCategory;
class LLAvatarName;

typedef boost::signals2::signal<void(const LLUUID& session_id)> floater_showed_signal_t;

class FSFloaterIM : public LLVoiceClientStatusObserver, public LLFriendObserver, public FSChatParticipants
{
    LOG_CLASS(FSFloaterIM);
public:
    bool handleDragAndDrop(S32 x, S32 y, MASK mask, bool drop, EDragAndDropType cargo_type, void* cargo_data,
                           EAcceptance* accept, std::string& tooltip_msg);
    bool dropCallingCard(LLInventoryItem* item, bool drop);
    bool dropCategory(LLInventoryCategory* category, bool drop);
    bool dropPerson(LLUUID* person_id, bool drop);

    FSFloaterIM(const LLUUID& session_id);

    virtual ~FSFloaterIM();

    bool getVisible();
    bool hasFocus() const;
    bool isInVisibleChain() { return getVisible(); }
    bool isMinimized() const;
    bool isDocked() const { return false; }
    static bool isVisible(const FSFloaterIM* floater);
    LLSD getKey() const { return LLSD(mSessionID); }
    void closeFloater(bool app_quitting = false);
    void setVisible(bool visible);
    void setFocus(bool focus);
    void onFocusReceived();
    void onFocusLost();

    void onClose(bool app_quitting);
    void onSnooze();

    // Make IM conversion visible and update the message history
    static FSFloaterIM* show(const LLUUID& session_id);

    // Toggle panel specified by session_id
    // Returns true iff panel became visible
    static bool toggle(const LLUUID& session_id);

    static FSFloaterIM* findInstance(const LLUUID& session_id);

    static FSFloaterIM* getInstance(const LLUUID& session_id);

    void sessionInitReplyReceived(const LLUUID& im_session_id);

    // get new messages from LLIMModel
    void updateMessages();
    void reloadMessages(bool clean_messages = false);
    void sendMsgFromInputEditor(EChatType type, const std::string& input_text);
    void sendMsg(const std::string& msg);

    // callback for LLIMModel on new messages
    // route to specific floater if it is visible
    static void newIMCallback(const LLSD& data);

    //AO: Callbacks for voice handling formerly in llPanelImControlPanel
    void onVoiceChannelStateChanged(const LLVoiceChannel::EState& old_state, const LLVoiceChannel::EState& new_state);
    void onChange(EStatusType status, const LLSD& channelInfo, bool proximal) override;
    void updateButtons(bool is_call_started);
    void updateCallButton();
    void changed(U32 mask) override;

    void onVisibilityChange(bool new_visibility);
    void processIMTyping(const LLUUID& from_id, bool typing);
    void processAgentListUpdates(const LLSD& body);

    void updateChatHistoryStyle();
    static void handleChatHistoryStyleChanged(const LLSD& newvalue);

    static void processChatHistoryStyleUpdate(bool clean_messages = false);    // <FS:CR> FIRE-11734

    /**
     * Returns true if chat is displayed in multi tabbed floater
     *         false if chat is displayed in multiple windows
     */
    static bool isChatMultiTab();

    void initIMSession(const LLUUID& session_id);
    static void initIMFloater();

    //used as a callback on receiving new IM message
    static void sRemoveTypingIndicator(const LLSD& data);

    static void onNewIMReceived(const LLUUID& session_id);

    static boost::signals2::connection setIMFloaterShowedCallback(const floater_showed_signal_t::slot_type& cb);
    static floater_showed_signal_t sIMFloaterShowedSignal;

    S32 getLastChatMessageIndex() {return mLastMessageIndex;}

    LLVoiceChannel* getVoiceChannel() { return mVoiceChannel; }

    void loadInitialInvitedIDs();

    bool isP2PSessionType() const { return mIsP2PChat; }

    void handleMinimized(bool minimized);

    void timedUpdate();

    uuid_vec_t getSessionParticipants() const override;

    LLUUID getSessionID() const { return mSessionID; }

    void onInputEditorKeystroke(const std::string& text);
    void onInputEditorFocusLost();
    void doToSelected(const LLSD& userdata);
    bool checkEnabled(const LLSD& userdata);
    void onClickCloseBtn(bool app_quitting = false);
    void onSysinfoButtonClicked();
    void onAddButtonClicked();
    LLSD describe() const;
    void publishSession();
    void publishParticipants(bool force);
    typedef std::map<LLUUID, FSFloaterIM*> instance_map_t;
    static const instance_map_t& instances() { return sInstances; }
    static void destroyAll();
    void destroyLater();
    static void flushDestroyed();

protected:
    bool enableViewerVersionCallback(const LLSD& notification,const LLSD& response);        // <FS:Zi> Viewer version popup
    void postBuild();

private:
    // Update the window title, input field help text, etc.
    void updateSessionName(const std::string& ui_title, const std::string& ui_label);

    // For display name lookups for IM window titles
    void onAvatarNameCache(const LLUUID& agent_id, const LLAvatarName& av_name);
    void fetchAvatarName(LLUUID& agent_id);

    bool isInviteAllowed() const;
    bool inviteToSession(const uuid_vec_t& agent_ids);

    bool onSendSysinfo(const LLSD& notification,const LLSD& response);

    // connection to voice channel state change signal
    boost::signals2::connection mVoiceChannelStateChangeConnection;

    void            setTyping(bool typing);

    // Add the "User is typing..." indicator.
    void addTypingIndicator(const LLUUID& from_id);

    // Remove the "User is typing..." indicator.
    void removeTypingIndicator(const LLUUID& from_id = LLUUID::null);

    static void closeHiddenIMToasts();

    static void confirmLeaveCallCallback(const LLSD& notification, const LLSD& response);

    void sendParticipantsAddedNotification(const uuid_vec_t& uuids);

    void confirmSnooze();
    void snoozeDurationCallback(const LLSD& notification, const LLSD& response);
    void snooze(S32 duration = -1);

    bool canAddSelectedToChat(const uuid_vec_t& uuids);
    void addSessionParticipants(const uuid_vec_t& uuids);
    void addP2PSessionParticipants(const LLSD& notification, const LLSD& response, const uuid_vec_t& uuids);

    LLUUID mSessionID;
    S32 mLastMessageIndex;
    S32 mPendingMessages;

    EInstantMessage mDialog;
    LLUUID mOtherParticipantUUID;

    std::string mSavedTitle;
    std::string mTitle;
    std::string mInputLabel;
    bool mInputEnabled;
    bool mTextMuted;
    std::string mInputText;
    LLUIString mTypingStart;
    bool mMeTyping;
    bool mOtherTyping;
    bool mShouldSendTypingState;
    LLFrameTimer mTypingTimer;
    LLFrameTimer mTypingTimeoutTimer;
    LLFrameTimer mMeTypingTimer;
    LLFrameTimer mOtherTypingTimer;
    LLFrameTimer mRefreshNameTimer;

    bool mSessionInitialized;
    LLSD mQueuedMsgsForInit;

    bool mIsP2PChat;

    LLVoiceChannel* mVoiceChannel;
    bool mCallStarted;
    bool mCallEnabled;
    bool mTeleportEnabled;
    bool mAddFriendEnabled;
    bool mSysinfoVisible;

    uuid_vec_t mInvitedParticipants;
    uuid_vec_t mPendingParticipants;

    boost::signals2::connection mAvatarNameCacheConnection;
    boost::signals2::connection mSysinfoSettingConnection;

    FSFloaterIMTimer*   mIMFloaterTimer;

    bool mClosing;
    size_t mParticipantsHash;
    LLFrameTimer mParticipantsTimer;

    static instance_map_t sInstances;
    static std::vector<FSFloaterIM*> sDestroyed;
};

class FSFloaterIMTimer : public LLEventTimer
{
public:
    typedef std::function<void()> callback_t;

    FSFloaterIMTimer(callback_t callback);
    bool tick() override;

private:
    callback_t mCallback;
};

#endif  // FS_FLOATERIM_H
