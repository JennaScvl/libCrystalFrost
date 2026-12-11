/**
 * @file fsfloaternearbychat.h
 * @brief Nearby chat history scrolling panel implementation
 *
 * $LicenseInfo:firstyear=2004&license=viewerlgpl$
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

// Original file: llfloaternearbychat.h

// libcrystalfrost: a seam. The nearby chat tab is the renderer's (port/cf_chat_model.h). This singleton keeps
// FSFloaterNearbyChat's non-drawing logic: addMessage (timestamps, the 200-line archive, logging to the chat log
// with FSShowIMInChatHistory / FSLogIMInChatHistory / antispam, the tab flash), loadHistory, reloadMessages, the
// send path of the tab's own input (OOC, /channel and the channel spinner, gestures, MU poses, chat type
// triggers), and publishes the lines. Its visibility and focus are the renderer's tab state.
// CF-CUT(UI): the widgets, the emoji panel, the chat options menu, the search floater, docking and tear-off.

#ifndef FS_FLOATERNEARBYCHAT_H
#define FS_FLOATERNEARBYCHAT_H

#include "llviewerchat.h"
#include "fschatparticipants.h"

class FSFloaterNearbyChat : public FSChatParticipants
{
public:
    FSFloaterNearbyChat();
    ~FSFloaterNearbyChat();

    /** @param archive true - to save a message to the chat history log */
    void addMessage(const LLChat& message, bool archive = true, const LLSD& args = LLSD());

    void openFloater(const LLSD& key);

    void         clearChatHistory();
    virtual void updateChatHistoryStyle();

    static void handleChatHistoryStyleChanged(const LLSD& newvalue);

    void loadHistory();
    void reloadMessages(bool clean_messages = false);

    static FSFloaterNearbyChat* findInstance();
    static FSFloaterNearbyChat* getInstance();

    void removeScreenChat();

    static bool isChatMultiTab();

    bool getVisible();
    bool hasFocus() const;
    bool isInVisibleChain() { return getVisible(); }
    void setFocus(bool focus);       // libcrystalfrost: asks the renderer to focus the tab's input

    void onHistoryButtonClicked();

    static bool isWordsName(const std::string& name);

    S32 getMessageArchiveLength() { return static_cast<S32>(mMessageArchive.size()); }

    static void stopChat();

    void handleMinimized(bool minimized);

    uuid_vec_t getSessionParticipants() const override;

    // libcrystalfrost: the renderer's tab and input
    void setVisible(bool visible);                     // the renderer reported the tab (not) shown
    void onFocusReceived();
    void onFocusLost();
    void onChatBoxFocusLost();
    void sendChat(const std::string& input_text, EChatType type, S32 spinner_channel);   // the tab's input
    void onChatBoxKeystroke(const LLSD& in);           // the tab's input changed (typing, predictions)
    void reset();                                      // logout: the archive and the line counter

protected:
    void sendChatFromViewer(const std::string& utf8text, EChatType type, bool animate);

    static S32 sLastSpecialChatChannel;

private:
    std::vector<LLChat> mMessageArchive;

    S32 mNextLineId;            // libcrystalfrost: the "id" of the next line published
    S32 mSpinnerChannel;        // libcrystalfrost: the renderer's channel spinner value (FSShowChatChannel)
};

#endif // FS_FLOATERNEARBYCHAT_H
