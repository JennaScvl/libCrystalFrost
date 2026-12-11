/**
 * @file fsfloatercontacts.cpp
 * @brief Legacy contacts floater implementation
 *
 * $LicenseInfo:firstyear=2011&license=fsviewerlgpl$
 * Phoenix Firestorm Viewer Source Code
 * Copyright (C) 2013, The Phoenix Firestorm Project, Inc.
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
 * The Phoenix Firestorm Project, Inc., 1831 Oakwood Drive, Fairmont, Minnesota 56031-3225 USA
 * http://www.firestormviewer.org
 * $/LicenseInfo$
 */

// libcrystalfrost: a seam (see fsfloatercontacts.h). The bodies are Firestorm's; the scroll list's rows become the
// published friends ("contacts" channel) and are marked "libcrystalfrost:"; cut widget code is marked CF-CUT(UI).

#include "llviewerprecompiledheaders.h"

#include "fsfloatercontacts.h"

#include "cf_chat_model.h"
#include "cf_ui_model.h"
#include "fscommon.h"
#include "fsfavoritegroups.h"
#include "fsfloaterimcontainer.h"
#include "llagent.h"
#include "llavataractions.h"
#include "llfloateravatarpicker.h"
#include "llfloatergroupinvite.h"
#include "llgroupactions.h"
#include "llnotificationsutil.h"
#include "llslurl.h"
#include "llstartup.h"
#include "lltrans.h"
#include "llviewercontrol.h"
#include "llviewermenu.h"
#include "llvoiceclient.h"
#include "lggcontactsets.h"
#include "cf_group_model.h"     // libcrystalfrost: the group titles window
// [RLVa:KB] - @pay
#include "rlvactions.h"
// [/RLVa:KB]

//Maximum number of people you can select to do an operation on at once.
constexpr U32 MAX_FRIEND_SELECT = 20;
constexpr F32 RIGHTS_CHANGE_TIMEOUT = 5.f;

namespace
{
    std::string hexColor(const LLColor4& color)
    {
        LLColor4U c(color);
        return llformat("#%02X%02X%02X%02X", c.mV[0], c.mV[1], c.mV[2], c.mV[3]);
    }

    LLColor4 parseColor(const std::string& text)
    {
        LLColor4 color = LLColor4::white;
        unsigned int r = 255, g = 255, b = 255, a = 255;
        const char* s = text.c_str();
        if (*s == '#')
        {
            ++s;
        }
        if (sscanf(s, "%02x%02x%02x%02x", &r, &g, &b, &a) >= 3)
        {
            color.set(r / 255.f, g / 255.f, b / 255.f, a / 255.f);
        }
        return color;
    }

    uuid_vec_t idsOf(const LLSD& in)
    {
        uuid_vec_t ids;
        if (in.isArray())
        {
            for (LLSD::array_const_iterator it = in.beginArray(); it != in.endArray(); ++it)
            {
                ids.push_back(it->asUUID());
            }
        }
        else if (in.isDefined())
        {
            ids.push_back(in.asUUID());
        }
        return ids;
    }
}

//
// FSFloaterContacts
//

FSFloaterContacts::FSFloaterContacts()
    : LLEventTimer(300.f)
{
    LLAvatarTracker::instance().addObserver(this);
    // For notification when SIP online status changes.
    LLVoiceClient::addObserver(this);
    mContactSetChangedConnection = LGGContactSets::getInstance()->setContactSetChangeCallback(boost::bind(&FSFloaterContacts::onContactSetsChanged, this, _1));

    // libcrystalfrost: postBuild()'s non-widget part
    mRlvBehaviorCallbackConnection = gRlvHandler.setBehaviourCallback(boost::bind(&FSFloaterContacts::updateRlvRestrictions, this, _1));

    gSavedSettings.getControl("FSFriendListFullNameFormat")->getSignal()->connect(boost::bind(&FSFloaterContacts::onDisplayNameChanged, this));
    gSavedSettings.getControl("FSFriendListSortOrder")->getSignal()->connect(boost::bind(&FSFloaterContacts::sortFriendList, this));
    gSavedSettings.getControl("FSContactSetsColorizeFriends")->getSignal()->connect(boost::bind(&FSFloaterContacts::onDisplayNameChanged, this));
    // CF-CUT(UI): the column display mode listeners (the renderer claims FSFriendListColumnShow*)

    LLAvatarNameCache::getInstance()->addUseDisplayNamesCallback(boost::bind(&FSFloaterContacts::onDisplayNameChanged, this));

    // libcrystalfrost: the groups tab's LLGroupList listens for "new group" (LLGroupList::LLGroupList) and the
    // favourites (FSFavoriteGroups) changes
    gAgent.addListener(this, "new group");
    mFavoritesChangedConnection = FSFavoriteGroups::getInstance()->setFavoritesChangedCallback([this]() { publishGroups(); });
}

FSFloaterContacts::~FSFloaterContacts()
{
    // For notification when SIP online status changes.
    LLVoiceClient::removeObserver(this);
    LLAvatarTracker::instance().removeObserver(this);

    if (mContactSetChangedConnection.connected())
    {
        mContactSetChangedConnection.disconnect();
    }

    if (mRlvBehaviorCallbackConnection.connected())
    {
        mRlvBehaviorCallbackConnection.disconnect();
    }

    mFavoritesChangedConnection.disconnect();

    for (avatar_name_cb_t::iterator it = mAvatarNameCacheConnections.begin(); it != mAvatarNameCacheConnections.end(); ++it)
    {
        if (it->second.connected())
        {
            it->second.disconnect();
        }
    }
    mAvatarNameCacheConnections.clear();
}

bool FSFloaterContacts::tick()
{
    onDisplayNameChanged();
    return false;
}

bool FSFloaterContacts::handleEvent(LLPointer<LLOldEvents::LLEvent> event, const LLSD& userdata)
{
    // LLGroupList::handleEvent(): "new group" is sufficient because update_group_floaters always calls that on
    // group changes
    if (event->desc() == "new group")
    {
        publishGroups();
        return true;
    }
    return false;
}

void FSFloaterContacts::onOpen(const LLSD& key)
{
    // CF-CUT(UI): tear-off (ContactsTornOff): the renderer's contacts tab is in the conversations window
    openTab(key.asString());
}

void FSFloaterContacts::openTab(std::string_view name)
{
    // libcrystalfrost: childShowTab("friends_and_groups", ...) and showing the conversations window with the contacts
    // tab -> the renderer. CF-DEVIATION: the open request says what was asked for ("reason"); the renderer owns its
    // pages and picks one itself
    LLSD extra;
    if (name == "friends" || name == "groups" || name == "contact_sets")
    {
        extra["reason"] = std::string(name);
        if (name == "groups")
        {
            publishGroups();    // updateGroupButtons()
        }
    }
    else if (!name.empty())
    {
        return;
    }
    cf::chat::requestOpen(cf::chat::TARGET_CONTACTS, false, false, extra);
}

//static
FSFloaterContacts* FSFloaterContacts::findInstance()
{
    // libcrystalfrost: the seam singleton (was LLFloaterReg "imcontacts")
    return getInstance();
}

namespace
{
    FSFloaterContacts* sContactsInstance = nullptr;
}

//static
FSFloaterContacts* FSFloaterContacts::getInstance()
{
    if (!sContactsInstance)
    {
        sContactsInstance = new FSFloaterContacts();
    }
    return sContactsInstance;
}

// libcrystalfrost: library shutdown. The floater is destroyed before the avatar tracker (it removes itself as an
// observer); LLAvatarTracker's destructor deletes the observers still registered.
//static
void FSFloaterContacts::destroyInstance()
{
    delete sContactsInstance;
    sContactsInstance = nullptr;
}


//
// Friend actions
//

void FSFloaterContacts::onImButtonClicked()
{
    uuid_vec_t selected_uuids = mSelection;     // libcrystalfrost: getCurrentItemIDs(selected_uuids);
    if (selected_uuids.size() == 1)
    {
        // if selected only one person then start up IM
        LLAvatarActions::startIM(selected_uuids.front());
    }
    else if (selected_uuids.size() > 1)
    {
        // for multiple selection start up friends conference
        LLAvatarActions::startConference(selected_uuids);
    }
}

void FSFloaterContacts::onViewProfileButtonClicked()
{
    LLUUID id = mSelection.empty() ? LLUUID::null : mSelection.front();  // libcrystalfrost: getCurrentItemID()
    LLAvatarActions::showProfile(id);
}

void FSFloaterContacts::onTeleportButtonClicked()
{
    LLAvatarActions::offerTeleport(mSelection);
}

void FSFloaterContacts::onPayButtonClicked()
{
    if (LLUUID id = mSelection.empty() ? LLUUID::null : mSelection.front(); id.notNull())
    {
        LLAvatarActions::pay(id);
    }
}

void FSFloaterContacts::onDeleteFriendButtonClicked()
{
    uuid_vec_t selected_uuids = mSelection;

    if (selected_uuids.size() == 1)
    {
        LLAvatarActions::removeFriendDialog(selected_uuids.front());
    }
    else if (selected_uuids.size() > 1)
    {
        LLAvatarActions::removeFriendsDialog(selected_uuids);
    }
}

bool FSFloaterContacts::isItemsFreeOfFriends(const uuid_vec_t& uuids) const
{
    const LLAvatarTracker& av_tracker = LLAvatarTracker::instance();
    for (const auto& id : uuids)
    {
        if (av_tracker.isBuddy(id))
        {
            return false;
        }
    }
    return true;
}

// static
void FSFloaterContacts::onAvatarPicked(const uuid_vec_t& ids, const std::vector<LLAvatarName>& names)
{
    if (!names.empty() && !ids.empty())
    {
        // libcrystalfrost: the picker's OK button is disabled for friends (setOkBtnEnableCb(isItemsFreeOfFriends))
        if (!getInstance()->isItemsFreeOfFriends(ids))
        {
            return;
        }
        LLAvatarActions::requestFriendshipDialog(ids.front(), names.front().getCompleteName());
    }
}

void FSFloaterContacts::onAddFriendWizButtonClicked()
{
    // Show add friend wizard.
    LLFloaterAvatarPicker* picker = LLFloaterAvatarPicker::show(boost::bind(&FSFloaterContacts::onAvatarPicked, _1, _2), false, true, true, "imcontacts");
    // Need to disable 'ok' button when friend occurs in selection
    if (picker)
    {
        picker->setOkBtnEnableCb(boost::bind(&FSFloaterContacts::isItemsFreeOfFriends, this, _1));
    }
    // CF-CUT(UI): root_floater->addDependentFloater(picker);
}

//
// Group actions
//

void FSFloaterContacts::onGroupChatButtonClicked(const LLUUID& group_id)
{
    if (group_id.notNull())
    {
        LLGroupActions::startIM(group_id);
    }
}

void FSFloaterContacts::onGroupInfoButtonClicked(const LLUUID& group_id)
{
    LLGroupActions::show(group_id);
}

void FSFloaterContacts::onGroupActivateButtonClicked(const LLUUID& group_id)
{
    LLGroupActions::activate(group_id);
}

void FSFloaterContacts::onGroupFavoriteButtonClicked(const LLUUID& group_id)
{
    if (group_id.notNull())
    {
        FSFavoriteGroups::getInstance()->toggleFavorite(group_id);
        publishGroups();    // updateGroupButtons();
    }
}

void FSFloaterContacts::onGroupLeaveButtonClicked(const LLUUID& group_id)
{
    if (group_id.notNull())
    {
        LLGroupActions::leave(group_id);
    }
}

void FSFloaterContacts::onGroupCreateButtonClicked()
{
    LLGroupActions::createGroup();
}

void FSFloaterContacts::onGroupSearchButtonClicked()
{
    LLGroupActions::search();
}

void FSFloaterContacts::onGroupTitlesButtonClicked()
{
    // libcrystalfrost: LLFloaterReg::toggleInstance("fs_group_titles"); -> the renderer's group titles window
    // (FSFloaterGroupTitles, port/cf_group_windows.cpp)
    cf::group::showWindow("fs_group_titles", LLSD(), true);
}

void FSFloaterContacts::onGroupInviteButtonClicked(const LLUUID& group_id)
{
    if (group_id.notNull())
    {
        LLFloaterGroupInvite::showForGroup(group_id);
    }
}

void FSFloaterContacts::sortFriendList()
{
    // libcrystalfrost: the renderer sorts (FSFriendListSortOrder: online first, then display or user name); the
    // names it sorts by may have changed
    publishFriends();
}


//
// Friends list
//

void FSFloaterContacts::changed(U32 changed_mask)
{
    LLAvatarTracker& at = LLAvatarTracker::instance();

    switch (changed_mask)
    {
        case (LLFriendObserver::ADD | LLFriendObserver::ONLINE) :
            {
                // MAINT-5250 will cause this kind of mask being sent at login
                LLAvatarTracker::buddy_map_t all_buddies;
                at.copyBuddyList(all_buddies);

                for (const auto& [id, rel] :  all_buddies)
                {
                    addFriend(id);
                    if (at.isBuddyOnline(id))
                    {
                        const LLRelationship* info = at.getBuddyInfo(id);
                        updateFriendItem(id, info);
                    }
                }
                publishFriends();   // libcrystalfrost: the whole list
            }
            break;
        case LLFriendObserver::ADD:
            {
                for (const auto& id : at.getChangedIDs())
                {
                    addFriend(id);
                    publishFriend(id);  // libcrystalfrost
                }
            }
            break;
        case LLFriendObserver::REMOVE:
            {
                for (const auto& id : at.getChangedIDs())
                {
                    // libcrystalfrost: mFriendsList->deleteSingleItem(mFriendsList->getItemIndex(id));
                    mRows.erase(id);
                    mSelection.erase(std::remove(mSelection.begin(), mSelection.end(), id), mSelection.end());
                    LLSD message;
                    message["kind"] = "friend_removed";
                    message["id"] = id;
                    cf::uimodel::publish(cf::chat::CONTACTS_CHANNEL, message);
                }
            }
            break;
        case LLFriendObserver::POWERS:
            {
                --mNumRightsChanged;
                if (mNumRightsChanged > 0)
                {
                    mAllowRightsChange = false;
                }
                else
                {
                    mAllowRightsChange = true;
                }

                for (const auto& id : at.getChangedIDs())
                {
                    const LLRelationship* info = at.getBuddyInfo(id);
                    updateFriendItem(id, info);
                }
            }
            break;
        case LLFriendObserver::ONLINE:
            {
                for (const auto& id : at.getChangedIDs())
                {
                    const LLRelationship* info = at.getBuddyInfo(id);
                    updateFriendItem(id, info);
                }
            }
            break;
        default:;
    }

    updateFriendCount();
    refreshUI();
}

void FSFloaterContacts::addFriend(const LLUUID& agent_id)
{
    LLAvatarTracker& at = LLAvatarTracker::instance();
    const LLRelationship* relationInfo = at.getBuddyInfo(agent_id);

    if (!relationInfo)
    {
        return;
    }

    LLAvatarName av_name;
    if (!LLAvatarNameCache::get(agent_id, &av_name))
    {
        const LLRelationship* info = at.getBuddyInfo(agent_id);
        LLUUID request_id = LLUUID::generateNewID();
        mAvatarNameCacheConnections.try_emplace(request_id, LLAvatarNameCache::get(agent_id, boost::bind(&FSFloaterContacts::updateFriendItem, this, agent_id, info, request_id)));
    }

    // libcrystalfrost: the row (the element's checkbox columns; the name columns are describeFriend()'s)
    Row& row = mRows[agent_id];
    row.online = relationInfo->isRightGrantedTo(LLRelationship::GRANT_ONLINE_STATUS);
    row.map = relationInfo->isRightGrantedTo(LLRelationship::GRANT_MAP_LOCATION);
    row.modify = relationInfo->isRightGrantedTo(LLRelationship::GRANT_MODIFY_OBJECTS);
    row.enabled = true;
}

void FSFloaterContacts::onMapButtonClicked()
{
    if (LLUUID current_id = mSelection.empty() ? LLUUID::null : mSelection.front(); current_id.notNull() && is_agent_mappable(current_id))
    {
        LLAvatarActions::showOnMap(current_id);
    }
}

// propagate actual relationship to UI.
// Does not resort the UI list because it can be called frequently. JC
void FSFloaterContacts::updateFriendItem(const LLUUID& agent_id, const LLRelationship* info)
{
    if (!info)
    {
        return;
    }

    auto itemp = mRows.find(agent_id);  // libcrystalfrost: mFriendsList->getItem(agent_id)
    if (itemp == mRows.end())
    {
        return;
    }

    LLAvatarName av_name;
    if (!LLAvatarNameCache::get(agent_id, &av_name))
    {
        LLUUID request_id = LLUUID::generateNewID();
        mAvatarNameCacheConnections.try_emplace(request_id, LLAvatarNameCache::get(agent_id, boost::bind(&FSFloaterContacts::updateFriendItem, this, agent_id, info, request_id)));
    }

    // libcrystalfrost: the status icon, the name columns, the colour and the bold font of online friends are
    // describeFriend()'s ("online", "online_sip", "name", "display", "user", "color")
    itemp->second.online = info->isRightGrantedTo(LLRelationship::GRANT_ONLINE_STATUS);
    itemp->second.map = info->isRightGrantedTo(LLRelationship::GRANT_MAP_LOCATION);
    itemp->second.modify = info->isRightGrantedTo(LLRelationship::GRANT_MODIFY_OBJECTS);

    // enable this item, in case it was disabled after user input
    itemp->second.enabled = true;
    publishFriend(agent_id);
}

void FSFloaterContacts::updateFriendItem(const LLUUID& agent_id, const LLRelationship* relationship, const LLUUID& request_id)
{
    disconnectAvatarNameCacheConnection(request_id);
    updateFriendItem(agent_id, relationship);
}

void FSFloaterContacts::refreshRightsChangeList()
{
    // libcrystalfrost: folded into refreshUI()'s "buttons" (im, offer_tp)
}

void FSFloaterContacts::refreshUI()
{
    // libcrystalfrost: the friends tab's button states for the renderer's selection ("buttons")
    const uuid_vec_t& friends = mSelection;
    size_t num_selected = friends.size();

    bool single_selected = false;
    bool multiple_selected = false;
    if (num_selected > 0)
    {
        single_selected = true;
        multiple_selected = (num_selected > 1);
    }

    LLSD buttons;
    //Options that can only be performed with one friend selected
    buttons["profile"] = single_selected && !multiple_selected;

    //Options that can be performed with up to MAX_FRIEND_SELECT friends selected
    //(single_selected will always be true in this situations)
    buttons["remove"] = single_selected;
    buttons["im"] = single_selected;

    bool mappable = false;
    bool payable = false;
    if (single_selected)
    {
        LLUUID av_id = friends.front();
        mappable = (single_selected && !multiple_selected && av_id.notNull() && is_agent_mappable(av_id));
        payable = (single_selected && !multiple_selected && av_id.notNull() && RlvActions::canPayAvatar(av_id));
    }
    buttons["map"] = mappable && !gRlvHandler.hasBehaviour(RLV_BHVR_SHOWWORLDMAP);
    buttons["pay"] = payable;

    // refreshRightsChangeList()
    bool can_offer_teleport = num_selected >= 1;
    bool selected_friends_online = true;

    const LLRelationship* friend_status = nullptr;
    for (const auto& id : friends)
    {
        friend_status = LLAvatarTracker::instance().getBuddyInfo(id);
        if (friend_status)
        {
            if (!friend_status->isOnline())
            {
                can_offer_teleport = false;
                selected_friends_online = false;
            }
            else
            {
                if (gRlvHandler.hasBehaviour(RLV_BHVR_SHOWLOC) &&
                    !gRlvHandler.isException(RLV_BHVR_TPLURE, id, ERlvExceptionCheck::Permissive) &&
                    !friend_status->isRightGrantedTo(LLRelationship::GRANT_MAP_LOCATION))
                {
                    can_offer_teleport = false;
                }
            }
        }
        else // missing buddy info, don't allow any operations
        {
            can_offer_teleport = false;
        }
    }

    if (num_selected == 0) // nothing selected
    {
        buttons["im"] = false;
        buttons["offer_tp"] = false;
    }
    else // we have at least one friend selected...
    {
        // only allow IMs to groups when everyone in the group is online
        // to be consistent with context menus in inventory and because otherwise
        // offline friends would be silently dropped from the session
        buttons["im"] = selected_friends_online || num_selected == 1;
        buttons["offer_tp"] = can_offer_teleport;
    }

    LLSD selection = LLSD::emptyArray();
    for (const auto& id : friends)
    {
        selection.append(id);
    }
    buttons["kind"] = "buttons";
    buttons["selection"] = selection;
    cf::uimodel::publish(cf::chat::CONTACTS_CHANNEL, buttons);
}

void FSFloaterContacts::updateFriendCount()
{
    // libcrystalfrost: the count is the "friends" list's "count" (mFriendsCountTb's COUNT)
}

void FSFloaterContacts::onSelectName()
{
    refreshUI();
    // check to see if rights have changed
    applyRightsToFriends();
}

void FSFloaterContacts::confirmModifyRights(const rights_map_t& ids, EGrantRevoke command)
{
    if (ids.empty())
    {
        return;
    }

    LLSD args;
    rights_map_t* rights = new rights_map_t(ids);

    // for single friend, show their name
    if (ids.size() == 1)
    {
        args["NAME"] = LLSLURL("agent", ids.begin()->first, "completename").getSLURLString();
        if (command == GRANT)
        {
            LLNotificationsUtil::add("GrantModifyRights",
                args,
                LLSD(),
                boost::bind(&FSFloaterContacts::modifyRightsConfirmation, this, _1, _2, rights));
        }
        else
        {
            LLNotificationsUtil::add("RevokeModifyRights",
                args,
                LLSD(),
                boost::bind(&FSFloaterContacts::modifyRightsConfirmation, this, _1, _2, rights));
        }
    }
    else
    {
        if (command == GRANT)
        {
            LLNotificationsUtil::add("GrantModifyRightsMultiple",
                args,
                LLSD(),
                boost::bind(&FSFloaterContacts::modifyRightsConfirmation, this, _1, _2, rights));
        }
        else
        {
            LLNotificationsUtil::add("RevokeModifyRightsMultiple",
                args,
                LLSD(),
                boost::bind(&FSFloaterContacts::modifyRightsConfirmation, this, _1, _2, rights));
        }
    }
}

bool FSFloaterContacts::modifyRightsConfirmation(const LLSD& notification, const LLSD& response, rights_map_t* rights)
{
    mRightsChangeNotificationTriggered = false;

    if (S32 option = LLNotificationsUtil::getSelectedOption(notification, response); 0 == option)
    {
        sendRightsGrant(*rights);
    }
    else
    {
        // need to resync view with model, since user cancelled operation
        rights_map_t::iterator rights_it;
        for (rights_it = rights->begin(); rights_it != rights->end(); ++rights_it)
        {
            const LLRelationship* info = LLAvatarTracker::instance().getBuddyInfo(rights_it->first);
            updateFriendItem(rights_it->first, info);
        }
    }
    refreshUI();

    delete rights;
    return false;
}

void FSFloaterContacts::applyRightsToFriends()
{
    if (mRightsChangeNotificationTriggered)
    {
        return;
    }

    bool rights_changed = false;

    // store modify rights separately for confirmation
    rights_map_t rights_updates;

    bool need_confirmation = false;
    EGrantRevoke confirmation_type = GRANT;

    // this assumes that changes only happened to selected items
    for (const LLUUID& id : mSelection)     // libcrystalfrost: mFriendsList->getAllSelected()
    {
        auto item = mRows.find(id);
        if (item == mRows.end())
        {
            continue;
        }
        const LLRelationship* buddy_relationship = LLAvatarTracker::instance().getBuddyInfo(id);
        if (!buddy_relationship)
        {
            continue;
        }

        bool show_online_staus = item->second.online;
        bool show_map_location = item->second.map;
        bool allow_modify_objects = item->second.modify;

        S32 rights = buddy_relationship->getRightsGrantedTo();
        if (buddy_relationship->isRightGrantedTo(LLRelationship::GRANT_ONLINE_STATUS) != show_online_staus)
        {
            rights_changed = true;
            if (show_online_staus)
            {
                rights |= LLRelationship::GRANT_ONLINE_STATUS;
            }
            else
            {
                // ONLINE_STATUS necessary for MAP_LOCATION
                rights &= ~LLRelationship::GRANT_ONLINE_STATUS;
                rights &= ~LLRelationship::GRANT_MAP_LOCATION;
                // propagate rights constraint to UI
                item->second.map = false;
            }
        }
        if (buddy_relationship->isRightGrantedTo(LLRelationship::GRANT_MAP_LOCATION) != show_map_location)
        {
            rights_changed = true;
            if (show_map_location)
            {
                // ONLINE_STATUS necessary for MAP_LOCATION
                rights |= LLRelationship::GRANT_MAP_LOCATION;
                rights |= LLRelationship::GRANT_ONLINE_STATUS;
                item->second.online = false;
            }
            else
            {
                rights &= ~LLRelationship::GRANT_MAP_LOCATION;
            }
        }

        // now check for change in modify object rights, which requires confirmation
        if (buddy_relationship->isRightGrantedTo(LLRelationship::GRANT_MODIFY_OBJECTS) != allow_modify_objects)
        {
            rights_changed = true;
            need_confirmation = true;

            if (allow_modify_objects)
            {
                rights |= LLRelationship::GRANT_MODIFY_OBJECTS;
                confirmation_type = GRANT;
            }
            else
            {
                rights &= ~LLRelationship::GRANT_MODIFY_OBJECTS;
                confirmation_type = REVOKE;
            }
        }

        if (rights_changed)
        {
            rights_updates.insert(std::make_pair(id, rights));
            // disable these ui elements until response from server
            // to avoid race conditions
            item->second.enabled = false;
        }
        publishFriend(id);  // libcrystalfrost: the row's state as the UI now shows it
    }

    // separately confirm grant and revoke of modify rights
    if (need_confirmation)
    {
        confirmModifyRights(rights_updates, confirmation_type);
        mRightsChangeNotificationTriggered = true;
    }
    else
    {
        sendRightsGrant(rights_updates);
    }
}

void FSFloaterContacts::sendRightsGrant(const rights_map_t& ids)
{
    if (ids.empty())
    {
        return;
    }

    LLMessageSystem* msg = gMessageSystem;
    if (!msg)
    {
        return; // libcrystalfrost: no session
    }

    // setup message header
    msg->newMessageFast(_PREHASH_GrantUserRights);
    msg->nextBlockFast(_PREHASH_AgentData);
    msg->addUUID(_PREHASH_AgentID, gAgentID);
    msg->addUUID(_PREHASH_SessionID, gAgentSessionID);

    for (const auto& [id, rights] : ids)
    {
        msg->nextBlockFast(_PREHASH_Rights);
        msg->addUUID(_PREHASH_AgentRelated, id);
        msg->addS32(_PREHASH_RelatedRights, rights);
    }

    mNumRightsChanged = ids.size();
    gAgent.sendReliableMessage();
}

void FSFloaterContacts::updateRlvRestrictions(ERlvBehaviour behavior)
{
    if (behavior == RLV_BHVR_SHOWLOC ||
        behavior == RLV_BHVR_SHOWWORLDMAP ||
        behavior == RLV_BHVR_PAY)
    {
        refreshUI();
    }
}

void FSFloaterContacts::onDisplayNameChanged()
{
    // libcrystalfrost: every row's names and colour (the whole list again)
    bool all_known = true;
    for (const auto& [id, row] : mRows)
    {
        LLAvatarName av_name;
        if (!LLAvatarNameCache::get(id, &av_name))
        {
            all_known = false;
            LLUUID request_id = LLUUID::generateNewID();
            mAvatarNameCacheConnections.try_emplace(request_id, LLAvatarNameCache::get(id, boost::bind(&FSFloaterContacts::setDirtyNames, this, request_id)));
        }
    }
    mDirtyNames = !all_known && mDirtyNames;
    publishFriends();
}

std::string FSFloaterContacts::getFullName(const LLAvatarName& av_name) const
{
    if (av_name.isDisplayNameDefault() || !gSavedSettings.getBOOL("UseDisplayNames"))
    {
        return av_name.getUserNameForDisplay();
    }

    if (gSavedSettings.getS32("FSFriendListFullNameFormat"))
    {
        // Display name (Username)
        return llformat("%s (%s)", av_name.getDisplayName().c_str(), av_name.getUserNameForDisplay().c_str());
    }
    else
    {
        // Username (Display name)
        return llformat("%s (%s)", av_name.getUserNameForDisplay().c_str(), av_name.getDisplayName().c_str());
    }
}

void FSFloaterContacts::setDirtyNames(const LLUUID& request_id)
{
    disconnectAvatarNameCacheConnection(request_id);
    mDirtyNames = true;
    // libcrystalfrost: draw() refreshes the names when they are dirty; the seam does it now
    publishFriends();
}

void FSFloaterContacts::disconnectAvatarNameCacheConnection(const LLUUID& request_id)
{
    if (avatar_name_cb_t::iterator found = mAvatarNameCacheConnections.find(request_id); found != mAvatarNameCacheConnections.end())
    {
        LLAvatarNameCache::callback_connection_t& conn = found->second;
        if (conn.connected())
        {
            conn.disconnect();
        }
        mAvatarNameCacheConnections.erase(found);
    }
}

void FSFloaterContacts::onContactSetsChanged(LGGContactSets::EContactSetUpdate type)
{
    if (type == LGGContactSets::UPDATED_LISTS || type == LGGContactSets::UPDATED_MEMBERS)
    {
        onDisplayNameChanged();
    }
    publishSets();  // libcrystalfrost
}

// ---- libcrystalfrost: the renderer's contacts tab ----

LLSD FSFloaterContacts::describeFriend(const LLUUID& agent_id) const
{
    LLSD f;
    f["id"] = agent_id;
    const LLRelationship* info = LLAvatarTracker::instance().getBuddyInfo(agent_id);
    LLAvatarName av_name;
    LLAvatarNameCache::get(agent_id, &av_name);
    // addFriend()'s columns
    f["user"] = av_name.getUserNameForDisplay();
    f["display"] = av_name.getDisplayName();
    f["name"] = getFullName(av_name);
    const bool online = info && info->isOnline();
    f["online"] = online;
    f["online_sip"] = LLVoiceClient::getInstance()->isOnlineSIP(agent_id);
    LLSD given;
    LLSD received;
    auto row = mRows.find(agent_id);
    given["online"] = row != mRows.end() ? row->second.online : (info && info->isRightGrantedTo(LLRelationship::GRANT_ONLINE_STATUS));
    given["map"] = row != mRows.end() ? row->second.map : (info && info->isRightGrantedTo(LLRelationship::GRANT_MAP_LOCATION));
    given["modify"] = row != mRows.end() ? row->second.modify : (info && info->isRightGrantedTo(LLRelationship::GRANT_MODIFY_OBJECTS));
    received["online"] = info && info->isRightGrantedFrom(LLRelationship::GRANT_ONLINE_STATUS);
    received["map"] = info && info->isRightGrantedFrom(LLRelationship::GRANT_MAP_LOCATION);
    received["modify"] = info && info->isRightGrantedFrom(LLRelationship::GRANT_MODIFY_OBJECTS);
    f["rights_given"] = given;
    f["rights_received"] = received;
    f["pending"] = row != mRows.end() && !row->second.enabled;
    f["serial"] = info ? info->getChangeSerialNum() : 0;
    // updateFriendItemColor()
    LLColor4 name_color;
    f["color"] = LGGContactSets::getInstance()->hasFriendColorThatShouldShow(agent_id, ContactSetType::FRIENDS, name_color) ? hexColor(name_color) : std::string();
    LLSD sets = LLSD::emptyArray();
    for (const std::string& set : LGGContactSets::getInstance()->getFriendSets(agent_id))
    {
        sets.append(set);
    }
    f["sets"] = sets;
    if (LGGContactSets::getInstance()->hasPseudonym(agent_id))
    {
        f["pseudonym"] = LGGContactSets::getInstance()->getPseudonym(agent_id);
    }
    return f;
}

void FSFloaterContacts::publishFriend(const LLUUID& agent_id)
{
    LLSD message;
    message["kind"] = "friend";
    message["friend"] = describeFriend(agent_id);
    cf::uimodel::publish(cf::chat::CONTACTS_CHANNEL, message);
}

void FSFloaterContacts::publishFriends()
{
    LLSD list = LLSD::emptyArray();
    for (const auto& [id, row] : mRows)
    {
        list.append(describeFriend(id));
    }
    LLSD message;
    message["kind"] = "friends";
    message["list"] = list;
    message["count"] = (S32)mRows.size();
    cf::uimodel::publish(cf::chat::CONTACTS_CHANNEL, message);
}

void FSFloaterContacts::publishGroups()
{
    // LLGroupList::refresh() (for the agent) and FSFloaterContacts::updateGroupButtons()
    struct Entry
    {
        const LLGroupData* data;
        bool favorite;
    };
    std::vector<Entry> entries;
    for (const LLGroupData& group_data : gAgent.mGroups)
    {
        entries.push_back({ &group_data, FSFavoriteGroups::getInstance()->isFavorite(group_data.mID) });
    }
    // LLGroupComparator: favourites first, then by upper-cased name
    std::sort(entries.begin(), entries.end(), [](const Entry& a, const Entry& b)
    {
        if (a.favorite != b.favorite)
        {
            return a.favorite > b.favorite;
        }
        std::string name1 = a.data->mName;
        std::string name2 = b.data->mName;
        LLStringUtil::toUpper(name1);
        LLStringUtil::toUpper(name2);
        return name1 < name2;
    });
    LLSD list = LLSD::emptyArray();
    for (const Entry& e : entries)
    {
        const LLUUID& group_id = e.data->mID;
        LLSD g;
        g["id"] = group_id;
        g["name"] = e.data->mName;
        g["favorite"] = e.favorite;
        g["insignia"] = e.data->mInsigniaID;
        g["contribution"] = e.data->mContribution;
        g["accept_notices"] = e.data->mAcceptNotices;
        g["list_in_profile"] = e.data->mListInProfile;
        g["can_chat"] = gAgent.hasPowerInGroup(group_id, GP_SESSION_JOIN);
        g["can_invite"] = gAgent.hasPowerInGroup(group_id, GP_MEMBER_INVITE);
        g["can_eject"] = gAgent.hasPowerInGroup(group_id, GP_MEMBER_EJECT);
        g["powers"] = llformat("%016llx", (unsigned long long)e.data->mPowers);
        list.append(g);
    }
    LLSD message;
    message["kind"] = "groups";
    message["list"] = list;
    message["active"] = gAgent.getGroupID();
    message["max_groups"] = gMaxAgentGroups;
    message["count_text"] = FSCommon::populateGroupCount();
    message["can_create"] = (!gMaxAgentGroups) || (gAgent.mGroups.size() < (size_t)gMaxAgentGroups);
    message["none_label"] = LLTrans::getString("GroupsNone");
    cf::uimodel::publish(cf::chat::CONTACTS_CHANNEL, message);
}

void FSFloaterContacts::publishSets()
{
    LGGContactSets& sets = LGGContactSets::instance();
    LLSD list = LLSD::emptyArray();
    for (const std::string& name : sets.getAllContactSets())
    {
        LLSD s;
        s["name"] = name;
        s["color"] = hexColor(sets.getSetColor(name));
        s["notify"] = sets.getNotifyForSet(name);
        s["sort_online"] = sets.getSortByOnlineStatusForSet(name);
        LLSD members = LLSD::emptyArray();
        if (const LGGContactSets::ContactSet* set = sets.getContactSet(name))
        {
            for (const LLUUID& id : set->mFriends)
            {
                members.append(id);
            }
        }
        s["members"] = members;
        list.append(s);
    }
    LLSD pseudonyms = LLSD::emptyArray();
    for (const LLUUID& id : sets.getListOfPseudonymAvs())
    {
        LLSD p;
        p["id"] = id;
        p["name"] = sets.getPseudonym(id);
        p["display_name_removed"] = sets.hasDisplayNameRemoved(id);
        pseudonyms.append(p);
    }
    LLSD message;
    message["kind"] = "sets";
    message["sets"] = list;
    message["pseudonyms"] = pseudonyms;
    message["default_color"] = hexColor(sets.getDefaultColor());
    cf::uimodel::publish(cf::chat::CONTACTS_CHANNEL, message);
}

void FSFloaterContacts::onAction(const LLSD& in)
{
    const std::string action = in["action"].asString();
    if (action == "selection")
    {
        // mFriendsList's selection (MAX_FRIEND_SELECT)
        mSelection = idsOf(in["ids"]);
        if (mSelection.size() > MAX_FRIEND_SELECT)
        {
            mSelection.resize(MAX_FRIEND_SELECT);
        }
        refreshUI();
    }
    else if (action == "rights")
    {
        // the user ticked a rights box: the row's checkbox values, then onSelectName() (the list's commit)
        const LLUUID id = in["id"].asUUID();
        auto row = mRows.find(id);
        if (row == mRows.end() || !row->second.enabled || !mAllowRightsChange)
        {
            publishFriend(id);  // the change is refused (disabled row): resync the renderer's checkboxes
            return;
        }
        if (in.has("online")) row->second.online = in["online"].asBoolean();
        if (in.has("map")) row->second.map = in["map"].asBoolean();
        if (in.has("modify")) row->second.modify = in["modify"].asBoolean();
        if (std::find(mSelection.begin(), mSelection.end(), id) == mSelection.end())
        {
            mSelection.assign(1, id);
        }
        onSelectName();
    }
    else if (action == "friend")
    {
        const std::string what = in["what"].asString();
        if (in.has("ids"))
        {
            mSelection = idsOf(in["ids"]);
        }
        if (what == "im") onImButtonClicked();
        else if (what == "profile") onViewProfileButtonClicked();
        else if (what == "offer_tp") onTeleportButtonClicked();
        else if (what == "pay") onPayButtonClicked();
        else if (what == "remove") onDeleteFriendButtonClicked();
        else if (what == "add") onAddFriendWizButtonClicked();
        else if (what == "map") onMapButtonClicked();
        else LL_WARNS("Contacts") << "Unknown friend action " << what << LL_ENDL;
    }
    else if (action == "group")
    {
        const std::string what = in["what"].asString();
        const LLUUID id = in["id"].asUUID();
        if (what == "activate") onGroupActivateButtonClicked(id);
        else if (what == "im") onGroupChatButtonClicked(id);
        else if (what == "info") onGroupInfoButtonClicked(id);
        else if (what == "leave") onGroupLeaveButtonClicked(id);
        else if (what == "create") onGroupCreateButtonClicked();
        else if (what == "search") onGroupSearchButtonClicked();
        else if (what == "titles") onGroupTitlesButtonClicked();
        else if (what == "invite") onGroupInviteButtonClicked(id);
        else if (what == "favorite") onGroupFavoriteButtonClicked(id);
        else LL_WARNS("Contacts") << "Unknown group action " << what << LL_ENDL;
    }
    else if (action == "set")
    {
        // FSPanelContactSets' buttons
        LGGContactSets& sets = LGGContactSets::instance();
        const std::string what = in["what"].asString();
        const std::string set = in["set"].asString();
        const uuid_vec_t ids = idsOf(in["ids"]);
        if (what == "add")
        {
            LLNotificationsUtil::add("AddNewContactSet", LLSD(), LLSD(), &LGGContactSets::handleAddContactSetCallback);
        }
        else if (what == "remove")
        {
            LLSD payload, args;
            args["SET_NAME"] = set;
            payload["contact_set"] = set;
            LLNotificationsUtil::add("RemoveContactSet", args, payload, &LGGContactSets::handleRemoveContactSetCallback);
        }
        else if (what == "rename")
        {
            sets.renameSet(set, in["name"].asString());
        }
        else if (what == "color")
        {
            sets.setSetColor(set, parseColor(in["color"].asString()));
        }
        else if (what == "notify")
        {
            sets.setNotifyForSet(set, in["on"].asBoolean());
        }
        else if (what == "add_member")
        {
            sets.addToSet(ids, set);
        }
        else if (what == "remove_member" && !ids.empty())
        {
            LLSD payload, args;
            args["SET_NAME"] = set;
            args["TARGET"] = (ids.size() > 1 ? llformat("%d", (S32)ids.size()) : LLSLURL("agent", ids.front(), "about").getSLURLString());
            payload["contact_set"] = set;
            for (auto const& id : ids)
            {
                payload["ids"].append(id);
            }
            LLNotificationsUtil::add((ids.size() > 1 ? "RemoveContactsFromSet" : "RemoveContactFromSet"), args, payload, &LGGContactSets::handleRemoveAvatarFromSetCallback);
        }
        else if (what == "pseudonym" && !ids.empty())
        {
            LLSD payload, args;
            if (ids.size() == 1)
            {
                args["AVATAR"] = LLSLURL("agent", ids.front(), "about").getSLURLString();
                payload["id"] = ids.front();
            }
            else
            {
                args["COUNT"] = llformat("%d", static_cast<S32>(ids.size()));
                for (const LLUUID& id : ids)
                {
                    payload["ids"].append(id);
                }
            }
            LLNotificationsUtil::add((ids.size() > 1 ? "SetAvatarPseudonymMultiple" : "SetAvatarPseudonym"), args, payload, &LGGContactSets::handleSetAvatarPseudonymCallback);
        }
        else if (what == "clear_pseudonym")
        {
            for (auto const& id : ids)
            {
                if (sets.hasPseudonym(id))
                {
                    sets.clearPseudonym(id);
                }
            }
        }
        else if (what == "remove_display_name")
        {
            for (auto const& id : ids)
            {
                if (!sets.hasDisplayNameRemoved(id))
                {
                    sets.removeDisplayName(id);
                }
            }
        }
        else
        {
            LL_WARNS("Contacts") << "Unknown contact set action " << what << LL_ENDL;
        }
        publishSets();
    }
    else if (action == "refresh")
    {
        publishFriends();
        publishGroups();
        publishSets();
        refreshUI();
    }
    else
    {
        LL_WARNS("Contacts") << "Unknown contacts action " << action << LL_ENDL;
    }
}

void FSFloaterContacts::reset()
{
    mRows.clear();
    mSelection.clear();
    mNumRightsChanged = 0;
    mAllowRightsChange = true;
    mRightsChangeNotificationTriggered = false;
}

// EOF
