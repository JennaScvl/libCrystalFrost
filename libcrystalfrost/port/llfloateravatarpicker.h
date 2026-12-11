/**
 * @file llfloateravatarpicker.h
 * @brief was llavatarpicker.h
 *
 * libcrystalfrost: Firestorm's avatar picker as the model of the renderer's picker window (channel "avatar_picker",
 * protocol in port/cf_search_model.h). The class keeps Firestorm's name, members and code; it is not an llui floater:
 * its widgets are the models of port/cf_model_window.h, published by Firestorm's widget names. Marked edits are
 * `// libcrystalfrost:`; drawing is CF-CUT(UI).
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

#ifndef LLFLOATERAVATARPICKER_H
#define LLFLOATERAVATARPICKER_H

#include "llboost.h"
#include "lluuid.h"
#include "llframetimer.h"
#include "cf_model_window.h"
#include "cf_search_model.h"

#include <boost/signals2.hpp>
#include <functional>
#include <map>
#include <vector>

class LLAvatarName;
class LLMessageSystem;
class LLView;

class LLFloaterAvatarPicker : public cf::search::ModelWindow
{
    // libcrystalfrost: the widget models (port/cf_model_window.h) under Firestorm's widget class names
    typedef cf::search::SList   LLScrollListCtrl;
    typedef cf::search::SList   FSScrollListCtrl;
    typedef cf::search::WRow    LLScrollListItem;
    typedef cf::search::WEditor LLLineEditor;
    typedef cf::search::WButton LLButton;
    typedef cf::search::SCombo  LLComboBox;

public:
    typedef boost::signals2::signal<bool(const uuid_vec_t&), boost_boolean_combiner> validate_signal_t;
    typedef validate_signal_t::slot_type validate_callback_t;

    // The callback function will be called with an avatar name and UUID.
    typedef std::function<void(const uuid_vec_t&, const std::vector<LLAvatarName>&)> select_callback_t;
    // Call this to select an avatar.
    static LLFloaterAvatarPicker* show(select_callback_t callback,
                                       bool allow_multiple = false,
                                       bool closeOnSelect = false,
                                       bool skip_agent = false,
                                       const std::string& name = "",
                                       LLView * frustumOrigin = NULL);

    LLFloaterAvatarPicker(const LLSD& key);
    virtual ~LLFloaterAvatarPicker();

    virtual bool postBuild();

    void setOkBtnEnableCb(validate_callback_t cb);

    static void processAvatarPickerReply(class LLMessageSystem* msg, void**);
    void processResponse(const LLUUID& query_id, const LLSD& content);

    // CF-CUT(UI): handleDragAndDrop (giving an inventory item to the resident under the mouse; the renderer has no
    // inventory drag yet)

    void openFriendsTab();
    bool isExcludeAgentFromSearchResults() {return mExcludeAgentFromSearchResults;}

    // <FS:Ansariel> FIRE-15194: Avatar picker doesn't work anymore when using legacy simulator messages
    typedef std::map<LLUUID, std::string> query_id_name_map_t;
    static query_id_name_map_t sQueryNameMap;
    // </FS:Ansariel>

    // libcrystalfrost: the renderer window's parts
    S32 getRequest() const { return mRequest; }
    const LLSD& getKey() const { return mFloaterKey; }
    void onAction(const LLSD& in);
    LLSD extraState() override;
    LLSD openMessage() override;
    void draw() override;
    void closeFloater() override;
    bool isMinimized() const { return false; }
    std::string getString(const std::string& name, const LLStringUtil::format_map_t& args = LLStringUtil::format_map_t()) const;
    template<class T> T* getChild(const std::string& name) { return mWidgets.get<T>(name); }
    cf::search::WCtrl* getChildView(const std::string& name) { return mWidgets.get<cf::search::WCtrl>(name); }
    // LLTabContainer "ResidentChooserTabs": the panels by name, the current one, the enabled tab buttons
    std::vector<std::string> mTabNames;
    std::string mCurrentTab;    // CF-DEVIATION: the tab the renderer names in its actions ("source"); it owns the shown tab
    std::map<std::string, bool> mTabEnabled;
    bool selectTabByName(const std::string& name);
    void enableTabButton(const std::string& name, bool enabled);

private:
    friend void cf::search::pickerTest(const LLSD& in);

    void editKeystroke(cf::search::WEditor* caller, void* user_data);
    // <FS:Ansariel> Search by UUID
    void editKeystrokeUUID(cf::search::WEditor* caller, void* user_data);
    void onBtnFindUUID();
    void onFindUUIDAvatarNameCache(const LLUUID& av_id, const LLAvatarName& av_name);
    boost::signals2::connection mFindUUIDAvatarNameCacheConnection;
    // </FS:Ansariel>

    void onBtnFind();
    void onBtnSelect();
    void onBtnRefresh();
    void onRangeAdjust();
    void onBtnClose();
    void onList();
    void onTabChanged();
    bool isSelectBtnEnabled();

    void populateNearMe();
    void populateFriend();
    bool visibleItemsSelected() const; // Returns true if any items in the current tab are selected.

    // <FS:PP> FIRE-34809 Contact Sets support in avatar picker
    void populateContactSets();
    void onContactSetSelected();
    // </FS:PP>

    static void findByIdCoro(std::string url, LLUUID query_id, LLUUID agent_id, std::string floater_key);
    static void findByNameCoro(std::string url, LLUUID mQueryID, std::string mName);
    void find();
    void setAllowMultiple(bool allow_multiple);
    cf::search::SList* getActiveList();

    // CF-CUT(UI): drawFrustum (the context cone to the floater that opened the picker)

    LLUUID              mQueryID;
    int                 mNumResultsReturned;
    bool                mNearMeListComplete;
    bool                mCloseOnSelect;
    bool                mExcludeAgentFromSearchResults;
    bool                mAllowMultipleSelection; // <FS:PP> FIRE-34809 Contact Sets support in avatar picker

    validate_signal_t mOkButtonValidateSignal;
    select_callback_t mSelectionCallback;

    // libcrystalfrost
    S32  mRequest;
    LLSD mFloaterKey;
    LLFrameTimer mListTimer;    // draw()'s static timer (one per picker here)
};

namespace cf
{
namespace search
{
    // LLFloaterReg::findTypedInstance<LLFloaterAvatarPicker>("avatar_picker", key)
    LLFloaterAvatarPicker* findPicker(const std::string& key);
}
}

#endif
