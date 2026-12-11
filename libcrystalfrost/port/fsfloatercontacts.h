/**
 * @file fsfloatercontacts.h
 * @brief Legacy contacts floater header file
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

// libcrystalfrost: a seam. The contacts tab is the renderer's (port/cf_chat_model.h, channel "contacts"). This
// singleton keeps FSFloaterContacts' non-drawing logic: it observes LLAvatarTracker (friends added, removed,
// online, rights) and publishes the friends list with Firestorm's name columns and contact-set colours; the
// rights changes (applyRightsToFriends: the online/map coupling, the GrantModifyRights / RevokeModifyRights
// confirmations, GrantUserRights); the button actions; the groups list (LLGroupList::refresh's data, favourites);
// the contact sets (LGGContactSets). CF-CUT(UI): the scroll list, columns, filters, tabs, drag and drop.

#ifndef FS_FLOATERCONTACTS_H
#define FS_FLOATERCONTACTS_H

#include "llavatarnamecache.h"
#include "llcallingcard.h"
#include "llevent.h"
#include "lleventtimer.h"
#include "lggcontactsets.h"
#include "rlvhandler.h"

class LLRelationship;

class FSFloaterContacts : public LLFriendObserver, public LLEventTimer, public LLOldEvents::LLSimpleListener
{
public:
    FSFloaterContacts();
    virtual ~FSFloaterContacts();

    void onOpen(const LLSD& key);
    bool tick() override;

    // LLFriendObserver implementation
    void changed(U32 changed_mask) override;

    // LLGroupList's "new group" listener (the groups tab)
    bool handleEvent(LLPointer<LLOldEvents::LLEvent> event, const LLSD& userdata) override;

    static FSFloaterContacts* getInstance();
    static FSFloaterContacts* findInstance();
    static void destroyInstance();  // libcrystalfrost: library shutdown

    void openTab(std::string_view name);

    void sortFriendList();
    void onDisplayNameChanged();
    void resetFriendFilter() {}     // libcrystalfrost: the friends filter is the renderer's (FSContactListShowSearch)

    // libcrystalfrost: the renderer's actions (channel "contacts")
    void onAction(const LLSD& in);
    void publishFriends();
    void publishGroups();
    void publishSets();
    void reset();   // logout

private:
    using rights_map_t = std::map<LLUUID, S32>;

    // libcrystalfrost: a friend row's checkbox values as the UI shows them (the scroll list item's columns)
    struct Row
    {
        bool online = false;    // LIST_VISIBLE_ONLINE
        bool map = false;       // LIST_VISIBLE_MAP
        bool modify = false;    // LIST_EDIT_MINE
        bool enabled = true;    // the item is enabled (disabled while a rights change waits for the server)
    };
    std::map<LLUUID, Row> mRows;
    uuid_vec_t mSelection;      // libcrystalfrost: the renderer's friends selection

    void                    refreshRightsChangeList();
    void                    refreshUI();
    void                    updateFriendCount();
    void                    onSelectName();
    void                    applyRightsToFriends();
    void                    addFriend(const LLUUID& agent_id);
    void                    updateFriendItem(const LLUUID& agent_id, const LLRelationship* relationship);
    void                    updateFriendItem(const LLUUID& agent_id, const LLRelationship* relationship, const LLUUID& request_id);
    LLSD                    describeFriend(const LLUUID& agent_id) const;
    void                    publishFriend(const LLUUID& agent_id);

    enum EGrantRevoke
    {
        GRANT,
        REVOKE
    };
    void                    confirmModifyRights(const rights_map_t& ids, EGrantRevoke command);
    void                    sendRightsGrant(const rights_map_t& ids);
    bool                    modifyRightsConfirmation(const LLSD& notification, const LLSD& response, rights_map_t* rights);


    bool                    isItemsFreeOfFriends(const uuid_vec_t& uuids) const;

    // misc callbacks
    static void             onAvatarPicked(const uuid_vec_t& ids, const std::vector<LLAvatarName>& names);
    void                    onContactSetsChanged(LGGContactSets::EContactSetUpdate type);

    // friend buttons
    void                    onViewProfileButtonClicked();
    void                    onImButtonClicked();
    void                    onTeleportButtonClicked();
    void                    onPayButtonClicked();
    void                    onDeleteFriendButtonClicked();
    void                    onAddFriendWizButtonClicked();
    void                    onMapButtonClicked();

    // group buttons
    void                    onGroupChatButtonClicked(const LLUUID& group_id);
    void                    onGroupInfoButtonClicked(const LLUUID& group_id);
    void                    onGroupActivateButtonClicked(const LLUUID& group_id);
    void                    onGroupFavoriteButtonClicked(const LLUUID& group_id);
    void                    onGroupLeaveButtonClicked(const LLUUID& group_id);
    void                    onGroupCreateButtonClicked();
    void                    onGroupSearchButtonClicked();
    void                    onGroupTitlesButtonClicked();
    void                    onGroupInviteButtonClicked(const LLUUID& group_id);

    bool                    mAllowRightsChange{ true };
    size_t                  mNumRightsChanged{ 0 };
    bool                    mRightsChangeNotificationTriggered{ false };

    bool                    mDirtyNames{ true };

    void updateRlvRestrictions(ERlvBehaviour behavior);
    boost::signals2::connection mRlvBehaviorCallbackConnection{};
    boost::signals2::connection mContactSetChangedConnection{};
    boost::signals2::connection mFavoritesChangedConnection{};

    std::string getFullName(const LLAvatarName& av_name) const;

    void setDirtyNames(const LLUUID& request_id);

    using avatar_name_cb_t = std::map<LLUUID, LLAvatarNameCache::callback_connection_t>;
    avatar_name_cb_t    mAvatarNameCacheConnections;
    void                disconnectAvatarNameCacheConnection(const LLUUID& request_id);
};

#endif // FS_FLOATERCONTACTS_H
