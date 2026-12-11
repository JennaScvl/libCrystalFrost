/**
 * @file cf_group_windows.cpp
 * @brief libcrystalfrost: the group windows besides the group profile, as models for the renderer's windows:
 *        LLFloaterGroupInvite / LLPanelGroupInvite (llfloatergroupinvite.cpp, llpanelgroupinvite.cpp),
 *        LLFloaterGroupBulkBan / LLPanelGroupBulk / LLPanelGroupBulkBan (llfloatergroupbulkban.cpp, llpanelgroupbulk.cpp,
 *        llpanelgroupbulkban.cpp), FSFloaterGroupTitles (fsfloatergrouptitles.cpp) and LLFloaterGroupPicker
 *        (llfloatergroups.cpp).
 *
 * The classes keep Firestorm's names and code; their widgets are the models of port/cf_group_widgets.h, published on
 * the channels "group_invite", "group_ban", "group_titles" and "group_picker" (protocol in port/cf_group_model.h).
 * Marked edits are `// libcrystalfrost:`; drawing is CF-CUT(UI); gaps CF-PORT-NEXT.
 *
 * $LicenseInfo:firstyear=2006&license=viewerlgpl$
 * Second Life Viewer Source Code
 * Copyright (C) 2010, Linden Research, Inc.
 * Copyright (c) 2012-2026 The Phoenix Firestorm Project, Inc. (fsfloatergrouptitles.cpp)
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

#include "llviewerprecompiledheaders.h"
#include "cf_group_model.h"
#include "cf_group_panels.h"

#include "llavatarnamecache.h"
#include "llcachename.h"
#include "llnotificationsutil.h"
#include "llsdutil.h"
#include "lltrans.h"

#include "llagent.h"
#include "llavataractions.h"
#include "llcallingcard.h"
#include "llfloateravatarpicker.h"
#include "llgroupactions.h"
#include "llviewerobject.h"
#include "llviewerobjectlist.h"
#include "fsgrouptitleregionmgr.h"
#include "roles_constants.h"

#include "cf_chat_model.h"
#include "cf_ui_model.h"

namespace cf
{
namespace group
{
const std::string INVITE_CHANNEL = "group_invite";
const std::string BAN_CHANNEL = "group_ban";
const std::string TITLES_CHANNEL = "group_titles";
const std::string PICKER_CHANNEL = "group_picker";

namespace
{
    // libcrystalfrost: a renderer window's life (LLFloater's parts: open, close, title) and its publishing
    class ModelWindow
    {
    public:
        ModelWindow(const std::string& channel, const LLSD& key) : mChannel(channel), mKey(key) {}
        virtual ~ModelWindow() {}

        virtual WidgetSet& widgets() = 0;
        virtual LLSD extraState() { return LLSD::emptyMap(); }
        virtual LLSD openMessage() { return LLSD::emptyMap(); }
        virtual void draw() {}

        void setTitle(const std::string& title) { mTitle = title; }
        void openFloater() { mOpenPending = true; }
        void closeFloater()
        {
            if (mClosed)
            {
                return;
            }
            mClosed = true;
            LLSD message = mKey;
            message["kind"] = "close";
            cf::uimodel::publish(mChannel, message);
        }
        bool isDead() const { return mClosed; }
        void forceRepublish() { mOpenPending = true; }

        void publish()
        {
            if (mClosed)
            {
                return;
            }
            bool force = false;
            if (mOpenPending)
            {
                LLSD message = openMessage();
                for (LLSD::map_const_iterator it = mKey.beginMap(); it != mKey.endMap(); ++it)
                {
                    message[it->first] = it->second;
                }
                message["kind"] = "open";
                cf::uimodel::publish(mChannel, message);
                mOpenPending = false;
                force = true;
            }
            LLSD extra = extraState();
            extra["title"] = mTitle;
            mPublisher.publish(mChannel, mKey, widgets(), extra, force);
        }

        // the common input of the windows' widgets: an editor's text, a check box, a combo box, the lists
        bool applyInput(const LLSD& in)
        {
            const std::string action = in["action"].asString();
            if (action == "select" || action == "double_click" || action == "check" || action == "sort")
            {
                WList* list = widgets().find<WList>(in["list"].asString());
                if (!list)
                {
                    return true;
                }
                if (action == "select")
                {
                    std::vector<LLSD> ids;
                    for (const LLSD& id : llsd::inArray(in["ids"]))
                    {
                        ids.push_back(id);
                    }
                    list->userSelect(ids);
                }
                else if (action == "double_click")
                {
                    list->userDoubleClick(in["row"]);
                }
                else if (action == "check")
                {
                    list->userCheck(in["row"], in["value"].asBoolean());
                }
                else
                {
                    list->userSort(in["column"].asString(), in["ascending"].asBoolean());
                }
                return true;
            }
            if (action == "edit" || action == "commit")
            {
                WCtrl* ctrl = widgets().findCtrl(in["name"].asString());
                if (!ctrl || !ctrl->getEnabled())
                {
                    return true;
                }
                if (WEditor* editor = dynamic_cast<WEditor*>(ctrl))
                {
                    editor->userEdit(in["text"].asString());
                    if (editor->mKeystroke) editor->mKeystroke();
                }
                else if (WCheck* check = dynamic_cast<WCheck*>(ctrl))
                {
                    check->set(in["value"].asBoolean());
                    check->markDirty();
                }
                else if (WCombo* combo = dynamic_cast<WCombo*>(ctrl))
                {
                    combo->setCurrentByIndex(in["index"].asInteger());
                    combo->markDirty();
                }
                ctrl->commit();
                return true;
            }
            return false;
        }

        // a button the renderer clicked, when it is enabled
        bool buttonEnabled(const std::string& name)
        {
            WButton* button = widgets().find<WButton>(name);
            return !button || (button->getEnabled() && button->getVisible());
        }

        std::string mChannel;
        LLSD        mKey;
        std::string mTitle;
        bool        mOpenPending = false;
        bool        mClosed = false;
        WindowPublisher mPublisher;
    };
}

//////////////////////////////////////////////////////////////////////////
// llpanelgroupinvite.cpp

class LLPanelGroupInvite : public GPanel
{
public:
    LLPanelGroupInvite(const LLUUID& group_id);
    ~LLPanelGroupInvite();

    void addUsers(uuid_vec_t& agent_ids);
    /**
     * this callback is being used to add a user whose fullname isn't been loaded before invoking of addUsers().
     */
    void addUserCallback(const LLUUID& id, const LLAvatarName& av_name);
    void clear();
    void update();

    void setCloseCallback(void (*close_callback)(void*), void* data);

    void draw();
    bool postBuild();

    class impl;
    impl* mImplementation;
    WidgetSet mOwnWidgets;
protected:

    bool mPendingUpdate;
    LLUUID mStoreSelected;
    void updateLists();
};

class LLPanelGroupInvite::impl
{
public:
    impl(const LLUUID& group_id);
    ~impl();

    void addUsers(const std::vector<std::string>& names,
                  const uuid_vec_t& agent_ids);
    void submitInvitations();
    void addRoleNames(LLGroupMgrGroupData* gdatap);
    void handleRemove();
    void handleSelection();

    static void callbackClickCancel(void* userdata);
    static void callbackClickOK(void* userdata);
    static void callbackClickAdd(void* userdata);
    static void callbackClickRemove(void* userdata);
    static void callbackSelect(LLUICtrl* ctrl, void* userdata);
    static void callbackAddUsers(const uuid_vec_t& agent_ids,
                                 void* user_data);

    static void onAvatarNameCache(const LLUUID& agent_id,
                                             const LLAvatarName& av_name,
                                             void* user_data);

    bool inviteOwnerCallback(const LLSD& notification, const LLSD& response);

public:
    LLUUID mGroupID;

    std::string     mLoadingText;
    LLNameListCtrl  *mInvitees;
    LLComboBox      *mRoleNames;
    LLButton        *mOKButton;
    LLButton        *mRemoveButton;
    LLTextBox       *mGroupName;
    std::string     mOwnerWarning;
    std::string     mAlreadyInGroup;
    std::string     mTooManySelected;
    bool        mConfirmedOwnerInvite;
    std::set<LLUUID>    mInviteeIDs;

    void (*mCloseCallback)(void* data);

    void* mCloseCallbackUserData;

    boost::signals2::connection mAvatarNameCacheConnection;
};

// llfloatergroupinvite.cpp
class LLFloaterGroupInvite : public ModelWindow
{
public:
    LLFloaterGroupInvite(const LLUUID& group_id);
    ~LLFloaterGroupInvite();

    static void showForGroup(const LLUUID &group_id, uuid_vec_t *agent_ids = NULL, bool request_update = true);

    class impl;
    impl* mImpl;

    WidgetSet& widgets() override;
    void draw() override;
    void onAction(const LLSD& in);
    void center() {}
};

class LLFloaterGroupInvite::impl
{
public:
    impl(const LLUUID& group_id);
    ~impl();

    static void closeFloater(void* data);

public:
    LLUUID mGroupID;
    LLPanelGroupInvite* mInvitePanelp;

    static std::map<LLUUID, LLFloaterGroupInvite*> sInstances;
};

namespace
{
    // the floaters (llui deletes a closed floater at the end of the frame; here at the next flush)
    std::map<LLUUID, std::unique_ptr<LLFloaterGroupInvite>> sInviteFloaters;
}

LLPanelGroupInvite::impl::impl(const LLUUID& group_id):
    mGroupID( group_id ),
    mLoadingText (),
    mInvitees ( NULL ),
    mRoleNames( NULL ),
    mOKButton ( NULL ),
    mRemoveButton( NULL ),
    mGroupName( NULL ),
    mConfirmedOwnerInvite( false ),
    mCloseCallback( NULL ),
    mCloseCallbackUserData( NULL ),
    mAvatarNameCacheConnection()
{
}

LLPanelGroupInvite::impl::~impl()
{
    if (mAvatarNameCacheConnection.connected())
    {
        mAvatarNameCacheConnection.disconnect();
    }
}

const S32 MAX_GROUP_INVITES = 100; // Max invites per request. 100 to match server cap.

void LLPanelGroupInvite::impl::addUsers(const std::vector<std::string>& names,
                                        const uuid_vec_t& agent_ids)
{
    std::string name;
    LLUUID id;

    if (names.size() + mInviteeIDs.size() > MAX_GROUP_INVITES)
    {
        // Fail! Show a warning and don't add any names.
        LLSD msg;
        msg["MESSAGE"] = mTooManySelected;
        LLNotificationsUtil::add("GenericAlert", msg);
        return;
    }

    for (S32 i = 0; i < (S32)names.size(); i++)
    {
        name = names[i];
        id = agent_ids[i];

        // Make sure this agent isn't already in the list.
        if (mInviteeIDs.find(id) != mInviteeIDs.end())
        {
            continue;
        }

        //add the name to the names list
        LLSD row;
        row["id"] = id;
        row["columns"][0]["value"] = name;

        mInvitees->addElement(row);
        mInviteeIDs.insert(id);
    }
}

void LLPanelGroupInvite::impl::submitInvitations()
{
    std::map<LLUUID, LLUUID> role_member_pairs;

    LLGroupMgrGroupData* gdatap = LLGroupMgr::getInstance()->getGroupData(mGroupID);

    // Default to everyone role.
    LLUUID role_id = LLUUID::null;

    if (mRoleNames)
    {
        role_id = mRoleNames->getCurrentID();

        // owner role: display confirmation and wait for callback
        if (gdatap && (role_id == gdatap->mOwnerRole) && (!mConfirmedOwnerInvite))
        {
            LLSD args;
            args["MESSAGE"] = mOwnerWarning;
            // libcrystalfrost: bound to the group id (the window may close meanwhile)
            const LLUUID group_id = mGroupID;
            LLNotificationsUtil::add("GenericAlertYesCancel", args, LLSD(),
                [group_id](const LLSD& notification, const LLSD& response)
                {
                    auto found = sInviteFloaters.find(group_id);
                    return (found != sInviteFloaters.end() && !found->second->isDead())
                        ? found->second->mImpl->mInvitePanelp->mImplementation->inviteOwnerCallback(notification, response) : false;
                });
            return; // we'll be called again if user confirms
        }
    }

    bool already_in_group = false;
    //loop over the users
    std::vector<LLScrollListItem*> items = mInvitees->getAllData();
    for (std::vector<LLScrollListItem*>::iterator iter = items.begin();
         iter != items.end(); ++iter)
    {
        LLScrollListItem* item = *iter;
        if(LLGroupActions::isAvatarMemberOfGroup(mGroupID, item->getUUID()))
        {
            already_in_group = true;
            continue;
        }
        role_member_pairs[item->getUUID()] = role_id;
    }

    if (role_member_pairs.size() > MAX_GROUP_INVITES)
    {
        // Fail!
        LLSD msg;
        msg["MESSAGE"] = mTooManySelected;
        LLNotificationsUtil::add("GenericAlert", msg);
        (*mCloseCallback)(mCloseCallbackUserData);
        return;
    }

    LLGroupMgr::getInstance()->sendGroupMemberInvites(mGroupID, role_member_pairs);

    if(already_in_group)
    {
        LLSD msg;
        msg["MESSAGE"] = mAlreadyInGroup;
        LLNotificationsUtil::add("GenericAlert", msg);
    }

    //then close
    (*mCloseCallback)(mCloseCallbackUserData);
}

bool LLPanelGroupInvite::impl::inviteOwnerCallback(const LLSD& notification, const LLSD& response)
{
    S32 option = LLNotificationsUtil::getSelectedOption(notification, response);

    switch(option)
    {
    case 0:
        // user confirmed that they really want a new group owner
        mConfirmedOwnerInvite = true;
        submitInvitations();
        break;
    case 1:
        // fall through
    default:
        break;
    }
    return false;
}



void LLPanelGroupInvite::impl::addRoleNames(LLGroupMgrGroupData* gdatap)
{
    LLGroupMgrGroupData::member_list_t::iterator agent_iter =
        gdatap->mMembers.find(gAgent.getID());

    //loop over the agent's roles in the group
    //then add those roles to the list of roles that the agent
    //can invite people to be.
    //if the user is the owner then we add
    //all of the roles in the group,
    //else if they have the add to roles power
    //we add every role but owner,
    //else if they have the limited add to roles power
    //we add every role the user is in,
    //else we just add to everyone
    bool is_owner = false;
    bool can_assign_any = gAgent.hasPowerInGroup(mGroupID,
                                                 GP_ROLE_ASSIGN_MEMBER);
    bool can_assign_limited = gAgent.hasPowerInGroup(mGroupID,
                                                     GP_ROLE_ASSIGN_MEMBER_LIMITED);
    LLGroupMemberData* member_data = NULL;
    //get the member data for the agent if it exists
    if (agent_iter != gdatap->mMembers.end())
    {
        member_data = (*agent_iter).second;
        if (member_data && mRoleNames)
        {
            is_owner = member_data->isOwner();
        }//end if member data is not null
    }//end if agent is in the group



    LLGroupMgrGroupData::role_list_t::iterator rit = gdatap->mRoles.begin();
    LLGroupMgrGroupData::role_list_t::iterator end = gdatap->mRoles.end();

    //populate the role list:
    for ( ; rit != end; ++rit)
    {
        LLUUID role_id = (*rit).first;
        LLRoleData rd;
        if ( gdatap->getRoleData(role_id,rd) )
        {
            // Owners can add any role.
            if ( is_owner
                // Even 'can_assign_any' can't add owner role.
                || (can_assign_any && role_id != gdatap->mOwnerRole)
                // Add all roles user is in
                || (can_assign_limited && member_data && member_data->isInRole(role_id))
                // Everyone role.
                || role_id == LLUUID::null )
            {
                mRoleNames->add(rd.mRoleName,
                                role_id,
                                ADD_BOTTOM);
            }
        }
    }
}

//static
void LLPanelGroupInvite::impl::callbackClickAdd(void* userdata)
{
    LLPanelGroupInvite* panelp = (LLPanelGroupInvite*) userdata;

    if ( panelp )
    {
        //Right now this is hard coded with some knowledge that it is part
        //of a floater since the avatar picker needs to be added as a dependent
        //floater to the parent floater.
        //Soon the avatar picker will be embedded into this panel
        //instead of being it's own separate floater.  But that is next week.
        //This will do for now. -jwolk May 10, 2006
        // libcrystalfrost: the renderer's avatar picker (channel "avatar_picker"); its answer finds this window again by
        // its group (it may have closed meanwhile); the picker is not a dependent floater (show() returns NULL)
        const LLUUID group_id = panelp->mImplementation->mGroupID;
        LLFloaterAvatarPicker* picker = LLFloaterAvatarPicker::show(
            [group_id](const uuid_vec_t& ids, const std::vector<LLAvatarName>&)
            {
                auto found = sInviteFloaters.find(group_id);
                if (found != sInviteFloaters.end() && !found->second->isDead())
                {
                    impl::callbackAddUsers(ids, found->second->mImpl->mInvitePanelp->mImplementation);
                }
            }, true, false, false, "group_invite");
        (void)picker;
    }
}

//static
void LLPanelGroupInvite::impl::callbackClickRemove(void* userdata)
{
    impl* selfp = (impl*) userdata;

    if ( selfp ) selfp->handleRemove();
}

void LLPanelGroupInvite::impl::handleRemove()
{
    // Check if there is anything selected.
    std::vector<LLScrollListItem*> selection =
            mInvitees->getAllSelected();
    if (selection.empty()) return;

    std::vector<LLScrollListItem*>::iterator iter;
    for(iter = selection.begin(); iter != selection.end(); ++iter)
    {
        mInviteeIDs.erase( (*iter)->getUUID() );
    }

    // Remove all selected invitees.
    mInvitees->deleteSelectedItems();
    mRemoveButton->setEnabled(false);
}

// static
void LLPanelGroupInvite::impl::callbackSelect(
                                    LLUICtrl* ctrl, void* userdata)
{
    impl* selfp = (impl*) userdata;
    if ( selfp ) selfp->handleSelection();
}

void LLPanelGroupInvite::impl::handleSelection()
{
    // Check if there is anything selected.
    std::vector<LLScrollListItem*> selection =
            mInvitees->getAllSelected();
    if (selection.empty())
    {
        mRemoveButton->setEnabled(false);
    }
    else
    {
        mRemoveButton->setEnabled(true);
    }
}

void LLPanelGroupInvite::impl::callbackClickCancel(void* userdata)
{
    impl* selfp = (impl*) userdata;

    if ( selfp )
    {
        (*(selfp->mCloseCallback))(selfp->mCloseCallbackUserData);
    }
}

void LLPanelGroupInvite::impl::callbackClickOK(void* userdata)
{
    impl* selfp = (impl*) userdata;

    if ( selfp ) selfp->submitInvitations();
}



//static
void LLPanelGroupInvite::impl::callbackAddUsers(const uuid_vec_t& agent_ids, void* user_data)
{
    std::vector<std::string> names;
    for (S32 i = 0; i < (S32)agent_ids.size(); i++)
    {
        LLAvatarName av_name;
        if (LLAvatarNameCache::get(agent_ids[i], &av_name))
        {
            LLPanelGroupInvite::impl::onAvatarNameCache(agent_ids[i], av_name, user_data);
        }
        else
        {
            impl* selfp = (impl*) user_data;
            if (selfp)
            {
                if (selfp->mAvatarNameCacheConnection.connected())
                {
                    selfp->mAvatarNameCacheConnection.disconnect();
                }
                // *TODO : Add a callback per avatar name being fetched.
                selfp->mAvatarNameCacheConnection = LLAvatarNameCache::get(agent_ids[i],boost::bind(&LLPanelGroupInvite::impl::onAvatarNameCache, _1, _2, user_data));
            }
        }
    }

}

void LLPanelGroupInvite::impl::onAvatarNameCache(const LLUUID& agent_id,
                                             const LLAvatarName& av_name,
                                             void* user_data)
{
    impl* selfp = (impl*) user_data;

    if (selfp)
    {
        if (selfp->mAvatarNameCacheConnection.connected())
        {
            selfp->mAvatarNameCacheConnection.disconnect();
        }
        std::vector<std::string> names;
        uuid_vec_t agent_ids;
        agent_ids.push_back(agent_id);
        names.push_back(av_name.getCompleteName());

        selfp->addUsers(names, agent_ids);
    }
}


LLPanelGroupInvite::LLPanelGroupInvite(const LLUUID& group_id)
    : GPanel(&mOwnWidgets, "panel_group_invite.xml", ""),
      mImplementation(new impl(group_id)),
      mPendingUpdate(false)
{
    // Pass on construction of this panel to the control factory.
    // libcrystalfrost: buildFromFile( "panel_group_invite.xml") builds its widgets and calls postBuild()
    postBuild();
}

LLPanelGroupInvite::~LLPanelGroupInvite()
{
    delete mImplementation;
}

void LLPanelGroupInvite::setCloseCallback(void (*close_callback)(void*),
                                          void* data)
{
    mImplementation->mCloseCallback         = close_callback;
    mImplementation->mCloseCallbackUserData = data;
}

void LLPanelGroupInvite::clear()
{
    mStoreSelected = LLUUID::null;
    mImplementation->mInvitees->deleteAllItems();
    mImplementation->mRoleNames->clear();
    mImplementation->mRoleNames->removeall();
    mImplementation->mOKButton->setEnabled(false);
    mImplementation->mInviteeIDs.clear();
}

void LLPanelGroupInvite::addUsers(uuid_vec_t& agent_ids)
{
    std::vector<std::string> names;
    for (S32 i = 0; i < (S32)agent_ids.size(); i++)
    {
        std::string fullname;
        LLUUID agent_id = agent_ids[i];
        LLViewerObject* dest = gObjectList.findObject(agent_id);
        if(dest && dest->isAvatar())
        {
            LLNameValue* nvfirst = dest->getNVPair("FirstName");
            LLNameValue* nvlast = dest->getNVPair("LastName");
            if(nvfirst && nvlast)
            {
                fullname = LLCacheName::buildFullName(
                    nvfirst->getString(), nvlast->getString());

            }
            if (!fullname.empty())
            {
                names.push_back(fullname);
            }
            else
            {
                LL_WARNS() << "llPanelGroupInvite: Selected avatar has no name: " << dest->getID() << LL_ENDL;
                names.push_back("(Unknown)");
            }
        }
        else
        {
            //looks like user try to invite offline avatar (or the avatar from the other region)
            //for offline avatar_id gObjectList.findObject() will return null
            //so we need to do this additional search in avatar tracker, see EXT-4732
            LLAvatarName av_name;
            if (!LLAvatarNameCache::get(agent_id, &av_name))
            {
                // actually it should happen, just in case
                //LLAvatarNameCache::get(LLUUID(agent_id), boost::bind(&LLPanelGroupInvite::addUserCallback, this, _1, _2));
                // for this special case!
                //when there is no cached name we should remove resident from agent_ids list to avoid breaking of sequence
                // removed id will be added in callback
                agent_ids.erase(agent_ids.begin() + i);
            }
            else
            {
                names.push_back(av_name.getAccountName());
            }
        }
    }
    mImplementation->addUsers(names, agent_ids);
}

void LLPanelGroupInvite::addUserCallback(const LLUUID& id, const LLAvatarName& av_name)
{
    std::vector<std::string> names;
    uuid_vec_t agent_ids;
    agent_ids.push_back(id);
    names.push_back(av_name.getAccountName());

    mImplementation->addUsers(names, agent_ids);
}

void LLPanelGroupInvite::draw()
{
    if (mPendingUpdate)
    {
        updateLists();
    }
}

void LLPanelGroupInvite::update()
{
    mPendingUpdate = false;
    if (mImplementation->mGroupName)
    {
        mImplementation->mGroupName->setText(mImplementation->mLoadingText);
    }
    if ( mImplementation->mRoleNames )
    {
        mStoreSelected = mImplementation->mRoleNames->getCurrentID();
        mImplementation->mRoleNames->clear();
        mImplementation->mRoleNames->removeall();
        mImplementation->mRoleNames->add(mImplementation->mLoadingText, LLUUID::null, ADD_BOTTOM);
        mImplementation->mRoleNames->setCurrentByID(LLUUID::null);
    }

    updateLists();
}

void LLPanelGroupInvite::updateLists()
{
    LLGroupMgrGroupData* gdatap = LLGroupMgr::getInstance()->getGroupData(mImplementation->mGroupID);
    bool waiting = false;

    if (gdatap)
    {
        if (gdatap->isGroupPropertiesDataComplete())
        {
            if (mImplementation->mGroupName)
            {
                mImplementation->mGroupName->setText(gdatap->mName);
            }
        }
        else
        {
            waiting = true;
        }
        if (gdatap->isRoleDataComplete() && gdatap->isMemberDataComplete()
            && (gdatap->isRoleMemberDataComplete() || !gdatap->mMembers.size())) // MAINT-5270: large groups receives an empty members list without some powers, so RoleMemberData wouldn't be complete for them
        {
            if ( mImplementation->mRoleNames )
            {
                mImplementation->mRoleNames->clear();
                mImplementation->mRoleNames->removeall();

                //add the role names and select the everybody role by default
                mImplementation->addRoleNames(gdatap);
                mImplementation->mRoleNames->setCurrentByID(mStoreSelected);
            }
        }
        else
        {
            waiting = true;
        }
    }
    else
    {
        waiting = true;
    }

    if (waiting)
    {
        if (!mPendingUpdate)
        {
            // Note: this will partially fail if some requests are already in progress
            LLGroupMgr::getInstance()->sendGroupPropertiesRequest(mImplementation->mGroupID);
            LLGroupMgr::getInstance()->sendGroupRoleDataRequest(mImplementation->mGroupID);
            LLGroupMgr::getInstance()->sendGroupRoleMembersRequest(mImplementation->mGroupID);
            LLGroupMgr::getInstance()->sendCapGroupMembersRequest(mImplementation->mGroupID);
        }
        else if (gdatap)
        {
            // <FS:Beq> FIRE-22912 Group send fail on OpenSim
            // Debug shows that GroupProperties data is frequently failing to be returned
            // Note that this method has a time-based SPAM check for existing pending requests.
            if (!gdatap->isGroupPropertiesDataComplete())
            {
                LLGroupMgr::getInstance()->sendGroupPropertiesRequest(mImplementation->mGroupID);
            }
            // </FS:Beq>
            // restart requests that were interrupted/dropped/failed to start
            if (!gdatap->isRoleDataPending() && !gdatap->isRoleDataComplete())
            {
                LLGroupMgr::getInstance()->sendGroupRoleDataRequest(mImplementation->mGroupID);
            }
            if (!gdatap->isRoleMemberDataPending() && !gdatap->isRoleMemberDataComplete())
            {
                LLGroupMgr::getInstance()->sendGroupRoleMembersRequest(mImplementation->mGroupID);
            }
            // sendCapGroupMembersRequest has a per frame send limitation that could have
            // interrupted previous request
            if (!gdatap->isMemberDataPending() && !gdatap->isMemberDataComplete())
            {
                LLGroupMgr::getInstance()->sendCapGroupMembersRequest(mImplementation->mGroupID);
            }
        }
        mPendingUpdate = true;
    }
    else
    {
        mPendingUpdate = false;
        if (mImplementation->mOKButton && mImplementation->mRoleNames->getItemCount())
        {
            mImplementation->mOKButton->setEnabled(true);
        }
    }
}

bool LLPanelGroupInvite::postBuild()
{
    constexpr bool recurse = true;

    mImplementation->mLoadingText = getString("loading");
    mImplementation->mRoleNames = getChild<LLComboBox>("role_name",
                                                               recurse);
    mImplementation->mGroupName = getChild<LLTextBox>("group_name_text", recurse);
    mImplementation->mInvitees =
        getChild<LLNameListCtrl>("invitee_list", recurse);
    if ( mImplementation->mInvitees )
    {
        mImplementation->mInvitees->setColumnOrder({ "name" });
        mImplementation->mInvitees->setCommitOnSelectionChange(true);
        impl* implementation = mImplementation;
        mImplementation->mInvitees->setCommitCallback([implementation]() { impl::callbackSelect(implementation->mInvitees, implementation); });
    }

    // add_button: impl::callbackClickAdd (onAction)
    mImplementation->mRemoveButton =
            getChild<LLButton>("remove_button", recurse);
    if ( mImplementation->mRemoveButton )
    {
        mImplementation->mRemoveButton->setEnabled(false);
    }

    mImplementation->mOKButton =
        getChild<LLButton>("invite_button", recurse);
    if ( mImplementation->mOKButton )
    {
        mImplementation->mOKButton->setEnabled(false);
    }

    // cancel_button: impl::callbackClickCancel (onAction)
    for (const char* name : { "add_button", "remove_button", "invite_button", "cancel_button" })
    {
        getChild<LLButton>(name)->setLabel(xuiLabel("panel_group_invite.xml", name));
    }
    getChild<LLTextBox>("help_text")->setText(xuiLabel("panel_group_invite.xml", "help_text"));

    mImplementation->mOwnerWarning = getString("confirm_invite_owner_str");
    mImplementation->mAlreadyInGroup = getString("already_in_group");
    mImplementation->mTooManySelected = getString("invite_selection_too_large");

    update();

    return (mImplementation->mRoleNames &&
            mImplementation->mInvitees &&
            mImplementation->mRemoveButton);
}

//////////////////////////////////////////////////////////////////////////
// llfloatergroupinvite.cpp

//
// Globals
//
std::map<LLUUID, LLFloaterGroupInvite*> LLFloaterGroupInvite::impl::sInstances;

LLFloaterGroupInvite::impl::impl(const LLUUID& group_id) :
    mGroupID(group_id),
    mInvitePanelp(NULL)
{
}

LLFloaterGroupInvite::impl::~impl()
{
}

//static
void LLFloaterGroupInvite::impl::closeFloater(void* data)
{
    LLFloaterGroupInvite* floaterp = (LLFloaterGroupInvite*) data;

    if ( floaterp ) floaterp->closeFloater();
}

//-----------------------------------------------------------------------------
// Implementation
//-----------------------------------------------------------------------------
LLFloaterGroupInvite::LLFloaterGroupInvite(const LLUUID& group_id)
:   ModelWindow(INVITE_CHANNEL, LLSD().with("id", group_id))
{
    mImpl = new impl(group_id);

    mImpl->mInvitePanelp = new LLPanelGroupInvite(group_id);

    setTitle (mImpl->mInvitePanelp->getString("GroupInvitation"));

    mImpl->mInvitePanelp->setCloseCallback(impl::closeFloater, this);
}

// virtual
LLFloaterGroupInvite::~LLFloaterGroupInvite()
{
    if (mImpl->mGroupID.notNull())
    {
        auto found = impl::sInstances.find(mImpl->mGroupID);
        if (found != impl::sInstances.end() && found->second == this)
        {
            impl::sInstances.erase(found);
        }
    }

    delete mImpl->mInvitePanelp;
    delete mImpl;
}

WidgetSet& LLFloaterGroupInvite::widgets()
{
    return mImpl->mInvitePanelp->mOwnWidgets;
}

void LLFloaterGroupInvite::draw()
{
    mImpl->mInvitePanelp->draw();
}

void LLFloaterGroupInvite::onAction(const LLSD& in)
{
    const std::string action = in["action"].asString();
    if (action == "close")
    {
        closeFloater();
        return;
    }
    if (applyInput(in))
    {
        return;
    }
    if (action != "button")
    {
        return;
    }
    const std::string name = in["name"].asString();
    if (!buttonEnabled(name))
    {
        return;
    }
    LLPanelGroupInvite::impl* implementation = mImpl->mInvitePanelp->mImplementation;
    if (name == "add_button")           LLPanelGroupInvite::impl::callbackClickAdd(mImpl->mInvitePanelp);
    else if (name == "remove_button")   LLPanelGroupInvite::impl::callbackClickRemove(implementation);
    else if (name == "invite_button")   LLPanelGroupInvite::impl::callbackClickOK(implementation);
    else if (name == "cancel_button")   LLPanelGroupInvite::impl::callbackClickCancel(implementation);
}

// static
void LLFloaterGroupInvite::showForGroup(const LLUUID& group_id, uuid_vec_t *agent_ids, bool request_update)
{
    // Make sure group_id isn't null
    if (group_id.isNull())
    {
        LL_WARNS() << "LLFloaterGroupInvite::showForGroup with null group_id!" << LL_ENDL;
        return;
    }

    // libcrystalfrost: the earlier open request on "group" (port/cf_chat_model.h), kept for compatibility: the agents
    // asked for (addUsers drops those whose names are not known yet)
    LLSD request;
    request["kind"] = "invite";
    request["id"] = group_id;
    request["ids"] = LLSD::emptyArray();
    if (agent_ids)
    {
        for (const LLUUID& id : *agent_ids)
        {
            request["ids"].append(id);
        }
    }

    // If we don't have a floater for this group, create one.
    LLFloaterGroupInvite *fgi = get_if_there(impl::sInstances,
                                             group_id,
                                             (LLFloaterGroupInvite*)NULL);
    if (fgi && fgi->isDead())
    {
        fgi = NULL;     // libcrystalfrost: closed this frame (destroyed at the next flush)
    }

    if (request_update)
    {
        // refresh group information
        gAgent.sendAgentDataUpdateRequest();
        LLGroupMgr::getInstance()->clearGroupData(group_id);
    }


    if (!fgi)
    {
        fgi = new LLFloaterGroupInvite(group_id);
        sInviteFloaters.erase(group_id);
        sInviteFloaters[group_id].reset(fgi);

        impl::sInstances[group_id] = fgi;

        fgi->mImpl->mInvitePanelp->clear();
    }

    if (agent_ids != NULL)
    {
        fgi->mImpl->mInvitePanelp->addUsers(*agent_ids);
    }

    fgi->center();
    fgi->openFloater();
    fgi->mImpl->mInvitePanelp->update();

    cf::chat::requestWindow(CHANNEL, request);
}

//////////////////////////////////////////////////////////////////////////
// llpanelgroupbulkimpl.h, llpanelgroupbulk.h, llpanelgroupbulkban.h

class LLPanelGroupBulk;

class LLPanelGroupBulkImpl
{
public:
    LLPanelGroupBulkImpl(const LLUUID& group_id);
    ~LLPanelGroupBulkImpl();

    void callbackClickAdd(LLPanelGroupBulk* panelp);
    static void callbackClickRemove(void* userdata);

    static void callbackClickCancel(void* userdata);

    static void callbackSelect(LLUICtrl* ctrl, void* userdata);

    void addUsers(const uuid_vec_t& agent_ids);

    void onAvatarNameCache(const LLUUID& agent_id, const LLAvatarName& av_name);

    void handleRemove();
    void handleSelection();

    void addUsers(const std::vector<std::string>& names, const uuid_vec_t& agent_ids);
    void setGroupName(const std::string& name);


public:
    static const S32 MAX_GROUP_INVITES = 100;   // Max invites per request. 100 to match server cap.


    LLUUID              mGroupID;

    LLNameListCtrl*     mBulkAgentList;
    LLButton*           mOKButton;
    LLButton*           mAddButton;
    LLButton*           mRemoveButton;
    LLTextBox*          mGroupName;

    std::string         mLoadingText;
    std::string         mTooManySelected;
    std::string         mBanNotPermitted;
    std::string         mBanLimitFail;
    std::string         mCannotBanYourself;

    std::set<LLUUID>    mInviteeIDs;

    void (*mCloseCallback)(void* data);
    void* mCloseCallbackUserData;
    std::map<LLUUID, boost::signals2::connection> mAvatarNameCacheConnections;

    // The following are for the LLPanelGroupInvite subclass only.
    // These aren't needed for LLPanelGroupBulkBan, but if we have to add another
    // group bulk floater for some reason, we'll have these objects too.
public:
    LLComboBox*     mRoleNames;
    std::string     mOwnerWarning;
    std::string     mAlreadyInGroup;
    bool            mConfirmedOwnerInvite;
    bool            mListFullNotificationSent;
};

// Base panel class for bulk group invite / ban floaters
class LLPanelGroupBulk : public GPanel
{
public:
    LLPanelGroupBulk(const LLUUID& group_id, const std::string& xml_file);
    virtual ~LLPanelGroupBulk();

public:
    static void callbackClickSubmit(void* userdata) {}
    virtual void submit() = 0;

public:
    virtual void clear();
    virtual void update();
    virtual void draw();

protected:
    virtual void updateGroupName();
    virtual void updateGroupData();

public:
    // this callback is being used to add a user whose fullname isn't been loaded before invoking of addUsers().
    virtual void addUserCallback(const LLUUID& id, const LLAvatarName& av_name);
    virtual void setCloseCallback(void (*close_callback)(void*), void* data);

    virtual void addUsers(uuid_vec_t& agent_ids);

public:
    WidgetSet mOwnWidgets;
    LLPanelGroupBulkImpl* mImplementation;

protected:
    bool mPendingGroupPropertiesUpdate;
    bool mPendingRoleDataUpdate;
    bool mPendingMemberDataUpdate;
};

class LLPanelGroupBulkBan : public LLPanelGroupBulk
{
public:
    LLPanelGroupBulkBan(const LLUUID& group_id);
    ~LLPanelGroupBulkBan() {}

    virtual bool postBuild();

    static void callbackClickSubmit(void* userdata);
    virtual void submit();
private:
    std::string buildResidentsArgument(std::vector<LLAvatarName> avatar_names, const std::string &format);
};

// llfloatergroupbulkban.h
class LLFloaterGroupBulkBan : public ModelWindow
{
public:
    LLFloaterGroupBulkBan(const LLUUID& group_id = LLUUID::null);
    ~LLFloaterGroupBulkBan();

    static void showForGroup(const LLUUID& group_id, uuid_vec_t* agent_ids = NULL);

    class impl;
    impl* mImpl;

    WidgetSet& widgets() override;
    void draw() override;
    void onAction(const LLSD& in);
    void center() {}
};

class LLFloaterGroupBulkBan::impl
{
public:
    impl(const LLUUID& group_id) : mGroupID(group_id), mBulkBanPanelp(NULL) {}
    ~impl() {}

    static void closeFloater(void* data);

public:
    LLUUID mGroupID;
    LLPanelGroupBulkBan* mBulkBanPanelp;

    static std::map<LLUUID, LLFloaterGroupBulkBan*> sInstances;
};

namespace
{
    std::map<LLUUID, std::unique_ptr<LLFloaterGroupBulkBan>> sBanFloaters;
}

//////////////////////////////////////////////////////////////////////////
// llpanelgroupbulk.cpp

LLPanelGroupBulkImpl::LLPanelGroupBulkImpl(const LLUUID& group_id) :
    mGroupID(group_id),
    mBulkAgentList(nullptr),
    mOKButton(nullptr),
    mAddButton(nullptr),
    mRemoveButton(nullptr),
    mGroupName(nullptr),
    mLoadingText(),
    mTooManySelected(),
    mCloseCallback(nullptr),
    mCloseCallbackUserData(nullptr),
    mRoleNames(nullptr),
    mOwnerWarning(),
    mAlreadyInGroup(),
    mConfirmedOwnerInvite(false),
    mListFullNotificationSent(false)
{
}

LLPanelGroupBulkImpl::~LLPanelGroupBulkImpl()
{
    for (auto& [id, connection] : mAvatarNameCacheConnections)
    {
        if (connection.connected())
            connection.disconnect();
    }

    mAvatarNameCacheConnections.clear();
}

void LLPanelGroupBulkImpl::callbackClickAdd(LLPanelGroupBulk* panelp)
{
    // libcrystalfrost: the renderer's avatar picker (channel "avatar_picker"); its answer finds this window again by its
    // group. LLFloaterAvatarPicker::show() returns NULL (the picker is the renderer's): the members request Firestorm
    // sends once the picker opened is sent here
    const LLUUID group_id = mGroupID;
    LLFloaterAvatarPicker* picker = LLFloaterAvatarPicker::show(
        [group_id](const uuid_vec_t& agent_ids, const std::vector<LLAvatarName>&)
        {
            auto found = sBanFloaters.find(group_id);
            if (found != sBanFloaters.end() && !found->second->isDead())
            {
                found->second->mImpl->mBulkBanPanelp->mImplementation->addUsers(agent_ids);
            }
        }, true, false, false, "group_ban");
    (void)picker;
    {
        LLGroupMgr::getInstance()->sendCapGroupMembersRequest(mGroupID);
    }
}

// static
void LLPanelGroupBulkImpl::callbackClickRemove(void* userdata)
{
    if (LLPanelGroupBulkImpl* selfp = (LLPanelGroupBulkImpl*)userdata)
    {
        selfp->handleRemove();
    }
}

// static
void LLPanelGroupBulkImpl::callbackClickCancel(void* userdata)
{
    if (LLPanelGroupBulkImpl* selfp = (LLPanelGroupBulkImpl*)userdata)
    {
        (*(selfp->mCloseCallback))(selfp->mCloseCallbackUserData);
    }
}

// static
void LLPanelGroupBulkImpl::callbackSelect(LLUICtrl* ctrl, void* userdata)
{
    if (LLPanelGroupBulkImpl* selfp = (LLPanelGroupBulkImpl*)userdata)
    {
        selfp->handleSelection();
    }
}

void LLPanelGroupBulkImpl::addUsers(const uuid_vec_t& agent_ids)
{
    for (const LLUUID& agent_id : agent_ids)
    {
        if (LLAvatarName av_name; LLAvatarNameCache::get(agent_id, &av_name))
        {
            onAvatarNameCache(agent_id, av_name);
        }
        else
        {
            if (auto found = mAvatarNameCacheConnections.find(agent_id); found != mAvatarNameCacheConnections.end())
            {
                if (found->second.connected())
                    found->second.disconnect();

                mAvatarNameCacheConnections.erase(found);
            }

            mAvatarNameCacheConnections.try_emplace(agent_id, LLAvatarNameCache::get(agent_id,
                [&](const LLUUID& agent_id, const LLAvatarName& av_name)
                {
                    onAvatarNameCache(agent_id, av_name);
                }));
        }
    }
}

void LLPanelGroupBulkImpl::onAvatarNameCache(const LLUUID& agent_id, const LLAvatarName& av_name)
{
    if (auto found = mAvatarNameCacheConnections.find(agent_id); found != mAvatarNameCacheConnections.end())
    {
        if (found->second.connected())
            found->second.disconnect();

        mAvatarNameCacheConnections.erase(found);
    }

    addUsers({ av_name.getCompleteName() }, { agent_id });
}

void LLPanelGroupBulkImpl::handleRemove()
{
    std::vector<LLScrollListItem*> selection = mBulkAgentList->getAllSelected();
    if (selection.empty())
        return;

    for (const LLScrollListItem* item : selection)
    {
        mInviteeIDs.erase(item->getUUID());
    }

    mBulkAgentList->deleteSelectedItems();
    mRemoveButton->setEnabled(false);

    if (mOKButton && mOKButton->getEnabled() && mBulkAgentList->isEmpty())
    {
        mOKButton->setEnabled(false);
    }
}

void LLPanelGroupBulkImpl::handleSelection()
{
    mRemoveButton->setEnabled(mBulkAgentList->getFirstSelected());
}

void LLPanelGroupBulkImpl::addUsers(const std::vector<std::string>& names, const uuid_vec_t& agent_ids)
{
    if (mListFullNotificationSent)
    {
        return;
    }

    if (!mListFullNotificationSent &&
        (names.size() + mInviteeIDs.size() > MAX_GROUP_INVITES))
    {
        mListFullNotificationSent = true;

        // Fail! Show a warning and don't add any names.
        LLSD msg;
        msg["MESSAGE"] = mTooManySelected;
        LLNotificationsUtil::add("GenericAlert", msg);
        return;
    }

    for (S32 i = 0; i < (S32)names.size(); ++i)
    {
        const LLUUID& id = agent_ids[i];

        if (mInviteeIDs.find(id) != mInviteeIDs.end())
        {
            continue;
        }

        // Add the name to the name list
        LLSD row;
        row["id"] = id;
        row["columns"][0]["value"] = names[i];

        mBulkAgentList->addElement(row);
        mInviteeIDs.insert(id);

        // We've successfully added someone to the list.
        if (mOKButton && !mOKButton->getEnabled())
        {
            mOKButton->setEnabled(true);
        }
    }
}

void LLPanelGroupBulkImpl::setGroupName(const std::string& name)
{
    if (mGroupName)
    {
        mGroupName->setText(name);
    }
}


LLPanelGroupBulk::LLPanelGroupBulk(const LLUUID& group_id, const std::string& xml_file) :
    GPanel(&mOwnWidgets, xml_file, ""),
    mImplementation(new LLPanelGroupBulkImpl(group_id)),
    mPendingGroupPropertiesUpdate(false),
    mPendingRoleDataUpdate(false),
    mPendingMemberDataUpdate(false)
{
}

LLPanelGroupBulk::~LLPanelGroupBulk()
{
    delete mImplementation;
}

void LLPanelGroupBulk::clear()
{
    mImplementation->mInviteeIDs.clear();

    if (mImplementation->mBulkAgentList)
    {
        mImplementation->mBulkAgentList->deleteAllItems();
    }

    if (mImplementation->mOKButton)
    {
        mImplementation->mOKButton->setEnabled(false);
    }
}

void LLPanelGroupBulk::update()
{
    updateGroupName();
    updateGroupData();
}

void LLPanelGroupBulk::draw()
{
    update();
}

void LLPanelGroupBulk::updateGroupName()
{
    LLGroupMgrGroupData* gdatap = LLGroupMgr::getInstance()->getGroupData(mImplementation->mGroupID);

    if (gdatap &&
        gdatap->isGroupPropertiesDataComplete())
    {
        // Only do work if the current group name differs
        if (mImplementation->mGroupName->getText().compare(gdatap->mName) != 0)
        {
            mImplementation->setGroupName(gdatap->mName);
        }
    }
    else
    {
        mImplementation->setGroupName(mImplementation->mLoadingText);
    }
}

void LLPanelGroupBulk::updateGroupData()
{
    LLGroupMgrGroupData* gdatap = LLGroupMgr::getInstance()->getGroupData(mImplementation->mGroupID);
    if (gdatap && gdatap->isGroupPropertiesDataComplete())
    {
        mPendingGroupPropertiesUpdate = false;
    }
    else if (!mPendingGroupPropertiesUpdate)
    {
        mPendingGroupPropertiesUpdate = true;
        LLGroupMgr::getInstance()->sendGroupPropertiesRequest(mImplementation->mGroupID);
    }

    if (gdatap && gdatap->isRoleDataComplete())
    {
        mPendingRoleDataUpdate = false;
    }
    else if (!mPendingRoleDataUpdate)
    {
        mPendingRoleDataUpdate = true;
        LLGroupMgr::getInstance()->sendGroupRoleDataRequest(mImplementation->mGroupID);
    }

    if (gdatap && gdatap->isMemberDataComplete())
    {
        mPendingMemberDataUpdate = false;
    }
    else if (!mPendingMemberDataUpdate)
    {
        mPendingMemberDataUpdate = true;
        LLGroupMgr::getInstance()->sendCapGroupMembersRequest(mImplementation->mGroupID);
    }
}

void LLPanelGroupBulk::addUserCallback(const LLUUID& id, const LLAvatarName& av_name)
{
    mImplementation->addUsers({ av_name.getAccountName() }, { id });
}

void LLPanelGroupBulk::setCloseCallback(void (*close_callback)(void*), void* data)
{
    mImplementation->mCloseCallback         = close_callback;
    mImplementation->mCloseCallbackUserData = data;
}

void LLPanelGroupBulk::addUsers(uuid_vec_t& agent_ids)
{
    std::vector<std::string> names;
    for (size_t i = 0; i < agent_ids.size(); i++)
    {
        std::string fullname;
        const LLUUID& agent_id = agent_ids[i];
        LLViewerObject* dest = gObjectList.findObject(agent_id);
        if (dest && dest->isAvatar())
        {
            LLNameValue* nvfirst = dest->getNVPair("FirstName");
            LLNameValue* nvlast = dest->getNVPair("LastName");
            if (nvfirst && nvlast)
            {
                fullname = LLCacheName::buildFullName(nvfirst->getString(), nvlast->getString());
            }

            if (!fullname.empty())
            {
                names.push_back(fullname);
            }
            else
            {
                LL_WARNS() << "llPanelGroupBulk: Selected avatar has no name: " << dest->getID() << LL_ENDL;
                names.push_back("(Unknown)");
            }
        }
        else
        {
            // Looks like the user tries to invite a friend which is offline.
            // For offline avatar_id gObjectList.findObject() will return null
            // so we need to do this additional search in avatar tracker, see EXT-4732
            if (LLAvatarTracker::instance().isBuddy(agent_id))
            {
                LLAvatarName av_name;
                if (!LLAvatarNameCache::get(agent_id, &av_name))
                {
                    // Actually it shouldn't happen, just in case
                    LLAvatarNameCache::get(LLUUID(agent_id),
                        [&](const LLUUID& agent_id, const LLAvatarName& av_name)
                        {
                            addUserCallback(agent_id, av_name);
                        });
                    // for this special case!
                    // when there is no cached name we should remove resident from agent_ids list to avoid breaking of sequence
                    // removed id will be added in callback
                    agent_ids.erase(agent_ids.begin() + i);
                    i--; // To process the next agent_id with the same index
                }
                else
                {
                    names.push_back(av_name.getAccountName());
                }
            }
        }
    }
    mImplementation->mListFullNotificationSent = false;
    mImplementation->addUsers(names, agent_ids);
}

//////////////////////////////////////////////////////////////////////////
// llpanelgroupbulkban.cpp

LLPanelGroupBulkBan::LLPanelGroupBulkBan(const LLUUID& group_id) : LLPanelGroupBulk(group_id, "panel_group_bulk_ban.xml")
{
    // Pass on construction of this panel to the control factory.
    // libcrystalfrost: buildFromFile( "panel_group_bulk_ban.xml") builds its widgets and calls postBuild()
    postBuild();
}

bool LLPanelGroupBulkBan::postBuild()
{
    constexpr bool recurse = true;

    mImplementation->mLoadingText = getString("loading");
    mImplementation->mGroupName = getChild<LLTextBox>("group_name_text", recurse);
    mImplementation->mBulkAgentList = getChild<LLNameListCtrl>("banned_agent_list", recurse);
    if ( mImplementation->mBulkAgentList )
    {
        mImplementation->mBulkAgentList->setColumnOrder({ "name" });
        mImplementation->mBulkAgentList->setCommitOnSelectionChange(true);
        LLPanelGroupBulkImpl* implementation = mImplementation;
        mImplementation->mBulkAgentList->setCommitCallback([implementation]() { LLPanelGroupBulkImpl::callbackSelect(implementation->mBulkAgentList, implementation); });
    }

    mImplementation->mAddButton = getChild<LLButton>("add_button", recurse);
    // default to opening avatarpicker automatically
    // libcrystalfrost: its click is onAction's (mImplementation->callbackClickAdd(this))

    mImplementation->mRemoveButton =
        getChild<LLButton>("remove_button", recurse);
    mImplementation->mRemoveButton->setEnabled(false);

    mImplementation->mOKButton =
        getChild<LLButton>("ban_button", recurse);
    mImplementation->mOKButton->setEnabled(false);

    // cancel_button: LLPanelGroupBulkImpl::callbackClickCancel (onAction)
    for (const char* name : { "add_button", "remove_button", "ban_button", "cancel_button" })
    {
        getChild<LLButton>(name)->setLabel(xuiLabel("panel_group_bulk_ban.xml", name));
    }
    getChild<LLTextBox>("help_text")->setText(xuiLabel("panel_group_bulk_ban.xml", "help_text"));

    mImplementation->mTooManySelected = getString("ban_selection_too_large");
    mImplementation->mBanNotPermitted = getString("ban_not_permitted");
    mImplementation->mBanLimitFail = getString("ban_limit_fail");
    mImplementation->mCannotBanYourself = getString("cant_ban_yourself");

    update();
    return true;
}

// TODO: Refactor the shitty callback functions with void* -- just use boost::bind to call submit() instead.
void LLPanelGroupBulkBan::callbackClickSubmit(void* userdata)
{
    LLPanelGroupBulkBan* selfp = (LLPanelGroupBulkBan*)userdata;

    if(selfp)
        selfp->submit();
}


void LLPanelGroupBulkBan::submit()
{
    if (!gAgent.hasPowerInGroup(mImplementation->mGroupID, GP_GROUP_BAN_ACCESS))
    {
        // Fail! Agent no longer have ban rights. Permissions could have changed after button was pressed.
        LLSD msg;
        msg["MESSAGE"] = mImplementation->mBanNotPermitted;
        LLNotificationsUtil::add("GenericAlert", msg);
        (*(mImplementation->mCloseCallback))(mImplementation->mCloseCallbackUserData);
        return;
    }
    LLGroupMgrGroupData * group_datap = LLGroupMgr::getInstance()->getGroupData(mImplementation->mGroupID);
    if (group_datap && group_datap->mBanList.size() >= GB_MAX_BANNED_AGENTS)
    {
        // Fail! Size limit exceeded. List could have updated after button was pressed.
        LLSD msg;
        msg["MESSAGE"] = mImplementation->mBanLimitFail;
        LLNotificationsUtil::add("GenericAlert", msg);
        (*(mImplementation->mCloseCallback))(mImplementation->mCloseCallbackUserData);
        return;
    }
    std::vector<LLUUID> banned_agent_list;
    std::vector<LLScrollListItem*> agents = mImplementation->mBulkAgentList->getAllData();
    std::vector<LLScrollListItem*>::iterator iter = agents.begin();
    for(;iter != agents.end(); ++iter)
    {
        LLScrollListItem* agent = *iter;
        banned_agent_list.push_back(agent->getUUID());
    }

    const S32 MAX_BANS_PER_REQUEST = 100; // Max bans per request. 100 to match server cap.
    if (banned_agent_list.size() > MAX_BANS_PER_REQUEST)
    {
        // Fail!
        LLSD msg;
        msg["MESSAGE"] = mImplementation->mTooManySelected;
        LLNotificationsUtil::add("GenericAlert", msg);
        (*(mImplementation->mCloseCallback))(mImplementation->mCloseCallbackUserData);
        return;
    }

    // remove already banned users and yourself from request.
    std::vector<LLAvatarName> banned_avatar_names;
    std::vector<LLAvatarName> out_of_limit_names;
    bool banning_self = false;
    std::vector<LLUUID>::iterator conflict = std::find(banned_agent_list.begin(), banned_agent_list.end(), gAgent.getID());
    if (conflict != banned_agent_list.end())
    {
        banned_agent_list.erase(conflict);
        banning_self = true;
    }
    if (group_datap)
    {
        for (const auto& [group_ban_agent_id, group_ban_data] : group_datap->mBanList)
        {
            std::vector<LLUUID>::iterator conflict = std::find(banned_agent_list.begin(), banned_agent_list.end(), group_ban_agent_id);
            if (conflict != banned_agent_list.end())
            {
                LLAvatarName av_name;
                LLAvatarNameCache::get(group_ban_agent_id, &av_name);
                banned_avatar_names.emplace_back(av_name);

                banned_agent_list.erase(conflict);
                if (banned_agent_list.empty())
                {
                    break;
                }
            }
        }
        // this check should always be the last one before we send the request.
        // Otherwise we have a possibility of cutting more then we need to.
        if (banned_agent_list.size() > GB_MAX_BANNED_AGENTS - group_datap->mBanList.size())
        {
            std::vector<LLUUID>::iterator exeedes_limit = banned_agent_list.begin() + GB_MAX_BANNED_AGENTS - group_datap->mBanList.size();
            for (std::vector<LLUUID>::iterator itor = exeedes_limit ;
                itor != banned_agent_list.end(); ++itor)
            {
                LLAvatarName av_name;
                LLAvatarNameCache::get(*itor, &av_name);
                out_of_limit_names.push_back(av_name);
            }
            banned_agent_list.erase(exeedes_limit,banned_agent_list.end());
        }
    }

    // sending request and ejecting members
    if (banned_agent_list.size() != 0)
    {
        LLGroupMgr::getInstance()->sendGroupBanRequest(LLGroupMgr::REQUEST_POST, mImplementation->mGroupID, LLGroupMgr::BAN_CREATE | LLGroupMgr::BAN_UPDATE, banned_agent_list);
        LLGroupMgr::getInstance()->sendGroupMemberEjects(mImplementation->mGroupID, banned_agent_list);
    }

    // building notification
    if (banned_avatar_names.size() > 0 || banning_self || out_of_limit_names.size() > 0)
    {
        std::string reasons;
        if(banned_avatar_names.size() > 0)
        {
            reasons = "\n " + buildResidentsArgument(banned_avatar_names, "residents_already_banned");
        }

        if(banning_self)
        {
            reasons += "\n " + mImplementation->mCannotBanYourself;
        }

        if(out_of_limit_names.size() > 0)
        {
            reasons += "\n " + buildResidentsArgument(out_of_limit_names, "ban_limit_reached");
        }

        LLStringUtil::format_map_t msg_args;
        msg_args["[REASONS]"] = reasons;
        LLSD msg;
        if (banned_agent_list.size() == 0)
        {
            msg["MESSAGE"] = getString("ban_failed", msg_args);
        }
        else
        {
            msg["MESSAGE"] = getString("partial_ban", msg_args);
        }
        LLNotificationsUtil::add("GenericAlert", msg);
    }

    //then close
    (*(mImplementation->mCloseCallback))(mImplementation->mCloseCallbackUserData);
}

std::string LLPanelGroupBulkBan::buildResidentsArgument(std::vector<LLAvatarName> avatar_names, const std::string &format)
{
    std::string names_string;
    LLAvatarActions::buildResidentsString(avatar_names, names_string);
    LLStringUtil::format_map_t args;
    args["[RESIDENTS]"] = names_string;
    return getString(format, args);
}

//////////////////////////////////////////////////////////////////////////
// llfloatergroupbulkban.cpp

//
// Globals
//
std::map<LLUUID, LLFloaterGroupBulkBan*> LLFloaterGroupBulkBan::impl::sInstances;

void LLFloaterGroupBulkBan::impl::closeFloater(void* data)
{
    LLFloaterGroupBulkBan* floaterp = (LLFloaterGroupBulkBan*)data;
    if(floaterp)
        floaterp->closeFloater();
}

//-----------------------------------------------------------------------------
// Implementation
//-----------------------------------------------------------------------------
LLFloaterGroupBulkBan::LLFloaterGroupBulkBan(const LLUUID& group_id/*=LLUUID::null*/)
    : ModelWindow(BAN_CHANNEL, LLSD().with("id", group_id))
{
    mImpl = new impl(group_id);
    mImpl->mBulkBanPanelp = new LLPanelGroupBulkBan(group_id);

    setTitle(mImpl->mBulkBanPanelp->getString("GroupBulkBan"));
    mImpl->mBulkBanPanelp->setCloseCallback(impl::closeFloater, this);
}

LLFloaterGroupBulkBan::~LLFloaterGroupBulkBan()
{
    if(mImpl->mGroupID.notNull())
    {
        auto found = impl::sInstances.find(mImpl->mGroupID);
        if (found != impl::sInstances.end() && found->second == this)
        {
            impl::sInstances.erase(found);
        }
    }

    delete mImpl->mBulkBanPanelp;
    delete mImpl;
}

WidgetSet& LLFloaterGroupBulkBan::widgets()
{
    return mImpl->mBulkBanPanelp->mOwnWidgets;
}

void LLFloaterGroupBulkBan::draw()
{
    mImpl->mBulkBanPanelp->draw();
}

void LLFloaterGroupBulkBan::onAction(const LLSD& in)
{
    const std::string action = in["action"].asString();
    if (action == "close")
    {
        closeFloater();
        return;
    }
    if (applyInput(in))
    {
        return;
    }
    if (action != "button")
    {
        return;
    }
    const std::string name = in["name"].asString();
    if (!buttonEnabled(name))
    {
        return;
    }
    LLPanelGroupBulkImpl* implementation = mImpl->mBulkBanPanelp->mImplementation;
    if (name == "add_button")           implementation->callbackClickAdd(mImpl->mBulkBanPanelp);
    else if (name == "remove_button")   LLPanelGroupBulkImpl::callbackClickRemove(implementation);
    else if (name == "ban_button")      LLPanelGroupBulkBan::callbackClickSubmit(mImpl->mBulkBanPanelp);
    else if (name == "cancel_button")   LLPanelGroupBulkImpl::callbackClickCancel(implementation);
}

void LLFloaterGroupBulkBan::showForGroup(const LLUUID& group_id, uuid_vec_t* agent_ids)
{
    // Make sure group_id isn't null
    if (group_id.isNull())
    {
        LL_WARNS() << "LLFloaterGroupInvite::showForGroup with null group_id!" << LL_ENDL;
        return;
    }

    // If we don't have a floater for this group, create one.
    LLFloaterGroupBulkBan* fgb = get_if_there(impl::sInstances,
        group_id,
        (LLFloaterGroupBulkBan*)NULL);
    if (fgb && fgb->isDead())
    {
        fgb = NULL;     // libcrystalfrost: closed this frame (destroyed at the next flush)
    }
    if (!fgb)
    {
        fgb = new LLFloaterGroupBulkBan(group_id);
        sBanFloaters.erase(group_id);
        sBanFloaters[group_id].reset(fgb);

        impl::sInstances[group_id] = fgb;

        fgb->mImpl->mBulkBanPanelp->clear();
    }

    if (agent_ids != NULL)
    {
        fgb->mImpl->mBulkBanPanelp->addUsers(*agent_ids);
    }

    fgb->center();
    fgb->openFloater();
    fgb->mImpl->mBulkBanPanelp->update();
}

//////////////////////////////////////////////////////////////////////////
// fsfloatergrouptitles.h / .cpp

class FSFloaterGroupTitles;

class FSGroupTitlesObserver : LLGroupMgrObserver
{

public:
    FSGroupTitlesObserver(const LLGroupData& group_data, FSFloaterGroupTitles* parent);
    virtual ~FSGroupTitlesObserver();

    void changed(LLGroupChange gc) override;

protected:
    FSFloaterGroupTitles*           mParent;    // libcrystalfrost: LLHandle<FSFloaterGroupTitles> (the floater deletes its observers)
    LLGroupData                     mGroupData;
};

class FSFloaterGroupTitles : public ModelWindow, public LLGroupMgrObserver, public LLOldEvents::LLSimpleListener, public GPanel
{

public:
    FSFloaterGroupTitles(const LLSD &);
    virtual ~FSFloaterGroupTitles();

    bool postBuild();
    void onOpen(const LLSD& key);

    void changed(LLGroupChange gc) override;
    bool handleEvent(LLPointer<LLOldEvents::LLEvent> event, const LLSD& userdata) override; // called on agent group list changes

    void processGroupTitleResults(const LLGroupData& group_data);

    // libcrystalfrost
    WidgetSet& widgets() override { return mOwnWidgets; }
    void onAction(const LLSD& in);
    WidgetSet mOwnWidgets;

private:
    void clearObservers();

    void addListItem(const LLUUID& group_id, const LLUUID& role_id, const std::string& title,
        const std::string& group_name, bool is_active, bool is_no_group = true);

    void refreshGroupTitles();
    void activateGroupTitle();
    void selectedTitleChanged();
    void openGroupInfo();
    void onFilterEdit(const std::string& search_string);

    void onSetRegion();
    void onSetRegionManual();
    void onClearRegion();
    void onUseDefaultToggle();
    void onSetAsDefault();
    void updateDefaultColumn();
    void updateRegionColumn();

    LLButton*           mActivateButton;
    LLButton*           mRefreshButton;
    LLButton*           mInfoButton;
    LLButton*           mSetRegionButton;
    LLButton*           mSetRegionManualButton;
    LLButton*           mClearRegionButton;
    LLButton*           mSetDefaultButton;
    LLCheckBoxCtrl*     mUseDefaultCheck;
    LLScrollListCtrl*   mTitleList;

    std::string         mFilterSubString;
    std::string         mFilterSubStringOrig;

    boost::signals2::connection mAssignmentsChangedConnection;

    typedef std::map<LLUUID, FSGroupTitlesObserver*> observer_map_t;
    observer_map_t      mGroupTitleObserverMap;
};

namespace
{
    std::unique_ptr<FSFloaterGroupTitles> sTitlesFloater;   // LLFloaterReg "fs_group_titles" (single instance)
}

/////////////////////////////////////////////////////
// FSGroupTitlesObserver class
//
FSGroupTitlesObserver::FSGroupTitlesObserver(const LLGroupData& group_data, FSFloaterGroupTitles* parent) :
    LLGroupMgrObserver(group_data.mID),
    mGroupData(group_data),
    mParent(parent)
{
    LLGroupMgr::instance().addObserver(this);
}

FSGroupTitlesObserver::~FSGroupTitlesObserver()
{
    LLGroupMgr::instance().removeObserver(this);
}

void FSGroupTitlesObserver::changed(LLGroupChange gc)
{
    if (gc == GC_TITLES && mParent && !mParent->isDead())
    {
        mParent->processGroupTitleResults(mGroupData);
    }
}


/////////////////////////////////////////////////////
// FSGroupTitles class
//
FSFloaterGroupTitles::FSFloaterGroupTitles(const LLSD& key) :
    ModelWindow(TITLES_CHANNEL, LLSD::emptyMap()),
    GPanel(&mOwnWidgets, "floater_fs_group_titles.xml", ""),
    mFilterSubString(LLStringUtil::null),
    mFilterSubStringOrig(LLStringUtil::null)
{
    // Register observer and event listener
    LLGroupMgr::getInstance()->addObserver(this);

    // Don't use "new group" listener. The "new group" event
    // will be fired n times with n = number of groups!
    gAgent.addListener(this, "update grouptitle list");
}

FSFloaterGroupTitles::~FSFloaterGroupTitles()
{
    gAgent.removeListener(this);
    LLGroupMgr::getInstance()->removeObserver(this);

    if (mAssignmentsChangedConnection.connected())
    {
        mAssignmentsChangedConnection.disconnect();
    }

    // CF-CUT(UI): the clear-region context menu (the renderer's)

    // Clean up still registered observers
    clearObservers();
}

bool FSFloaterGroupTitles::postBuild()
{
    mActivateButton = getChild<LLButton>("btnActivate");
    mRefreshButton = getChild<LLButton>("btnRefresh");
    mInfoButton = getChild<LLButton>("btnInfo");
    mSetRegionButton = getChild<LLButton>("btnSetRegion");
    mSetRegionManualButton = getChild<LLButton>("btnSetRegionManual");
    mClearRegionButton = getChild<LLButton>("btnClearRegion");
    mSetDefaultButton = getChild<LLButton>("btnSetDefault");
    mUseDefaultCheck = getChild<LLCheckBoxCtrl>("use_default_title");
    mTitleList = getChild<LLScrollListCtrl>("title_list");
    // CF-CUT(UI): mFilterEditor ("filter_input"): its commit is the renderer's "filter" (onFilterEdit)
    setTitle(xuiTitle("floater_fs_group_titles.xml"));

    for (const char* name : { "btnActivate", "btnRefresh", "btnInfo", "btnSetRegion", "btnSetRegionManual",
                              "btnClearRegion", "btnSetDefault" })
    {
        getChild<LLButton>(name)->setLabel(xuiLabel("floater_fs_group_titles.xml", name));
    }
    mUseDefaultCheck->setLabel(xuiLabel("floater_fs_group_titles.xml", "use_default_title"));

    // the button callbacks: onAction
    mUseDefaultCheck->setCommitCallback(boost::bind(&FSFloaterGroupTitles::onUseDefaultToggle, this));
    mTitleList->setDoubleClickCallback(boost::bind(&FSFloaterGroupTitles::activateGroupTitle, this));
    mTitleList->setCommitCallback(boost::bind(&FSFloaterGroupTitles::selectedTitleChanged, this));

    mSetRegionButton->setEnabled(false);
    mSetRegionManualButton->setEnabled(false);
    mClearRegionButton->setEnabled(false);
    mSetDefaultButton->setEnabled(false);
    mUseDefaultCheck->set(FSGroupTitleRegionMgr::getInstance()->getEnabled());
    mAssignmentsChangedConnection = FSGroupTitleRegionMgr::getInstance()->setAssignmentsChangedCallback([this]() { updateRegionColumn(); });

    mTitleList->setColumnOrder({ "default_marker", "grouptitle", "groupname", "regionname", "role_id", "group_id",
                                 "title_sort_column", "name_sort_column", "filter_text" });
    mTitleList->sortByColumn("title_sort_column", true);
    mTitleList->setFilterColumn("filter_text");

    refreshGroupTitles();

    return true;
}

void FSFloaterGroupTitles::onOpen(const LLSD& key)
{
    // CF-CUT(UI): mTitleList->setFocus(true);
}

void FSFloaterGroupTitles::changed(LLGroupChange gc)
{
    switch (gc)
    {
        case GC_MEMBER_DATA:
        case GC_ROLE_MEMBER_DATA:
        case GC_TITLES:
            refreshGroupTitles();
            break;
        default:
            ;
    }
}

bool FSFloaterGroupTitles::handleEvent(LLPointer<LLOldEvents::LLEvent> event, const LLSD& userdata)
{
    if (event->desc() == "update grouptitle list")
    {
        refreshGroupTitles();
        return true;
    }
    return false;
}


void FSFloaterGroupTitles::clearObservers()
{
    for (observer_map_t::iterator it = mGroupTitleObserverMap.begin(); it != mGroupTitleObserverMap.end(); ++it)
    {
        delete it->second;
    }
    mGroupTitleObserverMap.clear();
}

void FSFloaterGroupTitles::addListItem(const LLUUID& group_id, const LLUUID& role_id, const std::string& title,
    const std::string& group_name, bool is_active, bool is_group)
{
    std::string font_style = (is_active ? "BOLD" : "NORMAL");
    std::string region_name = FSGroupTitleRegionMgr::getInstance()->getRegionForTitle(group_id, role_id);

    LLSD item;
    item["id"] = group_id.asString() + role_id.asString(); // Only combination of group id and role id is unique!
    item["columns"][0]["column"] = "grouptitle";
    item["columns"][0]["type"] = "text";
    item["columns"][0]["font"]["style"] = font_style;
    item["columns"][0]["value"] = title;
    item["columns"][1]["column"] = "groupname";
    item["columns"][1]["type"] = "text";
    item["columns"][1]["font"]["style"] = font_style;
    item["columns"][1]["value"] = group_name;
    item["columns"][2]["column"] = "regionname";
    item["columns"][2]["type"] = "text";
    item["columns"][2]["font"]["style"] = font_style;
    item["columns"][2]["value"] = region_name;
    item["columns"][3]["column"] = "role_id";
    item["columns"][3]["type"] = "text";
    item["columns"][3]["value"] = role_id;
    item["columns"][4]["column"] = "group_id";
    item["columns"][4]["type"] = "text";
    item["columns"][4]["value"] = group_id;
    item["columns"][5]["column"] = "title_sort_column";
    item["columns"][5]["type"] = "text";
    item["columns"][5]["value"] = (is_group ? ("1_" + title) : "0");
    item["columns"][6]["column"] = "name_sort_column";
    item["columns"][6]["type"] = "text";
    item["columns"][6]["value"] = (is_group ? ("1_" + group_name) : "0");
    item["columns"][7]["column"] = "filter_text";
    item["columns"][7]["type"] = "text";
    item["columns"][7]["value"] = title + " " + group_name + " " + region_name;
    item["columns"][8]["column"] = "default_marker";
    item["columns"][8]["type"] = "icon";
    item["columns"][8]["halign"] = "center";
    item["columns"][8]["value"] = LLStringUtil::null;

    mTitleList->addElement(item);

    // Need to do use the selectByValue method or there would be multiple
    // selections on login.
    if (is_active)
    {
        mTitleList->selectByValue(group_id.asString() + role_id.asString());
    }
}

void FSFloaterGroupTitles::processGroupTitleResults(const LLGroupData& group_data)
{
    LLGroupMgrGroupData* gmgr_data = LLGroupMgr::getInstance()->getGroupData(group_data.mID);
    if (!gmgr_data || gmgr_data->mTitles.empty())
    {
        return;
    }

    std::string group_name(group_data.mName);
    const std::vector<LLGroupTitle> group_titles = gmgr_data->mTitles;

    // Add group titles
    for (std::vector<LLGroupTitle>::const_iterator it = group_titles.begin(); it != group_titles.end(); ++it)
    {
        LLGroupTitle group_title = *it;
        bool is_active_title = (group_title.mSelected && group_data.mID == gAgent.getGroupID());
        addListItem(group_data.mID, group_title.mRoleID, group_title.mTitle, group_name, is_active_title);
    }

    mTitleList->scrollToShowSelected();
    selectedTitleChanged();
    updateDefaultColumn();

    // Remove observer
    observer_map_t::iterator found_it = mGroupTitleObserverMap.find(group_data.mID);
    if (found_it != mGroupTitleObserverMap.end())
    {
        delete found_it->second;
        mGroupTitleObserverMap.erase(found_it);
    }
}

void FSFloaterGroupTitles::activateGroupTitle()
{
    LLScrollListItem* selected_item = mTitleList->getFirstSelected();
    if (selected_item)
    {
        LLUUID group_id = selected_item->column("group_id").asUUID();
        LLUUID role_id = selected_item->column("role_id").asUUID();

        // Don't update group title for role if "no group" is going to be activated
        if (group_id.notNull())
        {
            LLGroupMgr::getInstance()->sendGroupTitleUpdate(group_id, role_id);
        }

        // Send activate group request only if group is different from current group
        if (gAgent.getGroupID() != group_id)
        {
            LLGroupActions::activate(group_id);
        }
    }
}

void FSFloaterGroupTitles::refreshGroupTitles()
{
    clearObservers();
    mTitleList->clearRows();

    // Add "no group"
    addListItem(LLUUID::null, LLUUID::null, getString("NoGroupTitle"), LLTrans::getString("GroupsNone"), gAgent.getGroupID().isNull(), false);

    for (std::vector<LLGroupData>::iterator it = gAgent.mGroups.begin(); it != gAgent.mGroups.end(); ++it)
    {
        LLGroupData& group_data = *it;
        FSGroupTitlesObserver* roleObserver = new FSGroupTitlesObserver(group_data, this);
        mGroupTitleObserverMap[group_data.mID] = roleObserver;
        LLGroupMgr::getInstance()->sendGroupTitlesRequest(group_data.mID);
    }

    updateDefaultColumn();
}

void FSFloaterGroupTitles::selectedTitleChanged()
{
    LLScrollListItem* selected_item = mTitleList->getFirstSelected();
    if (selected_item)
    {
        LLUUID group_id = selected_item->column("group_id").asUUID();
        LLUUID role_id  = selected_item->column("role_id").asUUID();
        mInfoButton->setEnabled(group_id.notNull());
        const bool has_region = !FSGroupTitleRegionMgr::getInstance()->getRegionForTitle(group_id, role_id).empty();
        mSetRegionButton->setEnabled(true);
        mSetRegionManualButton->setEnabled(true);
        mClearRegionButton->setEnabled(has_region);
        mSetDefaultButton->setEnabled(true);
    }
    else
    {
        mInfoButton->setEnabled(false);
        mSetRegionButton->setEnabled(false);
        mSetRegionManualButton->setEnabled(false);
        mClearRegionButton->setEnabled(false);
        mSetDefaultButton->setEnabled(false);
    }
}

void FSFloaterGroupTitles::openGroupInfo()
{
    LLScrollListItem* selected_item = mTitleList->getFirstSelected();
    if (selected_item)
    {
        LLUUID group_id = selected_item->column("group_id").asUUID();
        LLGroupActions::show(group_id);
    }
}

void FSFloaterGroupTitles::onFilterEdit(const std::string& search_string)
{
    mFilterSubStringOrig = search_string;
    LLStringUtil::trimHead(mFilterSubStringOrig);
    // Searches are case-insensitive
    std::string search_upper = mFilterSubStringOrig;
    LLStringUtil::toUpper(search_upper);

    if (mFilterSubString == search_upper)
    {
        return;
    }

    mFilterSubString = search_upper;

    // Apply new filter.
    mTitleList->setFilterString(mFilterSubStringOrig);
}

void FSFloaterGroupTitles::onSetRegion()
{
    auto* selected_item = mTitleList->getFirstSelected();
    if (!selected_item)
    {
        return;
    }
    const auto group_id = selected_item->column("group_id").asUUID();
    const auto role_id  = selected_item->column("role_id").asUUID();
    FSGroupTitleRegionMgr::getInstance()->setAssignmentForCurrentRegion(group_id, role_id);
    selectedTitleChanged();
}

void FSFloaterGroupTitles::onSetRegionManual()
{
    auto* selected_item = mTitleList->getFirstSelected();
    if (!selected_item)
    {
        return;
    }
    const auto group_id = selected_item->column("group_id").asUUID();
    const auto role_id  = selected_item->column("role_id").asUUID();
    FSGroupTitleRegionMgr::getInstance()->showRegionInputDialog(group_id, role_id);
}

void FSFloaterGroupTitles::onClearRegion()
{
    auto* selected_item = mTitleList->getFirstSelected();
    if (!selected_item)
    {
        return;
    }
    const auto group_id = selected_item->column("group_id").asUUID();
    const auto role_id  = selected_item->column("role_id").asUUID();
    auto* mgr = FSGroupTitleRegionMgr::getInstance();
    std::vector<std::string> regions = mgr->getRegionDisplayNamesForTitle(group_id, role_id);

    if (regions.empty())
    {
        return;
    }

    if (regions.size() == 1)
    {
        mgr->clearAssignmentByRegion(regions[0]);
        selectedTitleChanged();
        return;
    }

    // Multiple regions, build a popup menu
    // libcrystalfrost: the renderer's menu: "clear_menu" {regions, group_id, role_id, all_label}; its items answer
    // "clear_region" {region} (clearAssignmentByRegion) and "clear_all" {group_id, role_id} (clearAssignment)
    LLSD message;
    message["kind"] = "clear_menu";
    LLSD list = LLSD::emptyArray();
    for (const auto& region : regions)
    {
        list.append(region);
    }
    message["regions"] = list;
    message["group_id"] = group_id;
    message["role_id"] = role_id;
    message["all_label"] = getString("ClearAllRegions");
    cf::uimodel::publish(TITLES_CHANNEL, message);
}

void FSFloaterGroupTitles::onUseDefaultToggle()
{
    FSGroupTitleRegionMgr::getInstance()->setEnabled(mUseDefaultCheck->get());
    updateDefaultColumn();
}

void FSFloaterGroupTitles::onSetAsDefault()
{
    LLScrollListItem* selected_item = mTitleList->getFirstSelected();
    if (!selected_item)
    {
        return;
    }
    const LLUUID group_id = selected_item->column("group_id").asUUID();
    const LLUUID role_id  = selected_item->column("role_id").asUUID();
    auto* mgr = FSGroupTitleRegionMgr::getInstance();
    mgr->setDefaultTitle(group_id, role_id);
    mgr->setEnabled(true);
    mUseDefaultCheck->set(true);
    updateDefaultColumn();
}

void FSFloaterGroupTitles::updateDefaultColumn()
{
    auto* mgr = FSGroupTitleRegionMgr::getInstance();
    const bool enabled = mgr->getEnabled();
    const LLUUID default_group = mgr->getDefaultGroupID();
    const LLUUID default_role = mgr->getDefaultRoleID();

    for (auto* item : mTitleList->getAllData())
    {
        const LLUUID group_id = item->column("group_id").asUUID();
        const LLUUID role_id = item->column("role_id").asUUID();
        const bool is_default = enabled && group_id == default_group && role_id == default_role;
        item->setColumn("default_marker", is_default ? LLSD("Check_Mark") : LLSD(LLStringUtil::null));
    }
}

void FSFloaterGroupTitles::updateRegionColumn()
{
    auto* mgr = FSGroupTitleRegionMgr::getInstance();
    for (auto* item : mTitleList->getAllData())
    {
        const auto group_id = item->column("group_id").asUUID();
        const auto role_id  = item->column("role_id").asUUID();
        const std::string region_name = mgr->getRegionForTitle(group_id, role_id);

        item->setColumn("regionname", region_name);

        {
            const std::string title = item->column("grouptitle").asString();
            const std::string group_name = item->column("groupname").asString();
            item->setColumn("filter_text", title + " " + group_name + " " + region_name);
        }
    }
}

void FSFloaterGroupTitles::onAction(const LLSD& in)
{
    const std::string action = in["action"].asString();
    if (action == "close")
    {
        closeFloater();
        return;
    }
    if (action == "filter")
    {
        onFilterEdit(in["text"].asString());
        return;
    }
    if (action == "clear_region")
    {
        FSGroupTitleRegionMgr::getInstance()->clearAssignmentByRegion(in["region"].asString());
        return;
    }
    if (action == "clear_all")
    {
        FSGroupTitleRegionMgr::getInstance()->clearAssignment(in["group_id"].asUUID(), in["role_id"].asUUID());
        return;
    }
    if (applyInput(in) || action != "button")
    {
        return;
    }
    const std::string name = in["name"].asString();
    if (!buttonEnabled(name))
    {
        return;
    }
    if (name == "btnActivate")              activateGroupTitle();
    else if (name == "btnRefresh")          refreshGroupTitles();
    else if (name == "btnInfo")             openGroupInfo();
    else if (name == "btnSetRegion")        onSetRegion();
    else if (name == "btnSetRegionManual")  onSetRegionManual();
    else if (name == "btnClearRegion")      onClearRegion();
    else if (name == "btnSetDefault")       onSetAsDefault();
}

//////////////////////////////////////////////////////////////////////////
// llfloatergroups.cpp: LLFloaterGroupPicker

// helper functions
void init_group_list(LLScrollListCtrl* ctrl, const LLUUID& highlight_id, U64 powers_mask = GP_ALL_POWERS);

class LLFloaterGroupPicker : public ModelWindow, public GPanel
{
public:
    LLFloaterGroupPicker(const LLSD& seed, S32 request);
    ~LLFloaterGroupPicker();

    // Note: Don't return connection; use boost::bind + boost::signals2::trackable to disconnect slots
    typedef boost::signals2::signal<void (LLUUID id)> signal_t;
    void setSelectGroupCallback(const signal_t::slot_type& cb) { mGroupSelectSignal.connect(cb); }
    void setPowersMask(U64 powers_mask);
    bool postBuild();

    // for cases like inviting avatar to group we don't want the none option
    void removeNoneOption();

    // libcrystalfrost
    WidgetSet& widgets() override { return mOwnWidgets; }
    void onAction(const LLSD& in);
    const LLUUID& seed() const { return mID; }
    WidgetSet mOwnWidgets;

protected:
    void ok();
    static void onBtnOK(void* userdata);
    static void onBtnCancel(void* userdata);

protected:
    LLUUID mID;
    U64 mPowersMask;
    signal_t mGroupSelectSignal;
};

namespace
{
    std::map<S32, std::unique_ptr<LLFloaterGroupPicker>> sPickers;   // by request (one per seed, as LLFloaterReg keys it)
    S32 sPickerRequest = 0;
}

LLFloaterGroupPicker::LLFloaterGroupPicker(const LLSD& seed, S32 request)
:   ModelWindow(PICKER_CHANNEL, LLSD().with("request", request)),
    GPanel(&mOwnWidgets, "floater_choose_group.xml", ""),
    mPowersMask(GP_ALL_POWERS),
    mID(seed.asUUID())
{
//  LLUICtrlFactory::getInstance()->buildFloater(this, "floater_choose_group.xml");
    setTitle(xuiTitle("floater_choose_group.xml"));
}

LLFloaterGroupPicker::~LLFloaterGroupPicker()
{
}

void LLFloaterGroupPicker::setPowersMask(U64 powers_mask)
{
    mPowersMask = powers_mask;
    init_group_list(getChild<LLScrollListCtrl>("group list"), gAgent.getGroupID(), mPowersMask);
}


bool LLFloaterGroupPicker::postBuild()
{
    LLScrollListCtrl* list_ctrl = getChild<LLScrollListCtrl>("group list");
    if (list_ctrl)
    {
        list_ctrl->setColumnOrder({ "name" });
        init_group_list(list_ctrl, gAgent.getGroupID(), mPowersMask);
        list_ctrl->setDoubleClickCallback([this]() { onBtnOK(this); });
        // CF-CUT(UI): the list's group context menu (MENU_GROUP)
    }

    // "OK" / "Cancel": onAction
    getChild<LLButton>("OK")->setLabel(xuiLabel("floater_choose_group.xml", "OK"));
    getChild<LLButton>("Cancel")->setLabel(xuiLabel("floater_choose_group.xml", "Cancel"));
    getChild<LLTextBox>("groupdesc")->setText(xuiLabel("floater_choose_group.xml", "groupdesc"));

    getChild<LLButton>("OK")->setEnabled(true);

    return true;
}

void LLFloaterGroupPicker::removeNoneOption()
{
    // Remove group "none" from list. Group "none" is added in init_group_list().
    // Some UI elements use group "none", we need to manually delete it here.
    // Group "none" ID is LLUUID:null.
    LLScrollListCtrl* group_list = getChild<LLScrollListCtrl>("group list");
    if(group_list)
    {
        group_list->selectByValue(LLUUID::null);
        group_list->deleteSelectedItems();  // operateOnSelection(LLCtrlListInterface::OP_DELETE)
    }
}


void LLFloaterGroupPicker::onBtnOK(void* userdata)
{
    LLFloaterGroupPicker* self = (LLFloaterGroupPicker*)userdata;
    if(self) self->ok();
}

void LLFloaterGroupPicker::onBtnCancel(void* userdata)
{
    LLFloaterGroupPicker* self = (LLFloaterGroupPicker*)userdata;
    if(self) self->closeFloater();
}


void LLFloaterGroupPicker::ok()
{
    LLScrollListCtrl* group_list = getChild<LLScrollListCtrl>("group list");
    LLUUID group_id;
    if (group_list)
    {
        group_id = group_list->getCurrentID();
    }
    mGroupSelectSignal(group_id);

    closeFloater();
}

void LLFloaterGroupPicker::onAction(const LLSD& in)
{
    const std::string action = in["action"].asString();
    if (action == "close")
    {
        closeFloater();
        return;
    }
    if (applyInput(in) || action != "button")
    {
        return;
    }
    const std::string name = in["name"].asString();
    if (!buttonEnabled(name))
    {
        return;
    }
    if (name == "OK")           onBtnOK(this);
    else if (name == "Cancel")  onBtnCancel(this);
}

void init_group_list(LLScrollListCtrl* group_list, const LLUUID& highlight_id, U64 powers_mask)
{
    auto count = gAgent.mGroups.size();
    LLUUID id;
    if (!group_list) return;

    group_list->deleteAllItems();   // operateOnAll(LLCtrlListInterface::OP_DELETE)

    for(size_t i = 0; i < count; ++i)
    {
        id = gAgent.mGroups.at(i).mID;
        LLGroupData* group_datap = &gAgent.mGroups.at(i);
        if ((powers_mask == GP_ALL_POWERS) || ((group_datap->mPowers & powers_mask) != 0))
        {
            std::string style = "NORMAL";
            if(highlight_id == id)
            {
                style = "BOLD";
            }

            LLSD element;
            element["id"] = id;
            element["columns"][0]["column"] = "name";
            element["columns"][0]["value"] = group_datap->mName;
            element["columns"][0]["font"]["name"] = "SANSSERIF";
            element["columns"][0]["font"]["style"] = style;

            group_list->addElement(element);
        }
    }

    group_list->sortOnce(0, true);

    // add "none" to list at top
    {
        std::string style = "NORMAL";
        if (highlight_id.isNull())
        {
            style = "BOLD";
        }
        LLSD element;
        element["id"] = LLUUID::null;
        element["columns"][0]["column"] = "name";
        element["columns"][0]["value"] = LLTrans::getString("GroupsNone");
        element["columns"][0]["font"]["name"] = "SANSSERIF";
        element["columns"][0]["font"]["style"] = style;

        group_list->addElement(element, ADD_TOP);
    }

    group_list->selectByValue(highlight_id);
}

//////////////////////////////////////////////////////////////////////////
// the API (port/cf_group_model.h, port/cf_group_panels.h)

void showInviteForGroup(const LLUUID& group_id, const uuid_vec_t* agent_ids, bool request_update)
{
    uuid_vec_t ids;
    if (agent_ids)
    {
        ids = *agent_ids;
    }
    LLFloaterGroupInvite::showForGroup(group_id, agent_ids ? &ids : nullptr, request_update);
}

void showBanForGroup(const LLUUID& group_id, const uuid_vec_t* agent_ids)
{
    uuid_vec_t ids;
    if (agent_ids)
    {
        ids = *agent_ids;
    }
    LLFloaterGroupBulkBan::showForGroup(group_id, agent_ids ? &ids : nullptr);
}

void showGroupPicker(const LLUUID& seed, U64 powers_mask, bool remove_none, std::function<void(LLUUID)> callback)
{
    // LLFloaterReg::showTypedInstance<LLFloaterGroupPicker>("group_picker", LLSD(seed)): one floater per seed
    for (auto& entry : sPickers)
    {
        if (!entry.second->isDead() && entry.second->seed() == seed)
        {
            entry.second->closeFloater();
        }
    }
    const S32 request = ++sPickerRequest;
    std::unique_ptr<LLFloaterGroupPicker> picker(new LLFloaterGroupPicker(LLSD(seed), request));
    LLFloaterGroupPicker* widget = picker.get();
    sPickers[request] = std::move(picker);
    widget->postBuild();
    widget->openFloater();
    // the caller's setup (LLAvatarActions::inviteToGroup)
    widget->setPowersMask(powers_mask);
    if (remove_none)
    {
        widget->removeNoneOption();
    }
    if (callback)
    {
        widget->setSelectGroupCallback(callback);
    }
}

bool titlesVisible()
{
    return sTitlesFloater && !sTitlesFloater->isDead();
}

void showTitles(bool toggle)
{
    // LLFloaterReg::toggleInstance / showInstance("fs_group_titles")
    if (titlesVisible())
    {
        if (toggle)
        {
            sTitlesFloater->closeFloater();
        }
        else
        {
            sTitlesFloater->openFloater();
            sTitlesFloater->onOpen(LLSD());
        }
        return;
    }
    sTitlesFloater.reset(new FSFloaterGroupTitles(LLSD()));
    sTitlesFloater->postBuild();
    sTitlesFloater->openFloater();
    sTitlesFloater->onOpen(LLSD());
    // libcrystalfrost: the earlier open request on "group" (port/cf_chat_model.h), kept for compatibility
    cf::chat::requestWindow(CHANNEL, LLSD().with("kind", "titles"));
}

void hideTitles()
{
    if (titlesVisible())
    {
        sTitlesFloater->closeFloater();
    }
}

void flushWindows()
{
    for (auto it = sInviteFloaters.begin(); it != sInviteFloaters.end(); )
    {
        if (it->second->isDead())
        {
            it = sInviteFloaters.erase(it);
            continue;
        }
        it->second->draw();
        it->second->publish();
        ++it;
    }
    for (auto it = sBanFloaters.begin(); it != sBanFloaters.end(); )
    {
        if (it->second->isDead())
        {
            it = sBanFloaters.erase(it);
            continue;
        }
        it->second->draw();
        it->second->publish();
        ++it;
    }
    if (sTitlesFloater)
    {
        if (sTitlesFloater->isDead())
        {
            sTitlesFloater.reset();
        }
        else
        {
            sTitlesFloater->publish();
        }
    }
    for (auto it = sPickers.begin(); it != sPickers.end(); )
    {
        if (it->second->isDead())
        {
            it = sPickers.erase(it);
            continue;
        }
        it->second->publish();
        ++it;
    }
}

void windowsLogout()
{
    sInviteFloaters.clear();
    sBanFloaters.clear();
    sTitlesFloater.reset();
    sPickers.clear();
}

void inviteAction(const LLSD& in)
{
    if (in["action"].asString() == "refresh")
    {
        for (auto& entry : sInviteFloaters)
        {
            entry.second->forceRepublish();
        }
        return;
    }
    auto found = sInviteFloaters.find(in["id"].asUUID());
    if (found != sInviteFloaters.end() && !found->second->isDead())
    {
        found->second->onAction(in);
    }
}

void banAction(const LLSD& in)
{
    if (in["action"].asString() == "refresh")
    {
        for (auto& entry : sBanFloaters)
        {
            entry.second->forceRepublish();
        }
        return;
    }
    auto found = sBanFloaters.find(in["id"].asUUID());
    if (found != sBanFloaters.end() && !found->second->isDead())
    {
        found->second->onAction(in);
    }
}

void titlesAction(const LLSD& in)
{
    if (!titlesVisible())
    {
        return;
    }
    if (in["action"].asString() == "refresh")
    {
        sTitlesFloater->forceRepublish();
        return;
    }
    sTitlesFloater->onAction(in);
}

void pickerAction(const LLSD& in)
{
    if (in["action"].asString() == "refresh")
    {
        for (auto& entry : sPickers)
        {
            entry.second->forceRepublish();
        }
        return;
    }
    auto found = sPickers.find(in["request"].asInteger());
    if (found != sPickers.end() && !found->second->isDead())
    {
        found->second->onAction(in);
    }
}

void testWindows(const LLSD& in)
{
    // {"op":"group_test","what":"invite","id":<group>,"ids":[agents]}: LLFloaterGroupInvite::showForGroup
    // {"op":"group_test","what":"ban","id":<group>}: LLFloaterGroupBulkBan::showForGroup
    // {"op":"group_test","what":"titles"}: the titles window (LLFloaterReg::toggleInstance("fs_group_titles"))
    // {"op":"group_test","what":"picker","id":<avatar>}: LLAvatarActions::inviteToGroup(id) (the group picker)
    const std::string what = in["what"].asString();
    if (what == "invite")
    {
        uuid_vec_t ids;
        for (const LLSD& id : llsd::inArray(in["ids"]))
        {
            ids.push_back(id.asUUID());
        }
        showInviteForGroup(in["id"].asUUID(), &ids, false);
    }
    else if (what == "ban")
    {
        showBanForGroup(in["id"].asUUID(), nullptr);
    }
    else if (what == "titles")
    {
        showTitles(true);
    }
    else if (what == "picker")
    {
        LLAvatarActions::inviteToGroup(in["id"].asUUID());
    }
}

} // namespace group
} // namespace cf
