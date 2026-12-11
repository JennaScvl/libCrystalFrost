/**
 * @file fsfloaterimcontainer.cpp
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

// Original file: llimfloatercontainer.cpp
// libcrystalfrost: a seam (see fsfloaterimcontainer.h); edits are marked "libcrystalfrost:" / CF-CUT(UI).


#include "llviewerprecompiledheaders.h"

#include "fsfloaterimcontainer.h"

#include "cf_chat_model.h"
#include "cf_ui_model.h"
#include "fsfloatercontacts.h"
#include "fsfloaterim.h"
#include "fsfloaternearbychat.h"
#include "lltoolbarview.h"
#include "llurlregistry.h"
#include "llvoiceclient.h"

// <FS:PP> Restore open IMs from previous session
#include "llavatarnamecache.h"
#include "llimview.h"
#include "llsdutil.h"               // libcrystalfrost: upstream reaches these through other viewer headers
#include "llviewercontrol.h"        // libcrystalfrost
// </FS:PP>

//
// FSFloaterIMContainer
//
FSFloaterIMContainer::FSFloaterIMContainer()
:   mIsAddingNewSession(false)
{
    // CF-CUT(UI): mAutoResize, the transient floater group

    // Firstly add our self to IMSession observers, so we catch session events
    LLIMMgr::getInstance()->addSessionObserver(this);

    // libcrystalfrost: postBuild()'s non-widget part
    mNewMessageConnection = LLIMModel::instance().mNewMsgSignal.connect(boost::bind(&FSFloaterIMContainer::onNewMessageReceived, this, _1));
    // CF-CUT(UI): the tab rearrange callback, the voice state indicator timer (FSFloaterIM's "voice_state")
}

FSFloaterIMContainer::~FSFloaterIMContainer()
{
    mNewMessageConnection.disconnect();

    if (LLIMMgr::instanceExists())
    {
        LLIMMgr::getInstance()->removeSessionObserver(this);
    }
}

void FSFloaterIMContainer::initTabs()
{
    // If we're using multitabs, and we open up for the first time
    // Add localchat by default if it's not already on the screen somewhere else. -AO
    // libcrystalfrost: the renderer's window always has the contacts tab first and nearby chat second (Firestorm's
    // ContactsTornOff / ChatHistoryTornOff tear-offs are the renderer's); the seams are created here as Firestorm
    // creates the floaters.
    FSFloaterContacts::getInstance();
    FSFloaterNearbyChat::getInstance();
    publishTabOrder();
}

void FSFloaterIMContainer::onOpen(const LLSD& key)
{
    initTabs();
    // CF-CUT(UI): focusing the active tab (the renderer's)
}

void FSFloaterIMContainer::onClose(bool app_quitting)
{
    if (app_quitting)
    {
        saveOpenIMs(); // <FS:PP> Save open IM sessions before closing
        // libcrystalfrost: every tab's floater (was mTabContainer's panels)
        std::vector<FSFloaterIM*> floaters;
        for (const auto& [id, floater] : FSFloaterIM::instances())
        {
            floaters.push_back(floater);
        }
        for (FSFloaterIM* floater : floaters)
        {
            floater->onClose(app_quitting);
        }
    }
}

void FSFloaterIMContainer::addFloater(FSFloaterIM* floaterp,
                                    bool select_added_floater,
                                    EInstantMessage type)
{
    if (!floaterp)
        return;

    const LLUUID session_id = floaterp->getSessionID();

    // already here
    if (std::find(mTabs.begin(), mTabs.end(), session_id) != mTabs.end())
    {
        // libcrystalfrost: openFloater(floaterp->getKey()) -> the renderer shows the window
        openFloater(floaterp->getKey());
        return;
    }

    // CF-CUT(UI): the contacts and nearby chat floaters (locked tabs: the renderer's first two tabs)

    size_t insertion_point = mTabs.size();  // LLTabContainer::END

    if (mIsAddingNewSession)
    {
        if (gSavedSettings.getBOOL("FSAutoOrderIMTabs"))
        {
            const std::string order_priorities = gSavedSettings.getString("FSAutoOrderIMTabsPriorities");

            // sort order uses the ascii values for 0, 1 and 2, just to make it simpler to store as a string
            // and the values can be easily compared via greater or less than
            std::map<EInstantMessage, S32> sort_order;
            sort_order[IM_SESSION_GROUP_START] = order_priorities[0];
            sort_order[IM_SESSION_CONFERENCE_START] =  order_priorities[1];
            sort_order[IM_NOTHING_SPECIAL] = order_priorities[2];

            bool insert_at_top = gSavedSettings.getBOOL("FSAutoOrderIMTabsAtTop");

            if (type == IM_SESSION_INVITE)
            {
                // make sure group IMs are always the same value
                type = IM_SESSION_GROUP_START;
            }
            bool type_found{ false };

            size_t index;
            for (index = 0; index < mTabs.size(); index++)
            {
                const LLIMModel::LLIMSession* session = LLIMModel::getInstance()->findIMSession(mTabs[index]);
                if (!session)
                {
                    continue;
                }

                EInstantMessage session_type = session->mType;
                if (session_type == IM_SESSION_INVITE)
                {
                    // make sure group IMs are always the same value
                    session_type = IM_SESSION_GROUP_START;
                }

                if (session_type == type)
                {
                    if (insert_at_top)
                    {
                        break;
                    }
                    type_found = true;
                }
                else if (type_found)
                {
                    break;
                }
                else if (sort_order[session_type] < sort_order[type])
                {
                    break;
                }
            }

            insertion_point = index;
        }
    }
    // CF-CUT(UI): re-docking a torn off IM floater at its chiclet's place (no tear-off)

    mTabs.insert(mTabs.begin() + insertion_point, session_id);

    mSessions[session_id] = floaterp;
    publishTabOrder();
    // libcrystalfrost: select_added_floater: the renderer selects the new tab (FSFloaterIM::show() asks "open")
    // CF-CUT(UI): floaterp->mCloseSignal.connect(onCloseFloater) (focus handling; sessionRemoved removes the tab)
}

void FSFloaterIMContainer::addNewSession(FSFloaterIM* floaterp, EInstantMessage type)
{
    // Make sure we don't do some strange re-arranging if we add a new IM floater due to a new session
    mIsAddingNewSession = true;
    addFloater(floaterp, false, type);
    mIsAddingNewSession = false;
}

void FSFloaterIMContainer::removeFloater(FSFloaterIM* floaterp)
{
    if (!floaterp)
    {
        return;
    }
    mFlashingTabStates.erase(cf::chat::targetOf(floaterp->getSessionID()));
    mTabs.erase(std::remove(mTabs.begin(), mTabs.end(), floaterp->getSessionID()), mTabs.end());
    mSessions.erase(floaterp->getSessionID());
    publishTabOrder();
}

bool FSFloaterIMContainer::hasFloater(const FSFloaterIM* floaterp) const
{
    return floaterp && std::find(mTabs.begin(), mTabs.end(), floaterp->getSessionID()) != mTabs.end();
}

void FSFloaterIMContainer::onNewMessageReceived(const LLSD& msg)
{
    LLUUID session_id = msg["session_id"].asUUID();
    FSFloaterIM* floaterp = get_ptr_in_map(mSessions, session_id);

    // KC: Don't flash tab on friend status changes per setting
    // libcrystalfrost: "floaterp != current_floater": the session's tab is not the one shown
    if (floaterp && !floaterp->getVisible()
        && (gSavedSettings.getBOOL("FSIMChatFlashOnFriendStatusChange") || !msg.has("from_id") || msg["from_id"].asUUID().notNull()))
    {
        startFlashingTab(cf::chat::targetOf(session_id), msg["message"].asString());
    }
}

FSFloaterIMContainer* FSFloaterIMContainer::findInstance()
{
    // libcrystalfrost: the seam singleton (was LLFloaterReg "fs_im_container")
    return getInstance();
}

FSFloaterIMContainer* FSFloaterIMContainer::getInstance()
{
    static FSFloaterIMContainer* sInstance = nullptr;
    if (!sInstance)
    {
        sInstance = new FSFloaterIMContainer();
    }
    return sInstance;
}

bool FSFloaterIMContainer::getVisible() const
{
    return cf::chat::isVisible(cf::chat::TARGET_CONVERSATIONS);
}

bool FSFloaterIMContainer::isMinimized() const
{
    return cf::chat::isMinimized(cf::chat::TARGET_CONVERSATIONS);
}

bool FSFloaterIMContainer::hasFocus() const
{
    return cf::chat::hasFocus(cf::chat::TARGET_CONVERSATIONS);
}

void FSFloaterIMContainer::openFloater(const LLSD& key)
{
    cf::chat::requestOpen(cf::chat::TARGET_CONVERSATIONS, false, false);
}

void FSFloaterIMContainer::setVisible(bool b)
{
    // libcrystalfrost: the renderer reported the window (LLMultiFloater::setVisible())
    if (b)
    {
        mFlashingSessions.clear();
        checkFlashing();    // libcrystalfrost: the toolbar button stops flashing (LLToolBarView refreshes it in draw)
    }
}

void FSFloaterIMContainer::setMinimized(bool b)
{
    // libcrystalfrost: the visible tab's floater (was mTabContainer->getCurrentPanel())
    if (FSFloaterNearbyChat* nearby_floater = FSFloaterNearbyChat::findInstance(); nearby_floater && nearby_floater->getVisible())
    {
        nearby_floater->handleMinimized(b);
    }

    for (const auto& [id, im_floater] : FSFloaterIM::instances())
    {
        if (cf::chat::isVisible(cf::chat::targetOf(id)))
        {
            im_floater->handleMinimized(b);
        }
    }
}

//virtual
void FSFloaterIMContainer::sessionAdded(const LLUUID& session_id, const std::string& name, const LLUUID& other_participant_id, bool has_offline_msg)
{
    LLIMModel::LLIMSession* session = LLIMModel::getInstance()->findIMSession(session_id);
    if (!session)
        return;

    FSFloaterIM::onNewIMReceived(session_id);
}

//virtual
void FSFloaterIMContainer::sessionRemoved(const LLUUID& session_id)
{
    if (FSFloaterIM* iMfloater = FSFloaterIM::findInstance(session_id); iMfloater)     // libcrystalfrost: the seam
    {
        iMfloater->closeFloater();
        // libcrystalfrost: the closed floater is destroyed (LLFloater::closeFloater() -> destroy()) and its tab goes
        removeFloater(iMfloater);
        iMfloater->destroyLater();
    }
    cf::chat::publishSessionRemoved(session_id);    // libcrystalfrost

    uuid_vec_t::iterator found = std::find(mFlashingSessions.begin(), mFlashingSessions.end(), session_id);
    if (found != mFlashingSessions.end())
    {
        mFlashingSessions.erase(found);
        checkFlashing();
    }
}

// static
void FSFloaterIMContainer::reloadEmptyFloaters()
{
    // libcrystalfrost: the seams (was LLFloaterReg::getFloaterList("fs_impanel") and "fs_nearby_chat")
    for (const auto& [id, floater] : FSFloaterIM::instances())
    {
        if (floater && floater->getLastChatMessageIndex() == -1)
        {
            floater->reloadMessages(true);
        }
    }

    FSFloaterNearbyChat* nearby_chat = FSFloaterNearbyChat::findInstance();
    if (nearby_chat && nearby_chat->getMessageArchiveLength() == 0)
    {
        nearby_chat->reloadMessages(true);
    }
}

void FSFloaterIMContainer::addFlashingSession(const LLUUID& session_id)
{
    uuid_vec_t::iterator found = std::find(mFlashingSessions.begin(), mFlashingSessions.end(), session_id);
    if (found == mFlashingSessions.end())
    {
        mFlashingSessions.emplace_back(session_id);
    }

    checkFlashing();
}

void FSFloaterIMContainer::checkFlashing()
{
    if (gToolBarView)   // libcrystalfrost: the toolbars exist from the first login on
    {
        gToolBarView->flashCommand(LLCommandId("chat"), !mFlashingSessions.empty(), isMinimized());
    }
    cf::chat::flash(cf::chat::TARGET_CONVERSATIONS, !mFlashingSessions.empty());    // libcrystalfrost
}

void FSFloaterIMContainer::sessionIDUpdated(const LLUUID& old_session_id, const LLUUID& new_session_id)
{
    if (avatarID_panel_map_t::iterator found = mSessions.find(old_session_id); found != mSessions.end())
    {
        FSFloaterIM* floaterp = found->second;
        mSessions.erase(found);
        mSessions[new_session_id] = floaterp;
    }
    // libcrystalfrost: the tab is re-keyed; the renderer drops the old id and gets the new session
    std::replace(mTabs.begin(), mTabs.end(), old_session_id, new_session_id);
    cf::chat::publishSessionRemoved(old_session_id);
    if (FSFloaterIM* floater = FSFloaterIM::findInstance(new_session_id))
    {
        floater->publishSession();
    }
    publishTabOrder();
}

void FSFloaterIMContainer::tabOpen(const std::string& target, bool from_click)
{
    // CF-CUT(UI): LLEmojiHelper::instance().hideHelper(nullptr, true); (the renderer's emoji helper)

    mFlashingTabStates.erase(target);
    cf::chat::flash(target, false);     // libcrystalfrost
}

void FSFloaterIMContainer::startFlashingTab(const std::string& target, const std::string& message)
{
    const bool contains_mention = LLUrlRegistry::getInstance()->containsAgentMention(message);

    auto& [session_floater, is_alt_flashing] = *(mFlashingTabStates.try_emplace(target, false).first);
    is_alt_flashing = is_alt_flashing || contains_mention;

    // libcrystalfrost: LLMultiFloater::setFloaterFlashing(floater, true, is_alt_flashing) -> the renderer's tab
    cf::chat::flash(target, true, is_alt_flashing);
}

// <FS:PP> Restore open IMs from previous session
void FSFloaterIMContainer::saveOpenIMs()
{
    if (!gSavedSettings.getBOOL("FSRestoreOpenIMs"))
    {
        gSavedPerAccountSettings.setLLSD("FSLastOpenIMs", LLSD::emptyArray());
        return;
    }

    LLSD openIMs = LLSD::emptyArray();
    // libcrystalfrost: the session tabs in order (was mTabContainer's panels)
    for (const LLUUID& session_id : mTabs)
    {
        if (session_id.notNull())
        {
            if (auto session = LLIMModel::getInstance()->findIMSession(session_id); session && session->mSessionType == LLIMModel::LLIMSession::P2P_SESSION)
            {
                LLSD session_data = LLSD::emptyMap();
                session_data["other_participant_id"] = session->mOtherParticipantID;
                openIMs.append(session_data);
            }
        }
    }

    gSavedPerAccountSettings.setLLSD("FSLastOpenIMs", openIMs);
}

void FSFloaterIMContainer::restoreOpenIMs()
{
    LLSD openIMs = gSavedPerAccountSettings.getLLSD("FSLastOpenIMs");
    if (!openIMs.isArray() || openIMs.size() == 0)
    {
        return;
    }

    for (const auto& session_data : llsd::inArray(openIMs))
    {
        if (!session_data.isMap())
        {
            continue;
        }

        const LLUUID other_participant_id = session_data["other_participant_id"].asUUID();
        if (other_participant_id.isNull())
        {
            continue;
        }

        LLAvatarNameCache::get(other_participant_id, boost::bind(&FSFloaterIMContainer::restoreOpenIMSession, _1, _2));
    }
}

void FSFloaterIMContainer::restoreOpenIMSession(const LLUUID& other_participant_id, const LLAvatarName& av_name)
{
    if (other_participant_id.isNull())
    {
        return;
    }

    const LLUUID new_session_id = LLIMMgr::getInstance()->addSession(av_name.getDisplayName(), IM_NOTHING_SPECIAL, other_participant_id);
    if (new_session_id.isNull())
    {
        return;
    }

    FSFloaterIM* im_floater = FSFloaterIM::show(new_session_id);
    if (!im_floater)
    {
        return;
    }

    FSFloaterIMContainer* container = FSFloaterIMContainer::findInstance();
    if (container && !container->hasFloater(im_floater))    // libcrystalfrost: im_floater->getHost() != container
    {
        container->addFloater(im_floater, false, IM_NOTHING_SPECIAL);
    }
}
// </FS:PP>

void FSFloaterIMContainer::publishTabOrder()
{
    LLSD order = LLSD::emptyArray();
    order.append(cf::chat::TARGET_CONTACTS);
    order.append(cf::chat::TARGET_NEARBY);
    for (const LLUUID& session_id : mTabs)
    {
        order.append(session_id.asString());
    }
    LLSD message;
    message["kind"] = "tab_order";
    message["order"] = order;
    cf::uimodel::publish(cf::chat::CHANNEL, message);
}

void FSFloaterIMContainer::reset()
{
    mTabs.clear();
    mSessions.clear();
    mFlashingSessions.clear();
    mFlashingTabStates.clear();
    checkFlashing();
}

// EOF
