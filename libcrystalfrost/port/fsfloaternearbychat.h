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
    void setFocus(bool focus);

    void onHistoryButtonClicked();

    static bool isWordsName(const std::string& name);

    S32 getMessageArchiveLength() { return static_cast<S32>(mMessageArchive.size()); }

    static void stopChat();

    void handleMinimized(bool minimized);

    uuid_vec_t getSessionParticipants() const override;

    void setVisible(bool visible);
    void onFocusReceived();
    void onFocusLost();
    void onChatBoxFocusLost();
    void sendChat(const std::string& input_text, EChatType type, S32 spinner_channel);
    void onChatBoxKeystroke(const LLSD& in);
    void reset();

protected:
    void sendChatFromViewer(const std::string& utf8text, EChatType type, bool animate);

    static S32 sLastSpecialChatChannel;

private:
    std::vector<LLChat> mMessageArchive;

    S32 mNextLineId;
    S32 mSpinnerChannel;
};

#endif // FS_FLOATERNEARBYCHAT_H
