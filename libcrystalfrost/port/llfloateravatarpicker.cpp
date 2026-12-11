/**
 * @file llfloateravatarpicker.cpp
 *
 * libcrystalfrost: Firestorm's avatar picker as the model of the renderer's picker window (see llfloateravatarpicker.h;
 * protocol in port/cf_search_model.h, channel "avatar_picker"). Marked edits are `// libcrystalfrost:`; drawing is
 * CF-CUT(UI).
 *
 * $LicenseInfo:firstyear=2003&license=viewerlgpl$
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

#include "llfloateravatarpicker.h"

// Viewer includes
#include "llagent.h"
#include "llcallingcard.h"
// CF-CUT(UI): llfocusmgr.h, llfloaterreg.h, llimview.h, lltooldraganddrop.h (drag and drop), lltransientfloatermgr.h
#include "lltrans.h"
#include "llviewercontrol.h"
#include "llviewerregion.h"     // getCapability()
#include "llworld.h"
// [RLVa:KB] - Checked: 2010-06-04 (RLVa-1.2.2a)
#include "rlvactions.h"
#include "rlvhandler.h"
// [/RLVa:KB]

// Linden libraries
#include "llavatarnamecache.h"  // IDEVO
#include "llcachename.h"
#include "message.h"
#include "llcorehttputil.h"
#include "llsdutil.h"

#include "lggcontactsets.h" // <FS:PP> FIRE-34809 Contact Sets support in avatar picker
#include "llappcorehttp.h"          // libcrystalfrost: cf::http::newHeaders (the User-Agent)
#include "../../client/cf_coro.h"   // libcrystalfrost: cf::launchCoro (the library's coroutines)

#include "cf_ui_model.h"

#include <memory>

// libcrystalfrost: the widget models' types carry Firestorm's names inside the class (llfloateravatarpicker.h)

static const U32 AVATAR_PICKER_SEARCH_TIMEOUT = 180U;
static const char* PICKER_XML = "floater_avatar_picker.xml";

//put it back as a member once the legacy path is out?
static std::map<LLUUID, LLAvatarName> sAvatarNameMap;

// <FS:Ansariel> FIRE-15194: Avatar picker doesn't work anymore when using legacy simulator messages
LLFloaterAvatarPicker::query_id_name_map_t LLFloaterAvatarPicker::sQueryNameMap;

namespace cf
{
namespace search
{
    const std::string PICKER_CHANNEL = "avatar_picker";

    namespace
    {
        // libcrystalfrost: LLFloaterReg's "avatar_picker" instances, by key (the caller's name)
        std::map<std::string, std::unique_ptr<LLFloaterAvatarPicker>> sPickers;
        S32 sNextRequest = 0;
    }

    LLFloaterAvatarPicker* findPicker(const std::string& key)
    {
        auto found = sPickers.find(key);
        return (found != sPickers.end() && !found->second->isDead()) ? found->second.get() : nullptr;
    }
}
}

LLFloaterAvatarPicker* LLFloaterAvatarPicker::show(select_callback_t callback,
                                                   bool allow_multiple,
                                                   bool closeOnSelect,
                                                   bool skip_agent,
                                                   const std::string& name,
                                                   LLView * frustumOrigin)
{
    // *TODO: Use a key to allow this not to be an effective singleton
    // libcrystalfrost: LLFloaterReg::showTypedInstance<LLFloaterAvatarPicker>("avatar_picker", LLSD(name)): the model
    // of that key (built and postBuild()'d when there is none), shown
    LLFloaterAvatarPicker* floater = cf::search::findPicker(name);
    if (!floater)
    {
        std::unique_ptr<LLFloaterAvatarPicker>& slot = cf::search::sPickers[name];
        slot.reset(new LLFloaterAvatarPicker(LLSD(name)));
        floater = slot.get();
        floater->postBuild();
    }
    if (!floater)
    {
        LL_WARNS() << "Cannot instantiate avatar picker" << LL_ENDL;
        return NULL;
    }
    floater->openFloater();

    floater->mSelectionCallback = callback;
    floater->setAllowMultiple(allow_multiple);
    floater->mNearMeListComplete = false;
    floater->mCloseOnSelect = closeOnSelect;
    floater->mExcludeAgentFromSearchResults = skip_agent;

    if (!closeOnSelect)
    {
        // Use Select/Close
        std::string select_string = floater->getString("Select");
        std::string close_string = floater->getString("Close");
        floater->getChild<LLButton>("ok_btn")->setLabel(select_string);
        floater->getChild<LLButton>("cancel_btn")->setLabel(close_string);
    }

    // CF-CUT(UI): frustumOrigin (the context cone)

    return floater;
}

// Default constructor
LLFloaterAvatarPicker::LLFloaterAvatarPicker(const LLSD& key)
  : ModelWindow(cf::search::PICKER_CHANNEL, LLSD().with("request", ++cf::search::sNextRequest)),
    mNumResultsReturned(0),
    mNearMeListComplete(false),
    mCloseOnSelect(false),
    mExcludeAgentFromSearchResults(false),
    mAllowMultipleSelection(false), // <FS:PP> FIRE-34809 Contact Sets support in avatar picker
    mFindUUIDAvatarNameCacheConnection(), // <FS:Ansariel> Search by UUID
    mRequest(cf::search::sNextRequest),
    mFloaterKey(key)
{
    // libcrystalfrost: mCommitCallbackRegistrar.add("Refresh.FriendList", ...): the XUI's RefreshFriends button (postBuild)
    setTitle(cf::group::xuiTitle(PICKER_XML));
}

std::string LLFloaterAvatarPicker::getString(const std::string& name, const LLStringUtil::format_map_t& args) const
{
    return cf::group::xuiString(PICKER_XML, name, "", args);
}

bool LLFloaterAvatarPicker::postBuild()
{
    // libcrystalfrost: the XUI's widgets with their types, texts, labels and columns (the model widgets are created on
    // first use with the type asked), the tabs in the XUI's order
    for (const char* name : { "InstructSearchResidentName", "InstructSelectFriend", "InstructSelectResident", "meters",
                              "SearchByUUIDLabel", "SelectContactSetLabel" })
    {
        getChild<cf::search::WText>(name)->setText(cf::group::xuiLabel(PICKER_XML, name));
    }
    for (const char* name : { "Find", "Refresh", "RefreshFriends", "FindUUID", "ok_btn", "cancel_btn" })
    {
        getChild<LLButton>(name)->setLabel(cf::group::xuiLabel(PICKER_XML, name));
    }
    getChild<LLLineEditor>("Edit");
    getChild<LLLineEditor>("EditUUID");
    getChild<FSScrollListCtrl>("SearchResults")->setColumnOrder({ "name", "username" });
    getChild<FSScrollListCtrl>("Friends")->setColumnOrder({ "name", "username" });
    getChild<FSScrollListCtrl>("NearMe")->setColumnOrder({ "name", "username" });
    getChild<FSScrollListCtrl>("SearchResultsUUID")->setColumnOrder({ "nameUUID", "usernameUUID" });
    getChild<LLComboBox>("ContactSetSelector");
    cf::search::WSpin* range = getChild<cf::search::WSpin>("near_me_range");
    range->setLimits(5.f, 130.f);
    bindControl("near_me_range", "NearMeRange");
    mTabNames = { "SearchPanel", "FriendsPanel", "NearMePanel", "SearchPanelUUID", "ContactSetsPanel" };
    for (const std::string& tab : mTabNames)
    {
        mTabEnabled[tab] = true;
    }
    mCurrentTab = mTabNames.front();
    getChild<LLButton>("RefreshFriends")->setCommitCallback(boost::bind(&LLFloaterAvatarPicker::populateFriend, this));

    LLLineEditor* edit = getChild<LLLineEditor>("Edit");
    edit->mKeystroke = [this, edit]() { editKeystroke(edit, NULL); };

    getChild<LLButton>("Find")->setCommitCallback(boost::bind(&LLFloaterAvatarPicker::onBtnFind, this));
    getChildView("Find")->setEnabled(false);
    getChild<LLButton>("Refresh")->setCommitCallback(boost::bind(&LLFloaterAvatarPicker::onBtnRefresh, this));
    getChild<cf::search::WSpin>("near_me_range")->setCommitCallback(boost::bind(&LLFloaterAvatarPicker::onRangeAdjust, this));

    // <FS:Ansariel> FIRE-5096: Add context menu for result lists
    //LLScrollListCtrl* searchresults = getChild<LLScrollListCtrl>("SearchResults");
    FSScrollListCtrl* searchresults = getChild<FSScrollListCtrl>("SearchResults");
    // CF-CUT(UI): searchresults->setContextMenu(&gFSAvatarSearchMenu) (the renderer's name menu)
    // </FS:Ansariel>
    searchresults->setDoubleClickCallback( boost::bind(&LLFloaterAvatarPicker::onBtnSelect, this));
    searchresults->setCommitCallback(boost::bind(&LLFloaterAvatarPicker::onList, this));
    getChildView("SearchResults")->setEnabled(false);

    // <FS:Ansariel> FIRE-5096: Add context menu for result lists
    //LLScrollListCtrl* nearme = getChild<LLScrollListCtrl>("NearMe");
    FSScrollListCtrl* nearme = getChild<FSScrollListCtrl>("NearMe");
    // CF-CUT(UI): nearme->setContextMenu(&gFSAvatarSearchMenu);
    // </FS:Ansariel>
    nearme->setDoubleClickCallback(boost::bind(&LLFloaterAvatarPicker::onBtnSelect, this));
    nearme->setCommitCallback(boost::bind(&LLFloaterAvatarPicker::onList, this));

    // <FS:Ansariel> FIRE-5096: Add context menu for result lists
    //LLScrollListCtrl* friends = getChild<LLScrollListCtrl>("Friends");
    FSScrollListCtrl* friends = getChild<FSScrollListCtrl>("Friends");
    // CF-CUT(UI): friends->setContextMenu(&gFSAvatarSearchMenu);
    // </FS:Ansariel>
    friends->setDoubleClickCallback(boost::bind(&LLFloaterAvatarPicker::onBtnSelect, this));
    getChild<FSScrollListCtrl>("Friends")->setCommitCallback(boost::bind(&LLFloaterAvatarPicker::onList, this));

    getChild<LLButton>("ok_btn")->setCommitCallback(boost::bind(&LLFloaterAvatarPicker::onBtnSelect, this));
    getChildView("ok_btn")->setEnabled(false);
    getChild<LLButton>("cancel_btn")->setCommitCallback(boost::bind(&LLFloaterAvatarPicker::onBtnClose, this));

    // CF-CUT(UI): getChild<LLUICtrl>("Edit")->setFocus(true) and search_panel->setDefaultBtn("Find") (the renderer
    // focuses Edit and sends Enter as the Find button: see handleKeyHere in port/cf_search_model.h)

    getChild<LLScrollListCtrl>("SearchResults")->setCommentText(getString("no_results"));

    // libcrystalfrost: getChild<LLTabContainer>("ResidentChooserTabs")->setCommitCallback(onTabChanged): selectTabByName

    // <FS:Ansariel> Search by UUID
    LLLineEditor* edit_uuid = getChild<LLLineEditor>("EditUUID");
    edit_uuid->mKeystroke = [this, edit_uuid]() { editKeystrokeUUID(edit_uuid, NULL); };
    getChild<LLButton>("FindUUID")->setCommitCallback(boost::bind(&LLFloaterAvatarPicker::onBtnFindUUID, this));
    getChildView("FindUUID")->setEnabled(false);

    FSScrollListCtrl* searchresultsuuid = getChild<FSScrollListCtrl>("SearchResultsUUID");
    // CF-CUT(UI): searchresultsuuid->setContextMenu(&gFSAvatarSearchMenu);
    searchresultsuuid->setDoubleClickCallback( boost::bind(&LLFloaterAvatarPicker::onBtnSelect, this));
    searchresultsuuid->setCommitCallback(boost::bind(&LLFloaterAvatarPicker::onList, this));
    searchresultsuuid->setEnabled(false);
    searchresultsuuid->setCommentText(getString("no_results"));

    // CF-CUT(UI): getChild<LLPanel>("SearchPanelUUID")->setDefaultBtn("FindUUID");
    // </FS:Ansariel>

    // <FS:PP> FIRE-34809 Contact Sets support in avatar picker
    getChild<LLComboBox>("ContactSetSelector")->setCommitCallback(boost::bind(&LLFloaterAvatarPicker::onContactSetSelected, this));
    populateContactSets();
    // </FS:PP>

    setAllowMultiple(false);

    // CF-CUT(UI): center();

    populateFriend();

    return true;
}

void LLFloaterAvatarPicker::setOkBtnEnableCb(validate_callback_t cb)
{
    mOkButtonValidateSignal.connect(cb);
}

void LLFloaterAvatarPicker::onTabChanged()
{
    getChildView("ok_btn")->setEnabled(isSelectBtnEnabled());
}

// Destroys the object
LLFloaterAvatarPicker::~LLFloaterAvatarPicker()
{
    // <FS:Ansariel> Search by UUID
    if (mFindUUIDAvatarNameCacheConnection.connected())
    {
        mFindUUIDAvatarNameCacheConnection.disconnect();
    }
    // </FS:Ansariel>

    // <FS:Ansariel> FIRE-15194: Avatar picker doesn't work anymore when using legacy simulator messages
    query_id_name_map_t::iterator found = sQueryNameMap.find(mQueryID);
    if (found != sQueryNameMap.end())
    {
        sQueryNameMap.erase(found);
    }
    // </FS:Ansariel>

    // CF-CUT(UI): gFocusMgr.releaseFocusIfNeeded( this ); LLTransientFloaterMgr::removeControlView(IM, this)
}

// <FS:Ansariel> Search by UUID
void LLFloaterAvatarPicker::onBtnFindUUID()
{
    LLScrollListCtrl* search_results = getChild<LLScrollListCtrl>("SearchResultsUUID");
    search_results->deleteAllItems();
    search_results->setCommentText(getString("searching"));

    if (mFindUUIDAvatarNameCacheConnection.connected())
    {
        mFindUUIDAvatarNameCacheConnection.disconnect();
    }
    mFindUUIDAvatarNameCacheConnection =    // libcrystalfrost: kept, so that the destructor disconnects it
    LLAvatarNameCache::get(LLUUID(getChild<LLLineEditor>("EditUUID")->getText()), boost::bind(&LLFloaterAvatarPicker::onFindUUIDAvatarNameCache, this, _1, _2));
}

void LLFloaterAvatarPicker::onFindUUIDAvatarNameCache(const LLUUID& av_id, const LLAvatarName& av_name)
{
    mFindUUIDAvatarNameCacheConnection.disconnect();
    LLScrollListCtrl* search_results = getChild<LLScrollListCtrl>("SearchResultsUUID");
    search_results->deleteAllItems();

    if (av_name.getAccountName() != "(?\?\?).(?\?\?)")
    {
        LLSD data;
        data["id"] = av_id;

        data["columns"][0]["name"] = "nameUUID";
        data["columns"][0]["value"] = av_name.getDisplayName();

        data["columns"][1]["name"] = "usernameUUID";
        data["columns"][1]["value"] = av_name.getUserName();

        search_results->addElement(data);
        search_results->setEnabled(true);
        search_results->sortByColumnIndex(1, true);
        search_results->selectFirstItem();
        onList();
        search_results->setFocus(true);

        getChildView("ok_btn")->setEnabled(true);
    }
    else
    {
        LLStringUtil::format_map_t map;
        map["[TEXT]"] = getChild<LLLineEditor>("EditUUID")->getValue().asString();
        LLSD data;
        data["id"] = LLUUID::null;
        data["columns"][0]["column"] = "nameUUID";
        data["columns"][0]["value"] = getString("not_found", map);
        search_results->addElement(data);
        search_results->setEnabled(false);
        getChildView("ok_btn")->setEnabled(false);
    }
}
// </FS:Ansariel>

void LLFloaterAvatarPicker::onBtnFind()
{
    find();
}

static void getSelectedAvatarData(const cf::search::SList* from, uuid_vec_t& avatar_ids, std::vector<LLAvatarName>& avatar_names)
{
    std::vector<cf::search::WRow*> items = from->getAllSelected();
    for (std::vector<cf::search::WRow*>::iterator iter = items.begin(); iter != items.end(); ++iter)
    {
        cf::search::WRow* item = *iter;
        if (item->getUUID().notNull())
        {
            avatar_ids.push_back(item->getUUID());

            std::map<LLUUID, LLAvatarName>::iterator iter = sAvatarNameMap.find(item->getUUID());
            if (iter != sAvatarNameMap.end())
            {
                avatar_names.push_back(iter->second);
            }
            else
            {
                // the only case where it isn't in the name map is friends
                // but it should be in the name cache
                LLAvatarName av_name;
                LLAvatarNameCache::get(item->getUUID(), &av_name);
                avatar_names.push_back(av_name);
            }
        }
    }
}

void LLFloaterAvatarPicker::onBtnSelect()
{

    // If select btn not enabled then do not callback
    if (!isSelectBtnEnabled())
        return;

    if(mSelectionCallback)
    {
        std::string acvtive_panel_name;
        // LLScrollListCtrl* list =  NULL; - <FS:PP> FIRE-34809 Contact Sets support in avatar picker
        // libcrystalfrost: getChild<LLTabContainer>("ResidentChooserTabs")->getCurrentPanel()->getName()
        acvtive_panel_name = mCurrentTab;
        // <FS:PP> FIRE-34809 Contact Sets support in avatar picker
        uuid_vec_t avatar_ids;
        std::vector<LLAvatarName> avatar_names;
        if (acvtive_panel_name == "ContactSetsPanel")
        {
            if (!mAllowMultipleSelection)
            {
                return;
            }
            LLComboBox* contact_sets_combo = getChild<LLComboBox>("ContactSetSelector");
            if (contact_sets_combo)
            {
                const std::string set_name = contact_sets_combo->getSimple();
                if (LGGContactSets::ContactSet* contact_set = LGGContactSets::instance().getContactSet(set_name); contact_set)
                {
                    avatar_ids.reserve(contact_set->mFriends.size());
                    avatar_names.reserve(contact_set->mFriends.size());
                    for (const LLUUID& avatar_id : contact_set->mFriends)
                    {
                        if (avatar_id.isNull())
                        {
                            continue;
                        }
                        avatar_ids.push_back(avatar_id);
                        LLAvatarName av_name;
                        LLAvatarNameCache::get(avatar_id, &av_name);
                        avatar_names.push_back(av_name);
                    }
                }
            }
            if (!avatar_ids.empty())
            {
                mSelectionCallback(avatar_ids, avatar_names);
            }
        }
        else
        {
            LLScrollListCtrl* list =  NULL;
        // </FS:PP>
            if(acvtive_panel_name == "SearchPanel")
            {
                list = getChild<LLScrollListCtrl>("SearchResults");
            }
            else if(acvtive_panel_name == "NearMePanel")
            {
                list = getChild<LLScrollListCtrl>("NearMe");
            }
            else if (acvtive_panel_name == "FriendsPanel")
            {
                list = getChild<LLScrollListCtrl>("Friends");
            }
            // <FS:Ansariel> Search by UUID
            else if (acvtive_panel_name == "SearchPanelUUID")
            {
                list = getChild<LLScrollListCtrl>("SearchResultsUUID");
            }
            // </FS:Ansariel>

            if(list)
            {
                // <FS:PP> FIRE-34809 Contact Sets support in avatar picker
                // uuid_vec_t          avatar_ids;
                // std::vector<LLAvatarName>   avatar_names;
                // </FS:PP>
                getSelectedAvatarData(list, avatar_ids, avatar_names);
                mSelectionCallback(avatar_ids, avatar_names);
            }
        } // <FS:PP> End bracket only; FIRE-34809 Contact Sets support in avatar picker
    }
    getChild<LLScrollListCtrl>("SearchResults")->deselectAllItems(true);
    getChild<LLScrollListCtrl>("NearMe")->deselectAllItems(true);
    getChild<LLScrollListCtrl>("Friends")->deselectAllItems(true);
    // <FS:Ansariel> Search by UUID
    getChild<LLScrollListCtrl>("SearchResultsUUID")->deselectAllItems(true);
    // </FS:Ansariel>
    if(mCloseOnSelect)
    {
        mCloseOnSelect = false;
        closeFloater();
    }
}

void LLFloaterAvatarPicker::onBtnRefresh()
{
    getChild<LLScrollListCtrl>("NearMe")->deleteAllItems();
    getChild<LLScrollListCtrl>("NearMe")->setCommentText(getString("searching"));
    mNearMeListComplete = false;
}

void LLFloaterAvatarPicker::onBtnClose()
{
    closeFloater();
}

void LLFloaterAvatarPicker::onRangeAdjust()
{
    onBtnRefresh();
}

void LLFloaterAvatarPicker::onList()
{
    getChildView("ok_btn")->setEnabled(isSelectBtnEnabled());

// [RLVa:KB] - Checked: 2010-06-05 (RLVa-1.2.2a) | Modified: RLVa-1.2.0d
    if (rlv_handler_t::isEnabled())
    {
        // libcrystalfrost: the tab container is the model's (mTabNames / mCurrentTab)
        {
            // TODO-RLVa: check this for RlvActions::canShowName()
            bool fRlvEnable = !gRlvHandler.hasBehaviour(RLV_BHVR_SHOWNAMES);
            enableTabButton("NearMePanel", fRlvEnable);
            if ( (!fRlvEnable) && (mCurrentTab == "NearMePanel") )
                selectTabByName("SearchPanel");
        }
    }
// [/RLVa:KB]
}

void LLFloaterAvatarPicker::populateNearMe()
{
    bool all_loaded = true;
    bool empty = true;
    LLScrollListCtrl* near_me_scroller = getChild<LLScrollListCtrl>("NearMe");
    near_me_scroller->deleteAllItems();

    uuid_vec_t avatar_ids;
    LLWorld::getInstance()->getAvatars(&avatar_ids, NULL, gAgent.getPositionGlobal(), gSavedSettings.getF32("NearMeRange"));
    for(U32 i=0; i<avatar_ids.size(); i++)
    {
        LLUUID& av = avatar_ids[i];
        if(mExcludeAgentFromSearchResults && (av == gAgent.getID())) continue;
        LLSD element;
        element["id"] = av; // value
        LLAvatarName av_name;

        if (!LLAvatarNameCache::get(av, &av_name))
        {
            element["columns"][0]["column"] = "name";
            element["columns"][0]["value"] = gCacheName->getDefaultName();
            all_loaded = false;
        }
        else
        {
            element["columns"][0]["column"] = "name";
            element["columns"][0]["value"] = av_name.getDisplayName();
            element["columns"][1]["column"] = "username";
            element["columns"][1]["value"] = av_name.getUserName();

            sAvatarNameMap[av] = av_name;
        }
        near_me_scroller->addElement(element);
        empty = false;
    }

    if (empty)
    {
        getChildView("NearMe")->setEnabled(false);
        getChildView("ok_btn")->setEnabled(false);
        near_me_scroller->setCommentText(getString("no_one_near"));
    }
    else
    {
        getChildView("NearMe")->setEnabled(true);
        getChildView("ok_btn")->setEnabled(true);
        near_me_scroller->selectFirstItem();
        onList();
        near_me_scroller->setFocus(true);
    }

    if (all_loaded)
    {
        mNearMeListComplete = true;
    }
}

void LLFloaterAvatarPicker::populateFriend()
{
    LLScrollListCtrl* friends_scroller = getChild<LLScrollListCtrl>("Friends");
    friends_scroller->deleteAllItems();
    // <FS:Ansariel> FIRE-16846: Make friend list sortable
    LLAvatarTracker::buddy_map_t friend_list;
    LLAvatarTracker::instance().copyBuddyList(friend_list);
    for (LLAvatarTracker::buddy_map_t::iterator it = friend_list.begin(); it != friend_list.end(); ++it)
    {
        const LLUUID& av_id = it->first;

        LLSD element;
        element["id"] = av_id;

        LLAvatarName av_name;
        LLAvatarNameCache::get(av_id, &av_name); // Should have the name in the cache already
        element["columns"][0]["column"] = "name";
        element["columns"][0]["value"] = av_name.getDisplayName();
        element["columns"][1]["column"] = "username";
        element["columns"][1]["value"] = av_name.getUserName();

        friends_scroller->addElement(element);
    }
    friends_scroller->sortByColumnIndex(0, true);
    // </FS:Ansariel>
}

// <FS:PP> FIRE-34809 Contact Sets support in avatar picker
void LLFloaterAvatarPicker::populateContactSets()
{
    LLComboBox* contact_sets_combo = getChild<LLComboBox>("ContactSetSelector");
    if (!contact_sets_combo)
    {
        return;
    }

    contact_sets_combo->clearRows();

    const LGGContactSets::string_vec_t contact_sets = LGGContactSets::instance().getAllContactSets();
    for (const std::string& set_name : contact_sets)
    {
        contact_sets_combo->add(set_name, LLSD(set_name));     // libcrystalfrost: LLComboBox::add(name): value = name
    }

    contact_sets_combo->sortByName();

    const bool has_contact_sets = !contact_sets.empty();
    contact_sets_combo->setEnabled(has_contact_sets);

    if (!has_contact_sets)
    {
        onList();
        return;
    }

    contact_sets_combo->selectFirstItem();
    onContactSetSelected();
}

void LLFloaterAvatarPicker::onContactSetSelected()
{
    onList();
}
// </FS:PP>

void LLFloaterAvatarPicker::draw()
{
    // CF-CUT(UI): drawFrustum();

    // sometimes it is hard to determine when Select/Ok button should be disabled (see LLAvatarActions::shareWithAvatars).
    // lets check this via mOkButtonValidateSignal callback periodically.
    // libcrystalfrost: the timer is the picker's (Firestorm's static timer is shared by the floaters it draws)
    if (mListTimer.hasExpired())
    {
        mListTimer.setTimerExpirySec(0.33f); // three times per second should be enough.

        // simulate list changes.
        onList();
        mListTimer.start();
    }

    // CF-CUT(UI): LLFloater::draw();
    // CF-DEVIATION: Firestorm fills Near Me only while its tab shows; the renderer owns the tab, so it fills whatever
    // the renderer shows (until the list is complete: onBtnRefresh / onRangeAdjust start it again)
    if (!mNearMeListComplete)
    {
        populateNearMe();
    }
}

bool LLFloaterAvatarPicker::visibleItemsSelected() const
{
    // libcrystalfrost: getChild<LLTabContainer>("ResidentChooserTabs")->getCurrentPanel() is mCurrentTab
    const std::string& active_panel = mCurrentTab;
    LLFloaterAvatarPicker* self = const_cast<LLFloaterAvatarPicker*>(this);

    if(active_panel == "SearchPanel")
    {
        return self->getChild<LLScrollListCtrl>("SearchResults")->getFirstSelectedIndex() >= 0;
    }
    else if(active_panel == "NearMePanel")
    {
        return self->getChild<LLScrollListCtrl>("NearMe")->getFirstSelectedIndex() >= 0;
    }
    else if(active_panel == "FriendsPanel")
    {
        return self->getChild<LLScrollListCtrl>("Friends")->getFirstSelectedIndex() >= 0;
    }
    // <FS:Ansariel> Search by UUID
    else if (active_panel == "SearchPanelUUID")
    {
        return self->getChild<LLScrollListCtrl>("SearchResultsUUID")->getFirstSelectedIndex() >= 0;
    }
    // </FS:Ansariel>
    // <FS:PP> FIRE-34809 Contact Sets support in avatar picker
    else if (active_panel == "ContactSetsPanel")
    {
        if (!mAllowMultipleSelection)
        {
            return false;
        }
        LLComboBox* contact_sets_combo = self->getChild<LLComboBox>("ContactSetSelector");
        if (!contact_sets_combo)
        {
            return false;
        }
        const std::string set_name = contact_sets_combo->getSimple();
        if (LGGContactSets::ContactSet* contact_set = LGGContactSets::instance().getContactSet(set_name); contact_set)
        {
            return !contact_set->mFriends.empty();
        }
    }
    // </FS:PP>
    return false;
}

/*static*/
void LLFloaterAvatarPicker::findByIdCoro(std::string url, LLUUID query_id, LLUUID agent_id, std::string floater_key)
{
    LLCore::HttpRequest::policy_t httpPolicy(LLCore::HttpRequest::DEFAULT_POLICY_ID);
    LLCoreHttpUtil::HttpCoroutineAdapter::ptr_t
        httpAdapter = std::make_shared<LLCoreHttpUtil::HttpCoroutineAdapter>("findByIdCoro", httpPolicy);
    LLCore::HttpRequest::ptr_t httpRequest = std::make_shared<LLCore::HttpRequest>();
    LLCore::HttpOptions::ptr_t httpOpts = std::make_shared<LLCore::HttpOptions>();

    httpOpts->setTimeout(AVATAR_PICKER_SEARCH_TIMEOUT);

    // libcrystalfrost: every library request carries the configured User-Agent (client/cf_http.h)
    LLSD result = httpAdapter->getAndSuspend(httpRequest, url, httpOpts, cf::http::newHeaders());

    LL_DEBUGS("Agent") << result << LL_ENDL;

    LLSD httpResults = result[LLCoreHttpUtil::HttpCoroutineAdapter::HTTP_RESULTS];
    LLCore::HttpStatus status = LLCoreHttpUtil::HttpCoroutineAdapter::getStatusFromLLSD(httpResults);

    if (status || (status == LLCore::HttpStatus(HTTP_BAD_REQUEST)))
    {
        result.erase(LLCoreHttpUtil::HttpCoroutineAdapter::HTTP_RESULTS);
    }
    else
    {
        result["failure_reason"] = status.toString();
    }

    // libcrystalfrost: LLFloaterReg::findTypedInstance<LLFloaterAvatarPicker>("avatar_picker", floater_key)
    LLFloaterAvatarPicker* floater = cf::search::findPicker(floater_key);
    if (floater)
    {
        floater->processResponse(query_id, result);
    }
}

/*static*/
void LLFloaterAvatarPicker::findByNameCoro(std::string url, LLUUID queryID, std::string name)
{
    LLCore::HttpRequest::policy_t httpPolicy(LLCore::HttpRequest::DEFAULT_POLICY_ID);
    LLCoreHttpUtil::HttpCoroutineAdapter::ptr_t
        httpAdapter = std::make_shared<LLCoreHttpUtil::HttpCoroutineAdapter>("findByNameCoro", httpPolicy);
    LLCore::HttpRequest::ptr_t httpRequest = std::make_shared<LLCore::HttpRequest>();
    LLCore::HttpOptions::ptr_t httpOpts = std::make_shared<LLCore::HttpOptions>();

    LL_INFOS("HttpCoroutineAdapter", "genericPostCoro", "Agent") << "Generic POST for " << url << LL_ENDL;

    httpOpts->setTimeout(AVATAR_PICKER_SEARCH_TIMEOUT);

    // libcrystalfrost: every library request carries the configured User-Agent (client/cf_http.h)
    LLSD result = httpAdapter->getAndSuspend(httpRequest, url, httpOpts, cf::http::newHeaders());

    LLSD httpResults = result[LLCoreHttpUtil::HttpCoroutineAdapter::HTTP_RESULTS];
    LLCore::HttpStatus status = LLCoreHttpUtil::HttpCoroutineAdapter::getStatusFromLLSD(httpResults);

    if (status || (status == LLCore::HttpStatus(HTTP_BAD_REQUEST)))
    {
        result.erase(LLCoreHttpUtil::HttpCoroutineAdapter::HTTP_RESULTS);
    }
    else
    {
        result["failure_reason"] = status.toString();
    }

    // libcrystalfrost: LLFloaterReg::findTypedInstance<LLFloaterAvatarPicker>("avatar_picker", name)
    LLFloaterAvatarPicker* floater = cf::search::findPicker(name);
    if (floater)
    {
        floater->processResponse(queryID, result);
    }
}


void LLFloaterAvatarPicker::find()
{
    //clear our stored LLAvatarNames
    sAvatarNameMap.clear();

    std::string text = getChild<LLLineEditor>("Edit")->getValue().asString();

    LLUUID agent_id;
    size_t separator_index = text.find_first_of(" ._");
    if (separator_index != text.npos)
    {
        std::string first = text.substr(0, separator_index);
        std::string last = text.substr(separator_index+1, text.npos);
        LLStringUtil::trim(last);
        if("Resident" == last)
        {
            text = first;
        }
    }
    else if (!text.empty())
    {
        agent_id.set(text);
    }

    mQueryID.generate();
    mNumResultsReturned = 0;

    getChild<LLScrollListCtrl>("SearchResults")->deleteAllItems();
    getChild<LLScrollListCtrl>("SearchResults")->setCommentText(getString("searching"));
    getChildView("ok_btn")->setEnabled(false);

    if (agent_id.notNull())
    {
        // Search by uuid
        // While cache could have been nicer, it neither has a failure callback, nor
        // can cleanup in case of an invalid uuid. So we go directly to the capability.
        LLViewerRegion* region = gAgent.getRegion();
        if (region)
        {
            std::string url;
            url.reserve(128);
            url = region->getCapability("GetDisplayNames");
            if (!url.empty())
            {
                // capability urls don't end in '/', but we need one to parse
                // query parameters correctly
                if (url[url.size() - 1] != '/')
                {
                    url += "/";
                }
                url += "?ids=";
                url += agent_id.asString();
                LL_DEBUGS("Agent") << "avatar picker " << url << LL_ENDL;

                // libcrystalfrost: started through cf::launchCoro (client/cf_coro.h), not LLCoros::instance().launch
                cf::launchCoro("LLFloaterAvatarPicker::findCoro",
                    boost::bind(&LLFloaterAvatarPicker::findByIdCoro, url, mQueryID, agent_id, getKey().asString()));
            }
            else
            {
                LLSD content;
                content["failure_reason"] = LLTrans::getString("ServerUnavailable");
                processResponse(mQueryID, content);
            }
        }
    }
    else
    {
        std::string url;
        url.reserve(128); // avoid a memory allocation or two

        LLViewerRegion* region = gAgent.getRegion();
        if (region)
        {
            url = region->getCapability("AvatarPickerSearch");
            // Prefer use of capabilities to search on both SLID and display name
            if (!url.empty())
            {
                // capability urls don't end in '/', but we need one to parse
                // query parameters correctly
                if (url.size() > 0 && url[url.size() - 1] != '/')
                {
                    url += "/";
                }
                url += "?page_size=100&names=";
                std::replace(text.begin(), text.end(), '.', ' ');
                url += LLURI::escape(text);
                LL_DEBUGS("Agent") << "avatar picker " << url << LL_ENDL;

                // libcrystalfrost: started through cf::launchCoro (client/cf_coro.h), not LLCoros::instance().launch
                cf::launchCoro("LLFloaterAvatarPicker::findCoro",
                    boost::bind(&LLFloaterAvatarPicker::findByNameCoro, url, mQueryID, getKey().asString()));
            }
            else
            {
                // <FS:Ansariel> FIRE-15194: Avatar picker doesn't work anymore when using legacy simulator messages
                sQueryNameMap[mQueryID] = getKey().asString();

                LLMessageSystem* msg = gMessageSystem;
                msg->newMessage("AvatarPickerRequest");
                msg->nextBlock("AgentData");
                msg->addUUID("AgentID", gAgent.getID());
                msg->addUUID("SessionID", gAgent.getSessionID());
                msg->addUUID("QueryID", mQueryID);  // not used right now
                msg->nextBlock("Data");
                msg->addString("Name", text);
                gAgent.sendReliableMessage();
            }
        }
    }
}

void LLFloaterAvatarPicker::setAllowMultiple(bool allow_multiple)
{
    getChild<LLScrollListCtrl>("SearchResults")->setAllowMultipleSelection(allow_multiple);
    getChild<LLScrollListCtrl>("NearMe")->setAllowMultipleSelection(allow_multiple);
    getChild<LLScrollListCtrl>("Friends")->setAllowMultipleSelection(allow_multiple);
    // <FS:Ansariel> Search by UUID
    getChild<LLScrollListCtrl>("SearchResultsUUID")->setAllowMultipleSelection(allow_multiple);

    // <FS:PP> FIRE-34809 Contact Sets support in avatar picker
    mAllowMultipleSelection = allow_multiple;
    // libcrystalfrost: the tab container is the model's (mTabNames / mCurrentTab)
    {
        {
            enableTabButton("ContactSetsPanel", allow_multiple);
            if (!allow_multiple && mCurrentTab == "ContactSetsPanel")
            {
                selectTabByName("FriendsPanel");
            }
        }
    }
    // </FS:PP>
}

cf::search::SList* LLFloaterAvatarPicker::getActiveList()
{
    std::string acvtive_panel_name;
    LLScrollListCtrl* list = NULL;
    acvtive_panel_name = mCurrentTab;   // libcrystalfrost: the tab container's current panel
    if(acvtive_panel_name == "SearchPanel")
    {
        list = getChild<LLScrollListCtrl>("SearchResults");
    }
    else if(acvtive_panel_name == "NearMePanel")
    {
        list = getChild<LLScrollListCtrl>("NearMe");
    }
    else if (acvtive_panel_name == "FriendsPanel")
    {
        list = getChild<LLScrollListCtrl>("Friends");
    }
    // <FS:Ansariel> Search by UUID
    else if (acvtive_panel_name == "SearchPanelUUID")
    {
        list = getChild<LLScrollListCtrl>("SearchResultsUUID");
    }
    // </FS:Ansariel>
    return list;
}

void LLFloaterAvatarPicker::openFriendsTab()
{
    selectTabByName("FriendsPanel");    // libcrystalfrost: tab_container->selectTabByName("FriendsPanel")
}

// static
void LLFloaterAvatarPicker::processAvatarPickerReply(LLMessageSystem* msg, void**)
{
    LLUUID  agent_id;
    LLUUID  query_id;
    LLUUID  avatar_id;
    std::string first_name;
    std::string last_name;

    msg->getUUID("AgentData", "AgentID", agent_id);
    msg->getUUID("AgentData", "QueryID", query_id);

    // Not for us
    if (agent_id != gAgent.getID()) return;

    // <FS:Ansariel> FIRE-15194: Avatar picker doesn't work anymore when using legacy simulator messages
    //LLFloaterAvatarPicker* floater = LLFloaterReg::findTypedInstance<LLFloaterAvatarPicker>("avatar_picker");
    query_id_name_map_t::iterator found = sQueryNameMap.find(query_id);
    if (found == sQueryNameMap.end())
    {
        return;
    }
    const LLSD floater_key(found->second);
    sQueryNameMap.erase(found);
    // libcrystalfrost: LLFloaterReg::findTypedInstance<LLFloaterAvatarPicker>("avatar_picker", floater_key)
    LLFloaterAvatarPicker* floater = cf::search::findPicker(floater_key.asString());
    // </FS:Ansariel>

    // floater is closed or these are not results from our last request
    if (NULL == floater || query_id != floater->mQueryID)
    {
        return;
    }

    LLScrollListCtrl* search_results = floater->getChild<LLScrollListCtrl>("SearchResults");

    // clear "Searching" label on first results
    if (floater->mNumResultsReturned++ == 0)
    {
        search_results->deleteAllItems();
    }

    bool found_one = false;
    S32 num_new_rows = msg->getNumberOfBlocks("Data");
    for (S32 i = 0; i < num_new_rows; i++)
    {
        msg->getUUIDFast(  _PREHASH_Data,_PREHASH_AvatarID, avatar_id, i);
        msg->getStringFast(_PREHASH_Data,_PREHASH_FirstName, first_name, i);
        msg->getStringFast(_PREHASH_Data,_PREHASH_LastName, last_name, i);

        if (avatar_id != agent_id || !floater->isExcludeAgentFromSearchResults()) // exclude agent from search results?
        {
            std::string avatar_name;
            if (avatar_id.isNull())
            {
                LLStringUtil::format_map_t map;
                map["[TEXT]"] = floater->getChild<LLLineEditor>("Edit")->getValue().asString();
                avatar_name = floater->getString("not_found", map);
                search_results->setEnabled(false);
                floater->getChildView("ok_btn")->setEnabled(false);
            }
            else
            {
                avatar_name = LLCacheName::buildFullName(first_name, last_name);
                search_results->setEnabled(true);
                found_one = true;

                LLAvatarName av_name;
                av_name.fromString(avatar_name);
                const LLUUID& agent_id = avatar_id;
                sAvatarNameMap[agent_id] = av_name;

            }
            LLSD element;
            element["id"] = avatar_id; // value
            element["columns"][0]["column"] = "name";
            element["columns"][0]["value"] = avatar_name;
            search_results->addElement(element);
        }
    }

    if (found_one)
    {
        floater->getChildView("ok_btn")->setEnabled(true);
        search_results->selectFirstItem();
        floater->onList();
        search_results->setFocus(true);
    }
}

void LLFloaterAvatarPicker::processResponse(const LLUUID& query_id, const LLSD& content)
{
    // Check for out-of-date query
    if (query_id == mQueryID)
    {
        LLScrollListCtrl* search_results = getChild<LLScrollListCtrl>("SearchResults");

        // clear "Searching" label on first results
        search_results->deleteAllItems();

        if (content.has("failure_reason"))
        {
            getChild<LLScrollListCtrl>("SearchResults")->setCommentText(content["failure_reason"].asString());
            getChildView("ok_btn")->setEnabled(false);
        }
        else
        {
            LLSD agents = content["agents"];

            LLSD item;
            LLSD::array_const_iterator it = agents.beginArray();
            for (; it != agents.endArray(); ++it)
            {
                const LLSD& row = *it;
                if (row["id"].asUUID() != gAgent.getID() || !mExcludeAgentFromSearchResults)
                {
                    item["id"] = row["id"];
                    LLSD& columns = item["columns"];
                    columns[0]["column"] = "name";
                    columns[0]["value"] = row["display_name"];
                    columns[1]["column"] = "username";
                    columns[1]["value"] = row["username"];
                    search_results->addElement(item);

                    // add the avatar name to our list
                    LLAvatarName avatar_name;
                    avatar_name.fromLLSD(row);
                    sAvatarNameMap[row["id"].asUUID()] = avatar_name;
                }
            }

            if (search_results->isEmpty())
            {
                std::string name = "'" + getChild<LLLineEditor>("Edit")->getValue().asString() + "'";
                LLSD item;
                item["id"] = LLUUID::null;
                item["columns"][0]["column"] = "name";
                item["columns"][0]["value"] = name;
                item["columns"][1]["column"] = "username";
                item["columns"][1]["value"] = getString("not_found_text");
                search_results->addElement(item);
                search_results->setEnabled(false);
                getChildView("ok_btn")->setEnabled(false);
            }
            else
            {
                getChildView("ok_btn")->setEnabled(true);
                search_results->setEnabled(true);
                search_results->sortByColumnIndex(1, true);
                std::string text = getChild<LLLineEditor>("Edit")->getValue().asString();
                if (!search_results->selectItemByLabel(text, true, 1))
                {
                    search_results->selectFirstItem();
                }
                onList();
                search_results->setFocus(true);
            }
        }
    }
}

void LLFloaterAvatarPicker::editKeystroke(cf::search::WEditor* caller, void* user_data)
{
    getChildView("Find")->setEnabled(caller->getText().size() > 0);
}

// <FS:Ansariel> Search by UUID
void LLFloaterAvatarPicker::editKeystrokeUUID(cf::search::WEditor* caller, void* user_data)
{
    if (caller)
    {
        LLUUID id(caller->getText());
        getChildView("FindUUID")->setEnabled(!id.isNull());
    }
}
// </FS:Ansariel>

// CF-CUT(UI): handleKeyHere (Enter: Find in Edit, FindUUID in EditUUID, else Select; Escape: close): the renderer
// sends those buttons / "close" (port/cf_search_model.h)

bool LLFloaterAvatarPicker::isSelectBtnEnabled()
{
    bool ret_val = visibleItemsSelected();

    if ( ret_val && !isMinimized())
    {
        std::string acvtive_panel_name;
        LLScrollListCtrl* list =  NULL;
        acvtive_panel_name = mCurrentTab;   // libcrystalfrost: the tab container's current panel

        if(acvtive_panel_name == "SearchPanel")
        {
            list = getChild<LLScrollListCtrl>("SearchResults");
        }
        else if(acvtive_panel_name == "NearMePanel")
        {
            list = getChild<LLScrollListCtrl>("NearMe");
        }
        else if (acvtive_panel_name == "FriendsPanel")
        {
            list = getChild<LLScrollListCtrl>("Friends");
        }
        // <FS:Ansariel> Search by UUID
        else if (acvtive_panel_name == "SearchPanelUUID")
        {
            list = getChild<LLScrollListCtrl>("SearchResultsUUID");
        }
        // </FS:Ansariel>
        // <FS:PP> FIRE-34809 Contact Sets support in avatar picker
        else if (acvtive_panel_name == "ContactSetsPanel")
        {
            if (!mAllowMultipleSelection)
            {
                return false;
            }
            return mOkButtonValidateSignal.num_slots() ? mOkButtonValidateSignal(uuid_vec_t{}) : true;
        }
        // </FS:PP>

        if(list)
        {
            uuid_vec_t avatar_ids;
            std::vector<LLAvatarName> avatar_names;
            getSelectedAvatarData(list, avatar_ids, avatar_names);
            if (avatar_ids.size() >= 1)
            {
                ret_val = mOkButtonValidateSignal.num_slots()?mOkButtonValidateSignal(avatar_ids):true;
            }
            else
            {
                ret_val = false;
            }
        }
    }

    return ret_val;
}

//////////////////////////////////////////////////////////////////////////
// libcrystalfrost: the renderer window's parts

bool LLFloaterAvatarPicker::selectTabByName(const std::string& name)
{
    // LLTabContainer::selectTabByName: a disabled tab can't be selected; selecting commits (onTabChanged)
    if (std::find(mTabNames.begin(), mTabNames.end(), name) == mTabNames.end() || !mTabEnabled[name])
    {
        return false;
    }
    mCurrentTab = name;
    onTabChanged();
    return true;
}

void LLFloaterAvatarPicker::enableTabButton(const std::string& name, bool enabled)
{
    mTabEnabled[name] = enabled;
}

void LLFloaterAvatarPicker::closeFloater()
{
    // LLFloater::closeFloater: the keyed instance is destroyed (removed in the next flush)
    ModelWindow::closeFloater();
}

LLSD LLFloaterAvatarPicker::openMessage()
{
    // compatible with the earlier open request (port/cf_chat_model.h)
    LLSD message;
    message["allow_multiple"] = mAllowMultipleSelection;
    message["close_on_select"] = mCloseOnSelect;
    message["skip_agent"] = mExcludeAgentFromSearchResults;
    message["name"] = mFloaterKey.asString();
    return message;
}

LLSD LLFloaterAvatarPicker::extraState()
{
    LLSD extra;
    LLSD tabs = LLSD::emptyArray();
    for (const std::string& name : mTabNames)
    {
        LLSD tab;
        tab["name"] = name;
        tab["label"] = cf::group::xuiLabel(PICKER_XML, name);
        tab["enabled"] = mTabEnabled[name];
        tabs.append(tab);
    }
    extra["tabs"] = tabs;
    // CF-DEVIATION: ok_btn's enabled state for each source list (isSelectBtnEnabled with that tab current): the
    // renderer owns the tab and enables OK for the one it shows
    LLSD ok_enabled = LLSD::emptyMap();
    const std::string source = mCurrentTab;
    for (const std::string& name : mTabNames)
    {
        mCurrentTab = name;
        ok_enabled[name] = mTabEnabled[name] && isSelectBtnEnabled();
    }
    mCurrentTab = source;
    extra["ok_enabled"] = ok_enabled;
    extra["allow_multiple"] = mAllowMultipleSelection;
    return extra;
}

void LLFloaterAvatarPicker::onAction(const LLSD& in)
{
    const std::string action = in["action"].asString();
    if (action == "close" || action == "cancel")
    {
        onBtnClose();
        return;
    }
    // CF-DEVIATION: the renderer owns the tab and names the tab it shows ("source": the list or contact set the action
    // is about) with every action; it stands for the tab container's current panel (mCurrentTab) that onBtnSelect,
    // getActiveList, visibleItemsSelected and isSelectBtnEnabled read. A disabled tab is refused as LLTabContainer does.
    if (in.has("source") && in["source"].asString() != mCurrentTab)
    {
        selectTabByName(in["source"].asString());
    }
    if (action == "refresh")
    {
        forceRepublish();
        return;
    }
    if (action == "picked")
    {
        // the earlier protocol (port/cf_chat_model.h): the callback with these residents
        uuid_vec_t ids;
        std::vector<LLAvatarName> names;
        for (const LLSD& id : llsd::inArray(in["ids"]))
        {
            LLAvatarName av_name;
            LLAvatarNameCache::get(id.asUUID(), &av_name);
            ids.push_back(id.asUUID());
            names.push_back(av_name);
        }
        if (mSelectionCallback && !ids.empty())
        {
            mSelectionCallback(ids, names);
        }
        if (mCloseOnSelect)
        {
            mCloseOnSelect = false;
            closeFloater();
        }
        return;
    }
    applyInput(in);
}

namespace cf
{
namespace search
{
    void pickerAction(const LLSD& in)
    {
        const S32 request = in["request"].asInteger();
        if (in["action"].asString() == "refresh" && request == 0)
        {
            for (auto& entry : sPickers)
            {
                entry.second->forceRepublish();
            }
            return;
        }
        for (auto& entry : sPickers)
        {
            if (entry.second->getRequest() == request && !entry.second->isDead())
            {
                entry.second->onAction(in);
                return;
            }
        }
    }

    void pickerFlush()
    {
        for (auto it = sPickers.begin(); it != sPickers.end(); )
        {
            if (it->second->isDead())
            {
                it = sPickers.erase(it);
                continue;
            }
            it->second->draw();
            if (!it->second->isDead())
            {
                it->second->publish();
            }
            ++it;
        }
    }

    void pickerLogout()
    {
        sPickers.clear();
        sAvatarNameMap.clear();
        LLFloaterAvatarPicker::sQueryNameMap.clear();
    }

    void pickerHideAll()
    {
        for (auto& entry : sPickers)
        {
            if (!entry.second->isDead())
            {
                entry.second->closeFloater();
            }
        }
    }

    bool pickerVisible()
    {
        for (auto& entry : sPickers)
        {
            if (entry.second->isShown())
            {
                return true;
            }
        }
        return false;
    }

    void pickerTest(const LLSD& in)
    {
        // {"op":"search_test","what":"picker","do":...}: test harnesses only
        //   "open" {name, multiple, close_on_select, skip_agent}  LLFloaterAvatarPicker::show() with a callback that logs
        //                                                         the residents picked ("search_test picked: ...")
        //   "response" {name, agents:[{id, display_name, username, legacy_first_name, legacy_last_name}]}  the
        //        AvatarPickerSearch capability's reply to the picker's last search (processResponse); a headless run
        //        has no region, so find() sends nothing
        const std::string what = in["do"].asString();
        const std::string name = in.has("name") ? in["name"].asString() : std::string("picker_test");
        if (what == "open")
        {
            LLFloaterAvatarPicker::show([](const uuid_vec_t& ids, const std::vector<LLAvatarName>& names)
            {
                std::ostringstream out;
                for (size_t i = 0; i < ids.size(); ++i)
                {
                    out << (i ? ", " : "") << ids[i] << " (" << (i < names.size() ? names[i].getCompleteName() : "") << ")";
                }
                LL_INFOS("Search") << "search_test picked: " << out.str() << LL_ENDL;
            }, in["multiple"].asBoolean(), in["close_on_select"].asBoolean(), in["skip_agent"].asBoolean(), name);
            return;
        }
        LLFloaterAvatarPicker* picker = findPicker(name);
        if (!picker)
        {
            LL_WARNS("Search") << "search_test: no picker " << name << LL_ENDL;
            return;
        }
        if (what == "response")
        {
            LLSD content;
            content["agents"] = in["agents"];
            picker->processResponse(picker->mQueryID, content);
        }
    }
}
}
