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

// libcrystalfrost: a seam. Firestorm's IM floater is not built: the renderer draws the session's tab (port/cf_chat_model.h).
// This class keeps FSFloaterIM's non-drawing logic (message pulls and unread counts, typing in and out, the
// pre-init send queue, the send path, speakers, the server history request through findInstance, the session's
// buttons' actions) and publishes the session to the renderer. One instance per IM session, created when the
// session is added (Firestorm's tabbed mode: FSFloaterIMContainer::sessionAdded -> onNewIMReceived) and destroyed
// when it is removed. Its visibility and focus are the renderer's tab state. CF-CUT(UI): the widgets, docking,
// drag and drop (dropPerson/dropCallingCard/dropCategory: the renderer has no inventory drag yet), the emoji
// picker buttons, the chat options menu, the search floater.

#ifndef FS_FLOATERIM_H
#define FS_FLOATERIM_H

#include "llchat.h"
#include "llinventorytype.h"
#include "llui.h"   // EDragAndDropType, EAcceptance (libcrystalfrost: the drops)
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
    // fsfloaterim.cpp, verbatim but for the timer (libcrystalfrost: the renderer's drops on the session's tab reach these
    // through port/cf_dnd_give.cpp; FSFloaterIM is not a view here, so handleDragAndDrop is not an override)
    bool handleDragAndDrop(S32 x, S32 y, MASK mask, bool drop, EDragAndDropType cargo_type, void* cargo_data,
                           EAcceptance* accept, std::string& tooltip_msg);
    bool dropCallingCard(LLInventoryItem* item, bool drop);
    bool dropCategory(LLInventoryCategory* category, bool drop);
    bool dropPerson(LLUUID* person_id, bool drop);

    FSFloaterIM(const LLUUID& session_id);

    virtual ~FSFloaterIM();

    // libcrystalfrost: the renderer's tab state stands in for LLFloater's
    bool getVisible();
    bool hasFocus() const;
    bool isInVisibleChain() { return getVisible(); }
    bool isMinimized() const;
    bool isDocked() const { return false; }  // libcrystalfrost: no docked IM windows (CF-CUT(UI))
    static bool isVisible(const FSFloaterIM* floater);  // LLFloater::isVisible()
    LLSD getKey() const { return LLSD(mSessionID); }
    void closeFloater(bool app_quitting = false);
    void setVisible(bool visible);       // the renderer reported the tab (not) shown
    void setFocus(bool focus);           // asks the renderer to focus the tab's input
    void onFocusReceived();              // the renderer reported focus in / out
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
    void sendMsgFromInputEditor(EChatType type, const std::string& input_text);   // libcrystalfrost: the renderer's text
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

    // libcrystalfrost: the renderer's input and buttons
    void onInputEditorKeystroke(const std::string& text);   // the editor's text changed
    void onInputEditorFocusLost();
    void doToSelected(const LLSD& userdata);
    bool checkEnabled(const LLSD& userdata);
    void onClickCloseBtn(bool app_quitting = false);
    void onSysinfoButtonClicked();
    void onAddButtonClicked();
    // libcrystalfrost: the session description for the renderer ("session" in cf_chat_model.h)
    LLSD describe() const;
    void publishSession();
    void publishParticipants(bool force);
    // libcrystalfrost: every instance (the seam's own registry, not LLFloaterReg)
    typedef std::map<LLUUID, FSFloaterIM*> instance_map_t;
    static const instance_map_t& instances() { return sInstances; }
    static void destroyAll();
    // The session was removed: the seam leaves the registry now and is deleted at the next flush (LLFloater::
    // destroy() deletes a closed floater later, outside the close's call stack)
    void destroyLater();
    static void flushDestroyed();

protected:
    bool enableViewerVersionCallback(const LLSD& notification,const LLSD& response);        // <FS:Zi> Viewer version popup
    void postBuild();   // libcrystalfrost: LLFloater::postBuild's non-widget part, run by the constructor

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
    std::string mTitle;             // libcrystalfrost: LLFloater::getTitle() (the tab name the renderer shows)
    std::string mInputLabel;        // libcrystalfrost: the input editor's label
    bool mInputEnabled;             // libcrystalfrost: the input editor's enabled state (text possible, moderator mute)
    bool mTextMuted;                // libcrystalfrost: a moderator muted my text
    std::string mInputText;         // libcrystalfrost: the renderer's editor text (for "is empty" checks)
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
    bool mCallStarted;              // libcrystalfrost: updateButtons()' state (the end call / call buttons)
    bool mCallEnabled;              // libcrystalfrost: the call button's enabled state
    bool mTeleportEnabled;          // libcrystalfrost: the teleport button's enabled state
    bool mAddFriendEnabled;         // libcrystalfrost: the add friend button's enabled state
    bool mSysinfoVisible;           // libcrystalfrost: the sysinfo button panel

    uuid_vec_t mInvitedParticipants;
    uuid_vec_t mPendingParticipants;

    boost::signals2::connection mAvatarNameCacheConnection;
    boost::signals2::connection mSysinfoSettingConnection;

    FSFloaterIMTimer*   mIMFloaterTimer;

    bool mClosing;                  // libcrystalfrost: closeFloater() ran (LLFloater closes once)
    size_t mParticipantsHash;       // libcrystalfrost: the last "participants" published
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
