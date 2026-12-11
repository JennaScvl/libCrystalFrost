/**
 * @file cf_group_model.cpp
 * @brief libcrystalfrost: Firestorm's group profile floater (fsfloatergroup.cpp, llpanelgroup.cpp, llpanelgroupgeneral.cpp,
 *        llpanelgroupnotices.cpp, llpanelgrouplandmoney.cpp, llpanelgroupexperiences.cpp, llpanelgroupcreate.cpp) as a
 *        model for the renderer's group windows. The Members & Roles tab is port/cf_group_roles.cpp.
 *
 * The classes keep Firestorm's names and code (port/cf_group_panels.h). They are not llui panels: their widgets are
 * models (port/cf_group_widgets.h) and the floater publishes them to the renderer (UI model channels "group" and
 * "group_create", protocol in port/cf_group_model.h). The renderer's input calls the callbacks Firestorm's widgets call
 * (onBtnApply, onCommitAny, onClickSendMessage ...). Drawing, layout, focus and the accordion are CF-CUT(UI) (the
 * renderer's); marked edits are `// libcrystalfrost:`; gaps CF-PORT-NEXT.
 *
 * FSUseStandaloneGroupFloater: the renderer's group windows are standalone floaters, so the standalone path of
 * Firestorm's code is the one that runs (the side panel container is CF-CUT(UI)).
 *
 * Lifetimes: llui deletes floaters at the end of the frame; here a closed floater is deleted at the next flush.
 * Notification callbacks Firestorm binds to a panel's `this` are bound to the group id and find the panel again.
 *
 * $LicenseInfo:firstyear=2006&license=viewerlgpl$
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

#include "llviewerprecompiledheaders.h"
#include "cf_group_model.h"
#include "cf_group_panels.h"

#include "llavatarnamecache.h"
#include "llclipboard.h"
#include "lldbstrings.h"
#include "llexperiencecache.h"
#include "llnotifications.h"
#include "llnotificationsutil.h"
#include "llparcel.h"
#include "llqueryflags.h"
#include "llsdutil.h"
#include "llslurl.h"
#include "lltransactiontypes.h"
#include "lltrans.h"
#include "llurlaction.h"
#include "message.h"

#include "llagent.h"
#include "llagentbenefits.h"
#include "llagentui.h"
#include "llavataractions.h"
#include "lldateutil.h"
#include "llgroupactions.h"
#include "llinventorydefines.h"
#include "llinventoryicon.h"
#include "llinventorymodel.h"
#include "llproductinforequest.h"
#include "llstartup.h"
#include "llurldispatcher.h"
#include "llstatusbar.h"
#include "llviewercontrol.h"
#include "llviewerinventory.h"
#include "llviewermessage.h"
#include "llviewerregion.h"
#include "llgiveinventory.h"
#include "roles_constants.h"
#include "exogroupmutelist.h"

#include "cf_chat_model.h"      // libcrystalfrost: requestWindow() (the map)
#include "cf_ui_model.h"

namespace cf
{
namespace group
{
const std::string CHANNEL = "group";
const std::string CREATE_CHANNEL = "group_create";

namespace
{
    // lluiconstants.h, verbatim
    const S32 SUMMARY_INTERVAL = 7;     // one week
    const S32 SUMMARY_MAX = 8;          //

    // ---- the floater registry stand-in ("fs_group", keyed by {"group_id"}) ----
    typedef std::map<LLUUID, std::unique_ptr<FSFloaterGroup>> floater_map_t;
    floater_map_t sFloaters;

    LLSD posSD(const LLVector3d& pos)
    {
        LLSD p = LLSD::emptyArray();
        p.append(pos.mdV[VX]);
        p.append(pos.mdV[VY]);
        p.append(pos.mdV[VZ]);
        return p;
    }

    // libcrystalfrost: Firestorm binds notification callbacks to panels' `this`; here to the group id (the window may
    // have closed meanwhile)
    LLPanelGroup* findGroupPanel(const LLUUID& group_id)
    {
        FSFloaterGroup* floater = findGroupFloater(group_id);
        return floater ? floater->getGroupPanel() : nullptr;
    }

    // llviewermessage.cpp, verbatim
    void send_places_query(const LLUUID& query_id,
                           const LLUUID& trans_id,
                           const std::string& query_text,
                           U32 query_flags,
                           S32 category,
                           const std::string& sim_name)
    {
        LLMessageSystem* msg = gMessageSystem;

        msg->newMessage("PlacesQuery");
        msg->nextBlock("AgentData");
        msg->addUUID("AgentID", gAgent.getID());
        msg->addUUID("SessionID", gAgent.getSessionID());
        msg->addUUID("QueryID", query_id);
        msg->nextBlock("TransactionData");
        msg->addUUID("TransactionID", trans_id);
        msg->nextBlock("QueryData");
        msg->addString("QueryText", query_text);
        msg->addU32("QueryFlags", query_flags);
        msg->addS8("Category", (S8)category);
        msg->addString("SimName", sim_name);
        gAgent.sendReliableMessage();
    }
}

FSFloaterGroup* findGroupFloater(const LLUUID& group_id)
{
    auto found = sFloaters.find(group_id);
    return (found != sFloaters.end() && !found->second->isDead()) ? found->second.get() : nullptr;
}

//////////////////////////////////////////////////////////////////////////
// llpanelgroup.cpp

LLPanelGroupTab::LLPanelGroupTab(WidgetSet* widgets, const std::string& xml_file, const std::string& panel_name)
    : GPanel(widgets, xml_file, panel_name),
      mAllowEdit(true),
      mHasModal(false)
{
    mGroupID = LLUUID::null;
}

LLPanelGroupTab::~LLPanelGroupTab()
{
}

bool LLPanelGroupTab::isVisibleByAgent(LLAgent* agentp)
{
    //default to being visible
    return true;
}

bool LLPanelGroupTab::postBuild()
{
    return true;
}

LLPanelGroup::LLPanelGroup(FSFloaterGroup* floater)
:   GPanel(&mOwnWidgets, "panel_group_info_sidetray.xml", ""),
    LLGroupMgrObserver( LLUUID() ),
    mSkipRefresh(false),
    mButtonJoin(NULL),
    mIsUsingTabContainer(false), // <FS:Ansariel> TabContainer switch
    mFloater(floater)
{
    // Set up the factory callbacks.
    // Roles sub tabs
    LLGroupMgr::getInstance()->addObserver(this);

    // libcrystalfrost: the XUI's tabs (panel_group_info_sidetray.xml), built and post-built before this panel
    mPanelGeneral.reset(new LLPanelGroupGeneral(&mOwnWidgets));
    mPanelRoles.reset(new LLPanelGroupRoles(&mOwnWidgets));
    mPanelNotices.reset(new LLPanelGroupNotices(&mOwnWidgets));
    mPanelLand.reset(new LLPanelGroupLandMoney(&mOwnWidgets));
    mPanelExperiences.reset(new LLPanelGroupExperiences(&mOwnWidgets));
    mPanelGeneral->postBuild();
    mPanelRoles->postBuild();
    mPanelNotices->postBuild();
    mPanelLand->postBuild();
    mPanelExperiences->postBuild();
}


LLPanelGroup::~LLPanelGroup()
{
    LLGroupMgr::getInstance()->removeObserver(this);
    LLVoiceClient::removeObserver(this);
    gAgent.removeListener(this);
}

void LLPanelGroup::onOpen(const LLSD& key)
{
    if(!key.has("group_id"))
        return;

    LLUUID group_id = key["group_id"];
    if(!key.has("action"))
    {
        setGroupID(group_id);
        // <FS:Ansariel> TabContainer switch
        //getChild<LLAccordionCtrl>("groups_accordion")->expandDefaultTab();
        // CF-DEVIATION: the renderer owns the shown tab: open_tab_name (tabcont_ctrl->selectTabByName / the
        // accordion's expand) selects nothing here (LLGroupActions' callers name the side tray panel anyway)
        // </FS:Ansariel>
        return;
    }

    std::string str_action = key["action"];

    if(str_action == "refresh")
    {
        if(mID == group_id || group_id == LLUUID::null)
            refreshData();
    }
    else if(str_action == "close")
    {
        // CF-CUT(UI): onBackBtnClick() (the side panel container's back button)
    }
    else if(str_action == "refresh_notices")
    {
        LLPanelGroupNotices* panel_notices = mPanelNotices.get();
        if(panel_notices)
            panel_notices->refreshNotices();
    }
    if (str_action == "show_notices")
    {
        setGroupID(group_id);

        // <FS:Ansariel> TabContainer switch
        // CF-DEVIATION: selectTabByName("group_notices_tab_panel") -> the renderer is told the notices were asked
        // for (the "notices_requested" event) and picks its tab itself
        mNoticesRequested = true;
    }

}

bool LLPanelGroup::postBuild()
{
    mDefaultNeedsApplyMesg = getString("default_needs_apply_text");
    mWantApplyMesg = getString("want_apply_text");

    mButtonApply = getChild<LLButton>("btn_apply");
    mButtonApply->setVisible(true);
    mButtonApply->setEnabled(false);

    mButtonCall = getChild<LLButton>("btn_call");
    // CF-CUT(UI): mButtonCall->setClickedCallback(onBtnGroupCallClicked, this); (the renderer's "button" action
    // calls it). Its enabled state is onChange's (voice works); it starts LLGroupActions::startCall.

    mButtonChat = getChild<LLButton>("btn_chat");

    mButtonRefresh = getChild<LLButton>("btn_refresh");

    mGroupNameCtrl = getChild<LLTextBox>("group_name");

    // <FS:PP> FIRE-33939: Activate button
    mButtonActivate = getChild<LLButton>("btn_activate");
    mButtonActivate->setVisible(false);
    mButtonActivate->setEnabled(gAgent.getGroupID() != mID);
    gAgent.addListener(this, "new group");
    // <FS:PP>

    for (const char* name : { "btn_apply", "btn_call", "btn_chat", "btn_refresh", "btn_activate" })
    {
        getChild<LLButton>(name)->setLabel(xuiLabel("panel_group_info_sidetray.xml", name));
    }

    LLPanelGroupTab* panel_general = mPanelGeneral.get();
    LLPanelGroupTab* panel_roles = mPanelRoles.get();
    LLPanelGroupTab* panel_notices = mPanelNotices.get();
    LLPanelGroupTab* panel_land = mPanelLand.get();
    LLPanelGroupTab* panel_experiences = mPanelExperiences.get();

    if(panel_general)   mTabs.push_back(panel_general);
    if(panel_roles)     mTabs.push_back(panel_roles);
    if(panel_notices)   mTabs.push_back(panel_notices);
    if(panel_land)      mTabs.push_back(panel_land);
    if(panel_experiences)       mTabs.push_back(panel_experiences);

    if(panel_general)
    {
        panel_general->setupCtrls(this);
        LLButton* button = panel_general->getChild<LLButton>("btn_join");
        button->setVisible(false);
        button->setEnabled(true);

        mButtonJoin = button;

        mJoinText = panel_general->getChild<LLTextBox>("join_cost_text");
    }

    LLVoiceClient::addObserver(this);

    // <FS:Ansariel> TabContainer switch
    // libcrystalfrost: the renderer's window has a tab container (Firestorm's TabContainer skin variant)
    mIsUsingTabContainer = true;

    return true;
}

void LLPanelGroup::onBtnRefresh(void* user_data)
{
    LLPanelGroup* self = static_cast<LLPanelGroup*>(user_data);
    self->refreshData();

    // <FS:Ansariel> FIRE-20149: Refresh insignia texture when clicking the refresh button
    LLPanelGroupGeneral* panel_general = self->mPanelGeneral.get();
    if (panel_general)
    {
        panel_general->refreshInsigniaTexture();
    }
    // </FS:Ansariel>
}

void LLPanelGroup::onBtnApply(void* user_data)
{
    LLPanelGroup* self = static_cast<LLPanelGroup*>(user_data);
    self->apply();
    self->refreshData();
}

void LLPanelGroup::onBtnGroupCallClicked(void* user_data)
{
    LLPanelGroup* self = static_cast<LLPanelGroup*>(user_data);
    self->callGroup();
}

void LLPanelGroup::onBtnGroupChatClicked(void* user_data)
{
    LLPanelGroup* self = static_cast<LLPanelGroup*>(user_data);
    self->chatGroup();
}

void LLPanelGroup::onBtnJoin()
{
    if (LLGroupActions::isInGroup(mID))
    {
        LLGroupActions::leave(mID);
        mButtonActivate->setVisible(false);
    }
    else
    {
        LL_DEBUGS() << "joining group: " << mID << LL_ENDL;
        LLGroupActions::join(mID);
    }
}

void LLPanelGroup::onBtnActivate()
{
    LLGroupActions::activate(mID);
    mButtonActivate->setEnabled(false);
}

void LLPanelGroup::changed(LLGroupChange gc)
{
    for(std::vector<LLPanelGroupTab* >::iterator it = mTabs.begin();it!=mTabs.end();++it)
        (*it)->update(gc);
    update(gc);
}

// virtual
void LLPanelGroup::onChange(EStatusType status, const LLSD& channelInfo, bool proximal)
{
    if(status == STATUS_JOINING || status == STATUS_LEFT_CHANNEL)
    {
        return;
    }

    mButtonCall->setEnabled(LLVoiceClient::getInstance()->voiceEnabled() && LLVoiceClient::getInstance()->isVoiceWorking());
}

void LLPanelGroup::notifyObservers()
{
    changed(GC_ALL);
}

void LLPanelGroup::update(LLGroupChange gc)
{
    LLGroupMgrGroupData* gdatap = LLGroupMgr::getInstance()->getGroupData(mID);
    if(gdatap)
    {
        // <FS:Ansariel> Standalone group floaters
        if (gSavedSettings.getBOOL("FSUseStandaloneGroupFloater"))
        {
            FSFloaterGroup* parent = mFloater;
            if (parent)
            {
                parent->setGroupName(gdatap->mName);
            }
        }
        else
        {
            std::string group_name =  gdatap->mName.empty() ? LLTrans::getString("LoadingData") : gdatap->mName;
            mGroupNameCtrl->setValue(group_name);
        }
        // libcrystalfrost: the renderer's window is standalone whatever FSUseStandaloneGroupFloater says: it shows the
        // name as the floater's title and as the side panel's header text both
        if (mFloater)
        {
            mFloater->setGroupName(gdatap->mName);
        }
        mGroupNameCtrl->setValue(gdatap->mName.empty() ? LLTrans::getString("LoadingData") : gdatap->mName);
        // </FS:Ansariel>

        LLGroupData agent_gdatap;
        bool is_member = gAgent.getGroupData(mID,agent_gdatap) || gAgent.isGodlikeWithoutAdminMenuFakery();
        bool join_btn_visible = is_member || gdatap->mOpenEnrollment;

        mButtonJoin->setVisible(join_btn_visible);
        mButtonActivate->setEnabled(gAgent.getGroupID() != mID);
        mButtonActivate->setVisible(is_member);
        mJoinText->setVisible(join_btn_visible);

        if (is_member)
        {
            mJoinText->setValue(getString("group_member"));
            mButtonJoin->setLabel(getString("leave_txt"));
        }
        else if(join_btn_visible)
        {
            LLStringUtil::format_map_t string_args;
            std::string fee_buff;
            if(gdatap->mMembershipFee)
            {
                string_args["[AMOUNT]"] = llformat("%d", gdatap->mMembershipFee);
                fee_buff = getString("group_join_btn", string_args);

            }
            else
            {
                fee_buff = getString("group_join_free", string_args);
            }
            mJoinText->setValue(fee_buff);
            mButtonJoin->setLabel(getString("join_txt"));
        }
    }
}

void LLPanelGroup::setGroupID(const LLUUID& group_id)
{
    std::string str_group_id;
    group_id.toString(str_group_id);

    bool is_same_id = group_id == mID;

    LLGroupMgr::getInstance()->removeObserver(this);
    mID = group_id;
    LLGroupMgr::getInstance()->addObserver(this);

    for(std::vector<LLPanelGroupTab* >::iterator it = mTabs.begin();it!=mTabs.end();++it)
        (*it)->setGroupID(group_id);

    LLGroupMgrGroupData* gdatap = LLGroupMgr::getInstance()->getGroupData(mID);
    if(gdatap)
    {
        std::string group_name =  gdatap->mName.empty() ? LLTrans::getString("LoadingData") : gdatap->mName;
        mGroupNameCtrl->setValue(group_name);
        mGroupNameCtrl->setToolTip(group_name);
    }

    bool is_null_group_id = group_id == LLUUID::null;
    if(mButtonApply)
        mButtonApply->setVisible(!is_null_group_id);
    if(mButtonRefresh)
        mButtonRefresh->setVisible(!is_null_group_id);

    if(mButtonCall)
            mButtonCall->setVisible(!is_null_group_id);
    if(mButtonChat)
            mButtonChat->setVisible(!is_null_group_id);

    getChild<LLTextBox>("prepend_founded_by")->setVisible(!is_null_group_id);

    // <FS:Ansariel> TabContainer switch (libcrystalfrost: the tab container; the accordion is CF-CUT(UI))

    if(mButtonJoin)
        mButtonJoin->setVisible(false);
    if (mButtonActivate)
        mButtonActivate->setVisible(false);


    if(is_null_group_id)//creating new group
    {
        // <FS:Ansariel> TabContainer switch
        for (const char* tab : { "group_roles_tab_panel", "group_notices_tab_panel", "group_land_tab_panel", "group_experiences_tab_panel" })
        {
            mTabVisible[tab] = false;   // tabcont_ctrl->setTabVisibility(tabcont_ctrl->getPanelByIndex(i), false);
        }

        mGroupNameCtrl->setVisible(false);
        getChild<LLLineEditor>("group_name_editor")->setVisible(true);

        if(mButtonCall)
            mButtonCall->setVisible(false);
        if(mButtonChat)
            mButtonChat->setVisible(false);
    }
    else
    {
        // CF-DEVIATION: tabcont_ctrl->selectFirstTab() for another group is the renderer's (it owns the shown tab;
        // a window shows one group)

        LLGroupData agent_gdatap;
        bool is_member = gAgent.getGroupData(mID,agent_gdatap) || gAgent.isGodlikeWithoutAdminMenuFakery();

        // <FS:Ansariel> TabContainer switch
        for (const char* tab : { "group_roles_tab_panel", "group_notices_tab_panel", "group_land_tab_panel", "group_experiences_tab_panel" })
        {
            mTabVisible[tab] = is_member;   // tabcont_ctrl->setTabVisibility(tabcont_ctrl->getPanelByIndex(i), is_member);
        }
        // CF-DEVIATION: a hidden tab cannot stay selected: the renderer's tab container picks another (it owns the
        // shown tab; the state's tabs carry the visibility)

        mGroupNameCtrl->setVisible(true);
        getChild<LLLineEditor>("group_name_editor")->setVisible(false);

        if(mButtonApply)
            mButtonApply->setVisible(is_member);
        if(mButtonCall)
            mButtonCall->setVisible(is_member);
        if(mButtonChat)
            mButtonChat->setVisible(is_member);
    }

    // CF-CUT(UI): reposButtons()
    update(GC_ALL);//show/hide "join" button if data is already ready
}

bool LLPanelGroup::apply(LLPanelGroupTab* tab)
{
    if(!tab)
        return false;

    std::string mesg;
    if ( !tab->needsApply(mesg) )
        return true;

    std::string apply_mesg;
    if(tab->apply( apply_mesg ) )
    {
        //we skip refreshing group after ew manually apply changes since its very annoying
        //for those who are editing group

        LLPanelGroupRoles * roles_tab = dynamic_cast<LLPanelGroupRoles*>(tab);
        if (roles_tab)
        {
            LLGroupMgr* gmgrp = LLGroupMgr::getInstance();
            LLGroupMgrGroupData* gdatap = gmgrp->getGroupData(roles_tab->getGroupID());

            // allow refresh only for one specific case:
            // there is only one member in group and it is not owner
            // it's a wrong situation and need refresh panels from server
            if (gdatap && gdatap->isSingleMemberNotOwner())
            {
                return true;
            }
        }

        mSkipRefresh = true;
        return true;
    }

    if ( !apply_mesg.empty() )
    {
        LLSD args;
        args["MESSAGE"] = apply_mesg;
        LLNotificationsUtil::add("GenericAlert", args);
    }
    return false;
}

bool LLPanelGroup::apply()
{
    return apply(mPanelGeneral.get())
        && apply(mPanelRoles.get())
        && apply(mPanelNotices.get())
        && apply(mPanelLand.get())
        && apply(mPanelExperiences.get())
        ;
}


// virtual
void LLPanelGroup::draw()
{
    // libcrystalfrost: LLPanel::draw() draws the visible children: the tabs' draw() (their per-frame work).
    // CF-DEVIATION: every tab's, not only the shown one's (the renderer owns which tab shows; the work is
    // pending-flag driven, e.g. General's updateMembers)
    if (mPanelGeneral)      mPanelGeneral->draw();
    if (mPanelRoles)        mPanelRoles->draw();
    if (mPanelNotices)      mPanelNotices->draw();
    if (mPanelLand)         mPanelLand->draw();
    if (mPanelExperiences)  mPanelExperiences->draw();

    // <FS:Beq> FIRE-30667 - group hang fixes
    LLPanelGroupNotices* panel_notices = mPanelNotices.get();
    if(panel_notices)
    {
        panel_notices->updateSelected();
    }
    // </FS:Beq>
    if (mRefreshTimer.hasExpired())
    {
        mRefreshTimer.stop();
        if(mButtonRefresh) mButtonRefresh->setEnabled(true);
        mTabsEnabled = true;    // if(mGroupsAccordion) mGroupsAccordion->setEnabled(true);
    }

    if(mButtonApply && mButtonApply->getVisible())
    {
        bool enable = false;
        std::string mesg;
        for(std::vector<LLPanelGroupTab* >::iterator it = mTabs.begin();it!=mTabs.end();++it)
            enable = enable || (*it)->needsApply(mesg);

        mButtonApply->setEnabled(enable);
    }
}

void LLPanelGroup::refreshData()
{
    if(mSkipRefresh)
    {
        mSkipRefresh = false;
        return;
    }
    LLGroupMgr::getInstance()->clearGroupData(getID());

    setGroupID(getID());

    // 5 second timeout
    if(mButtonRefresh) mButtonRefresh->setEnabled(false);
    mTabsEnabled = false;   // if(mGroupsAccordion) mGroupsAccordion->setEnabled(false);
    if(mButtonActivate) mButtonActivate->setEnabled(false); // <FS:PP> FIRE-33939: Activate button

    mRefreshTimer.start();
    mRefreshTimer.setTimerExpirySec(5);
}

void LLPanelGroup::callGroup()
{
    LLGroupActions::startCall(getID());
}

void LLPanelGroup::chatGroup()
{
    LLGroupActions::startIM(getID());
}

void LLPanelGroup::showNotice(const std::string& subject,
                  const std::string& message,
                  const bool& has_inventory,
                  const std::string& inventory_name,
                  LLOfferInfo* inventory_offer)
{
    LLPanelGroupNotices* panel_notices = mPanelNotices.get();
    if(!panel_notices)
    {
        // We need to clean up that inventory offer.
        if (inventory_offer)
        {
            inventory_offer->forceResponse(IOR_DECLINE);
        }
        return;
    }
    panel_notices->showNotice(subject,message,has_inventory,inventory_name,inventory_offer);
}

//static

void LLPanelGroup::showNotice(const std::string& subject,
                       const std::string& message,
                       const LLUUID& group_id,
                       const bool& has_inventory,
                       const std::string& inventory_name,
                       LLOfferInfo* inventory_offer)
{
    // <FS:Ansariel> Standalone group floaters
    LLPanelGroup* panel(NULL);

    // libcrystalfrost: always the standalone floater (the side panel container is CF-CUT(UI))
    {
        FSFloaterGroup* floater = FSFloaterGroup::findInstance(group_id);
        if (!floater)
        {
            // libcrystalfrost: Firestorm returns here and leaves the offer to its owner; the IM handler's offer is
            // otherwise never answered: decline it as the panel's own path does
            if (inventory_offer)
            {
                inventory_offer->forceResponse(IOR_DECLINE);
            }
            return;
        }

        panel = floater->getGroupPanel();
    }
    // </FS:Ansariel>

    if(!panel)
        return;

    if(panel->getID() != group_id)//???? only for current group_id or switch panels? FIXME
        return;
    panel->showNotice(subject,message,has_inventory,inventory_name,inventory_offer);

}

bool LLPanelGroup::handleEvent(LLPointer<LLOldEvents::LLEvent> event, const LLSD& userdata)
{
    if (event->desc() == "new group")
    {
        mButtonActivate->setEnabled(gAgent.getGroupID() != mID);
        return true;
    }

    if (event->desc() == "value_changed")
    {
        mButtonActivate->setEnabled(gAgent.getGroupID() != mID);
        return true;
    }

    return false;
}

LLSD LLPanelGroup::getState() const
{
    LLSD s;
    LLSD tabs = LLSD::emptyMap();
    for (const char* tab : { "group_general_tab_panel", "group_roles_tab_panel", "group_notices_tab_panel",
                             "group_land_tab_panel", "group_experiences_tab_panel" })
    {
        auto it = mTabVisible.find(tab);
        tabs[tab] = it == mTabVisible.end() ? true : it->second;
    }
    s["tabs"] = tabs;
    s["tabs_enabled"] = mTabsEnabled;
    s["group_id"] = mID;
    if (mPanelGeneral)
    {
        s["founder_id"] = mPanelGeneral->mFounderID;
        s["founder_name"] = mPanelGeneral->mFounderID.notNull() ? avatarName(mPanelGeneral->mFounderID) : std::string();
    }
    if (mPanelRoles)
    {
        // CF-DEVIATION: no current sub tab is published (the renderer's); whether the sub tab the renderer last
        // asked for has unapplied changes (LLPanelGroupRoles::needsApply, as draw()'s Apply button check)
        std::string mesg;
        s["roles_needs_apply"] = mPanelRoles->needsApply(mesg);
    }
    if (mPanelNotices)
    {
        s["notices"] = mPanelNotices->getState();
    }
    if (mPanelLand)
    {
        s["land"] = mPanelLand->getState();
    }
    return s;
}

void LLPanelGroup::onAction(const LLSD& in)
{
    const std::string action = in["action"].asString();
    const std::string name = in["name"].asString();
    if (action == "button")
    {
        if (name == "btn_apply")            onBtnApply(this);
        else if (name == "btn_refresh")     { if (mButtonRefresh->getEnabled()) onBtnRefresh(this); }
        else if (name == "btn_call")        { if (mButtonCall->getEnabled()) onBtnGroupCallClicked(this); }
        else if (name == "btn_chat")        onBtnGroupChatClicked(this);
        else if (name == "btn_join")        onBtnJoin();
        else if (name == "btn_activate")    { if (mButtonActivate->getEnabled()) onBtnActivate(); }
        else if (mPanelGeneral && (name == "copy_uri" || name == "copy_name" || name == "info"))
        {
            mPanelGeneral->onAction(name, in);
        }
        else if (mPanelRoles && (name == "member_invite" || name == "member_eject" || name == "member_ban" ||
                                 name == "export_list" || name == "role_create" || name == "role_copy" ||
                                 name == "role_delete" || name == "ban_create" || name == "ban_delete" ||
                                 name == "ban_refresh"))
        {
            mPanelRoles->onAction(name, in);
        }
        else if (mPanelNotices && (name == "create_new_notice" || name == "refresh_notices" || name == "send_notice" ||
                                   name == "remove_attachment" || name == "open_attachment"))
        {
            mPanelNotices->onAction(name, in);
        }
        else if (mPanelLand && (name == "map_button" || name == "earlier_details_button" || name == "later_details_button" ||
                                name == "earlier_sales_button" || name == "later_sales_button"))
        {
            mPanelLand->onAction(name, in);
        }
        return;
    }
    if (action == "edit" || action == "commit")
    {
        if (name == "charter" || name == "show_in_group_list" || name == "group_mature_check" ||
            name == "open_enrollement" || name == "check_enrollment_fee" || name == "spin_enrollment_fee" ||
            name == "receive_notices" || name == "receive_chat" || name == "list_groups_in_profile" ||
            name == "active_title" || name == "insignia")
        {
            mPanelGeneral->onAction(action, in);
        }
        else if (name == "role_name" || name == "role_title" || name == "role_description" || name == "role_visible_in_list")
        {
            mPanelRoles->onAction(action, in);
        }
        else if (name == "create_subject" || name == "create_message")
        {
            mPanelNotices->onAction(action, in);
        }
        else if (name == "your_contribution_line_editor")
        {
            mPanelLand->onAction(action, in);
        }
        return;
    }
    if (action == "fetch_members" || action == "fetch_roles" || action == "fetch_actions" || action == "fetch_ban_list" ||
        action == "filter")
    {
        mPanelRoles->onAction(action, in);
        return;
    }
    if (action == "fetch_money")
    {
        mPanelLand->onAction(action, in);
        return;
    }
    if (action == "drop")
    {
        mPanelNotices->onAction(action, in);
        return;
    }
    if (action == "select" || action == "double_click" || action == "check" || action == "sort")
    {
        const std::string list_name = in["list"].asString();
        WList* list = mOwnWidgets.find<WList>(list_name);
        if (!list)
        {
            return;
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
        return;
    }
}

//////////////////////////////////////////////////////////////////////////
// llpanelgroupgeneral.cpp

// consts
const S32 MATURE_CONTENT = 1;
const S32 NON_MATURE_CONTENT = 2;
const S32 DECLINE_TO_STATE = 0;

// <FS:Ansariel> Re-add group member list on general panel
static F32 sSDTime = 0.0f;
static F32 sElementTime = 0.0f;
static F32 sAllTime = 0.0f;
// </FS:Ansariel>

LLPanelGroupGeneral::LLPanelGroupGeneral(WidgetSet* widgets)
:   LLPanelGroupTab(widgets, "panel_group_general.xml", ""),
    mChanged(false),
    mFirstUse(true),
    mGroupNameEditor(NULL),
    mFounderName(NULL),
    mInsignia(NULL),
    mEditCharter(NULL),
    mCtrlShowInGroupList(NULL),
    mComboMature(NULL),
    mCtrlOpenEnrollment(NULL),
    mCtrlEnrollmentFee(NULL),
    mSpinEnrollmentFee(NULL),
    mCtrlReceiveNotices(NULL),
    mCtrlListGroup(NULL),
    mActiveTitleLabel(NULL),
    mComboActiveTitle(NULL),
    mCtrlReceiveGroupChat(NULL), // <exodus/>
    // <FS:Ansariel> Re-add group member list on general panel
    mPendingMemberUpdate(false),
    mListVisibleMembers(NULL)
    // </FS:Ansariel>
{

}

LLPanelGroupGeneral::~LLPanelGroupGeneral()
{
    // <FS:Ansariel> Re-add group member list on general panel
    for (avatar_name_cache_connection_map_t::iterator it = mAvatarNameCacheConnections.begin(); it != mAvatarNameCacheConnections.end(); ++it)
    {
        if (it->second.connected())
        {
            it->second.disconnect();
        }
    }
    mAvatarNameCacheConnections.clear();
    // </FS:Ansariel>
}

bool LLPanelGroupGeneral::postBuild()
{
    constexpr bool recurse = true;

    mEditCharter = getChild<LLTextEditor>("charter", recurse);
    if(mEditCharter)
    {
        mEditCharter->setCommitCallback([this]() { onCommitAny(mEditCharter, this); });
        // CF-CUT(UI): setFocusReceivedCallback / setFocusChangedCallback (onFocusEdit: updateChanged, the same as
        // the commit); setContentTrusted(false)
    }
    // <FS> set up callbacks for copy URI and name buttons
    childSetEnabled("copy_name", false);
    // </FS>

    // <FS:Ansariel> Re-add group member list on general panel
    mListVisibleMembers = getChild<LLNameListCtrl>("visible_members", recurse);
    if (mListVisibleMembers)
    {
        mListVisibleMembers->setDoubleClickCallback([this]() { openProfile(this); });
        // <FS:Ansariel> Special Firestorm menu also allowing multi-select action
        // libcrystalfrost: the renderer's name menu (gFSNameListAvatarMenu)
        mListVisibleMembers->setColumnOrder({ "name", "title", "status" });
        // libcrystalfrost: setSortCallback(sortMembersList): "Online" sorts first in the status column (the renderer's
        // sort of this list does the same)
    }
    // </FS:Ansariel>

    // Options
    mCtrlShowInGroupList = getChild<LLCheckBoxCtrl>("show_in_group_list", recurse);
    if (mCtrlShowInGroupList)
    {
        mCtrlShowInGroupList->setCommitCallback([this]() { onCommitAny(mCtrlShowInGroupList, this); });
    }

    mComboMature = getChild<LLComboBox>("group_mature_check", recurse);
    if(mComboMature)
    {
        // libcrystalfrost: the XUI's items (panel_group_general.xml: "- Select maturity rating -", "Moderate Content",
        // "General Content")
        mComboMature->removeall();
        for (const auto& item : xuiItems("panel_group_general.xml", "group_mature_check"))
        {
            mComboMature->add(item.first, LLSD(item.second));
        }
        mComboMature->setCurrentByIndex(0);
        mComboMature->setCommitCallback([this]() { onCommitAny(mComboMature, this); });
        if (gAgent.isTeen())
        {
            // Teens don't get to set mature flag. JC
            mComboMature->setVisible(false);
            mComboMature->setCurrentByIndex(NON_MATURE_CONTENT);
        }
    }
    mCtrlOpenEnrollment = getChild<LLCheckBoxCtrl>("open_enrollement", recurse);
    if (mCtrlOpenEnrollment)
    {
        mCtrlOpenEnrollment->setCommitCallback([this]() { onCommitAny(mCtrlOpenEnrollment, this); });
    }

    mCtrlEnrollmentFee = getChild<LLCheckBoxCtrl>("check_enrollment_fee", recurse);
    if (mCtrlEnrollmentFee)
    {
        mCtrlEnrollmentFee->setCommitCallback([this]() { onCommitEnrollment(mCtrlEnrollmentFee, this); });
    }

    mSpinEnrollmentFee = getChild<LLSpinCtrl>("spin_enrollment_fee", recurse);
    if (mSpinEnrollmentFee)
    {
        mSpinEnrollmentFee->setCommitCallback([this]() { onCommitAny(mSpinEnrollmentFee, this); });
        mSpinEnrollmentFee->setPrecision(0);
        mSpinEnrollmentFee->resetDirty();
        // libcrystalfrost: the XUI's limits (panel_group_general.xml: max_val="99999", min_val="0")
        mSpinEnrollmentFee->setLimits(0.f, 99999.f);
    }

    bool accept_notices = false;
    bool list_in_profile = false;
    LLGroupData data;
    if(gAgent.getGroupData(mGroupID,data))
    {
        accept_notices = data.mAcceptNotices;
        list_in_profile = data.mListInProfile;
    }
    // <FS:Ansariel> Groupdata debug
    else
    {
        LL_INFOS("Agent_GroupData") << "GROUPDEBUG: Group panel: No agent group data for group " << mGroupID.asString() << LL_ENDL;
    }
    // </FS:Ansariel>
    mCtrlReceiveNotices = getChild<LLCheckBoxCtrl>("receive_notices", recurse);
    if (mCtrlReceiveNotices)
    {
        mCtrlReceiveNotices->setCommitCallback([this]() { onCommitUserOnly(mCtrlReceiveNotices, this); });
        mCtrlReceiveNotices->set(accept_notices);
        mCtrlReceiveNotices->setEnabled(data.mID.notNull());
    }

    // <exodus>
    mCtrlReceiveGroupChat = getChild<LLCheckBoxCtrl>("receive_chat", recurse);
    if(mCtrlReceiveGroupChat)
    {
        mCtrlReceiveGroupChat->setCommitCallback([this]() { onCommitUserOnly(mCtrlReceiveGroupChat, this); });
        mCtrlReceiveGroupChat->setEnabled(data.mID.notNull());
        if(data.mID.notNull())
        {
            mCtrlReceiveGroupChat->set(!exoGroupMuteList::instance().isMuted(data.mID));
        }
    }
    // </exodus>

    mCtrlListGroup = getChild<LLCheckBoxCtrl>("list_groups_in_profile", recurse);
    if (mCtrlListGroup)
    {
        mCtrlListGroup->setCommitCallback([this]() { onCommitUserOnly(mCtrlListGroup, this); });
        mCtrlListGroup->set(list_in_profile);
        mCtrlListGroup->setEnabled(data.mID.notNull());
        mCtrlListGroup->resetDirty();
    }

    mActiveTitleLabel = getChild<LLTextBox>("active_title_label", recurse);

    mComboActiveTitle = getChild<LLComboBox>("active_title", recurse);
    if (mComboActiveTitle)
    {
        mComboActiveTitle->setCommitCallback([this]() { onCommitAny(mComboActiveTitle, this); });
    }

    mIncompleteMemberDataStr = getString("incomplete_member_data_str");

    // If the group_id is null, then we are creating a new group
    if (mGroupID.isNull())
    {
        mEditCharter->setEnabled(true);

        mCtrlShowInGroupList->setEnabled(true);
        mComboMature->setEnabled(true);
        mCtrlOpenEnrollment->setEnabled(true);
        mCtrlEnrollmentFee->setEnabled(true);
        mSpinEnrollmentFee->setEnabled(true);

    }

    return LLPanelGroupTab::postBuild();
}

void LLPanelGroupGeneral::setupCtrls(LLPanelGroup* panel_group)
{
    mInsignia = getChild<LLTextureCtrl>("insignia");
    if (mInsignia)
    {
        mInsignia->setCommitCallback([this]() { onCommitAny(mInsignia, this); });
        mInsignia->setAllowLocalTexture(false);
        mInsignia->setBakeTextureEnabled(false);
    }
    mFounderName = getChild<LLTextBox>("founder_name");


    mGroupNameEditor = panel_group->getChild<LLLineEditor>("group_name_editor");
    // CF-CUT(UI): mGroupNameEditor->setPrevalidate( LLTextValidate::validateASCIINoLeadingSpace ) (the editor is
    // only shown while creating a group, which the creation panel does)


}

// static
void LLPanelGroupGeneral::onFocusEdit(LLUICtrl* ctrl, void* data)
{
    LLPanelGroupGeneral* self = (LLPanelGroupGeneral*)data;
    self->updateChanged();
    self->notifyObservers();
}

// static
void LLPanelGroupGeneral::onCommitAny(LLUICtrl* ctrl, void* data)
{
    LLPanelGroupGeneral* self = (LLPanelGroupGeneral*)data;
    self->updateChanged();
    self->notifyObservers();
}

// static
void LLPanelGroupGeneral::onCommitUserOnly(LLUICtrl* ctrl, void* data)
{
    LLPanelGroupGeneral* self = (LLPanelGroupGeneral*)data;
    self->mChanged = true;
    self->notifyObservers();
}


// static
void LLPanelGroupGeneral::onCommitEnrollment(LLUICtrl* ctrl, void* data)
{
    onCommitAny(ctrl, data);

    LLPanelGroupGeneral* self = (LLPanelGroupGeneral*)data;
    // Make sure both enrollment related widgets are there.
    if (!self->mCtrlEnrollmentFee || !self->mSpinEnrollmentFee)
    {
        return;
    }

    // Make sure the agent can change enrollment info.
    if (!gAgent.hasPowerInGroup(self->mGroupID,GP_MEMBER_OPTIONS)
        || !self->mAllowEdit)
    {
        return;
    }

    if (self->mCtrlEnrollmentFee->get())
    {
        self->mSpinEnrollmentFee->setEnabled(true);
    }
    else
    {
        self->mSpinEnrollmentFee->setEnabled(false);
        self->mSpinEnrollmentFee->set(0);
    }
}

// static
void LLPanelGroupGeneral::onClickInfo(void *userdata)
{
    LLPanelGroupGeneral *self = (LLPanelGroupGeneral *)userdata;

    if ( !self ) return;

    LL_DEBUGS() << "open group info: " << self->mGroupID << LL_ENDL;

    LLGroupActions::show(self->mGroupID);

}

bool LLPanelGroupGeneral::needsApply(std::string& mesg)
{
    updateChanged();
    mesg = getString("group_info_unchanged");
    return mChanged || mGroupID.isNull();
}

void LLPanelGroupGeneral::activate()
{
    LLGroupMgrGroupData* gdatap = LLGroupMgr::getInstance()->getGroupData(mGroupID);
    if (mGroupID.notNull()
        && (!gdatap || mFirstUse))
    {
        LLGroupMgr::getInstance()->sendGroupTitlesRequest(mGroupID);
        LLGroupMgr::getInstance()->sendGroupPropertiesRequest(mGroupID);

        if (!gdatap || !gdatap->isMemberDataComplete() )
        {
            LLGroupMgr::getInstance()->sendCapGroupMembersRequest(mGroupID);
        }

        mFirstUse = false;
    }
    mChanged = false;

    update(GC_ALL);
}

void LLPanelGroupGeneral::draw()
{
    // <FS:Ansariel> Re-add group member list on general panel
    if (mPendingMemberUpdate)
    {
        updateMembers();
    }
    // </FS:Ansariel>
}

bool LLPanelGroupGeneral::apply(std::string& mesg)
{
    if (mGroupID.isNull())
    {
        return false;
    }

    if (!mGroupID.isNull() && mAllowEdit && mComboActiveTitle && mComboActiveTitle->isDirty())
    {
        LLGroupMgr::getInstance()->sendGroupTitleUpdate(mGroupID,mComboActiveTitle->getCurrentID());
        update(GC_TITLES);
        mComboActiveTitle->resetDirty();
    }

    bool has_power_in_group = gAgent.hasPowerInGroup(mGroupID,GP_GROUP_CHANGE_IDENTITY);

    if (has_power_in_group)
    {
        LL_INFOS() << "LLPanelGroupGeneral::apply" << LL_ENDL;

        // Check to make sure mature has been set
        if(mComboMature &&
           mComboMature->getCurrentIndex() == DECLINE_TO_STATE)
        {
            // libcrystalfrost: bound to the group id (the window may close meanwhile)
            const LLUUID group_id = mGroupID;
            LLNotificationsUtil::add("SetGroupMature", LLSD(), LLSD(),
                                     [group_id](const LLSD& notification, const LLSD& response)
                                     {
                                         LLPanelGroup* panel = findGroupPanel(group_id);
                                         return panel && panel->mPanelGeneral ? panel->mPanelGeneral->confirmMatureApply(notification, response) : false;
                                     });
            return false;
        }

        LLGroupMgrGroupData* gdatap = LLGroupMgr::getInstance()->getGroupData(mGroupID);
        if (!gdatap)
        {
            mesg = LLTrans::getString("NoGroupDataFound");
            mesg.append(mGroupID.asString());
            return false;
        }
        bool can_change_ident = false;
        bool can_change_member_opts = false;
        can_change_ident = gAgent.hasPowerInGroup(mGroupID,GP_GROUP_CHANGE_IDENTITY);
        can_change_member_opts = gAgent.hasPowerInGroup(mGroupID,GP_MEMBER_OPTIONS);

        if (can_change_ident)
        {
            if (mEditCharter) gdatap->mCharter = mEditCharter->getText();
            if (mInsignia) gdatap->mInsigniaID = mInsignia->getImageAssetID();
            if (mComboMature)
            {
                if (!gAgent.isTeen())
                {
                    gdatap->mMaturePublish =
                        mComboMature->getCurrentIndex() == MATURE_CONTENT;
                }
                else
                {
                    gdatap->mMaturePublish = false;
                }
            }
            if (mCtrlShowInGroupList) gdatap->mShowInList = mCtrlShowInGroupList->get();
        }

        if (can_change_member_opts)
        {
            if (mCtrlOpenEnrollment) gdatap->mOpenEnrollment = mCtrlOpenEnrollment->get();
            if (mCtrlEnrollmentFee && mSpinEnrollmentFee)
            {
                gdatap->mMembershipFee = (mCtrlEnrollmentFee->get()) ?
                    (S32) mSpinEnrollmentFee->get() : 0;
                // Set to the used value, and reset initial value used for isdirty check
                mSpinEnrollmentFee->set( (F32)gdatap->mMembershipFee );
            }
        }

        if (can_change_ident || can_change_member_opts)
        {
            LLGroupMgr::getInstance()->sendUpdateGroupInfo(mGroupID);
        }
    }

    bool receive_notices = false;
    bool list_in_profile = false;
    if (mCtrlReceiveNotices)
        receive_notices = mCtrlReceiveNotices->get();
    if (mCtrlListGroup)
        list_in_profile = mCtrlListGroup->get();

    gAgent.setUserGroupFlags(mGroupID, receive_notices, list_in_profile);

    // <exodus>
    if(mCtrlReceiveGroupChat)
    {
        if(mCtrlReceiveGroupChat->get())
        {
            exoGroupMuteList::instance().remove(mGroupID);
        }
        else
        {
            exoGroupMuteList::instance().add(mGroupID);
        }
    }
    // </exodus>

    resetDirty();

    mChanged = false;

    return true;
}

void LLPanelGroupGeneral::cancel()
{
    mChanged = false;

    //cancel out all of the click changes to, although since we are
    //shifting tabs or closing the floater, this need not be done...yet
    notifyObservers();
}

// invoked from callbackConfirmMature
bool LLPanelGroupGeneral::confirmMatureApply(const LLSD& notification, const LLSD& response)
{
    S32 option = LLNotificationsUtil::getSelectedOption(notification, response);
    // 0 == Yes
    // 1 == No
    // 2 == Cancel
    switch(option)
    {
    case 0:
        mComboMature->setCurrentByIndex(MATURE_CONTENT);
        break;
    case 1:
        mComboMature->setCurrentByIndex(NON_MATURE_CONTENT);
        break;
    default:
        return false;
    }

    // If we got here it means they set a valid value
    std::string mesg = "";
    bool ret = apply(mesg);
    if ( !mesg.empty() )
    {
        LLSD args;
        args["MESSAGE"] = mesg;
        LLNotificationsUtil::add("GenericAlert", args);
    }

    return ret;
}

// virtual
void LLPanelGroupGeneral::update(LLGroupChange gc)
{
    if (mGroupID.isNull()) return;

    LLGroupMgrGroupData* gdatap = LLGroupMgr::getInstance()->getGroupData(mGroupID);

    if (!gdatap) return;

    LLGroupData agent_gdatap;
    bool is_member = false;
    if (gAgent.getGroupData(mGroupID,agent_gdatap)) is_member = true;

    if (mComboActiveTitle)
    {
        mComboActiveTitle->setVisible(is_member);
        mComboActiveTitle->setEnabled(mAllowEdit);

        if ( mActiveTitleLabel) mActiveTitleLabel->setVisible(is_member);

        if (is_member)
        {
            LLUUID current_title_role;

            mComboActiveTitle->clear();
            mComboActiveTitle->removeall();
            bool has_selected_title = false;

            if (1 == gdatap->mTitles.size())
            {
                // Only the everyone title.  Don't bother letting them try changing this.
                mComboActiveTitle->setEnabled(false);
            }
            else
            {
                mComboActiveTitle->setEnabled(true);
            }

            std::vector<LLGroupTitle>::const_iterator citer = gdatap->mTitles.begin();
            std::vector<LLGroupTitle>::const_iterator end = gdatap->mTitles.end();

            for ( ; citer != end; ++citer)
            {
                mComboActiveTitle->add(citer->mTitle,citer->mRoleID, (citer->mSelected ? ADD_TOP : ADD_BOTTOM));
                if (citer->mSelected)
                {
                    mComboActiveTitle->setCurrentByID(citer->mRoleID);
                    has_selected_title = true;
                }
            }

            if (!has_selected_title)
            {
                mComboActiveTitle->setCurrentByID(LLUUID::null);
            }
        }

    }

    // After role member data was changed in Roles->Members
    // need to update role titles. See STORM-918.
    if (gc == GC_ROLE_MEMBER_DATA)
        LLGroupMgr::getInstance()->sendGroupTitlesRequest(mGroupID);

    // If this was just a titles update, we are done.
    if (gc == GC_TITLES) return;

    bool can_change_ident = false;
    bool can_change_member_opts = false;
    can_change_ident = gAgent.hasPowerInGroup(mGroupID,GP_GROUP_CHANGE_IDENTITY);
    can_change_member_opts = gAgent.hasPowerInGroup(mGroupID,GP_MEMBER_OPTIONS);

    if (mCtrlShowInGroupList)
    {
        mCtrlShowInGroupList->set(gdatap->mShowInList);
        mCtrlShowInGroupList->setEnabled(mAllowEdit && can_change_ident);
    }
    if (mComboMature)
    {
        if(gdatap->mMaturePublish)
        {
            mComboMature->setCurrentByIndex(MATURE_CONTENT);
        }
        else
        {
            mComboMature->setCurrentByIndex(NON_MATURE_CONTENT);
        }
        mComboMature->setEnabled(mAllowEdit && can_change_ident);
        mComboMature->setVisible( !gAgent.isTeen() );
    }
    if (mCtrlOpenEnrollment)
    {
        mCtrlOpenEnrollment->set(gdatap->mOpenEnrollment);
        mCtrlOpenEnrollment->setEnabled(mAllowEdit && can_change_member_opts);
    }
    if (mCtrlEnrollmentFee)
    {
        mCtrlEnrollmentFee->set(gdatap->mMembershipFee > 0);
        mCtrlEnrollmentFee->setEnabled(mAllowEdit && can_change_member_opts);
    }

    if (mSpinEnrollmentFee)
    {
        S32 fee = gdatap->mMembershipFee;
        mSpinEnrollmentFee->set((F32)fee);
        mSpinEnrollmentFee->setEnabled( mAllowEdit &&
                        (fee > 0) &&
                        can_change_member_opts);
    }
    if (mCtrlReceiveNotices)
    {
        mCtrlReceiveNotices->setVisible(is_member);
        if (is_member)
        {
            mCtrlReceiveNotices->setEnabled(mAllowEdit);
        }
    }

    // <exodus>
    if (mCtrlReceiveGroupChat)
    {
        mCtrlReceiveGroupChat->setVisible(is_member);
        if (is_member)
        {
            mCtrlReceiveGroupChat->setEnabled(mAllowEdit);
        }
    }
    // </exodus>

    if (mInsignia) mInsignia->setEnabled(mAllowEdit && can_change_ident);
    if (mEditCharter) mEditCharter->setEnabled(mAllowEdit && can_change_ident);

    if (mGroupNameEditor) mGroupNameEditor->setVisible(false);
    if (mFounderName) mFounderName->setText(LLSLURL("agent", gdatap->mFounderID, "inspect").getSLURLString());
    mFounderID = gdatap->mFounderID;    // libcrystalfrost: the founder's name for the renderer
    if (mInsignia)
    {
        if (gdatap->mInsigniaID.notNull())
        {
            mInsignia->setImageAssetID(gdatap->mInsigniaID);
        }
        else
        {
            mInsignia->setImageAssetName(mInsignia->getDefaultImageName());
        }
    }

    if (mEditCharter)
    {
        mEditCharter->setParseURLs(!mAllowEdit || !can_change_ident);
        mEditCharter->setText(gdatap->mCharter);
    }

    // <FS:Ansariel> Re-add group member list on general panel
    if (mListVisibleMembers)
    {
        mListVisibleMembers->deleteAllItems();

        if (gdatap->isMemberDataComplete())
        {
            mMemberProgress = gdatap->mMembers.begin();
            mPendingMemberUpdate = true;
            mIteratorGroup = mGroupID; // <FS:ND/> FIRE-6074

            sSDTime = 0.0f;
            sElementTime = 0.0f;
            sAllTime = 0.0f;
        }
        else
        {
            std::stringstream pending;
            pending << "Retrieving member list (" << gdatap->mMembers.size() << "\\" << gdatap->mMemberCount  << ")";

            LLSD row;
            row["columns"][0]["value"] = pending.str();
            row["columns"][0]["column"] = "name";

            mListVisibleMembers->setEnabled(false);
            mListVisibleMembers->addElement(row);
        }
    }
    // </FS:Ansariel>

    // <FS:Ansariel> Copy group name button
    childSetEnabled("copy_name", !gdatap->mName.empty());
    mGroupName = gdatap->mName;
    // </FS:Ansariel>

    resetDirty();
}

void LLPanelGroupGeneral::updateChanged()
{
    // List all the controls we want to check for changes...
    LLUICtrl *check_list[] =
    {
        mGroupNameEditor,
        mFounderName,
        mInsignia,
        mEditCharter,
        mCtrlShowInGroupList,
        mComboMature,
        mCtrlOpenEnrollment,
        mCtrlEnrollmentFee,
        mSpinEnrollmentFee,
        mCtrlReceiveNotices,
        mCtrlListGroup,
        mActiveTitleLabel,
        mComboActiveTitle,
        mCtrlReceiveGroupChat // <exodus/>
    };

    mChanged = false;

    for( size_t i=0; i<LL_ARRAY_SIZE(check_list); i++ )
    {
        if( check_list[i] && check_list[i]->isDirty() )
        {
            mChanged = true;
            break;
        }
    }
}

void LLPanelGroupGeneral::reset()
{
    mFounderName->setVisible(false);


    mCtrlReceiveNotices->set(false);


    mCtrlListGroup->set(true);

    mCtrlReceiveNotices->setEnabled(false);
    mCtrlReceiveNotices->setVisible(true);

    mCtrlListGroup->setEnabled(false);

    mGroupNameEditor->setEnabled(true);
    mEditCharter->setEnabled(true);

    mCtrlShowInGroupList->setEnabled(false);
    mComboMature->setEnabled(true);

    mCtrlOpenEnrollment->setEnabled(true);

    mCtrlEnrollmentFee->setEnabled(true);

    mSpinEnrollmentFee->setEnabled(true);
    mSpinEnrollmentFee->set((F32)0);

    mGroupNameEditor->setVisible(true);

    mComboActiveTitle->setVisible(false);

    mInsignia->setImageAssetID(LLUUID::null);

    mInsignia->setEnabled(true);

    mInsignia->setImageAssetName(mInsignia->getDefaultImageName());

    // <exodus>
    mCtrlReceiveGroupChat->set(false);
    mCtrlReceiveGroupChat->setEnabled(false);
    mCtrlReceiveGroupChat->setVisible(true);
    // </exodus>

    {
        std::string empty_str = "";
        mEditCharter->setText(empty_str);
        mGroupNameEditor->setText(empty_str);
    }

    // <FS:Ansariel> Re-add group member list on general panel
    {
        LLSD row;
        row["columns"][0]["value"] = "no members yet";
        row["columns"][0]["column"] = "name";

        mListVisibleMembers->deleteAllItems();
        mListVisibleMembers->setEnabled(false);
        mListVisibleMembers->addElement(row);
    }
    // </FS:Ansariel>

    {
        mComboMature->setEnabled(true);
        mComboMature->setVisible( !gAgent.isTeen() );
        mComboMature->selectFirstItem();
    }


    resetDirty();
}

void    LLPanelGroupGeneral::resetDirty()
{
    // List all the controls we want to check for changes...
    LLUICtrl *check_list[] =
    {
        mGroupNameEditor,
        mFounderName,
        mInsignia,
        mEditCharter,
        mCtrlShowInGroupList,
        mComboMature,
        mCtrlOpenEnrollment,
        mCtrlEnrollmentFee,
        mSpinEnrollmentFee,
        mCtrlReceiveNotices,
        mCtrlListGroup,
        mActiveTitleLabel,
        mComboActiveTitle,
        mCtrlReceiveGroupChat // <exodus/>
    };

    for( size_t i=0; i<LL_ARRAY_SIZE(check_list); i++ )
    {
        if( check_list[i] )
            check_list[i]->resetDirty() ;
    }


}

void LLPanelGroupGeneral::setGroupID(const LLUUID& id)
{
    LLPanelGroupTab::setGroupID(id);
    // <FS> Get group key display and copy URI/name button pointers
    LLTextEditor* groupKeyEditor = getChild<LLTextEditor>("group_key");
    LLButton* copyURIButton = getChild<LLButton>("copy_uri");
    LLButton* copyNameButton = getChild<LLButton>("copy_name");
    // happens when a new group is created
    // </FS>
    if(id == LLUUID::null)
    {
        // <FS>
        if (groupKeyEditor)
            groupKeyEditor->setValue(LLSD());

        if (copyURIButton)
            copyURIButton->setEnabled(false);

        if (copyNameButton)
            copyNameButton->setEnabled(false);
        // </FS>

        reset();
        return;
    }
    // <FS>
    // fill in group key
    if (groupKeyEditor)
        groupKeyEditor->setValue(id.asString());

    // activate copy URI button
    if (copyURIButton)
        copyURIButton->setEnabled(true);
    // </FS>

    bool accept_notices = false;
    bool list_in_profile = false;
    LLGroupData data;
    if(gAgent.getGroupData(mGroupID,data))
    {
        accept_notices = data.mAcceptNotices;
        list_in_profile = data.mListInProfile;
    }
    // <FS:Ansariel> Groupdata debug
    else
    {
        LL_INFOS("Agent_GroupData") << "GROUPDEBUG: Group panel: No agent group data for group " << mGroupID.asString() << LL_ENDL;
    }
    // </FS:Ansariel>
    mCtrlReceiveNotices = getChild<LLCheckBoxCtrl>("receive_notices");
    if (mCtrlReceiveNotices)
    {
        mCtrlReceiveNotices->set(accept_notices);
        mCtrlReceiveNotices->setEnabled(data.mID.notNull());
    }

    mCtrlListGroup = getChild<LLCheckBoxCtrl>("list_groups_in_profile");
    if (mCtrlListGroup)
    {
        mCtrlListGroup->set(list_in_profile);
        mCtrlListGroup->setEnabled(data.mID.notNull());
    }

    // <exodus>
    mCtrlReceiveGroupChat = getChild<LLCheckBoxCtrl>("receive_chat");
    if (mCtrlReceiveGroupChat)
    {
        if(data.mID.notNull())
        {
            mCtrlReceiveGroupChat->set(!exoGroupMuteList::instance().isMuted(data.mID));
        }
        mCtrlReceiveGroupChat->setEnabled(data.mID.notNull());
    }
    // </exodus>

    mCtrlShowInGroupList->setEnabled(data.mID.notNull());

    mActiveTitleLabel = getChild<LLTextBox>("active_title_label");

    mComboActiveTitle = getChild<LLComboBox>("active_title");

    mFounderName->setVisible(true);

    mInsignia->setImageAssetID(LLUUID::null);

    resetDirty();

    activate();
}

// <FS> Copy button handlers
// Copy URI button callback
void LLPanelGroupGeneral::onCopyURI()
{
    LLUrlAction::copyURLToClipboard(LLSLURL("group", getGroupID(), "about").getSLURLString());
}

void LLPanelGroupGeneral::onCopyName()
{
    // libcrystalfrost: getWindow()->copyTextToClipboard(...) through LLClipboard (the library's window's clipboard)
    LLWString wstr = utf8str_to_wstring(mGroupName);
    LLClipboard::instance().copyToClipboard(wstr, 0, static_cast<S32>(wstr.size()));
}
// </FS> Copy button handlers

// <FS:Ansariel> Re-add group member list on general panel
// static
void LLPanelGroupGeneral::openProfile(void* data)
{
    LLPanelGroupGeneral* self = (LLPanelGroupGeneral*)data;

    if (self && self->mListVisibleMembers)
    {
        LLScrollListItem* selected = self->mListVisibleMembers->getFirstSelected();
        if (selected)
        {
            LLAvatarActions::showProfile(selected->getUUID());
        }
    }
}

void LLPanelGroupGeneral::updateMembers()
{
    mPendingMemberUpdate = false;

    LLGroupMgrGroupData* gdatap = LLGroupMgr::getInstance()->getGroupData(mGroupID);

    if (!mListVisibleMembers
        || !gdatap
        || !gdatap->isMemberDataComplete()
        || gdatap->mMembers.empty())
    {
        return;
    }

    LLTimer update_time;
    update_time.setTimerExpirySec(UPDATE_MEMBERS_SECONDS_PER_FRAME);

    // <FS:ND> FIRE-6074; If the group changes, mMemberPRogresss is invalid, as it belongs to a different LLGroupMgrGroupData. Reset it, start over.
    if( mIteratorGroup != mGroupID )
    {
        mMemberProgress = gdatap->mMembers.begin();
        mIteratorGroup = mGroupID;
    }
    // </FS:ND> FIRE-6074

    // <FS:Ansariel> Clear old callbacks so we don't end up adding people twice
    for (avatar_name_cache_connection_map_t::iterator it = mAvatarNameCacheConnections.begin(); it != mAvatarNameCacheConnections.end(); ++it)
    {
        if (it->second.connected())
        {
            it->second.disconnect();
        }
    }
    mAvatarNameCacheConnections.clear();
    // </FS:Ansariel>

    LLAvatarName av_name;

    for( ; mMemberProgress != gdatap->mMembers.end() && !update_time.hasExpired();
            ++mMemberProgress)
    {
        LLGroupMemberData* member = mMemberProgress->second;
        if (!member)
        {
            continue;
        }

        if (LLAvatarNameCache::get(mMemberProgress->first, &av_name))
        {
            addMember(mMemberProgress->second);
        }
        else
        {
            avatar_name_cache_connection_map_t::iterator it = mAvatarNameCacheConnections.find(mMemberProgress->first);
            if (it != mAvatarNameCacheConnections.end())
            {
                if (it->second.connected())
                {
                    it->second.disconnect();
                }
                mAvatarNameCacheConnections.erase(it);
            }
            mAvatarNameCacheConnections[mMemberProgress->first] = LLAvatarNameCache::get(mMemberProgress->first, boost::bind(&LLPanelGroupGeneral::onNameCache, this, gdatap->getMemberVersion(), member, _2, _1));
        }
    }

    if (mMemberProgress == gdatap->mMembers.end())
    {
        LL_DEBUGS() << "   member list completed." << LL_ENDL;
        mListVisibleMembers->setEnabled(true);
    }
    else
    {
        mPendingMemberUpdate = true;
        mListVisibleMembers->setEnabled(false);
    }
}

void LLPanelGroupGeneral::addMember(LLGroupMemberData* member)
{
    // libcrystalfrost: LLNameListCtrl::NameItem (name, title, status columns); the owner's name is bold
    LLSD columns;
    columns["title"] = member->getTitle();
    columns["status"] = member->getOnlineStatus();
    mListVisibleMembers->addNameItemRow(member->getID(), columns, member->isOwner());
}

void LLPanelGroupGeneral::onNameCache(const LLUUID& update_id, LLGroupMemberData* member, const LLAvatarName& av_name, const LLUUID& av_id)
{
    avatar_name_cache_connection_map_t::iterator it = mAvatarNameCacheConnections.find(av_id);
    if (it != mAvatarNameCacheConnections.end())
    {
        if (it->second.connected())
        {
            it->second.disconnect();
        }
        mAvatarNameCacheConnections.erase(it);
    }

    LLGroupMgrGroupData* gdatap = LLGroupMgr::getInstance()->getGroupData(mGroupID);

    if (!gdatap
        || !gdatap->isMemberDataComplete()
        || gdatap->getMemberVersion() != update_id)
    {
        // Stale data
        return;
    }

    addMember(member);
}
// </FS:Ansariel>

// <FS:Ansariel> FIRE-20149: Refresh insignia texture when clicking the refresh button
void LLPanelGroupGeneral::refreshInsigniaTexture()
{
    // libcrystalfrost: destroy_texture(mInsignia->getTexture()->getID()): the renderer's image is asked for again
    // (CF-PORT-NEXT(TEXTURES): the library's texture cache keeps its decoded copy)
}
// </FS:Ansariel>

void LLPanelGroupGeneral::onAction(const std::string& what, const LLSD& in)
{
    const std::string name = in["name"].asString();
    if (what == "copy_uri")             { onCopyURI(); return; }
    if (what == "copy_name")            { if (getChild<LLButton>("copy_name")->getEnabled()) onCopyName(); return; }
    if (what == "info")                 { onClickInfo(this); return; }
    // the renderer's edits and commits: the widget's value, dirty, then its commit callback (as llui's)
    WCtrl* ctrl = mWidgets->findCtrl(name);
    if (!ctrl || !ctrl->getEnabled())
    {
        return;
    }
    if (WEditor* editor = dynamic_cast<WEditor*>(ctrl))
    {
        editor->userEdit(in["text"].asString());
    }
    else if (WCheck* check = dynamic_cast<WCheck*>(ctrl))
    {
        check->set(in["value"].asBoolean());
        check->markDirty();
    }
    else if (WSpin* spin = dynamic_cast<WSpin*>(ctrl))
    {
        spin->set(llclamp((F32)in["value"].asReal(), spin->mMin, spin->mMax));
        spin->markDirty();
    }
    else if (WCombo* combo = dynamic_cast<WCombo*>(ctrl))
    {
        if (in.has("index"))
        {
            combo->setCurrentByIndex(in["index"].asInteger());
        }
        else
        {
            combo->setCurrentByID(in["value"].asUUID());
        }
        combo->markDirty();
    }
    else
    {
        // CF-PORT-NEXT(TEXTUREPICKER): the insignia's texture picker
        return;
    }
    ctrl->commit();
}

//////////////////////////////////////////////////////////////////////////
// llpanelgroupnotices.cpp

std::map<LLUUID,LLPanelGroupNotices*> LLPanelGroupNotices::sInstances;

std::string build_notice_date(const U32& the_time)
{
    // ISO 8601 date format

    time_t t = (time_t)the_time;

    if (!t)
    {
        time(&t);
    }

    // <FS:Ansariel> FIRE-17649: Localizable date formats for group notices
    static bool use_24h = gSavedSettings.getBOOL("Use24HourClock");
    std::string dateStr = use_24h ? LLTrans::getString("GroupNoticesPanelDateString") : LLTrans::getString("GroupNoticesPanelDateStringAMPM");
    // </FS:Ansariel>

    LLSD substitution;
    substitution["datetime"] = (S32) t;
    LLStringUtil::format (dateStr, substitution);
    return dateStr;
}

LLPanelGroupNotices::LLPanelGroupNotices(WidgetSet* widgets) :
    LLPanelGroupTab(widgets, "panel_group_notices.xml", ""),
    mInventoryItem(NULL),
    mInventoryOffer(NULL)
{


}

LLPanelGroupNotices::~LLPanelGroupNotices()
{
    sInstances.erase(mGroupID);

    if (mInventoryOffer)
    {
        // Cancel the inventory offer.
        mInventoryOffer->forceResponse(IOR_DECLINE);

        mInventoryOffer = NULL;
    }
}


bool LLPanelGroupNotices::isVisibleByAgent(LLAgent* agentp)
{
    return mAllowEdit &&
        agentp->hasPowerInGroup(mGroupID, GP_NOTICES_SEND | GP_NOTICES_RECEIVE);
}

bool LLPanelGroupNotices::postBuild()
{
    constexpr bool recurse = true;

    mNoticesList = getChild<LLScrollListCtrl>("notice_list",recurse);
    mNoticesList->setCommitOnSelectionChange(true);
    mNoticesList->setCommitCallback([this]() { onSelectNotice(mNoticesList, this); });
    mNoticesList->sortByColumn("sort", false);  // <FS:Ansariel> Done in XUI (sort_column="sort", sort_ascending="false")
    mNoticesList->setColumnOrder({ "icon", "subject", "from", "date", "sort" });

    mBtnNewMessage = getChild<LLButton>("create_new_notice",recurse);
    mBtnNewMessage->setEnabled(gAgent.hasPowerInGroup(mGroupID, GP_NOTICES_SEND));

    mBtnGetPastNotices = getChild<LLButton>("refresh_notices",recurse);

    // Create
    mCreateSubject = getChild<LLLineEditor>("create_subject",recurse);
    mCreateMessage = getChild<LLTextEditor>("create_message",recurse);

    mCreateInventoryName =  getChild<LLLineEditor>("create_inventory_name",recurse);
    mCreateInventoryName->setTabStop(false);
    mCreateInventoryName->setEnabled(false);

    mBtnSendMessage = getChild<LLButton>("send_notice",recurse);

    mBtnRemoveAttachment = getChild<LLButton>("remove_attachment",recurse);
    mBtnRemoveAttachment->setEnabled(false);

    // View
    mViewSubject = getChild<LLLineEditor>("view_subject",recurse);
    mViewMessage = getChild<LLTextEditor>("view_message",recurse);

    mViewInventoryName =  getChild<LLLineEditor>("view_inventory_name",recurse);
    mViewInventoryName->setTabStop(false);
    mViewInventoryName->setEnabled(false);

    mBtnOpenAttachment = getChild<LLButton>("open_attachment",recurse);

    mNoNoticesStr = getString("no_notices_text");

    mPanelCreateNotice = getChild<LLUICtrl>("panel_create_new_notice",recurse);
    mPanelViewNotice = getChild<LLUICtrl>("panel_view_past_notice",recurse);

    // CF-CUT(UI): the "drop_target" view (LLGroupDropTarget): its drop is dropItem() (the renderer's "drop")

    arrangeNoticeView(VIEW_PAST_NOTICE);

    return LLPanelGroupTab::postBuild();
}

void LLPanelGroupNotices::activate()
{
    if (mNoticesList)
    {
        mNoticesList->deleteAllItems();
        mKnownNoticeIds.clear();
    }

    mPrevSelectedNotice = LLUUID();

    bool can_send = gAgent.hasPowerInGroup(mGroupID,GP_NOTICES_SEND);
    bool can_receive = gAgent.hasPowerInGroup(mGroupID,GP_NOTICES_RECEIVE);

    mPanelViewNotice->setEnabled(can_receive);
    mPanelCreateNotice->setEnabled(can_send);

    // Always disabled to stop direct editing of attachment names
    mCreateInventoryName->setEnabled(false);
    mViewInventoryName->setEnabled(false);

    // If we can receive notices, grab them right away.
    if (can_receive)
    {
        onClickRefreshNotices(this);
    }
}

void LLPanelGroupNotices::setItem(LLPointer<LLInventoryItem> inv_item)
{
    mInventoryItem = inv_item;

    bool item_is_multi = false;
    if ( inv_item->getFlags() & LLInventoryItemFlags::II_FLAGS_OBJECT_HAS_MULTIPLE_ITEMS )
    {
        item_is_multi = true;
    };

    std::string icon_name = LLInventoryIcon::getIconName(inv_item->getType(),
                                        inv_item->getInventoryType(),
                                        inv_item->getFlags(),
                                        item_is_multi );

    // <FS:Ansariel> Doesn't exist as of 2015-11-27
    mCreateInventoryIcon = icon_name;   // libcrystalfrost: the renderer shows it

    std::stringstream ss;
    ss << "        " << mInventoryItem->getName();

    mCreateInventoryName->setText(ss.str());
    mBtnRemoveAttachment->setEnabled(true);
}

// libcrystalfrost: LLGroupDropTarget::handleDragAndDrop (drop = true), with the item the renderer dropped
bool LLPanelGroupNotices::dropItem(const LLUUID& item_id)
{
    if (!gAgent.hasPowerInGroup(mGroupID,GP_NOTICES_SEND))
    {
        return false;
    }

    LLViewerInventoryItem* inv_item = gInventory.getItem(item_id);
    if (!inv_item)
    {
        return false;
    }
    switch (inv_item->getActualType())
    {
    case LLAssetType::AT_TEXTURE:
    case LLAssetType::AT_SOUND:
    case LLAssetType::AT_LANDMARK:
    case LLAssetType::AT_LSL_TEXT:
    case LLAssetType::AT_OBJECT:
    case LLAssetType::AT_NOTECARD:
    case LLAssetType::AT_CLOTHING:
    case LLAssetType::AT_BODYPART:
    case LLAssetType::AT_ANIMATION:
    case LLAssetType::AT_GESTURE:
    case LLAssetType::AT_CALLINGCARD:
    case LLAssetType::AT_MESH:
    case LLAssetType::AT_SETTINGS:
    case LLAssetType::AT_MATERIAL:
        break;
    default:
        return false;   // DAD_CATEGORY and the rest: ACCEPT_NO
    }
    if(gInventory.getItem(inv_item->getUUID())
        && LLGiveInventory::isInventoryGroupGiveAcceptable(inv_item))
    {
        // *TODO: get multiple object transfers working
        setItem(inv_item);
        return true;
    }
    // It's not in the user's inventory (it's probably
    // in an object's contents), so disallow dragging
    // it here.  You can't give something you don't
    // yet have.
    return false;
}

void LLPanelGroupNotices::onClickRemoveAttachment(void* data)
{
    LLPanelGroupNotices* self = (LLPanelGroupNotices*)data;
    self->mInventoryItem = NULL;
    self->mCreateInventoryName->clear();
    self->mCreateInventoryIcon.clear(); // <FS:Ansariel> Doesn't exist as of 2015-11-27
    self->mBtnRemoveAttachment->setEnabled(false);
}

//static
void LLPanelGroupNotices::onClickOpenAttachment(void* data)
{
    LLPanelGroupNotices* self = (LLPanelGroupNotices*)data;

    // libcrystalfrost: the button is only enabled with an offer (as Firestorm's); the renderer may send a stale click
    if (!self->mInventoryOffer)
    {
        return;
    }
    self->mInventoryOffer->forceResponse(IOR_ACCEPT);
    self->mInventoryOffer = NULL;
    self->mBtnOpenAttachment->setEnabled(false);
}

void LLPanelGroupNotices::onClickSendMessage(void* data)
{
    LLPanelGroupNotices* self = (LLPanelGroupNotices*)data;

    if (self->mCreateSubject->getText().empty())
    {
        // Must supply a subject
        LLNotificationsUtil::add("MustSpecifyGroupNoticeSubject");
        return;
    }
    send_group_notice(
            self->mGroupID,
            self->mCreateSubject->getText(),
            self->mCreateMessage->getText(),
            self->mInventoryItem);


    //instantly add new notice. actual notice will be added after ferreshNotices call
    LLUUID id = LLUUID::generateNewID();
    std::string subj = self->mCreateSubject->getText();
    std::string name ;
    LLAgentUI::buildFullname(name);
    U32 timestamp = 0;

    LLSD row;
    row["id"] = id;

    row["columns"][0]["column"] = "icon";

    row["columns"][1]["column"] = "subject";
    row["columns"][1]["value"] = subj;

    row["columns"][2]["column"] = "from";
    row["columns"][2]["value"] = name;

    row["columns"][3]["column"] = "date";
    row["columns"][3]["value"] = build_notice_date(timestamp);

    row["columns"][4]["column"] = "sort";
    row["columns"][4]["value"] = llformat( "%u", timestamp);

    self->mNoticesList->addElement(row, ADD_BOTTOM);
    self->mKnownNoticeIds.insert(id);

    self->mCreateMessage->clear();
    self->mCreateSubject->clear();
    onClickRemoveAttachment(data);

    self->arrangeNoticeView(VIEW_PAST_NOTICE);
}

//static
void LLPanelGroupNotices::onClickNewMessage(void* data)
{
    LLPanelGroupNotices* self = (LLPanelGroupNotices*)data;

    self->arrangeNoticeView(CREATE_NEW_NOTICE);

    if (self->mInventoryOffer)
    {
        self->mInventoryOffer->forceResponse(IOR_DECLINE);
        self->mInventoryOffer = NULL;
    }

    self->mCreateSubject->clear();
    self->mCreateMessage->clear();
    if (self->mInventoryItem) onClickRemoveAttachment(self);
    self->mNoticesList->deselectAllItems(true); // true == don't commit on chnage
}

void LLPanelGroupNotices::refreshNotices()
{
    onClickRefreshNotices(this);
}

void LLPanelGroupNotices::clearNoticeList()
{
    mPrevSelectedNotice = mNoticesList->getStringUUIDSelectedItem();
    mNoticesList->deleteAllItems();
    mKnownNoticeIds.clear();
}

void LLPanelGroupNotices::onClickRefreshNotices(void* data)
{
    LL_DEBUGS() << "LLPanelGroupNotices::onClickGetPastNotices" << LL_ENDL;
    LLPanelGroupNotices* self = (LLPanelGroupNotices*)data;

    self->clearNoticeList();

    // libcrystalfrost: no circuit (logged out, a headless test): nothing to ask
    if (!gMessageSystem || !gAgent.getRegion())
    {
        return;
    }

    LLMessageSystem* msg = gMessageSystem;
    msg->newMessage("GroupNoticesListRequest");
    msg->nextBlock("AgentData");
    msg->addUUID("AgentID",gAgent.getID());
    msg->addUUID("SessionID",gAgent.getSessionID());
    msg->nextBlock("Data");
    msg->addUUID("GroupID",self->mGroupID);
    gAgent.sendReliableMessage();
}

// static
void LLPanelGroupNotices::processGroupNoticesListReply(LLMessageSystem* msg, void** data)
{
    LLUUID group_id;
    msg->getUUID("AgentData", "GroupID", group_id);

    std::map<LLUUID,LLPanelGroupNotices*>::iterator it = sInstances.find(group_id);
    if (it == sInstances.end())
    {
        LL_INFOS() << "Group Panel Notices " << group_id << " no longer in existence."
                << LL_ENDL;
        return;
    }

    LLPanelGroupNotices* selfp = it->second;
    if(!selfp)
    {
        LL_INFOS() << "Group Panel Notices " << group_id << " no longer in existence."
                << LL_ENDL;
        return;
    }

    selfp->processNotices(msg);
}

void LLPanelGroupNotices::processNotices(LLMessageSystem* msg)
{
    LLUUID id;
    std::string subj;
    std::string name;
    U32 timestamp;
    bool has_attachment;
    U8 asset_type;

    S32 i=0;
    S32 count = msg->getNumberOfBlocks("Data");

    mNoticesList->setEnabled(true);

    //save sort state and set unsorted state to prevent unnecessary
    //sorting while adding notices
    // <FS:Beq> FIRE-30667 et al. we will need sorting at the end
    mNoticesList->setNeedsSort(false);

    for (;i<count;++i)
    {
        msg->getUUID("Data","NoticeID",id,i);
        if (1 == count && id.isNull())
        {
            // Only one entry, the dummy entry.
            mNoticesList->setCommentText(mNoNoticesStr);
            mNoticesList->setEnabled(false);
            return;
        }

        // Due to some network delays we can receive notice list more than once...
        // So add only unique notices
        if (mKnownNoticeIds.find(id) != mKnownNoticeIds.end())
        {
            // If items with this ID already in the list - skip it
            continue;
        }

        msg->getString("Data","Subject",subj,i);
        msg->getString("Data","FromName",name,i);
        msg->getBOOL("Data","HasAttachment",has_attachment,i);
        msg->getU8("Data","AssetType",asset_type,i);
        msg->getU32("Data","Timestamp",timestamp,i);

        // we only have the legacy name here, convert it to a username
        // <FS:CR> FIRE-11247 - Let the user decide how they want to see names
        name = gSavedSettings.getBOOL("FSNameTagShowLegacyUsernames") ? LLCacheName::buildLegacyName(name) : LLCacheName::buildUsername(name);
        // </FS:CR>

        LLSD row;
        row["id"] = id;
        row["columns"][0]["column"] = "icon";
        if (has_attachment)
        {
            std::string icon_name = LLInventoryIcon::getIconName(
                                    (LLAssetType::EType)asset_type,
                                    LLInventoryType::IT_NONE);
            row["columns"][0]["type"] = "icon";
            row["columns"][0]["value"] = icon_name;
        }

        row["columns"][1]["column"] = "subject";
        row["columns"][1]["value"] = subj;

        row["columns"][2]["column"] = "from";
        row["columns"][2]["value"] = name;

        row["columns"][3]["column"] = "date";
        row["columns"][3]["value"] = build_notice_date(timestamp);

        row["columns"][4]["column"] = "sort";
        row["columns"][4]["value"] = llformat( "%u", timestamp);

        mNoticesList->addElement(row, ADD_BOTTOM);
        mKnownNoticeIds.insert(id);
    }

    mNoticesList->setNeedsSort(true);
    // <FS:Beq> FIRE-30667 et al. defer sorting and updating selection
    mNoticesList->mLastUpdateFrame = 0; // libcrystalfrost: LLScrollListCtrl::updateSort() sets it to 0 when it resorts
}

void LLPanelGroupNotices::updateSelected()
{
    if( mNoticesList->mLastUpdateFrame == 0 )
    {
        if (mPanelViewNotice->getVisible())
        {
            if (!mNoticesList->selectByID(mPrevSelectedNotice))
            {
                mNoticesList->selectFirstItem();
            }
        }
        mNoticesList->mLastUpdateFrame = 1;
    }
    // </FS:Beq>
}

void LLPanelGroupNotices::onSelectNotice(LLUICtrl* ctrl, void* data)
{
    LLPanelGroupNotices* self = (LLPanelGroupNotices*)data;

    if(!self) return;
    LLScrollListItem* item = self->mNoticesList->getFirstSelected();
    if (!item) return;

    // libcrystalfrost: no circuit (logged out, a headless test)
    if (!gMessageSystem || !gAgent.getRegion())
    {
        return;
    }

    LLMessageSystem* msg = gMessageSystem;
    msg->newMessage("GroupNoticeRequest");
    msg->nextBlock("AgentData");
    msg->addUUID("AgentID",gAgent.getID());
    msg->addUUID("SessionID",gAgent.getSessionID());
    msg->nextBlock("Data");
    msg->addUUID("GroupNoticeID",item->getUUID());
    gAgent.sendReliableMessage();

    LL_DEBUGS() << "Item " << item->getUUID() << " selected." << LL_ENDL;
}

void LLPanelGroupNotices::showNotice(const std::string& subject,
                                     const std::string& message,
                                     const bool& has_inventory,
                                     const std::string& inventory_name,
                                     LLOfferInfo* inventory_offer)
{
    arrangeNoticeView(VIEW_PAST_NOTICE);

    if(mViewSubject) mViewSubject->setText(subject);
    if(mViewMessage) mViewMessage->setText(message);

    if (mInventoryOffer)
    {
        // Cancel the inventory offer for the previously viewed notice
        mInventoryOffer->forceResponse(IOR_DECLINE);
        mInventoryOffer = NULL;
    }

    if (inventory_offer)
    {
        mInventoryOffer = inventory_offer;

        std::string icon_name = LLInventoryIcon::getIconName(mInventoryOffer->mType,
                                                LLInventoryType::IT_TEXTURE);

        // <FS:Ansariel> Doesn't exist as of 2015-11-27
        mViewInventoryIcon = icon_name;     // libcrystalfrost: the renderer shows it

        std::stringstream ss;
        ss << "        " << inventory_name;

        mViewInventoryName->setText(ss.str());
        mBtnOpenAttachment->setEnabled(true);
    }
    else
    {
        mViewInventoryName->clear();
        mViewInventoryIcon.clear();
        mBtnOpenAttachment->setEnabled(false);
    }
}

void LLPanelGroupNotices::arrangeNoticeView(ENoticeView view_type)
{
    if (CREATE_NEW_NOTICE == view_type)
    {
        mPanelCreateNotice->setVisible(true);
        mPanelViewNotice->setVisible(false);
    }
    else
    {
        mPanelCreateNotice->setVisible(false);
        mPanelViewNotice->setVisible(true);
        mBtnOpenAttachment->setEnabled(false);
    }
}
void LLPanelGroupNotices::setGroupID(const LLUUID& id)
{
    sInstances.erase(mGroupID);
    LLPanelGroupTab::setGroupID(id);
    sInstances[mGroupID] = this;

    mBtnNewMessage->setEnabled(gAgent.hasPowerInGroup(mGroupID, GP_NOTICES_SEND));

    // CF-CUT(UI): the drop target's panel and group (dropItem() reads this panel's)

    if(mViewMessage)
        mViewMessage->clear();

    if(mViewInventoryName)
        mViewInventoryName->clear();

    activate();
}

LLSD LLPanelGroupNotices::getState() const
{
    LLSD s;
    s["create_icon"] = mCreateInventoryIcon;
    s["view_icon"] = mViewInventoryIcon;
    s["can_drop"] = gAgent.hasPowerInGroup(mGroupID, GP_NOTICES_SEND);
    return s;
}

void LLPanelGroupNotices::onAction(const std::string& what, const LLSD& in)
{
    if (what == "drop")
    {
        // the renderer dropped an inventory item on the create panel (LLGroupDropTarget)
        dropItem(in["item_id"].asUUID());
        return;
    }
    if (what == "edit" || what == "commit")
    {
        if (WEditor* editor = mWidgets->find<WEditor>(in["name"].asString()))
        {
            editor->userEdit(in["text"].asString());
        }
        return;
    }
    LLButton* button = mWidgets->find<LLButton>(what);
    if (button && !button->getEnabled())
    {
        return;
    }
    if (what == "create_new_notice")        onClickNewMessage(this);
    else if (what == "refresh_notices")     onClickRefreshNotices(this);
    else if (what == "send_notice")         onClickSendMessage(this);
    else if (what == "remove_attachment")   onClickRemoveAttachment(this);
    else if (what == "open_attachment")     onClickOpenAttachment(this);
}

//////////////////////////////////////////////////////////////////////////
// llpanelgrouplandmoney.cpp

class LLGroupMoneyTabEventHandlerImpl
{
public:
    LLGroupMoneyTabEventHandlerImpl(LLButton* earlier_buttonp,
         LLButton* later_buttonp,
         LLTextEditor* text_editorp,
         const std::string& tabpanel,
         const std::string& loading_text,
         S32 interval_length_days,
         S32 max_interval_days);
    ~LLGroupMoneyTabEventHandlerImpl();

    bool getCanClickLater();
    bool getCanClickEarlier();

    void updateButtons();

    void setGroupID(const LLUUID&   group_id) { mGroupID = group_id; } ;
    const LLUUID&   getGroupID() const { return mGroupID;}


//member variables
public:
    LLUUID mPanelID;
    LLUUID mGroupID;

    std::string mTabPanelp;     // libcrystalfrost: the tab panel's name

    int mIntervalLength;
    int mMaxInterval;
    int mCurrentInterval;

    LLTextEditor* mTextEditorp;
    LLButton*     mEarlierButtonp;
    LLButton*     mLaterButtonp;

    std::string mLoadingText;
};


class LLGroupMoneyTabEventHandler
{
public:
    LLGroupMoneyTabEventHandler(LLButton* earlier_button,
                                LLButton* later_button,
                                LLTextEditor* text_editor,
                                const std::string& panelp,
                                const std::string& loading_text,
                                S32 interval_length_days,
                                S32 max_interval_days);
    virtual ~LLGroupMoneyTabEventHandler();

    virtual void requestData(LLMessageSystem* msg);
    virtual void processReply(LLMessageSystem* msg, void** data);

    virtual void onClickEarlier();
    virtual void onClickLater();
    virtual void onClickTab();

    void setGroupID(const LLUUID&   group_id) { if(mImplementationp) mImplementationp->setGroupID(group_id); } ;

    static void clickEarlierCallback(void* data);
    static void clickLaterCallback(void* data);



    static std::map<LLUUID, LLGroupMoneyTabEventHandler*> sInstanceIDs;
    static std::map<std::string, LLGroupMoneyTabEventHandler*> sTabsToHandlers;
protected:
    LLGroupMoneyTabEventHandlerImpl* mImplementationp;
};

class LLGroupMoneyDetailsTabEventHandler : public LLGroupMoneyTabEventHandler
{
public:
    LLGroupMoneyDetailsTabEventHandler(LLButton* earlier_buttonp,
                                       LLButton* later_buttonp,
                                       LLTextEditor* text_editorp,
                                       const std::string& panelp,
                                       const std::string& loading_text
                                       );
    virtual ~LLGroupMoneyDetailsTabEventHandler();

    virtual void requestData(LLMessageSystem* msg);
    virtual void processReply(LLMessageSystem* msg, void** data);
};


class LLGroupMoneySalesTabEventHandler : public LLGroupMoneyTabEventHandler
{
public:
    LLGroupMoneySalesTabEventHandler(LLButton* earlier_buttonp,
                                     LLButton* later_buttonp,
                                     LLTextEditor* text_editorp,
                                     const std::string& panelp,
                                     const std::string& loading_text
                                     );
    virtual ~LLGroupMoneySalesTabEventHandler();

    virtual void requestData(LLMessageSystem* msg);
    virtual void processReply(LLMessageSystem* msg, void** data);
};

class LLGroupMoneyPlanningTabEventHandler : public LLGroupMoneyTabEventHandler
{
public:
    LLGroupMoneyPlanningTabEventHandler(LLTextEditor* text_editor,
                                        const std::string& panelp,
                                        const std::string& loading_text
                                        );
    virtual ~LLGroupMoneyPlanningTabEventHandler();

    virtual void requestData(LLMessageSystem* msg);
    virtual void processReply(LLMessageSystem* msg, void** data);
};

////////////////////////////////////////////////////////////////////////////

class LLPanelGroupLandMoney::impl
{
public:
    impl(LLPanelGroupLandMoney& panel); //constructor
    virtual ~impl();

    void requestGroupLandInfo();

    int getStoredContribution();
    void setYourContributionTextField(int contrib);
    void setYourMaxContributionTextBox(int max);

    virtual void onMapButton();
    virtual bool applyContribution();
    virtual void processGroupLand(LLMessageSystem* msg);

    static void mapCallback(void* data);
    static void contributionCommitCallback(LLUICtrl* ctrl, void* userdata);
    static void contributionKeystrokeCallback(LLLineEditor* caller, void* userdata);

//member variables
public:
    LLPanelGroupLandMoney& mPanel;

    LLTextBox* mGroupOverLimitTextp;
    LLIconCtrl* mGroupOverLimitIconp;

    LLLineEditor* mYourContributionEditorp;

    LLButton* mMapButtonp;

    LLGroupMoneyTabEventHandler* mMoneyDetailsTabEHp;
    LLGroupMoneyTabEventHandler* mMoneyPlanningTabEHp;
    LLGroupMoneyTabEventHandler* mMoneySalesTabEHp;

    LLScrollListCtrl* mGroupParcelsp;

    LLUUID mTransID;

    bool mBeenActivated;
    bool mNeedsSendGroupLandRequest;
    bool mNeedsApply;

    std::string mCantViewParcelsText;
    std::string mCantViewAccountsText;
    std::string mEmptyParcelsText;
};

//*******************************************
//** LLPanelGroupLandMoney::impl Functions **
//*******************************************
LLPanelGroupLandMoney::impl::impl(LLPanelGroupLandMoney& panel)
    : mPanel(panel)
{
    mTransID = LLUUID::null;

    mBeenActivated = false;
    mNeedsSendGroupLandRequest = true;
    mNeedsApply = false;

    mYourContributionEditorp = NULL;
    mMapButtonp = NULL;
    mGroupParcelsp = NULL;
    mGroupOverLimitTextp = NULL;
    mGroupOverLimitIconp = NULL;

    mMoneySalesTabEHp    = NULL;
    mMoneyPlanningTabEHp = NULL;
    mMoneyDetailsTabEHp  = NULL;
}

LLPanelGroupLandMoney::impl::~impl()
{
    if ( mMoneySalesTabEHp ) delete mMoneySalesTabEHp;
    if ( mMoneyDetailsTabEHp ) delete mMoneyDetailsTabEHp;
    if ( mMoneyPlanningTabEHp ) delete mMoneyPlanningTabEHp;
}

void LLPanelGroupLandMoney::impl::requestGroupLandInfo()
{
    U32 query_flags = DFQ_GROUP_OWNED;

    mTransID.generate();
    mGroupParcelsp->deleteAllItems();

    // libcrystalfrost: no circuit (logged out, a headless test)
    if (!gMessageSystem || !gAgent.getRegion())
    {
        return;
    }
    send_places_query(mPanel.mGroupID, mTransID, "", query_flags, LLParcel::C_ANY, "");
}

void LLPanelGroupLandMoney::impl::onMapButton()
{
    LLScrollListItem* itemp;
    itemp = mGroupParcelsp->getFirstSelected();
    if (!itemp) return;

    // hidden column is last
    const LLSD hidden = itemp->column("hidden");

    F32 global_x = 0.f;
    F32 global_y = 0.f;
    sscanf(hidden.asString().c_str(), "%f %f", &global_x, &global_y);

    // Hack: Use the agent's z-height
    F64 global_z = gAgent.getPositionGlobal().mdV[VZ];

    LLVector3d pos_global(global_x, global_y, global_z);
    // libcrystalfrost: LLFloaterWorldMap::getInstance()->trackLocation(pos_global); LLFloaterReg::showInstance("world_map",
    // "center") -> the renderer's world map (channel "map")
    cf::chat::requestWindow("map", LLSD().with("kind", "show_location").with("pos", posSD(pos_global)));
}

bool LLPanelGroupLandMoney::impl::applyContribution()
{
    // calculate max donation, which is sum of available and current.
    S32 your_contribution = 0;
    S32 sqm_avail;

    your_contribution = getStoredContribution();
    sqm_avail = your_contribution;

    if(gStatusBar)
    {
        sqm_avail += gStatusBar->getSquareMetersLeft();
    }

    // get new contribution and compare to available
    S32 new_contribution = atoi(mYourContributionEditorp->getText().c_str());

    if( new_contribution != your_contribution &&
        new_contribution >= 0 &&
        new_contribution <= sqm_avail )
    {
        // update group info and server
        if(!gAgent.setGroupContribution(mPanel.mGroupID, new_contribution))
        {
            // should never happen...
            LL_WARNS() << "Unable to set contribution." << LL_ENDL;
            return false;
        }
    }
    else
    {
        //TODO: throw up some error message here and return?  right now we just
        //fail silently and force the previous value  -jwolk
        new_contribution =  your_contribution;
    }

    //set your contribution
    setYourContributionTextField(new_contribution);

    return true;
}

// Retrieves the land contribution for this agent that is currently
// stored in the database, NOT what is currently entered in the text field
int LLPanelGroupLandMoney::impl::getStoredContribution()
{
    LLGroupData group_data;

    group_data.mContribution = 0;
    gAgent.getGroupData(mPanel.mGroupID, group_data);

    return group_data.mContribution;
}

// Fills in the text field with the contribution, contrib
void LLPanelGroupLandMoney::impl::setYourContributionTextField(int contrib)
{
    std::string buffer = llformat("%d", contrib);

    if ( mYourContributionEditorp )
    {
        mYourContributionEditorp->setText(buffer);
    }
}

void LLPanelGroupLandMoney::impl::setYourMaxContributionTextBox(int max)
{
    mPanel.getChild<LLTextBox>("your_contribution_max_value")->setTextArg("[AMOUNT]", llformat("%d", max));
}

//static
void LLPanelGroupLandMoney::impl::mapCallback(void* data)
{
    LLPanelGroupLandMoney::impl* selfp = (LLPanelGroupLandMoney::impl*) data;

    if ( selfp ) selfp->onMapButton();
}

void LLPanelGroupLandMoney::impl::contributionCommitCallback(LLUICtrl* ctrl,
                                                             void* userdata)
{
    LLPanelGroupLandMoney* tabp    = (LLPanelGroupLandMoney*) userdata;
    LLLineEditor*          editorp = (LLLineEditor*) ctrl;

    if ( tabp && editorp )
    {
        impl* self = tabp->mImplementationp;
        int your_contribution = 0;
        int new_contribution = 0;

        new_contribution= atoi(editorp->getText().c_str());
        your_contribution = self->getStoredContribution();

        //reset their junk data to be "good" data to us
        self->setYourContributionTextField(new_contribution);

        //check to see if they're contribution text has changed
        self->mNeedsApply = new_contribution != your_contribution;
        tabp->notifyObservers();
    }
}

void LLPanelGroupLandMoney::impl::contributionKeystrokeCallback(LLLineEditor* caller,
                                                                void* userdata)
{
    impl::contributionCommitCallback(caller, userdata);
}

//static
void LLPanelGroupLandMoney::impl::processGroupLand(LLMessageSystem* msg)
{
    S32 count = msg->getNumberOfBlocks("QueryData");
    if(count > 0)
    {
        S32 first_block = 0;

        LLUUID owner_id;
        LLUUID trans_id;

        msg->getUUID("QueryData", "OwnerID", owner_id, 0);
        msg->getUUID("TransactionData", "TransactionID", trans_id);

        if(owner_id.isNull())
        {
            // special block which has total contribution
            ++first_block;

            S32 committed = 0;
            S32 billable_area = 0;

            if(count == 1)
            {
                msg->getS32("QueryData", "BillableArea", committed, 0);
            }
            else
            {
                for(S32 i = first_block; i < count; ++i)
                {
                    msg->getS32("QueryData", "BillableArea", billable_area, i);
                    committed+=billable_area;
                }
            }

            S32 total_contribution;
            msg->getS32("QueryData", "ActualArea", total_contribution, 0);
            mPanel.getChild<LLTextBox>("total_contributed_land_value")->setTextArg("[AREA]", llformat("%d", total_contribution));

            mPanel.getChild<LLTextBox>("total_land_in_use_value")->setTextArg("[AREA]", llformat("%d", committed));
            S32 available = total_contribution - committed;
            mPanel.getChild<LLTextBox>("land_available_value")->setTextArg("[AREA]", llformat("%d", available));


            if ( mGroupOverLimitTextp && mGroupOverLimitIconp )

            {
                mGroupOverLimitIconp->setVisible(available < 0);
                mGroupOverLimitTextp->setVisible(available < 0);
            }

        }

        if ( trans_id != mTransID ) return;

        // This power was removed to make group roles simpler
        //if ( !gAgent.hasPowerInGroup(mGroupID, GP_LAND_VIEW_OWNED) ) return;
        if (!gAgent.isInGroup(mPanel.mGroupID)) return;

        mGroupParcelsp->setCommentText(mEmptyParcelsText);

        std::string name;
        std::string desc;
        S32 actual_area;
        S32 billable_area;
        U8 flags;
        F32 global_x;
        F32 global_y;
        std::string sim_name;
        std::string land_sku;
        std::string land_type;

        for(S32 i = first_block; i < count; ++i)
        {
            msg->getUUID("QueryData", "OwnerID", owner_id, i);
            msg->getString("QueryData", "Name", name, i);
            msg->getString("QueryData", "Desc", desc, i);
            msg->getS32("QueryData", "ActualArea", actual_area, i);
            msg->getS32("QueryData", "BillableArea", billable_area, i);
            msg->getU8("QueryData", "Flags", flags, i);
            msg->getF32("QueryData", "GlobalX", global_x, i);
            msg->getF32("QueryData", "GlobalY", global_y, i);
            msg->getString("QueryData", "SimName", sim_name, i);

            if ( msg->getSizeFast(_PREHASH_QueryData, i, _PREHASH_ProductSKU) > 0 )
            {
                msg->getStringFast( _PREHASH_QueryData, _PREHASH_ProductSKU, land_sku, i);
                LL_INFOS() << "Land sku: " << land_sku << LL_ENDL;
                land_type = LLProductInfoRequestManager::instance().getDescriptionForSku(land_sku);
            }
            else
            {
                land_sku.clear();
                land_type = LLTrans::getString("land_type_unknown");
            }

            S32 region_x = ll_round(global_x) % REGION_WIDTH_UNITS;
            S32 region_y = ll_round(global_y) % REGION_WIDTH_UNITS;
            std::string location = sim_name + llformat(" (%d, %d)", region_x, region_y);
            std::string area;


            if(billable_area == actual_area)
            {
                area = llformat("%d", billable_area);
            }
            else
            {
                area = llformat("%d / %d", billable_area, actual_area);
            }

            std::string hidden;
            hidden = llformat("%f %f", global_x, global_y);

            LLSD row;

            row["columns"][0]["column"] = "name";
            row["columns"][0]["value"] = name;
            row["columns"][0]["font"] = "SANSSERIF";

            row["columns"][1]["column"] = "location";
            row["columns"][1]["value"] = location;
            row["columns"][1]["font"] = "SANSSERIF";

            row["columns"][2]["column"] = "area";
            row["columns"][2]["value"] = area;
            row["columns"][2]["font"] = "SANSSERIF";

            row["columns"][3]["column"] = "type";
            row["columns"][3]["value"] = land_type;
            row["columns"][3]["font"] = "SANSSERIF";

            // hidden is always last column
            row["columns"][4]["column"] = "hidden";
            row["columns"][4]["value"] = hidden;

            // libcrystalfrost: llui's rows without an id are told apart by their position; the renderer's by "id"
            row["id"] = llformat("%d", mGroupParcelsp->getItemCount());

            mGroupParcelsp->addElement(row);
        }
    }
}

//*************************************
//** LLPanelGroupLandMoney Functions **
//*************************************


//static
std::map<LLUUID, LLPanelGroupLandMoney*> LLPanelGroupLandMoney::sGroupIDs;

LLPanelGroupLandMoney::LLPanelGroupLandMoney(WidgetSet* widgets) :
    LLPanelGroupTab(widgets, "panel_group_land_money.xml", "")
{
    //FIXME - add setGroupID();
    mImplementationp = new impl(*this);

    //problem what if someone has both the group floater open and the finder
    //open to the same group?  Some maps that map group ids to panels
    //will then only be working for the last panel for a given group id :(

    //FIXME - add to setGroupID()
    //LLPanelGroupLandMoney::sGroupIDs.insert(group_id, this);
}

LLPanelGroupLandMoney::~LLPanelGroupLandMoney()
{
    delete mImplementationp;
    // libcrystalfrost: only this panel's entry (another window of the same group may have replaced it)
    auto found = LLPanelGroupLandMoney::sGroupIDs.find(mGroupID);
    if (found != LLPanelGroupLandMoney::sGroupIDs.end() && found->second == this)
    {
        LLPanelGroupLandMoney::sGroupIDs.erase(found);
    }
}

void LLPanelGroupLandMoney::activate()
{
    if ( !mImplementationp->mBeenActivated )
    {
        //select the first tab
        // CF-DEVIATION: tabp->selectFirstTab() is the renderer's (it owns the shown L$ tab; mMoneyTab is the one its
        // "fetch_money" last named)
        mImplementationp->mBeenActivated = true;

        //fill in the max contribution

        //This calculation is unfortunately based on
        //the status bar's concept of how much land the user has
        //which can change dynamically if the user buys new land, gives
        //more land to a group, etc.
        //A race condition can occur if we want to update the UI's
        //concept of the user's max contribution before the status
        //bar has been updated from a change in the user's group contribution.

        //Since the max contribution should not change solely on changing
        //a user's group contribution, (it would only change through
        //purchasing of new land) this code is placed here
        //and only updated once to prevent the race condition
        //at the price of having stale data.
        //We need to have the status bar have observers
        //or find better way of distributing up to date land data. - jwolk
        S32 max_avail = mImplementationp->getStoredContribution();
        if(gStatusBar)
        {
            max_avail += gStatusBar->getSquareMetersLeft();
        }
        mImplementationp->setYourMaxContributionTextBox(max_avail);
    }

    mImplementationp->mMapButtonp->setEnabled(false);
    update(GC_ALL);
}

void LLPanelGroupLandMoney::update(LLGroupChange gc)
{
    if (gc != GC_ALL) return;  //Don't update if it's the wrong panel!

    {
        LLGroupMoneyTabEventHandler* eh;

        //now pull the event handler associated with that L$ tab
        {
            eh = get_if_there(LLGroupMoneyTabEventHandler::sTabsToHandlers,
                              mMoneyTab,
                              (LLGroupMoneyTabEventHandler*)NULL);
            // libcrystalfrost: Firestorm's map is keyed by the tab panel; every group window has its own handlers
            if (eh && mImplementationp && (eh == mImplementationp->mMoneyDetailsTabEHp || eh == mImplementationp->mMoneyPlanningTabEHp ||
                       eh == mImplementationp->mMoneySalesTabEHp))
            {
                eh->onClickTab();
            }
            else if (mMoneyTab == "group_money_planning_tab" && mImplementationp->mMoneyPlanningTabEHp)
            {
                mImplementationp->mMoneyPlanningTabEHp->onClickTab();
            }
            else if (mMoneyTab == "group_money_details_tab" && mImplementationp->mMoneyDetailsTabEHp)
            {
                mImplementationp->mMoneyDetailsTabEHp->onClickTab();
            }
            else if (mMoneyTab == "group_money_sales_tab" && mImplementationp->mMoneySalesTabEHp)
            {
                mImplementationp->mMoneySalesTabEHp->onClickTab();
            }
        }
    }

    mImplementationp->requestGroupLandInfo();
    mImplementationp->setYourContributionTextField(mImplementationp->getStoredContribution());
}

bool LLPanelGroupLandMoney::needsApply(std::string& mesg)
{
    return mImplementationp->mNeedsApply;
}

bool LLPanelGroupLandMoney::apply(std::string& mesg)
{
    if (!mImplementationp->applyContribution() )
    {
        mesg = getString("land_contrib_error");
        return false;
    }

    mImplementationp->mNeedsApply = false;
    notifyObservers();

    return true;
}

void LLPanelGroupLandMoney::cancel()
{
    //set the contribution back to the "stored value"
    mImplementationp->setYourContributionTextField(mImplementationp->getStoredContribution());

    mImplementationp->mNeedsApply = false;
    notifyObservers();
}


bool LLPanelGroupLandMoney::postBuild()
{
    /* This power was removed to make group roles simpler
    bool has_parcel_view     = gAgent.hasPowerInGroup(mGroupID,
                                                      GP_LAND_VIEW_OWNED);
    bool has_accounting_view = gAgent.hasPowerInGroup(mGroupID,
                                                      GP_ACCOUNTING_VIEW);
    */

    bool can_view = gAgent.isInGroup(mGroupID);

    // libcrystalfrost: the XUI's texts with [ARG]s (panel_group_land_money.xml)
    for (const char* name : { "total_contributed_land_value", "total_land_in_use_value", "land_available_value",
                              "your_contribution_max_value", "group_over_limit_text" })
    {
        getChild<LLTextBox>(name)->setTemplate(xuiLabel("panel_group_land_money.xml", name));
    }
    getChild<LLTextBox>("total_contributed_land_value")->setTextArg("[AREA]", "0");
    getChild<LLTextBox>("total_land_in_use_value")->setTextArg("[AREA]", "0");
    getChild<LLTextBox>("land_available_value")->setTextArg("[AREA]", "0");
    getChild<LLTextBox>("your_contribution_max_value")->setTextArg("[AMOUNT]", "0");
    getChild<LLScrollListCtrl>("group_parcel_list")->setColumnOrder({ "name", "location", "area", "type", "hidden" });

    mImplementationp->mGroupOverLimitIconp =
        getChild<LLIconCtrl>("group_over_limit_icon");
    mImplementationp->mGroupOverLimitTextp =
        getChild<LLTextBox>("group_over_limit_text");

    mImplementationp->mYourContributionEditorp
        = getChild<LLLineEditor>("your_contribution_line_editor");
    if ( mImplementationp->mYourContributionEditorp )
    {
        LLLineEditor* editor = mImplementationp->mYourContributionEditorp;

        editor->setCommitCallback([this, editor]() { impl::contributionCommitCallback(editor, this); });
        editor->mKeystroke = [this, editor]() { impl::contributionKeystrokeCallback(editor, this); };
    }

    mImplementationp->mMapButtonp = getChild<LLButton>("map_button");

    mImplementationp->mGroupParcelsp =
        getChild<LLScrollListCtrl>("group_parcel_list");

    if ( mImplementationp->mGroupParcelsp )
    {
        mImplementationp->mGroupParcelsp->setCommitCallback(boost::bind(&LLPanelGroupLandMoney::onLandSelectionChanged, this));
        mImplementationp->mGroupParcelsp->setCommitOnSelectionChange(true);
    }

    mImplementationp->mCantViewParcelsText = getString("cant_view_group_land_text");
    mImplementationp->mCantViewAccountsText = getString("cant_view_group_accounting_text");
    mImplementationp->mEmptyParcelsText = getString("epmty_view_group_land_text");

    if ( mImplementationp->mGroupOverLimitTextp )
    {
        mImplementationp->mGroupOverLimitTextp->setVisible(false);
    }

    if ( mImplementationp->mGroupOverLimitIconp )
    {
        mImplementationp->mGroupOverLimitIconp->setVisible(false);
    }

    if ( !can_view )
    {
        if ( mImplementationp->mGroupParcelsp )
        {
            mImplementationp->mGroupParcelsp->setCommentText(
                            mImplementationp->mCantViewParcelsText);
            mImplementationp->mGroupParcelsp->setEnabled(false);
        }
    }



    LLButton* earlierp, *laterp;
    LLTextEditor* textp;
    std::string panelp;

    if ( !can_view )
    {
        for (const char* tab : { "group_money_planning_tab", "group_money_details_tab", "group_money_sales_tab" })
        {
            mMoneyTabEnabled[tab] = false;  // tabcp->enableTabButton(i, false);
        }
    }

    std::string loading_text = getString("loading_txt");

    //pull out the widgets for the L$ details tab
    earlierp = getChild<LLButton>("earlier_details_button", true);
    laterp = getChild<LLButton>("later_details_button", true);
    textp = getChild<LLTextEditor>("group_money_details_text", true);
    panelp = "group_money_details_tab";

    if ( !can_view )
    {
        textp->setText(mImplementationp->mCantViewAccountsText);
    }
    else
    {
        mImplementationp->mMoneyDetailsTabEHp =
            new LLGroupMoneyDetailsTabEventHandler(earlierp,
                                                   laterp,
                                                   textp,
                                                   panelp,
                                                   loading_text);
    }

    textp = getChild<LLTextEditor>("group_money_planning_text", true);
    panelp = "group_money_planning_tab";

    if ( !can_view )
    {
        textp->setText(mImplementationp->mCantViewAccountsText);
    }
    else
    {
        //Temporally disabled for DEV-11287.
        mImplementationp->mMoneyPlanningTabEHp =
            new LLGroupMoneyPlanningTabEventHandler(textp,
                                                    panelp,
                                                    loading_text);
    }

    //pull out the widgets for the L$ sales tab
    earlierp = getChild<LLButton>("earlier_sales_button", true);
    laterp = getChild<LLButton>("later_sales_button", true);
    textp = getChild<LLTextEditor>("group_money_sales_text", true);
    panelp = "group_money_sales_tab";

    if ( !can_view )
    {
        textp->setText(mImplementationp->mCantViewAccountsText);
    }
    else
    {
        mImplementationp->mMoneySalesTabEHp =
            new LLGroupMoneySalesTabEventHandler(earlierp,
                                                 laterp,
                                                 textp,
                                                 panelp,
                                                 loading_text);
    }

    return LLPanelGroupTab::postBuild();
}

void LLPanelGroupLandMoney::onLandSelectionChanged()
{
    mImplementationp->mMapButtonp->setEnabled( mImplementationp->mGroupParcelsp->getItemCount() > 0 );
}

bool LLPanelGroupLandMoney::isVisibleByAgent(LLAgent* agentp)
{
    return mAllowEdit && agentp->isInGroup(mGroupID);
}

void LLPanelGroupLandMoney::processPlacesReply(LLMessageSystem* msg, void**)
{
    LLUUID group_id;
    msg->getUUID("AgentData", "QueryID", group_id);

    group_id_map_t::iterator found_it = sGroupIDs.find(group_id);
    if(found_it == sGroupIDs.end())
    {
// <FS:AW opensim currency support>
        LL_INFOS() << "Group Panel Land L$ " << group_id << " no longer in existence."
// </FS:AW opensim currency support>
                << LL_ENDL;
        return;
    }

    found_it->second->mImplementationp->processGroupLand(msg);
}


LLGroupMoneyTabEventHandlerImpl::LLGroupMoneyTabEventHandlerImpl(LLButton* earlier_buttonp,
                                        LLButton* later_buttonp,
                                        LLTextEditor* text_editorp,
                                        const std::string& tabpanelp,
                                        const std::string& loading_text,
                                        S32 interval_length_days,
                                        S32 max_interval_days)
{
    mPanelID.generate();

    mIntervalLength = interval_length_days;
    mMaxInterval = max_interval_days;
    mCurrentInterval = 0;

    mTextEditorp = text_editorp;
    mEarlierButtonp = earlier_buttonp;
    mLaterButtonp = later_buttonp;
    mTabPanelp = tabpanelp;

    mLoadingText = loading_text;
}

LLGroupMoneyTabEventHandlerImpl::~LLGroupMoneyTabEventHandlerImpl()
{
}

bool LLGroupMoneyTabEventHandlerImpl::getCanClickEarlier()
{
    return (mCurrentInterval < mMaxInterval);
}

bool LLGroupMoneyTabEventHandlerImpl::getCanClickLater()
{
    return ( mCurrentInterval > 0 );
}

void LLGroupMoneyTabEventHandlerImpl::updateButtons()
{
    if ( mEarlierButtonp )
    {
        mEarlierButtonp->setEnabled(getCanClickEarlier());
    }
    if ( mLaterButtonp )
    {
        mLaterButtonp->setEnabled(getCanClickLater());
    }
}

//*******************************************
//** LLGroupMoneyTabEventHandler Functions **
//*******************************************

std::map<LLUUID, LLGroupMoneyTabEventHandler*> LLGroupMoneyTabEventHandler::sInstanceIDs;
std::map<std::string, LLGroupMoneyTabEventHandler*> LLGroupMoneyTabEventHandler::sTabsToHandlers;

LLGroupMoneyTabEventHandler::LLGroupMoneyTabEventHandler(LLButton* earlier_buttonp,
                                                         LLButton* later_buttonp,
                                                         LLTextEditor* text_editorp,
                                                         const std::string& panelp,
                                                         const std::string& loading_text,
                                                         S32 interval_length_days,
                                                         S32 max_interval_days)
{
    mImplementationp = new LLGroupMoneyTabEventHandlerImpl(earlier_buttonp,
                                later_buttonp,
                                text_editorp,
                                panelp,
                                loading_text,
                                interval_length_days,
                                max_interval_days);

    // CF-CUT(UI): the earlier / later buttons' click callbacks (the renderer's "button" actions call
    // onClickEarlier / onClickLater); the tab container's commit callback (the renderer's "fetch_money" calls
    // onClickTab of every handler, as the three handlers each connected one)

    mImplementationp->updateButtons();

    sInstanceIDs.insert(std::make_pair(mImplementationp->mPanelID, this));
    // libcrystalfrost: keyed by the tab's name, which every group window shares: see LLPanelGroupLandMoney::update
    sTabsToHandlers[panelp] = this;
}

LLGroupMoneyTabEventHandler::~LLGroupMoneyTabEventHandler()
{
    sInstanceIDs.erase(mImplementationp->mPanelID);
    auto found = sTabsToHandlers.find(mImplementationp->mTabPanelp);
    if (found != sTabsToHandlers.end() && found->second == this)
    {
        sTabsToHandlers.erase(found);
    }

    delete mImplementationp;
}


void LLGroupMoneyTabEventHandler::onClickTab()
{
    requestData(gMessageSystem);
}

void LLGroupMoneyTabEventHandler::requestData(LLMessageSystem* msg)
{
    //do nothing
}

void LLGroupMoneyTabEventHandler::processReply(LLMessageSystem* msg, void** data)
{
    //do nothing
}

void LLGroupMoneyTabEventHandler::onClickEarlier()
{
    if ( mImplementationp->mTextEditorp)
    {
        mImplementationp->mTextEditorp->setText(mImplementationp->mLoadingText);
    }
    mImplementationp->mCurrentInterval++;

    mImplementationp->updateButtons();

    requestData(gMessageSystem);
}

void LLGroupMoneyTabEventHandler::onClickLater()
{
    if ( mImplementationp->mTextEditorp )
    {
        mImplementationp->mTextEditorp->setText(mImplementationp->mLoadingText);
    }
    mImplementationp->mCurrentInterval--;

    mImplementationp->updateButtons();

    requestData(gMessageSystem);
}

//static
void LLGroupMoneyTabEventHandler::clickEarlierCallback(void* data)
{
    LLGroupMoneyTabEventHandler* selfp = (LLGroupMoneyTabEventHandler*) data;

    if ( selfp ) selfp->onClickEarlier();
}

//static
void LLGroupMoneyTabEventHandler::clickLaterCallback(void* data)
{
    LLGroupMoneyTabEventHandler* selfp = (LLGroupMoneyTabEventHandler*) data;
    if ( selfp ) selfp->onClickLater();
}

//**************************************************
//** LLGroupMoneyDetailsTabEventHandler Functions **
//**************************************************

LLGroupMoneyDetailsTabEventHandler::LLGroupMoneyDetailsTabEventHandler(LLButton* earlier_buttonp,
                                                                       LLButton* later_buttonp,
                                                                       LLTextEditor* text_editorp,
                                                                       const std::string& panelp,
                                                                       const std::string& loading_text)
    : LLGroupMoneyTabEventHandler(earlier_buttonp,
                                  later_buttonp,
                                  text_editorp,
                                  panelp,
                                  loading_text,
                                  SUMMARY_INTERVAL,
                                  SUMMARY_MAX)
{
}

LLGroupMoneyDetailsTabEventHandler::~LLGroupMoneyDetailsTabEventHandler()
{
}

void LLGroupMoneyDetailsTabEventHandler::requestData(LLMessageSystem* msg)
{
    // libcrystalfrost: no circuit (logged out, a headless test)
    if (msg && gAgent.getRegion())
    {
    msg->newMessageFast(_PREHASH_GroupAccountDetailsRequest);
    msg->nextBlockFast(_PREHASH_AgentData);
    msg->addUUIDFast(_PREHASH_AgentID, gAgent.getID() );
    msg->addUUIDFast(_PREHASH_SessionID, gAgent.getSessionID() );
    msg->addUUIDFast(_PREHASH_GroupID,  mImplementationp->getGroupID() );
    msg->nextBlockFast(_PREHASH_MoneyData);
    msg->addUUIDFast(_PREHASH_RequestID, mImplementationp->mPanelID );
    msg->addS32Fast(_PREHASH_IntervalDays, mImplementationp->mIntervalLength );
    msg->addS32Fast(_PREHASH_CurrentInterval, mImplementationp->mCurrentInterval);

    gAgent.sendReliableMessage();
    }

    if ( mImplementationp->mTextEditorp )
    {
        mImplementationp->mTextEditorp->setText(mImplementationp->mLoadingText);
    }

    LLGroupMoneyTabEventHandler::requestData(msg);
}

void LLGroupMoneyDetailsTabEventHandler::processReply(LLMessageSystem* msg,
                                                      void** data)
{
    LLUUID group_id;
    msg->getUUIDFast(_PREHASH_AgentData, _PREHASH_GroupID, group_id );
    if (mImplementationp->getGroupID() != group_id)
    {
        LL_WARNS() << "Group Account details not for this group!" << LL_ENDL;
        return;
    }

    std::string start_date;
    S32 interval_days;
    S32 current_interval;

    msg->getS32Fast(_PREHASH_MoneyData, _PREHASH_IntervalDays, interval_days );
    msg->getS32Fast(_PREHASH_MoneyData, _PREHASH_CurrentInterval, current_interval );
    msg->getStringFast(_PREHASH_MoneyData, _PREHASH_StartDate, start_date);

    std::string time_str = LLTrans::getString("GroupMoneyStartDate");
    LLSD substitution;

    // We don't do time zone corrections of the calculated number of seconds
    // because we don't have a full time stamp, only a date.
    substitution["datetime"] = LLDateUtil::secondsSinceEpochFromString("%Y-%m-%d", start_date);
    LLStringUtil::format (time_str, substitution);

    if ( interval_days != mImplementationp->mIntervalLength ||
         current_interval != mImplementationp->mCurrentInterval )
    {
        LL_INFOS() << "Out of date details packet " << interval_days << " "
            << current_interval << LL_ENDL;
        return;
    }

    std::string text = time_str;
    text.append("\n\n");

    S32 total_amount = 0;
    S32 transactions = msg->getNumberOfBlocksFast(_PREHASH_HistoryData);
    for(S32 i = 0; i < transactions; i++)
    {
        S32 amount = 0;
        std::string desc;

        msg->getStringFast(_PREHASH_HistoryData, _PREHASH_Description, desc, i );
        msg->getS32Fast(_PREHASH_HistoryData, _PREHASH_Amount, amount, i);

        if (amount != 0)
        {
            text.append(llformat("%-24s %6d\n", desc.c_str(), amount));
        }
        else
        {
            // skip it
        }

        total_amount += amount;
    }

    text.append(1, '\n');

    text.append(llformat("%-24s %6d\n", LLTrans::getString("GroupMoneyTotal").c_str(), total_amount));

    if ( mImplementationp->mTextEditorp )
    {
        mImplementationp->mTextEditorp->setText(text);
    }
}

//static
void LLPanelGroupLandMoney::processGroupAccountDetailsReply(LLMessageSystem* msg,
                                                            void** data)
{
    LLUUID agent_id;
    msg->getUUIDFast(_PREHASH_AgentData, _PREHASH_AgentID, agent_id );
    if (gAgent.getID() != agent_id)
    {
// <FS:AW opensim currency support>
        LL_WARNS() << "Got group L$ history reply for another agent!" << LL_ENDL;
// </FS:AW opensim currency support>
        return;
    }

    LLUUID request_id;
    msg->getUUIDFast(_PREHASH_MoneyData, _PREHASH_RequestID, request_id );
    LLGroupMoneyTabEventHandler* selfp = get_ptr_in_map(LLGroupMoneyTabEventHandler::sInstanceIDs, request_id);
    if (!selfp)
    {
        LL_WARNS() << "GroupAccountDetails received for non-existent group panel." << LL_ENDL;
        return;
    }

    selfp->processReply(msg, data);
}

//************************************************
//** LLGroupMoneySalesTabEventHandler Functions **
//************************************************

LLGroupMoneySalesTabEventHandler::LLGroupMoneySalesTabEventHandler(LLButton* earlier_buttonp,
                                                                   LLButton* later_buttonp,
                                                                   LLTextEditor* text_editorp,
                                                                   const std::string& panelp,
                                                                   const std::string& loading_text)
    : LLGroupMoneyTabEventHandler(earlier_buttonp,
                                  later_buttonp,
                                  text_editorp,
                                  panelp,
                                  loading_text,
                                  SUMMARY_INTERVAL,
                                  SUMMARY_MAX)
{
}

LLGroupMoneySalesTabEventHandler::~LLGroupMoneySalesTabEventHandler()
{
}

void LLGroupMoneySalesTabEventHandler::requestData(LLMessageSystem* msg)
{
    // libcrystalfrost: no circuit (logged out, a headless test)
    if (msg && gAgent.getRegion())
    {
    msg->newMessageFast(_PREHASH_GroupAccountTransactionsRequest);
    msg->nextBlockFast(_PREHASH_AgentData);
    msg->addUUIDFast(_PREHASH_AgentID, gAgent.getID() );
    msg->addUUIDFast(_PREHASH_SessionID, gAgent.getSessionID() );
    msg->addUUIDFast(_PREHASH_GroupID, mImplementationp->getGroupID() );
    msg->nextBlockFast(_PREHASH_MoneyData);
    msg->addUUIDFast(_PREHASH_RequestID, mImplementationp->mPanelID );
    msg->addS32Fast(_PREHASH_IntervalDays, mImplementationp->mIntervalLength );
    msg->addS32Fast(_PREHASH_CurrentInterval, mImplementationp->mCurrentInterval);

    gAgent.sendReliableMessage();
    }

    if ( mImplementationp->mTextEditorp )
    {
        mImplementationp->mTextEditorp->setText(mImplementationp->mLoadingText);
    }

    LLGroupMoneyTabEventHandler::requestData(msg);
}

void LLGroupMoneySalesTabEventHandler::processReply(LLMessageSystem* msg,
                                                    void** data)
{
    LLUUID group_id;
    msg->getUUIDFast(_PREHASH_AgentData, _PREHASH_GroupID, group_id );
    if (mImplementationp->getGroupID() != group_id)
    {
        LL_WARNS() << "Group Account Transactions not for this group!" << LL_ENDL;
        return;
    }

    std::string text = mImplementationp->mTextEditorp->getText();

    std::string start_date;
    S32 interval_days;
    S32 current_interval;

    msg->getS32Fast(_PREHASH_MoneyData, _PREHASH_IntervalDays, interval_days );
    msg->getS32Fast(_PREHASH_MoneyData, _PREHASH_CurrentInterval, current_interval );
    msg->getStringFast(_PREHASH_MoneyData, _PREHASH_StartDate, start_date);

    if (interval_days != mImplementationp->mIntervalLength ||
        current_interval != mImplementationp->mCurrentInterval)
    {
        LL_INFOS() << "Out of date details packet " << interval_days << " "
            << current_interval << LL_ENDL;
        return;
    }

    // If this is the first packet, clear the text, don't append.
    // Start with the date.
    if (text == mImplementationp->mLoadingText)
    {
        std::string time_str = LLTrans::getString("GroupMoneyStartDate");
        LLSD substitution;

        // We don't do time zone corrections of the calculated number of seconds
        // because we don't have a full time stamp, only a date.
        substitution["datetime"] = LLDateUtil::secondsSinceEpochFromString("%Y-%m-%d", start_date);
        LLStringUtil::format (time_str, substitution);

        text = time_str + "\n\n";
    }

    S32 transactions = msg->getNumberOfBlocksFast(_PREHASH_HistoryData);
    if (transactions == 0)
    {
        text.append(LLTrans::getString("none_text"));
    }
    else
    {
        for(S32 i = 0; i < transactions; i++)
        {
            std::string time;
            S32         type = 0;
            S32         amount = 0;
            std::string user;
            std::string item;

            msg->getStringFast(_PREHASH_HistoryData, _PREHASH_Time,     time, i);
            msg->getStringFast(_PREHASH_HistoryData, _PREHASH_User,     user, i );
            msg->getS32Fast(_PREHASH_HistoryData, _PREHASH_Type,        type, i);
            msg->getStringFast(_PREHASH_HistoryData, _PREHASH_Item,     item, i );
            msg->getS32Fast(_PREHASH_HistoryData, _PREHASH_Amount,      amount, i);

            if (amount != 0)
            {
                std::string verb;

                switch(type)
                {
                case TRANS_OBJECT_SALE:
                    verb = LLTrans::getString("GroupMoneyBought").c_str();
                    break;
                case TRANS_GIFT:
                    verb = LLTrans::getString("GroupMoneyPaidYou").c_str();
                    break;
                case TRANS_PAY_OBJECT:
                    verb = LLTrans::getString("GroupMoneyPaidInto").c_str();
                    break;
                case TRANS_LAND_PASS_SALE:
                    verb = LLTrans::getString("GroupMoneyBoughtPassTo").c_str();
                    break;
                case TRANS_EVENT_FEE:
                    verb = LLTrans::getString("GroupMoneyPaidFeeForEvent").c_str();
                    break;
                case TRANS_EVENT_PRIZE:
                    verb = LLTrans::getString("GroupMoneyPaidPrizeForEvent").c_str();
                    break;
                default:
                    verb = "";
                    break;
                }

                std::string line = llformat("%s %6d - %s %s %s\n", time.c_str(), amount, user.c_str(), verb.c_str(), item.c_str());
                text.append(line);
            }
        }
    }

    if ( mImplementationp->mTextEditorp)
    {
        mImplementationp->mTextEditorp->setText(text);
    }
}

//static
void LLPanelGroupLandMoney::processGroupAccountTransactionsReply(LLMessageSystem* msg,
                                                                 void** data)
{
    LLUUID agent_id;
    msg->getUUIDFast(_PREHASH_AgentData, _PREHASH_AgentID, agent_id );
    if (gAgent.getID() != agent_id)
    {
// <FS:AW opensim currency support>
        LL_WARNS() << "Got group L$ history reply for another agent!" << LL_ENDL;
// </FS:AW opensim currency support>
        return;
    }

    LLUUID request_id;
    msg->getUUIDFast(_PREHASH_MoneyData, _PREHASH_RequestID, request_id );

    LLGroupMoneyTabEventHandler* self;

    self = get_ptr_in_map(LLGroupMoneyTabEventHandler::sInstanceIDs, request_id);
    if (!self)
    {
        LL_WARNS() << "GroupAccountTransactions recieved for non-existent group panel." << LL_ENDL;
        return;
    }

    self->processReply(msg, data);
}

//***************************************************
//** LLGroupMoneyPlanningTabEventHandler Functions **
//***************************************************

LLGroupMoneyPlanningTabEventHandler::LLGroupMoneyPlanningTabEventHandler(LLTextEditor* text_editorp,
                                                                         const std::string& panelp,
                                                                         const std::string& loading_text)
    : LLGroupMoneyTabEventHandler(NULL,
                                  NULL,
                                  text_editorp,
                                  panelp,
                                  loading_text,
                                  SUMMARY_INTERVAL,
                                  SUMMARY_MAX)
{
}

LLGroupMoneyPlanningTabEventHandler::~LLGroupMoneyPlanningTabEventHandler()
{
}

void LLGroupMoneyPlanningTabEventHandler::requestData(LLMessageSystem* msg)
{
    // libcrystalfrost: no circuit (logged out, a headless test)
    if (msg && gAgent.getRegion())
    {
    msg->newMessageFast(_PREHASH_GroupAccountSummaryRequest);
    msg->nextBlockFast(_PREHASH_AgentData);
    msg->addUUIDFast(_PREHASH_AgentID, gAgent.getID() );
    msg->addUUIDFast(_PREHASH_SessionID, gAgent.getSessionID() );
    msg->addUUIDFast(_PREHASH_GroupID, mImplementationp->getGroupID() );
    msg->nextBlockFast(_PREHASH_MoneyData);
    msg->addUUIDFast(_PREHASH_RequestID, mImplementationp->mPanelID );
    msg->addS32Fast(_PREHASH_IntervalDays, mImplementationp->mIntervalLength);
    msg->addS32Fast(_PREHASH_CurrentInterval, 0); //planning has 0 interval

    gAgent.sendReliableMessage();
    }

    if ( mImplementationp->mTextEditorp )
    {
        mImplementationp->mTextEditorp->setText(mImplementationp->mLoadingText);
    }

    LLGroupMoneyTabEventHandler::requestData(msg);
}

void LLGroupMoneyPlanningTabEventHandler::processReply(LLMessageSystem* msg,
                                                            void** data)
{
    LLUUID group_id;
    msg->getUUIDFast(_PREHASH_AgentData, _PREHASH_GroupID, group_id );
    if (mImplementationp->getGroupID() != group_id)
    {
        LL_WARNS() << "Group Account Summary received not for this group!" << LL_ENDL;
        return;
    }

    std::string text;

    std::string start_date;
    std::string last_stipend_date;
    std::string next_stipend_date;
    S32 interval_days;
    S32 current_interval;
    S32 balance;
    S32 total_credits;
    S32 total_debits;
    S32 cur_object_tax;
    S32 cur_light_tax;
    S32 cur_land_tax;
    S32 cur_group_tax;
    S32 cur_parcel_dir_fee;
    S32 proj_object_tax;
    S32 proj_light_tax;
    S32 proj_land_tax;
    S32 proj_group_tax;
    S32 proj_parcel_dir_fee;
    S32 non_exempt_members;

    msg->getS32Fast(_PREHASH_MoneyData, _PREHASH_IntervalDays, interval_days );
    msg->getS32Fast(_PREHASH_MoneyData, _PREHASH_CurrentInterval, current_interval );
    msg->getS32Fast(_PREHASH_MoneyData, _PREHASH_Balance, balance );
    msg->getS32Fast(_PREHASH_MoneyData, _PREHASH_TotalCredits, total_credits );
    msg->getS32Fast(_PREHASH_MoneyData, _PREHASH_TotalDebits, total_debits );
    msg->getS32Fast(_PREHASH_MoneyData, _PREHASH_ObjectTaxCurrent, cur_object_tax );
    msg->getS32Fast(_PREHASH_MoneyData, _PREHASH_LightTaxCurrent, cur_light_tax );
    msg->getS32Fast(_PREHASH_MoneyData, _PREHASH_LandTaxCurrent, cur_land_tax );
    msg->getS32Fast(_PREHASH_MoneyData, _PREHASH_GroupTaxCurrent, cur_group_tax );
    msg->getS32Fast(_PREHASH_MoneyData, _PREHASH_ParcelDirFeeCurrent, cur_parcel_dir_fee );
    msg->getS32Fast(_PREHASH_MoneyData, _PREHASH_ObjectTaxEstimate, proj_object_tax );
    msg->getS32Fast(_PREHASH_MoneyData, _PREHASH_LightTaxEstimate, proj_light_tax );
    msg->getS32Fast(_PREHASH_MoneyData, _PREHASH_LandTaxEstimate, proj_land_tax );
    msg->getS32Fast(_PREHASH_MoneyData, _PREHASH_GroupTaxEstimate, proj_group_tax );
    msg->getS32Fast(_PREHASH_MoneyData, _PREHASH_ParcelDirFeeEstimate, proj_parcel_dir_fee );
    msg->getS32Fast(_PREHASH_MoneyData, _PREHASH_NonExemptMembers, non_exempt_members );

    msg->getStringFast(_PREHASH_MoneyData, _PREHASH_StartDate, start_date);
    msg->getStringFast(_PREHASH_MoneyData, _PREHASH_LastTaxDate, last_stipend_date);
    msg->getStringFast(_PREHASH_MoneyData, _PREHASH_TaxDate, next_stipend_date);


    if (interval_days != mImplementationp->mIntervalLength ||
        current_interval != mImplementationp->mCurrentInterval)
    {
        LL_INFOS() << "Out of date summary packet " << interval_days << " "
            << current_interval << LL_ENDL;
        return;
    }

    text.append(LLTrans::getString("SummaryForTheWeek"));

    std::string date_format_str = LLTrans::getString("GroupPlanningDate");
    std::string time_str = date_format_str;
    LLSD substitution;
    // We don't do time zone corrections of the calculated number of seconds
    // because we don't have a full time stamp, only a date.
    substitution["datetime"] = LLDateUtil::secondsSinceEpochFromString("%Y-%m-%d", start_date);
    LLStringUtil::format (time_str, substitution);

    text.append(time_str);
    text.append(".  ");

    if (current_interval == 0)
    {
        text.append(LLTrans::getString("NextStipendDay"));

        time_str = date_format_str;
        substitution["datetime"] = LLDateUtil::secondsSinceEpochFromString("%Y-%m-%d", next_stipend_date);
        LLStringUtil::format (time_str, substitution);

        text.append(time_str);
        text.append(".\n\n");
        text.append(llformat("%-23sL$%6d\n", LLTrans::getString("GroupMoneyBalance").c_str(), balance ));
        text.append(1, '\n');
    }

    // [DEV-29503] Hide the individual info since
    // non_exempt_member here is a wrong choice to calculate individual shares.

    text.append(llformat( "%s\n", LLTrans::getString("GroupColumn").c_str()));
    text.append(llformat( "%-24s %6d\n", LLTrans::getString("GroupMoneyCredits").c_str(), total_credits));
    text.append(llformat( "%-24s %6d\n", LLTrans::getString("GroupMoneyDebits").c_str(), total_debits));
    text.append(llformat( "%-24s %6d\n", LLTrans::getString("GroupMoneyTotal").c_str(), total_credits + total_debits));

    if ( mImplementationp->mTextEditorp )
    {
        mImplementationp->mTextEditorp->setText(text);
    }
}

//static
void LLPanelGroupLandMoney::processGroupAccountSummaryReply(LLMessageSystem* msg,
                                                            void** data)
{
    LLUUID agent_id;
    msg->getUUIDFast(_PREHASH_AgentData, _PREHASH_AgentID, agent_id );
    if (gAgent.getID() != agent_id)
    {
// <FS:AW opensim currency support>
        LL_WARNS() << "Got group L$ history reply for another agent!" << LL_ENDL;
// </FS:AW opensim currency support>
        return;
    }

    LLUUID request_id;
    msg->getUUIDFast(_PREHASH_MoneyData, _PREHASH_RequestID, request_id );

    LLGroupMoneyTabEventHandler* self;

    self = get_ptr_in_map(LLGroupMoneyTabEventHandler::sInstanceIDs, request_id);
    if (!self)
    {
// <FS:AW opensim currency support>
        LL_WARNS() << "GroupAccountSummary recieved for non-existent group L$ planning tab." << LL_ENDL;
// </FS:AW opensim currency support>
        return;
    }

    self->processReply(msg, data);
}

void LLPanelGroupLandMoney::setGroupID(const LLUUID& id)
{
    // libcrystalfrost: only this panel's entry (see the destructor)
    {
        auto found = LLPanelGroupLandMoney::sGroupIDs.find(mGroupID);
        if (found != LLPanelGroupLandMoney::sGroupIDs.end() && found->second == this)
        {
            LLPanelGroupLandMoney::sGroupIDs.erase(found);
        }
    }
    LLPanelGroupTab::setGroupID(id);
    LLPanelGroupLandMoney::sGroupIDs[mGroupID] = this;   // libcrystalfrost: insert() kept an older panel's entry


    bool can_view = gAgent.isInGroup(mGroupID);

    mImplementationp->mGroupOverLimitIconp =
        getChild<LLIconCtrl>("group_over_limit_icon");
    mImplementationp->mGroupOverLimitTextp =
        getChild<LLTextBox>("group_over_limit_text");

    mImplementationp->mYourContributionEditorp
        = getChild<LLLineEditor>("your_contribution_line_editor");
    if ( mImplementationp->mYourContributionEditorp )
    {
        LLLineEditor* editor = mImplementationp->mYourContributionEditorp;

        editor->setCommitCallback([this, editor]() { impl::contributionCommitCallback(editor, this); });
        editor->mKeystroke = [this, editor]() { impl::contributionKeystrokeCallback(editor, this); };
    }

    mImplementationp->mMapButtonp = getChild<LLButton>("map_button");

    mImplementationp->mGroupParcelsp =
        getChild<LLScrollListCtrl>("group_parcel_list");

    if ( mImplementationp->mGroupParcelsp )
    {
        mImplementationp->mGroupParcelsp->setCommitCallback(boost::bind(&LLPanelGroupLandMoney::onLandSelectionChanged, this));
        mImplementationp->mGroupParcelsp->setCommitOnSelectionChange(true);
    }

    mImplementationp->mCantViewParcelsText = getString("cant_view_group_land_text");
    mImplementationp->mCantViewAccountsText = getString("cant_view_group_accounting_text");

    if ( mImplementationp->mGroupOverLimitTextp )
    {
        mImplementationp->mGroupOverLimitTextp->setVisible(false);
    }

    if ( mImplementationp->mGroupOverLimitIconp )
    {
        mImplementationp->mGroupOverLimitIconp->setVisible(false);
    }

    if ( mImplementationp->mGroupParcelsp )
    {
        mImplementationp->mGroupParcelsp->setEnabled(can_view);
    }

    if ( !can_view && mImplementationp->mGroupParcelsp )
    {
        mImplementationp->mGroupParcelsp->setEnabled(false);
    }


    LLButton* earlierp, *laterp;
    LLTextEditor* textp;
    std::string panelp;

    for (const char* tab : { "group_money_planning_tab", "group_money_details_tab", "group_money_sales_tab" })
    {
        mMoneyTabEnabled[tab] = can_view;   // tabcp->enableTabButton(i, can_view );
    }

    std::string loading_text = getString("loading_txt");

    //pull out the widgets for the L$ details tab
    earlierp = getChild<LLButton>("earlier_details_button", true);
    laterp = getChild<LLButton>("later_details_button", true);
    textp = getChild<LLTextEditor>("group_money_details_text", true);
    panelp = "group_money_details_tab";

    if ( !can_view )
    {
        textp->setText(mImplementationp->mCantViewAccountsText);
    }
    else
    {
        if(mImplementationp->mMoneyDetailsTabEHp == 0)
            mImplementationp->mMoneyDetailsTabEHp = new LLGroupMoneyDetailsTabEventHandler(earlierp,laterp,textp,panelp,loading_text);
        mImplementationp->mMoneyDetailsTabEHp->setGroupID(mGroupID);
    }

    textp = getChild<LLTextEditor>("group_money_planning_text", true);


    if ( !can_view )
    {
        textp->setText(mImplementationp->mCantViewAccountsText);
    }
    else
    {
        panelp = "group_money_planning_tab";
        if(mImplementationp->mMoneyPlanningTabEHp == 0)
            mImplementationp->mMoneyPlanningTabEHp = new LLGroupMoneyPlanningTabEventHandler(textp,panelp,loading_text);
        mImplementationp->mMoneyPlanningTabEHp->setGroupID(mGroupID);
    }

    //pull out the widgets for the L$ sales tab
    textp = getChild<LLTextEditor>("group_money_sales_text", true);


    if ( !can_view )
    {
        textp->setText(mImplementationp->mCantViewAccountsText);
    }
    else
    {
        earlierp = getChild<LLButton>("earlier_sales_button", true);
        laterp = getChild<LLButton>("later_sales_button", true);
        panelp = "group_money_sales_tab";
        if(mImplementationp->mMoneySalesTabEHp == NULL)
            mImplementationp->mMoneySalesTabEHp = new LLGroupMoneySalesTabEventHandler(earlierp,laterp,textp,panelp,loading_text);
        mImplementationp->mMoneySalesTabEHp->setGroupID(mGroupID);
    }

    mImplementationp->mBeenActivated = false;

    activate();
}

LLSD LLPanelGroupLandMoney::getState() const
{
    LLSD s;
    LLSD enabled = LLSD::emptyMap();
    for (const char* tab : { "group_money_planning_tab", "group_money_details_tab", "group_money_sales_tab" })
    {
        auto it = mMoneyTabEnabled.find(tab);
        enabled[tab] = it == mMoneyTabEnabled.end() ? true : it->second;
    }
    s["money_tabs"] = enabled;
    s["needs_apply"] = mImplementationp->mNeedsApply;
    return s;
}

void LLPanelGroupLandMoney::onAction(const std::string& what, const LLSD& in)
{
    if (what == "fetch_money")
    {
        // CF-DEVIATION: the renderer shows an L$ tab (it owns which) and asks for the data: kind planning | details |
        // sales names the shown tab (update(GC_ALL) asks for that one's data again)
        const std::string tab = "group_money_" + in["kind"].asString() + "_tab";
        auto enabled = mMoneyTabEnabled.find(tab);
        if ((tab != "group_money_planning_tab" && tab != "group_money_details_tab" && tab != "group_money_sales_tab") ||
            (enabled != mMoneyTabEnabled.end() && !enabled->second))
        {
            return;
        }
        mMoneyTab = tab;
        // the tab container's commit: each handler connected its onClickTab (they all ask for their data)
        for (LLGroupMoneyTabEventHandler* eh : { mImplementationp->mMoneyDetailsTabEHp, mImplementationp->mMoneyPlanningTabEHp,
                                                 mImplementationp->mMoneySalesTabEHp })
        {
            if (eh)
            {
                eh->onClickTab();
            }
        }
        return;
    }
    if (what == "edit" || what == "commit")
    {
        LLLineEditor* editor = mImplementationp->mYourContributionEditorp;
        if (!editor)
        {
            return;
        }
        // the field's prevalidation (panel_group_land_money.xml: prevalidate_callback="non_negative_s32")
        std::string text = in["text"].asString();
        LLStringUtil::trim(text);
        for (char c : text)
        {
            if (!isdigit((unsigned char)c))
            {
                return;
            }
        }
        editor->userEdit(text);
        if (what == "edit")
        {
            if (editor->mKeystroke) editor->mKeystroke();
        }
        else
        {
            editor->commit();
        }
        return;
    }
    LLButton* button = mWidgets->find<LLButton>(what);
    if (button && !button->getEnabled())
    {
        return;
    }
    if (what == "map_button")
    {
        impl::mapCallback(mImplementationp);
    }
    else if (what == "earlier_details_button" && mImplementationp->mMoneyDetailsTabEHp)
    {
        LLGroupMoneyTabEventHandler::clickEarlierCallback(mImplementationp->mMoneyDetailsTabEHp);
    }
    else if (what == "later_details_button" && mImplementationp->mMoneyDetailsTabEHp)
    {
        LLGroupMoneyTabEventHandler::clickLaterCallback(mImplementationp->mMoneyDetailsTabEHp);
    }
    else if (what == "earlier_sales_button" && mImplementationp->mMoneySalesTabEHp)
    {
        LLGroupMoneyTabEventHandler::clickEarlierCallback(mImplementationp->mMoneySalesTabEHp);
    }
    else if (what == "later_sales_button" && mImplementationp->mMoneySalesTabEHp)
    {
        LLGroupMoneyTabEventHandler::clickLaterCallback(mImplementationp->mMoneySalesTabEHp);
    }
}

//////////////////////////////////////////////////////////////////////////
// llpanelgroupexperiences.cpp

LLPanelGroupExperiences::LLPanelGroupExperiences(WidgetSet* widgets)
:   LLPanelGroupTab(widgets, "panel_experiences.xml", ""), mExperiencesList(NULL)
{
}

LLPanelGroupExperiences::~LLPanelGroupExperiences()
{
}

bool LLPanelGroupExperiences::postBuild()
{
    mExperiencesList = getChild<LLScrollListCtrl>("experiences_list");
    if (hasString("loading_experiences"))
    {
        mExperiencesList->setCommentText(getString("loading_experiences"));
    }
    else if (hasString("no_experiences"))
    {
        mExperiencesList->setCommentText(getString("no_experiences"));
    }

    return LLPanelGroupTab::postBuild();
}

void LLPanelGroupExperiences::activate()
{
    if ((getGroupID() == LLUUID::null) || gDisconnected)
    {
        return;
    }

    // libcrystalfrost: bound to the group id (LLHandle<LLPanelGroupExperiences>)
    LLExperienceCache::instance().getGroupExperiences(getGroupID(),
        boost::bind(&LLPanelGroupExperiences::groupExperiencesResults, getGroupID(), _1));
}

void LLPanelGroupExperiences::setGroupID(const LLUUID& id)
{
    LLPanelGroupTab::setGroupID(id);

    if(id == LLUUID::null)
    {
        return;
    }

    activate();
}

void LLPanelGroupExperiences::setExperienceList(const LLSD& experiences)
{
    if (hasString("no_experiences"))
    {
        mExperiencesList->setCommentText(getString("no_experiences"));
    }
    mExperiencesList->deleteAllItems();
    if (hasString("no_experiences"))
    {
        mExperiencesList->setCommentText(getString("no_experiences"));  // libcrystalfrost: deleteAllItems clears it
    }

    LLSD::array_const_iterator it = experiences.beginArray();
    for ( /**/ ; it != experiences.endArray(); ++it)
    {
        LLUUID public_key = it->asUUID();
        // LLExperienceItem::init(): the item's text is the experience's SLURL, which shows its name
        // (LLUrlEntryExperienceProfile: LLExperienceCache's name, asked for here)
        LLSD row;
        row["id"] = public_key;
        row["columns"][0]["column"] = "experience_name";
        row["columns"][0]["value"] = LLSLURL("experience", public_key, "profile").getSLURLString();
        WRow* item = mExperiencesList->addElement(row);
        const LLSD& details = LLExperienceCache::instance().get(public_key);
        if (details.has(LLExperienceCache::NAME))
        {
            item->setColumn("name", details[LLExperienceCache::NAME]);
        }
        else
        {
            const LLUUID group_id = mGroupID;
            LLExperienceCache::instance().get(public_key, [group_id, public_key](const LLSD& experience)
            {
                LLPanelGroup* panel = findGroupPanel(group_id);
                if (panel && panel->mPanelExperiences)
                {
                    WList* list = panel->mOwnWidgets.find<WList>("experiences_list");
                    S32 index = list ? list->getItemIndex(LLSD(public_key)) : -1;
                    if (index >= 0)
                    {
                        list->getAllData()[index]->setColumn("name", experience[LLExperienceCache::NAME]);
                    }
                }
            });
        }
    }
}

/*static*/
void LLPanelGroupExperiences::groupExperiencesResults(LLUUID group_id, const LLSD &experiences)
{
    LLPanelGroup* panel_group = findGroupPanel(group_id);
    if (!panel_group)
    {
        return;
    }

    LLPanelGroupExperiences* panel = panel_group->mPanelExperiences.get();
    if (panel)
    {
        panel->setExperienceList(experiences);
    }

}

//////////////////////////////////////////////////////////////////////////
// llpanelgroupcreate.cpp

LLPanelGroupCreate::LLPanelGroupCreate()
:    GPanel(&mOwnWidgets, "panel_group_creation_sidetray.xml", "")
{
}

LLPanelGroupCreate::~LLPanelGroupCreate()
{
}

bool LLPanelGroupCreate::postBuild()
{
    // CF-CUT(UI): the "back" button (the side panel container's)

    mComboMature = getChild<LLComboBox>("group_mature_check", true);
    // libcrystalfrost: the XUI's items (panel_group_creation_sidetray.xml)
    mComboMature->removeall();
    for (const auto& item : xuiItems("panel_group_creation_sidetray.xml", "group_mature_check"))
    {
        mComboMature->add(item.first, LLSD(item.second));
    }
    mComboMature->setCurrentByIndex(0);
    mCtrlOpenEnrollment = getChild<LLCheckBoxCtrl>("open_enrollement", true);
    mCtrlEnrollmentFee = getChild<LLCheckBoxCtrl>("check_enrollment_fee", true);
    mEditCharter = getChild<LLTextEditor>("charter", true);
    mSpinEnrollmentFee = getChild<LLSpinCtrl>("spin_enrollment_fee", true);
    mSpinEnrollmentFee->setLimits(0.f, 99999.f);
    mMembershipList = getChild<LLScrollListCtrl>("membership_list", true);
    mMembershipList->setColumnOrder({ "clmn_name", "clmn_price" });

    mCreateButton = getChild<LLButton>("btn_create", true);
    mCreateButton->setTemplate(xuiLabel("panel_group_creation_sidetray.xml", "btn_create"));

    mGroupNameEditor = getChild<LLLineEditor>("group_name_editor", true);
    // libcrystalfrost: setPrevalidate(LLTextValidate::validateASCIINoLeadingSpace): onAction applies it

    mInsignia = getChild<LLTextureCtrl>("insignia", true);
    mInsignia->setAllowLocalTexture(false);
    mInsignia->setBakeTextureEnabled(false);
    mInsignia->setCanApplyImmediately(false);

    return true;
}

void LLPanelGroupCreate::onOpen(const LLSD& key)
{
    mInsignia->setImageAssetID(LLUUID::null);
    mInsignia->setImageAssetName(mInsignia->getDefaultImageName());
    mGroupNameEditor->clear();
    mEditCharter->clear();
    mSpinEnrollmentFee->set(0.f);
    mCtrlEnrollmentFee->set(false);
    mCtrlOpenEnrollment->set(false);
    mMembershipList->clearRows();

    // populate list
    addMembershipRow("Base");
    addMembershipRow("Premium");
    addMembershipRow("Premium_Plus");
    addMembershipRow("Internal");// Present only if you are already in one, needed for testing

    S32 cost = LLAgentBenefitsMgr::current().getCreateGroupCost();
    mCreateButton->setLabelArg("[COST]", llformat("%d", cost));
}

//static
void LLPanelGroupCreate::refreshCreatedGroup(const LLUUID& group_id)
{
    // <FS:Ansariel> Standalone group floaters
    // libcrystalfrost: always the standalone floaters (the side panel container is CF-CUT(UI))
    {
        FSFloaterGroup::closeGroupFloater(LLUUID::null);
        FSFloaterGroup::openGroupFloater(group_id);
    }
    // </FS:Ansariel>
    LLStatusBar::sendMoneyBalanceRequest();

}

void LLPanelGroupCreate::addMembershipRow(const std::string &name)
{
    if (LLAgentBenefitsMgr::has(name))
    {
        bool is_current = LLAgentBenefitsMgr::isCurrent(name);

        LLSD row;
        row["id"] = name;   // libcrystalfrost: the renderer tells rows apart by id
        row["columns"][0]["column"] = "clmn_name";
        std::string mem_str = name + "Membership";
        if (is_current)
        {
            row["columns"][0]["value"] = LLTrans::getString(mem_str) + " " + getString("current_membership");
        }
        else
        {
            row["columns"][0]["value"] = LLTrans::getString(mem_str);
        }
        row["columns"][1]["column"] = "clmn_price";
        row["columns"][1]["value"] = llformat("L$ %d",LLAgentBenefitsMgr::get(name).getCreateGroupCost());
        WRow* item = mMembershipList->addElement(row);
        if (is_current)
        {
            // cell_params.color = LLUIColorTable::instance().getColor("DrYellow");
            item->mColor = cf::chat::colorString(LLUIColorTable::instance().getColor("DrYellow"));
        }
    }
}

void LLPanelGroupCreate::onBackBtnClick()
{
    // <FS:Ansariel> Standalone group floaters
    FSFloaterGroup::closeGroupFloater(LLUUID::null);
    // </FS:Ansariel>
}

bool LLPanelGroupCreate::confirmMatureApply(const LLSD& notification, const LLSD& response)
{
    S32 option = LLNotificationsUtil::getSelectedOption(notification, response);
    // 0 == Yes
    // 1 == No
    // 2 == Cancel
    switch (option)
    {
    case 0:
        mComboMature->setCurrentByIndex(MATURE_CONTENT);
        createGroup();
        break;
    case 1:
        mComboMature->setCurrentByIndex(NON_MATURE_CONTENT);
        createGroup();
        break;
    default:
        break;
    }

    return true;
}

void LLPanelGroupCreate::onBtnCreate()
{
    LL_INFOS() << "Validating group creation" << LL_ENDL;

    // Validate the group name length.
    std::string gr_name = mGroupNameEditor->getText();
    LLStringUtil::trim(gr_name);
    S32 group_name_len = static_cast<S32>(gr_name.size());
    if (group_name_len < DB_GROUP_NAME_MIN_LEN
        || group_name_len > DB_GROUP_NAME_STR_LEN)
    {
        LLSD args;
        args["MIN_LEN"] = DB_GROUP_NAME_MIN_LEN;
        args["MAX_LEN"] = DB_GROUP_NAME_STR_LEN;
        LLNotificationsUtil::add("GroupNameLengthWarning", args);
    }
    else
    // Check to make sure mature has been set
    if (mComboMature &&
        mComboMature->getCurrentIndex() == DECLINE_TO_STATE)
    {
        // libcrystalfrost: bound to the creation floater (it may close meanwhile)
        LLNotificationsUtil::add("SetGroupMature", LLSD(), LLSD(),
                                 [](const LLSD& notification, const LLSD& response)
                                 {
                                     FSFloaterGroup* floater = findGroupFloater(LLUUID::null);
                                     return floater && floater->isCreate() && floater->getCreatePanel()
                                         ? floater->getCreatePanel()->confirmMatureApply(notification, response) : false;
                                 });
    }
    else
    {
        createGroup();
    }
}

void LLPanelGroupCreate::createGroup()
{
    LL_INFOS() << "Creating group" << LL_ENDL;

    U32 enrollment_fee = (mCtrlEnrollmentFee->get() ?
        (U32)mSpinEnrollmentFee->get() : 0);
    LLUUID insignia_id = mInsignia->getImageItemID().isNull() ? LLUUID::null : mInsignia->getImageAssetID();

    std::string gr_name = mGroupNameEditor->getText();
    LLStringUtil::trim(gr_name);
    LLGroupMgr::getInstance()->sendCreateGroupRequest(gr_name,
        mEditCharter->getText(),
        true,
        insignia_id,
        enrollment_fee,
        mCtrlOpenEnrollment->get(),
        false,
        mComboMature->getCurrentIndex() == MATURE_CONTENT);
}

void LLPanelGroupCreate::onAction(const LLSD& in)
{
    const std::string action = in["action"].asString();
    const std::string name = in["name"].asString();
    if (action == "button")
    {
        if (name == "btn_create")       onBtnCreate();
        else if (name == "back")        onBackBtnClick();
        return;
    }
    if (action != "edit" && action != "commit")
    {
        return;
    }
    WCtrl* ctrl = mOwnWidgets.findCtrl(name);
    if (!ctrl || !ctrl->getEnabled())
    {
        return;
    }
    if (WEditor* editor = dynamic_cast<WEditor*>(ctrl))
    {
        std::string text = in["text"].asString();
        if (editor == mGroupNameEditor)
        {
            // LLTextValidate::validateASCIINoLeadingSpace: printable ASCII, no leading space (the line editor refuses
            // the keystroke); DB_GROUP_NAME_STR_LEN max (the XUI's max_length_bytes)
            bool valid = text.empty() || text[0] != ' ';
            for (char c : text)
            {
                valid = valid && (U8)c >= 32 && (U8)c < 127;
            }
            if (!valid || (S32)text.size() > DB_GROUP_NAME_STR_LEN)
            {
                editor->setText(editor->getText());  // the renderer's text goes back to the accepted one
                return;
            }
        }
        editor->userEdit(text);
    }
    else if (WCheck* check = dynamic_cast<WCheck*>(ctrl))
    {
        check->set(in["value"].asBoolean());
        check->markDirty();
        // the XUI: the fee spinner is enabled with its check box (panel_group_creation_sidetray.xml
        // enabled_control-less: llpanelgroupcreate.cpp leaves it to the user); Firestorm leaves it enabled
    }
    else if (WSpin* spin = dynamic_cast<WSpin*>(ctrl))
    {
        spin->set(llclamp((F32)in["value"].asReal(), spin->mMin, spin->mMax));
        spin->markDirty();
    }
    else if (WCombo* combo = dynamic_cast<WCombo*>(ctrl))
    {
        combo->setCurrentByIndex(in["index"].asInteger());
        combo->markDirty();
    }
    ctrl->commit();
}

//////////////////////////////////////////////////////////////////////////
// fsfloatergroup.cpp

FSFloaterGroup::FSFloaterGroup(const LLSD& seed)
    : mGroupPanel(nullptr),
    mGroupCreatePanel(nullptr),
    mIsCreateGroup(false),
    mKey(seed)
{
}

FSFloaterGroup::~FSFloaterGroup()
{
}

bool FSFloaterGroup::postBuild()
{
    // libcrystalfrost: the XUI's panels (floater_fs_group.xml), built here
    mGroupPanelOwned.reset(new LLPanelGroup(this));
    mGroupPanelOwned->postBuild();
    mGroupCreatePanelOwned.reset(new LLPanelGroupCreate());
    mGroupCreatePanelOwned->postBuild();
    mGroupPanel = mGroupPanelOwned.get();
    mGroupCreatePanel = mGroupCreatePanelOwned.get();
    if (!mGroupPanel || !mGroupCreatePanel)
    {
        return false;
    }

    return true;
}

void FSFloaterGroup::onOpen(const LLSD& key)
{
    // openFloater() sets the key again - we only want the group id as key, so set it again!
    mKey = LLSD().with("group_id", key.get("group_id").asUUID());
    mIsCreateGroup = (key.has("action") && key.get("action").asString() == "create");

    if (mIsCreateGroup)
    {
        mGroupCreatePanel->onOpen(key);
        setTitle(xuiString("floater_fs_group.xml", "title_create_group"));
    }
    else
    {
        mGroupPanel->onOpen(key);
        mGroupPanel->getChild<LLUICtrl>("header_container")->setVisible(false);
    }
}

void FSFloaterGroup::setGroup(const LLUUID& group_id)
{
    mGroupPanel->setGroupID(group_id);
}

void FSFloaterGroup::setGroupName(const std::string& group_name)
{
    if (mIsCreateGroup)
    {
        setTitle(xuiString("floater_fs_group.xml", "title_create_group"));
    }
    else
    {
        if (group_name.empty())
        {
            setTitle(xuiString("floater_fs_group.xml", "title_loading"));
        }
        else
        {
            LLStringUtil::format_map_t args;
            args["[NAME]"] = group_name.c_str();
            setTitle(xuiString("floater_fs_group.xml", "title", "", args));
        }
    }
}

// static
FSFloaterGroup* FSFloaterGroup::openGroupFloater(const LLUUID& group_id)
{
    return FSFloaterGroup::openGroupFloater(LLSD().with("group_id", group_id));
}

// static
FSFloaterGroup* FSFloaterGroup::openGroupFloater(const LLSD& params)
{
    if (!params.has("group_id"))
    {
        return NULL;
    }

    FSFloaterGroup* floater = getInstance(params.get("group_id").asUUID());
    if (floater->getVisible())
    {
        // If floater is already open, simply call onOpen.
        // This will pass-through the parameters to the group panel.
        floater->onOpen(params);
    }
    else
    {
        floater->openFloater(params);
    }

    return floater;
}

// static
void FSFloaterGroup::closeGroupFloater(const LLUUID& group_id)
{
    // LLFloaterReg::hideInstance("fs_group", LLSD().with("group_id", group_id));
    if (FSFloaterGroup* floater = findInstance(group_id))
    {
        floater->closeFloater();
    }
}

// static
bool FSFloaterGroup::isFloaterVisible(const LLUUID& group_id)
{
    FSFloaterGroup* inst = findInstance(group_id);
    if (inst)
    {
        return inst->getVisible();
    }

    return false;
}

// static
FSFloaterGroup* FSFloaterGroup::getInstance(const LLUUID& group_id)
{
    // LLFloaterReg::getTypedInstance<FSFloaterGroup>("fs_group", LLSD().with("group_id", group_id)): created and
    // built when there is none
    FSFloaterGroup* floater = findInstance(group_id);
    if (!floater)
    {
        sFloaters.erase(group_id);  // a closed one waiting for its deletion
        std::unique_ptr<FSFloaterGroup> created(new FSFloaterGroup(LLSD().with("group_id", group_id)));
        floater = created.get();
        sFloaters[group_id] = std::move(created);
        floater->postBuild();
    }
    return floater;
}

// static
FSFloaterGroup* FSFloaterGroup::findInstance(const LLUUID& group_id)
{
    return findGroupFloater(group_id);
}

// libcrystalfrost: LLFloater::openFloater: shown, then onOpen; the renderer is asked to show its window
void FSFloaterGroup::openFloater(const LLSD& key)
{
    mShown = true;
    mOpenPending = true;
    onOpen(key);
}

// libcrystalfrost: LLFloater::closeFloater: the renderer's window goes away; the floater is deleted at the next flush
// (an "fs_group" floater is not single-instance: llui destroys it on close)
void FSFloaterGroup::closeFloater()
{
    if (mClosed)
    {
        return;
    }
    mClosed = true;
    mShown = false;
    LLSD message;
    message["kind"] = "close";
    if (mIsCreateGroup)
    {
        cf::uimodel::publish(CREATE_CHANNEL, message);
    }
    else
    {
        message["id"] = getGroupID();
        cf::uimodel::publish(CHANNEL, message);
    }
}

void FSFloaterGroup::draw()
{
    if (mShown && !mIsCreateGroup && mGroupPanel)
    {
        mGroupPanel->draw();
    }
}

void FSFloaterGroup::publish()
{
    if (mClosed || !mShown)
    {
        return;
    }
    const std::string& channel = mIsCreateGroup ? CREATE_CHANNEL : CHANNEL;
    LLSD key = LLSD::emptyMap();
    if (!mIsCreateGroup)
    {
        key["id"] = getGroupID();
    }
    bool force = false;
    if (mOpenPending)
    {
        LLSD message = key;
        message["kind"] = "open";
        cf::uimodel::publish(channel, message);
        mOpenPending = false;
        force = true;
    }
    // CF-DEVIATION: LLPanelGroup::onOpen's "show_notices" (LLGroupActions::show(id, true)): the renderer is told the
    // notices were asked for; it picks its tab itself
    if (!mIsCreateGroup && mGroupPanel->takeNoticesRequested())
    {
        LLSD message = key;
        message["kind"] = "notices_requested";
        cf::uimodel::publish(channel, message);
    }
    LLSD extra;
    extra["title"] = mTitle;
    if (mIsCreateGroup)
    {
        mPublisher.publish(channel, key, mGroupCreatePanel->mOwnWidgets, extra, force);
    }
    else
    {
        LLSD state = mGroupPanel->getState();
        for (LLSD::map_const_iterator it = state.beginMap(); it != state.endMap(); ++it)
        {
            extra[it->first] = it->second;
        }
        mPublisher.publish(channel, key, mGroupPanel->mOwnWidgets, extra, force);
    }
}

void FSFloaterGroup::onAction(const LLSD& in)
{
    const std::string action = in["action"].asString();
    if (action == "close")
    {
        // the window's close button (LLFloater::onClickClose)
        closeFloater();
        return;
    }
    if (mIsCreateGroup)
    {
        mGroupCreatePanel->onAction(in);
    }
    else
    {
        mGroupPanel->onAction(in);
    }
}

// ---- the channels -----------------------------------------------------------------------------------------------

namespace
{
    void flush()
    {
        for (auto it = sFloaters.begin(); it != sFloaters.end(); )
        {
            FSFloaterGroup* floater = it->second.get();
            if (floater->isDead())
            {
                it = sFloaters.erase(it);   // closed during the frame: destroyed now
                continue;
            }
            floater->draw();
            floater->publish();
            ++it;
        }
        flushWindows();
    }

    void onGroupAction(const LLSD& in)
    {
        const std::string action = in["action"].asString();
        if (action == "refresh")
        {
            for (auto& entry : sFloaters)
            {
                if (!entry.second->isDead() && entry.second->getVisible() && !entry.second->isCreate())
                {
                    entry.second->forceRepublish();
                }
            }
            return;
        }
        if (FSFloaterGroup* floater = findGroupFloater(in["id"].asUUID()))
        {
            if (!floater->isCreate())
            {
                floater->onAction(in);
            }
        }
    }

    void onCreateAction(const LLSD& in)
    {
        FSFloaterGroup* floater = findGroupFloater(LLUUID::null);
        if (in["action"].asString() == "refresh")
        {
            if (floater && floater->getVisible())
            {
                floater->forceRepublish();
            }
            return;
        }
        if (floater && floater->isCreate())
        {
            floater->onAction(in);
        }
    }
}

// ---- the API (port/cf_group_model.h) ----------------------------------------------------------------------------

void openGroupFloater(const LLSD& params)
{
    FSFloaterGroup::openGroupFloater(params);
}

void closeGroupFloater(const LLUUID& group_id)
{
    FSFloaterGroup::closeGroupFloater(group_id);
}

bool isGroupFloaterVisible(const LLUUID& group_id)
{
    return FSFloaterGroup::isFloaterVisible(group_id);
}

void focusGroupFloater(const LLUUID& group_id)
{
    // LLFloater::setMinimized(false) / setFocus(true): the renderer shows the window in front ("open" again)
    if (FSFloaterGroup* floater = FSFloaterGroup::findInstance(group_id))
    {
        floater->forceRepublish();
    }
}

void showNotice(const std::string& subject, const std::string& message, const LLUUID& group_id, bool has_inventory,
                const std::string& inventory_name, LLOfferInfo* inventory_offer)
{
    LLPanelGroup::showNotice(subject, message, group_id, has_inventory, inventory_name, inventory_offer);
}

void refreshCreatedGroup(const LLUUID& group_id)
{
    LLPanelGroupCreate::refreshCreatedGroup(group_id);
}

void processGroupNoticesListReply(LLMessageSystem* msg, void** data)
{
    LLPanelGroupNotices::processGroupNoticesListReply(msg, data);
}

void processPlacesReply(LLMessageSystem* msg, void** data)
{
    LLPanelGroupLandMoney::processPlacesReply(msg, data);
}

void processGroupAccountSummaryReply(LLMessageSystem* msg, void** data)
{
    LLPanelGroupLandMoney::processGroupAccountSummaryReply(msg, data);
}

void processGroupAccountDetailsReply(LLMessageSystem* msg, void** data)
{
    LLPanelGroupLandMoney::processGroupAccountDetailsReply(msg, data);
}

void processGroupAccountTransactionsReply(LLMessageSystem* msg, void** data)
{
    LLPanelGroupLandMoney::processGroupAccountTransactionsReply(msg, data);
}

bool isRendererWindow(const std::string& floater_name)
{
    return floater_name == "fs_group" || floater_name == "fs_group_titles" || floater_name == "group_picker";
}

void showWindow(const std::string& floater_name, const LLSD& key, bool toggle)
{
    if (floater_name == "fs_group")
    {
        if (toggle && isGroupFloaterVisible(key["group_id"].asUUID()))
        {
            closeGroupFloater(key["group_id"].asUUID());
        }
        else
        {
            openGroupFloater(key);
        }
    }
    else if (floater_name == "fs_group_titles")
    {
        showTitles(toggle);
    }
    // "group_picker" opens only through LLAvatarActions::inviteToGroup / showGroupPicker (it needs a callback)
}

void hideWindow(const std::string& floater_name, const LLSD& key)
{
    if (floater_name == "fs_group")
    {
        closeGroupFloater(key["group_id"].asUUID());
    }
    else if (floater_name == "fs_group_titles")
    {
        hideTitles();
    }
}

bool windowVisible(const std::string& floater_name, const LLSD& key)
{
    if (floater_name == "fs_group")
    {
        return isGroupFloaterVisible(key["group_id"].asUUID());
    }
    if (floater_name == "fs_group_titles")
    {
        return titlesVisible();
    }
    return false;
}

void init()
{
    static bool sDone = false;
    if (sDone)
    {
        return;
    }
    sDone = true;
    uimodel::registerHandler(CHANNEL, &onGroupAction);
    uimodel::registerHandler(CREATE_CHANNEL, &onCreateAction);
    uimodel::registerHandler(INVITE_CHANNEL, &inviteAction);
    uimodel::registerHandler(BAN_CHANNEL, &banAction);
    uimodel::registerHandler(TITLES_CHANNEL, &titlesAction);
    uimodel::registerHandler(PICKER_CHANNEL, &pickerAction);
    uimodel::registerFlush(&flush);
}

void logout()
{
    // Firestorm's floaters end with its process; the library outlives the session, so every group window closes at
    // logout
    sFloaters.clear();
    windowsLogout();
    LLSD message;
    message["kind"] = "reset";
    uimodel::publish(CHANNEL, message);
    uimodel::publish(CREATE_CHANNEL, message);
    uimodel::publish(INVITE_CHANNEL, message);
    uimodel::publish(BAN_CHANNEL, message);
    uimodel::publish(TITLES_CHANNEL, message);
    uimodel::publish(PICKER_CHANNEL, message);
}

// ---- the test harness -------------------------------------------------------------------------------------------

void test(const LLSD& in)
{
    // {"op":"group_test","what":"open","id":<uuid>}: LLGroupActions::show(id)
    // {"op":"group_test","what":"create"}: LLGroupActions::createGroup()
    // {"op":"group_test","what":"data","id":<uuid>, "name", "charter", "founder", "fee", "open", "mature", "members":
    //     [{id, title, owner, online}], "roles": [{id, name, title, powers}], "titles": [{title, role, selected}]}: the
    //     group manager's data as the server's replies leave it (a headless run has no region: this stands in for
    //     GroupProfileReply / the members capability / GroupRoleDataReply / GroupTitlesReply), then the observers
    // {"op":"group_test","what":"slurl","url":...}: a clicked SLURL (LLURLDispatcher::dispatchFromTextEditor)
    // other "what"s: the invite, ban, titles and picker windows (testWindows)
    const std::string what = in["what"].asString();
    const LLUUID id = in["id"].asUUID();
    if (what == "open")
    {
        LLGroupActions::show(id, in["notices"].asBoolean());
    }
    else if (what == "create")
    {
        LLGroupActions::createGroup();
    }
    else if (what == "close")
    {
        closeGroupFloater(id);
    }
    else if (what == "data")
    {
        if (in["member"].asBoolean() && !gAgent.isInGroup(id))
        {
            // the agent's membership, as AgentGroupDataUpdate leaves it
            LLGroupData group;
            group.mID = id;
            group.mName = in["name"].asString();
            group.mPowers = (U64)in["powers"].asReal();
            group.mAcceptNotices = true;
            group.mListInProfile = true;
            group.mContribution = 0;
            gAgent.mGroups.push_back(group);
        }
        LLGroupMgrGroupData* gdatap = LLGroupMgr::getInstance()->createGroupData(id);   // as the replies create it
        gdatap->mName = in["name"].asString();
        gdatap->mCharter = in["charter"].asString();
        gdatap->mFounderID = in["founder"].asUUID();
        gdatap->mMembershipFee = in["fee"].asInteger();
        gdatap->mOpenEnrollment = in["open"].asBoolean();
        gdatap->mMaturePublish = in["mature"].asBoolean();
        gdatap->mShowInList = true;
        gdatap->mMemberCount = (S32)in["members"].size();
        for (const LLSD& member : llsd::inArray(in["members"]))
        {
            const LLUUID member_id = member["id"].asUUID();
            if (member.has("name"))
            {
                // the name cache's answer for the member (the members list waits for names)
                LLAvatarName av_name;
                LLSD name_sd;
                name_sd["username"] = member["name"].asString();
                name_sd["display_name"] = member["name"].asString();
                name_sd["legacy_first_name"] = member["name"].asString();
                name_sd["legacy_last_name"] = "Resident";
                name_sd["is_display_name_default"] = true;
                av_name.fromLLSD(name_sd);
                LLAvatarNameCache::getInstance()->idle();   // the cache runs from its first idle() (a session's frames)
                LLAvatarNameCache::getInstance()->insert(member_id, av_name);
            }
            if (gdatap->mMembers.find(member_id) == gdatap->mMembers.end())
            {
                gdatap->mMembers[member_id] = new LLGroupMemberData(member_id, 0, 0, member["title"].asString(),
                                                                    member["online"].asString(), member["owner"].asBoolean());
            }
        }
        gdatap->mMemberDataComplete = true;
        gdatap->mGroupPropertiesDataComplete = true;
        gdatap->mMemberVersion.generate();
        for (const LLSD& role : llsd::inArray(in["roles"]))
        {
            const LLUUID role_id = role["id"].asUUID();
            if (gdatap->mRoles.find(role_id) == gdatap->mRoles.end())
            {
                gdatap->mRoles[role_id] = new LLGroupRoleData(role_id, role["name"].asString(), role["title"].asString(),
                                                              role["description"].asString(), (U64)role["powers"].asReal(),
                                                              (S32)role["members"].size());
                for (const LLSD& member : llsd::inArray(role["members"]))
                {
                    gdatap->mRoles[role_id]->addMember(member.asUUID());
                    auto mi = gdatap->mMembers.find(member.asUUID());
                    if (mi != gdatap->mMembers.end())
                    {
                        mi->second->addRole(role_id, gdatap->mRoles[role_id]);
                    }
                }
                if (role["owner"].asBoolean())
                {
                    gdatap->mOwnerRole = role_id;
                }
            }
        }
        gdatap->mRoleCount = (S32)gdatap->mRoles.size();
        if (in.has("roles"))
        {
            gdatap->mRoleDataComplete = true;
            gdatap->mRoleMemberDataComplete = true;
            gdatap->recalcAllAgentPowers();
        }
        gdatap->mTitles.clear();
        for (const LLSD& title : llsd::inArray(in["titles"]))
        {
            LLGroupTitle t;
            t.mTitle = title["title"].asString();
            t.mRoleID = title["role"].asUUID();
            t.mSelected = title["selected"].asBoolean();
            gdatap->mTitles.push_back(t);
        }
        // as each reply does: the group changed, then the observers
        const auto notify = [gdatap](LLGroupChange gc)
        {
            gdatap->mChanged = true;
            LLGroupMgr::getInstance()->notifyObservers(gc);
        };
        notify(GC_PROPERTIES);
        notify(GC_MEMBER_DATA);
        if (in.has("roles"))
        {
            notify(GC_ROLE_DATA);
            notify(GC_ROLE_MEMBER_DATA);
        }
        notify(GC_TITLES);
    }
    else if (what == "slurl")
    {
        LLURLDispatcher::dispatchFromTextEditor(in["url"].asString(), true);
    }
    else
    {
        testWindows(in);
    }
}

} // namespace group
} // namespace cf
