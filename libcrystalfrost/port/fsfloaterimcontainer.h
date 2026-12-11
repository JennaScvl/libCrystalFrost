/**
 * @file fsfloaterimcontainer.h
 * @brief Multifloater containing active IM sessions in separate tab container tabs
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

// Original file: llimfloatercontainer.h

// libcrystalfrost: a seam. The conversations window is the renderer's (port/cf_chat_model.h). This singleton keeps
// FSFloaterIMContainer's non-drawing logic: the IM session observer (a seam FSFloaterIM per session, removed with
// the session), the tab order (FSAutoOrderIMTabs: published as "tab_order"), the flashing sessions and tabs, the
// toolbar "chat" button flash, saving and restoring open IMs (FSRestoreOpenIMs). Its visibility and minimized state
// are the renderer's window state. CF-CUT(UI): the multifloater, tear-off, transparency, tab images.

#ifndef FS_FLOATERIMCONTAINER_H
#define FS_FLOATERIMCONTAINER_H

#include "llimview.h"
#include "llinstantmessage.h"

class FSFloaterIM;
class FSFloaterNearbyChat;
class LLAvatarName;

class FSFloaterIMContainer : public LLIMSessionObserver
{
public:
    FSFloaterIMContainer();
    virtual ~FSFloaterIMContainer();

    void onOpen(const LLSD& key);
    void onClose(bool app_quitting);

    // The tabs: "contacts" and "nearby" are locked first; sessions follow in Firestorm's order
    void addFloater(FSFloaterIM* floaterp, bool select_added_floater, EInstantMessage type);
    void removeFloater(FSFloaterIM* floaterp);
    bool hasFloater(const FSFloaterIM* floaterp) const;
    bool hasFloater(const FSFloaterNearbyChat* floaterp) const { return floaterp != nullptr; }  // libcrystalfrost: nearby chat is always the second tab

    void addNewSession(FSFloaterIM* floaterp, EInstantMessage type);

    static FSFloaterIMContainer* findInstance();
    static FSFloaterIMContainer* getInstance();

    // libcrystalfrost: the renderer's window state
    bool getVisible() const;
    bool isMinimized() const;
    bool hasFocus() const;
    void setVisible(bool b);    // the renderer reported the window shown / hidden
    void setMinimized(bool b);  // the renderer reported it (un)minimized
    void openFloater(const LLSD& key = LLSD());   // asks the renderer to show the window

    void onNewMessageReceived(const LLSD& msg);

    void sessionAdded(const LLUUID& session_id, const std::string& name, const LLUUID& other_participant_id, bool has_offline_msg) override;
    void sessionActivated(const LLUUID& session_id, const std::string& name, const LLUUID& other_participant_id) override {};
    void sessionVoiceOrIMStarted(const LLUUID& session_id) override {};
    void sessionRemoved(const LLUUID& session_id) override;
    void sessionIDUpdated(const LLUUID& old_session_id, const LLUUID& new_session_id) override;

    static void reloadEmptyFloaters();
    void initTabs();

    void addFlashingSession(const LLUUID& session_id);

    void tabOpen(const std::string& target, bool from_click);

    void startFlashingTab(const std::string& target, const std::string& message);

    // <FS:PP> Restore open IMs from previous session
    void saveOpenIMs();
    void restoreOpenIMs();
    static void restoreOpenIMSession(const LLUUID& other_participant_id, const LLAvatarName& av_name);
    // </FS:PP>

    // libcrystalfrost: the renderer's tab order ("tab_order")
    void publishTabOrder();
    // libcrystalfrost: logout (Firestorm's quit closes the container with app_quitting)
    void reset();

private:
    typedef std::map<LLUUID, FSFloaterIM*> avatarID_panel_map_t;
    avatarID_panel_map_t mSessions;
    std::vector<LLUUID> mTabs;          // libcrystalfrost: the session tabs in order (after the two locked tabs)
    boost::signals2::connection mNewMessageConnection;

    void checkFlashing();
    uuid_vec_t  mFlashingSessions;

    bool        mIsAddingNewSession;

    std::map<std::string, bool> mFlashingTabStates;
};

#endif // FS_FLOATERIMCONTAINER_H
