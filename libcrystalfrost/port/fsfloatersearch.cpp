/**
 * @file fsfloatersearch.cpp
 * @brief Firestorm Search Floater
 *
 * libcrystalfrost: Firestorm's legacy search floater (fsfloatersearch.h / .cpp) as the model of the renderer's search
 * window (channel "search", protocol in port/cf_search_model.h). The classes keep Firestorm's names, members and code;
 * they are not llui panels: their widgets are the models of port/cf_model_window.h, published by Firestorm's widget
 * names ("<panel>/<widget>" for the tab panels' widgets, the floater's own widgets unprefixed). Marked edits are
 * `// libcrystalfrost:`; drawing is CF-CUT(UI); gaps CF-PORT-NEXT. getChild<LLUICtrl>(name)->getValue() reads are
 * childGetValue(name).
 *
 * $LicenseInfo:firstyear=2012&license=fsviewerlgpl$
 * Phoenix Firestorm Viewer Source Code
 * Copyright (C) 2012, Cinder Roxley <cinder.roxley@phoenixviewer.com>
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

#include "llviewerprecompiledheaders.h"

#include "cf_search_model.h"
#include "cf_model_window.h"

// CF-CUT(UI): fsavatarsearchmenu.h (the people list's context menu is the renderer's name menu)
#include "lfsimfeaturehandler.h"
#include "llagent.h"
#include "llavataractions.h"
#include "llavatarname.h"
#include "llavatarnamecache.h"
#include "llavatarpropertiesprocessor.h"
#include "llcachename.h"
#include "llclassifiedflags.h"
#include "llclassifiedinfo.h"
#include "lldateutil.h"
#include "lldispatcher.h"
#include "lleventflags.h"
#include "lleventnotifier.h"
#include "llgroupactions.h"
#include "llgroupmgr.h"
#include "lllogininstance.h"
#include "llnotificationsutil.h"
#include "llparcel.h"
#include "llproductinforequest.h"
#include "llqueryflags.h"
#include "llregionhandle.h"
#include "llremoteparcelrequest.h"
#include "llsearchhistory.h"
#include "llslurl.h"
#include "lltimer.h"
#include "lltrans.h"
#include "llviewercontrol.h"
#include "llviewergenericmessage.h"
#include "llviewernetwork.h"
#include "llviewerregion.h"
#include "lluictrlfactory.h"
#include "llweb.h"
#include "llworldmapmessage.h"
#include "llxmlnode.h"
#include "message.h"
#include "llappcorehttp.h"          // libcrystalfrost: cf::http::callbackHttpPost (the User-Agent)

#include "cf_chat_model.h"          // libcrystalfrost: cf::chat::requestWindow (the world map's channel "map")
#include "cf_profile_model.h"       // libcrystalfrost: the classifieds' click-through counts (LLPanelProfileClassified)
#include "cf_ui_model.h"

#include <boost/tokenizer.hpp>
#include <boost/algorithm/string.hpp>
#include <memory>
#include <string>

namespace cf
{
namespace search
{
const std::string CHANNEL = "search";

static const S32 MIN_SEARCH_STRING_SIZE = 2;
static const S32 RESULT_PAGE_SIZE = 100;

static const char* FLOATER_XML = "floater_fs_search.xml";

std::string filterShortWords(std::string query_string);

// libcrystalfrost: the widget types the panels use (port/cf_model_window.h)
typedef WCtrl           LLUICtrl;
typedef WCtrl           LLView;
typedef WButton         LLButton;
typedef WText           LLTextBox;
typedef WEditor         LLLineEditor;
typedef WCheck          LLCheckBoxCtrl;
typedef SLinkText       LLTextEditor;
typedef STexture        LLTextureCtrl;
typedef SIcon           LLIconCtrl;
typedef SCombo          LLComboBox;
typedef SRadio          LLRadioGroup;
typedef SSearchCombo    LLSearchComboBox;
typedef SList           LLScrollListCtrl;
typedef SList           FSScrollListCtrl;
typedef SIndicator      LLLoadingIndicator;

class FSFloaterSearch;
class FSSearchRemoteParcelInfoObserver;
class FSSearchGroupInfoObserver;

void fillSearchComboBox(LLSearchComboBox* search_combo);

// fsfloatersearch.h
struct SearchQuery
{
    // libcrystalfrost: LLInitParam::Block<SearchQuery> (category, query) read from the floater's key
    std::string category;
    std::string query;
    bool has_query = false;

    SearchQuery() {}
    explicit SearchQuery(const LLSD& key)
    {
        category = key["category"].asString();
        if (key.has("query"))
        {
            query = key["query"].asString();
            has_query = true;
        }
    }
    bool validateBlock() const { return true; }
};

///////////////////////////////
//       Search Panels       //
///////////////////////////////

class FSSearchPanelBase
{
public:
    // libcrystalfrost: the LLPanel parts the panels use: the window's widgets by "<panel>/<name>", the panel's name
    FSSearchPanelBase(FSFloaterSearch* floater, const std::string& name, const std::string& xml_file, WidgetSet* widgets)
        : mFloater(floater), mName(name), mXmlFile(xml_file), mWidgets(widgets) {}
    virtual ~FSSearchPanelBase() = default;
    virtual void focusDefaultElement() { }
    virtual bool postBuild() = 0;
    virtual void draw() {}

    const std::string& getName() const { return mName; }
    const std::string& getXmlFile() const { return mXmlFile; }
    std::string widgetName(const std::string& name) const { return mName + "/" + name; }

    template<class T> T* getChild(const std::string& name) { return mWidgets->get<T>(widgetName(name)); }
    // libcrystalfrost: the panel's XUI widgets are created in postBuild; findChild finds only those (null otherwise)
    template<class T> T* findChild(const std::string& name) { return mWidgets->find<T>(widgetName(name)); }
    LLView* getChildView(const std::string& name)
    {
        LLView* view = mWidgets->findCtrl(widgetName(name));
        return view ? view : mWidgets->get<LLView>(widgetName(name));
    }
    template<class F> void childSetAction(const std::string& name, F cb) { getChild<LLButton>(name)->setCommitCallback(cb); }
    void childSetValue(const std::string& name, const LLSD& value);
    LLSD childGetValue(const std::string& name);

protected:
    FSFloaterSearch* mFloater;
    std::string mName;
    std::string mXmlFile;
    WidgetSet* mWidgets;
};

class FSPanelSearchPeople : public FSSearchPanelBase
{
    LOG_CLASS(FSFloaterSearch);
public:
    FSPanelSearchPeople(FSFloaterSearch* floater, WidgetSet* widgets);
    static void processSearchReply(LLMessageSystem* msg, void**);

    void focusDefaultElement() override;
    bool postBuild() override;
    virtual ~FSPanelSearchPeople();

protected:
    const S32& getNumResultsReturned() const { return mNumResultsReturned; };
    const S32& getNumResultsReceived() const { return mResultsReceived; };

private:
    friend void test(const LLSD& in);

    void onBtnFind();
    void onSelectItem();
    void onBtnNext();
    void onBtnBack();

    void find();
    void resetSearch();
    S32  showNextButton(S32);

    const LLUUID& getQueryID() const { return mQueryID; }

    void onAvatarNameCallback(const LLUUID& id, const LLAvatarName& av_name);

    typedef boost::signals2::connection avatar_name_callback_connection_t;
    avatar_name_callback_connection_t mAvatarNameCallbackConnection;

    S32         mNumResultsReturned = 0;
    S32         mStartSearch;
    S32         mResultsReceived;
    LLSD        mResultsContent;
    LLUUID      mQueryID;

    LLSearchComboBox*       mSearchComboBox = nullptr;
    FSScrollListCtrl*       mSearchResults = nullptr;
};

class FSPanelSearchGroups : public FSSearchPanelBase
{
    LOG_CLASS(FSFloaterSearch);
public:
    FSPanelSearchGroups(FSFloaterSearch* floater, WidgetSet* widgets);
    static void processSearchReply(LLMessageSystem* msg, void**);

    void focusDefaultElement() override;
    bool postBuild() override;
    virtual ~FSPanelSearchGroups();

private:
    friend void test(const LLSD& in);

    void onBtnFind();
    void onSelectItem();
    void onBtnNext();
    void onBtnBack();

    void find();
    void resetSearch();
    S32  showNextButton(S32);

    const LLUUID& getQueryID() const { return mQueryID; }

    S32         mNumResultsReturned = 0;
    S32         mStartSearch;
    S32         mResultsReceived;
    LLSD        mResultsContent;
    LLUUID      mQueryID;

    LLSearchComboBox*   mSearchComboBox = nullptr;
    LLScrollListCtrl*   mSearchResults = nullptr;
};

class FSPanelSearchPlaces : public FSSearchPanelBase
{
    LOG_CLASS(FSFloaterSearch);
public:
    FSPanelSearchPlaces(FSFloaterSearch* floater, WidgetSet* widgets);
    static void processSearchReply(LLMessageSystem* msg, void**);

    void focusDefaultElement() override;
    bool postBuild() override;
    virtual ~FSPanelSearchPlaces();

private:
    friend void test(const LLSD& in);

    void onBtnFind();
    void onSelectItem();
    void onBtnNext();
    void onBtnBack();

    void find();
    void resetSearch();
    S32  showNextButton(S32);

    const LLUUID& getQueryID() const { return mQueryID; }

    S32         mNumResultsReturned = 0;
    S32         mStartSearch;
    S32         mResultsReceived;
    LLSD        mResultsContent;
    LLUUID      mQueryID;

    LLSearchComboBox*   mSearchComboBox = nullptr;
    LLScrollListCtrl*   mSearchResults = nullptr;
    LLComboBox*         mPlacesCategory = nullptr;
};

class FSPanelSearchLand : public FSSearchPanelBase
{
    LOG_CLASS(FSFloaterSearch);
public:
    FSPanelSearchLand(FSFloaterSearch* floater, WidgetSet* widgets);
    static void processSearchReply(LLMessageSystem* msg, void**);

    bool postBuild() override;
    virtual ~FSPanelSearchLand();

private:
    friend void test(const LLSD& in);

    void onBtnFind();
    void onSelectItem();
    void onBtnNext();
    void onBtnBack();

    void find();
    void resetSearch();
    S32  showNextButton(S32);

    const LLUUID& getQueryID() const { return mQueryID; }

    S32         mNumResultsReturned = 0;
    S32         mStartSearch;
    S32         mResultsReceived;
    LLSD        mResultsContent;
    LLUUID      mQueryID;

    LLLineEditor*       mPriceEditor = nullptr;
    LLLineEditor*       mAreaEditor = nullptr;
    LLScrollListCtrl*   mSearchResults = nullptr;
};

class FSPanelSearchClassifieds : public FSSearchPanelBase
{
    LOG_CLASS(FSFloaterSearch);
public:
    FSPanelSearchClassifieds(FSFloaterSearch* floater, WidgetSet* widgets);
    static void processSearchReply(LLMessageSystem* msg, void**);

    void focusDefaultElement() override;
    bool postBuild() override;
    virtual ~FSPanelSearchClassifieds();

private:
    friend void test(const LLSD& in);

    void onBtnFind();
    void onSelectItem();
    void onBtnNext();
    void onBtnBack();

    void find();
    void resetSearch();
    S32  showNextButton(S32);

    const LLUUID& getQueryID() const { return mQueryID; }

    S32         mNumResultsReturned = 0;
    S32         mStartSearch;
    S32         mResultsReceived;
    LLSD        mResultsContent;
    LLUUID      mQueryID;

    LLSearchComboBox*   mSearchComboBox = nullptr;
    LLScrollListCtrl*   mSearchResults = nullptr;
    LLComboBox*         mClassifiedsCategory = nullptr;
};

class FSPanelSearchEvents : public FSSearchPanelBase
{
    LOG_CLASS(FSFloaterSearch);
public:
    FSPanelSearchEvents(FSFloaterSearch* floater, WidgetSet* widgets);
    static void processSearchReply(LLMessageSystem* msg, void**);

    void focusDefaultElement() override;
    bool postBuild() override;
    virtual ~FSPanelSearchEvents();

private:
    friend void test(const LLSD& in);

    void onBtnFind();
    void onSelectItem();
    void onBtnNext();
    void onBtnBack();
    void onBtnTomorrow();
    void onBtnYesterday();
    void onBtnToday();

    void find();
    void setDay(S32 day);
    void onSearchModeChanged();
    void resetSearch();
    S32  showNextButton(S32);

    const LLUUID& getQueryID() const { return mQueryID; }

    S32         mNumResultsReturned = 0;
    S32         mResultsReceived;
    S32         mStartSearch;
    S32         mDay;
    LLSD        mResultsContent;
    LLUUID      mQueryID;

    LLSearchComboBox*   mSearchComboBox = nullptr;
    LLScrollListCtrl*   mSearchResults = nullptr;
    LLRadioGroup*       mEventsMode = nullptr;
};

class FSPanelSearchWeb : public FSSearchPanelBase
{
    LOG_CLASS(FSFloaterSearch);
public:
    FSPanelSearchWeb(FSFloaterSearch* floater, WidgetSet* widgets);
    bool postBuild() override;
    void loadURL(const SearchQuery &query);
    void focusDefaultElement() override;
    void draw() override;
    void resetFocusOnLoad() { mResetFocusOnLoad = true; }
    virtual ~FSPanelSearchWeb() {};

private:
    // libcrystalfrost: CF-PORT-NEXT(MEDIA): no embedded browser (LLMediaCtrl "webbrowser"); its URL is a text the renderer
    // shows with "open in the system browser" (the button "web_open": LLWeb::loadURLExternal)
    LLTextBox*   mWebBrowser = nullptr;
    LLSD         mCategoryPaths;
    bool         mResetFocusOnLoad;
};

// libcrystalfrost: LLTabContainer "ls_tabs": the panels in the XUI's order, the current one; selecting a tab commits
class FSSearchTabs
{
public:
    std::vector<FSSearchPanelBase*> mPanels;
    S32 mCurrent = -1;
    std::function<void()> mCommit;

    void setCommitCallback(std::function<void()> cb) { mCommit = cb; }
    FSSearchPanelBase* getCurrentPanel() const { return (mCurrent >= 0 && mCurrent < (S32)mPanels.size()) ? mPanels[mCurrent] : nullptr; }
    S32 getCurrentPanelIndex() const { return mCurrent; }
    FSSearchPanelBase* getPanelByName(std::string_view name) const
    {
        for (FSSearchPanelBase* panel : mPanels)
        {
            if (panel->getName() == name)
            {
                return panel;
            }
        }
        return nullptr;
    }
    bool selectTab(S32 which)
    {
        if (which < 0 || which >= (S32)mPanels.size())
        {
            return false;
        }
        mCurrent = which;
        if (mCommit)
        {
            mCommit();
        }
        return true;
    }
    bool selectFirstTab() { return selectTab(0); }
    bool selectTabPanel(FSSearchPanelBase* panel)
    {
        for (S32 i = 0; i < (S32)mPanels.size(); ++i)
        {
            if (mPanels[i] == panel)
            {
                return selectTab(i);
            }
        }
        return false;
    }
    bool selectTabByName(const std::string& name) { return selectTabPanel(getPanelByName(name)); }
};

class FSFloaterSearch : public ModelWindow
{
    LOG_CLASS(FSFloaterSearch);
public:
    typedef enum e_search_category
    {
        SC_AVATAR,
        SC_GROUP,
        SC_PLACE,
        SC_CLASSIFIED
    }   ESearchCategory;

    FSFloaterSearch(const LLSD& key);
    ~FSFloaterSearch();
    void onOpen(const LLSD& key);
    bool postBuild();

    void avatarNameUpdatedCallback(const LLUUID& id, const LLAvatarName& av_name);
    void groupNameUpdatedCallback(const LLUUID& id, const std::string& name, bool is_group);
    void onSelectedItem(const LLUUID& selected_item, ESearchCategory type);
    void onSelectedEvent(const S32 selected_event);
    void displayParcelDetails(const LLParcelData& parcel_data);
    void displayClassifiedDetails(LLAvatarClassifiedInfo*& c_info);
    void displayAvatarDetails(LLAvatarData* avatar_data);
    void displayGroupDetails(LLGroupMgrGroupData*& group_data);
    bool displayEventDetails(LLEventInfo event);
    void displayEventParcelImage(const LLParcelData& parcel_data);
    void setLoadingProgress(bool started);

    template <class T>
    static T* getSearchPanel(std::string_view panel_name);

    // libcrystalfrost: the floater's parts the renderer drives
    static FSFloaterSearch* sInstance;
    void onClose(bool app_quitting);
    void closeFloater() override;
    void onAction(const LLSD& in);
    LLSD extraState() override;
    LLSD openMessage() override { return mOpenMessage; }
    void draw() override;
    LLSD mOpenMessage;
    std::string getString(const std::string& name, const LLStringUtil::format_map_t& args = LLStringUtil::format_map_t()) const
    {
        return cf::group::xuiString(FLOATER_XML, name, "", args);
    }
    template<class T> T* getChild(const std::string& name) { return mWidgets.get<T>(name); }
    LLView* getChildView(const std::string& name) { return mWidgets.get<LLView>(name); }
    template<class F> void childSetAction(const std::string& name, F cb) { getChild<LLButton>(name)->setCommitCallback(cb); }
    void childSetVisible(const std::string& name, bool visible) { getChildView(name)->setVisible(visible); }

private:
    friend void test(const LLSD& in);

    const LLUUID& getSelectedID() const { return mSelectedID; }
    LLVector3d  mParcelGlobal;
    LLUUID      mSelectedID;
    U32         mEventID = 0;
    bool        mHasSelection;

    void resetVerbs();
    void flushDetails();
    void setDetailsTabs(std::initializer_list<FSSearchPanelBase*> panels);
    LLSD        mDetailsTabs = LLSD::emptyArray();  // libcrystalfrost: the tab panels the shown details belong to
    void onBtnPeopleProfile();
    void onBtnPeopleIM();
    void onBtnPeopleFriend();
    void onBtnGroupProfile();
    void onBtnGroupChat();
    void onBtnGroupJoin();
    void onBtnEventReminder();
    void onBtnTeleport();
    void onBtnMap();

    void regionHandleCallback(U64 region_handle, LLVector3d pos_global);

    FSSearchRemoteParcelInfoObserver* mRemoteParcelObserver;
    FSSearchRemoteParcelInfoObserver* mRemoteParcelEventLocationObserver;
    LLAvatarPropertiesObserver* mAvatarPropertiesObserver;
    // libcrystalfrost: owned (Firestorm leaks one observer per group selection)
    std::unique_ptr<FSSearchGroupInfoObserver> mGroupPropertiesRequest;

    FSPanelSearchPeople*    mPanelPeople;
    FSPanelSearchGroups*    mPanelGroups;
    FSPanelSearchPlaces*    mPanelPlaces;
    FSPanelSearchEvents*    mPanelEvents;
    FSPanelSearchLand*      mPanelLand;
    FSPanelSearchClassifieds* mPanelClassifieds;
    FSPanelSearchWeb*       mPanelWeb;
    std::vector<std::unique_ptr<FSSearchPanelBase>> mOwnedPanels;   // libcrystalfrost

    LLView*         mDetailsPanel;
    LLTextEditor*   mDetailTitle;
    LLTextEditor*   mDetailDesc;
    LLTextEditor*   mDetailAux1;
    LLTextEditor*   mDetailAux2;
    LLTextEditor*   mDetailLocation;
    LLTextureCtrl*  mDetailSnapshot;
    LLTextureCtrl*  mDetailSnapshotParcel;
    LLIconCtrl*     mDetailMaturity;
    FSSearchTabs*   mTabContainer;
    FSSearchTabs    mTabs;                  // libcrystalfrost

    boost::signals2::connection mEventInfoConnection;
};

FSFloaterSearch* FSFloaterSearch::sInstance = nullptr;

namespace
{
    std::unique_ptr<FSFloaterSearch> sFloater;     // libcrystalfrost: LLFloaterReg's single instance of "search"
}

// libcrystalfrost: LLPanel::childSetValue / childGetValue on the model widgets
void FSSearchPanelBase::childSetValue(const std::string& name, const LLSD& value)
{
    WCtrl* ctrl = mWidgets->findCtrl(widgetName(name));
    if (WText* text = dynamic_cast<WText*>(ctrl))
    {
        text->setValue(value);
    }
    else if (WEditor* editor = dynamic_cast<WEditor*>(ctrl))
    {
        editor->setValue(value);
    }
    else if (WCheck* check = dynamic_cast<WCheck*>(ctrl))
    {
        check->setValue(value);
    }
    else if (SCombo* combo = dynamic_cast<SCombo*>(ctrl))
    {
        combo->setValue(value);
    }
}

LLSD FSSearchPanelBase::childGetValue(const std::string& name)
{
    WCtrl* ctrl = mWidgets->findCtrl(widgetName(name));
    if (WText* text = dynamic_cast<WText*>(ctrl))
    {
        return text->getValue();
    }
    if (WEditor* editor = dynamic_cast<WEditor*>(ctrl))
    {
        return editor->getValue();
    }
    if (WCheck* check = dynamic_cast<WCheck*>(ctrl))
    {
        return check->getValue();
    }
    if (SCombo* combo = dynamic_cast<SCombo*>(ctrl))
    {
        return combo->getValue();
    }
    return LLSD();
}

////////////////////////////////////////
//          Observer Classes          //
////////////////////////////////////////

class FSSearchRemoteParcelInfoObserver : public LLRemoteParcelInfoObserver
{
public:
    FSSearchRemoteParcelInfoObserver(FSFloaterSearch* floater, bool for_events) : LLRemoteParcelInfoObserver(),
        mParent(floater),
        mForEvents(for_events)
    {}

    ~FSSearchRemoteParcelInfoObserver()
    {
        // remove any in-flight observers
        std::set<LLUUID>::iterator it;
        for (it = mParcelIDs.begin(); it != mParcelIDs.end(); ++it)
        {
            const LLUUID &id = *it;
            LLRemoteParcelInfoProcessor::getInstance()->removeObserver(id, this);
        }
        mParcelIDs.clear();
    }

    /*virtual*/ void processParcelInfo(const LLParcelData& parcel_data)
    {
        if (mParent)
        {
            if (mForEvents)
            {
                mParent->displayEventParcelImage(parcel_data);
            }
            else
            {
                mParent->displayParcelDetails(parcel_data);
            }
        }
        mParcelIDs.erase(parcel_data.parcel_id);
        LLRemoteParcelInfoProcessor::getInstance()->removeObserver(parcel_data.parcel_id, this);
    }

    /*virtual*/ void setParcelID(const LLUUID& parcel_id)
    {
        if (!parcel_id.isNull())
        {
            mParcelIDs.insert(parcel_id);
            LLRemoteParcelInfoProcessor::getInstance()->addObserver(parcel_id, this);
            LLRemoteParcelInfoProcessor::getInstance()->sendParcelInfoRequest(parcel_id);
        }
    }

    /*virtual*/ void setErrorStatus(S32 status, const std::string& reason)
    {
        LL_WARNS("Search") << "Can't complete remote parcel request. Http Status: " << status << ". Reason : " << reason << LL_ENDL;
    }
private:
    std::set<LLUUID>    mParcelIDs;
    FSFloaterSearch*    mParent;
    bool                mForEvents;
};

///// Avatar Properties Observer /////

class FSSearchAvatarPropertiesObserver : public LLAvatarPropertiesObserver
{
public:
    FSSearchAvatarPropertiesObserver(FSFloaterSearch* floater) : LLAvatarPropertiesObserver(),
    mParent(floater)
    {}

    ~FSSearchAvatarPropertiesObserver()
    {
        // remove any in-flight observers
        std::set<LLUUID>::iterator it;
        for (it = mAvatarIDs.begin(); it != mAvatarIDs.end(); ++it)
        {
            const LLUUID &id = *it;
            LLAvatarPropertiesProcessor::getInstance()->removeObserver(id, this);
        }
        mAvatarIDs.clear();
    }

    void processProperties(void* data, EAvatarProcessorType type)
    {
        if (!data)
            return;

        if (APT_PROPERTIES == type)
        {
            LLAvatarData* avatar_data = static_cast<LLAvatarData*>(data);
            if (avatar_data)
            {
                mParent->displayAvatarDetails(avatar_data);
                LLAvatarPropertiesProcessor::getInstance()->removeObserver(avatar_data->avatar_id, this);
            }
        }
        else if (APT_PROPERTIES_LEGACY == type)
        {
            LLAvatarData avatar_data(*static_cast<LLAvatarLegacyData*>(data));
            mParent->displayAvatarDetails(&avatar_data);
            LLAvatarPropertiesProcessor::getInstance()->removeObserver(avatar_data.avatar_id, this);
        }
        if (APT_CLASSIFIED_INFO == type)
        {
            LLAvatarClassifiedInfo* c_info = static_cast<LLAvatarClassifiedInfo*>(data);
            if (c_info)
            {
                mParent->displayClassifiedDetails(c_info);
                LLAvatarPropertiesProcessor::getInstance()->removeObserver(c_info->classified_id, this);
                std::string url = gAgent.getRegionCapability("SearchStatRequest");
                if (!url.empty())
                {
                    LL_INFOS("Search") << "Classified stat request via capability" << LL_ENDL;
                    LLSD body;
                    body["classified_id"] = c_info->classified_id;
                    // libcrystalfrost: cf::http::callbackHttpPost (the User-Agent); LLPanelProfileClassified's handler
                    // lives in the profile model (port/cf_profile_model.h)
                    const LLUUID classified_id = c_info->classified_id;
                    cf::http::callbackHttpPost(url, body, [classified_id](const LLSD& result)
                    {
                        cf::profile::classifiedSearchStatResponse(classified_id, result);
                    });
                }
            }
        }
    }
private:
    std::set<LLUUID>    mAvatarIDs;
    FSFloaterSearch*    mParent;
};

///// Group Info Observer /////

class FSSearchGroupInfoObserver : public LLGroupMgrObserver
{
public:
    FSSearchGroupInfoObserver(const LLUUID& group_id, FSFloaterSearch* parent) :
    LLGroupMgrObserver(group_id),
    mParent(parent)
    {
        LLGroupMgr* groupmgr = LLGroupMgr::getInstance();
        if (!group_id.isNull() && groupmgr)
        {
            groupmgr->addObserver(this);
            mID = group_id;
            groupmgr->sendGroupPropertiesRequest(group_id);
        }
    }

    ~FSSearchGroupInfoObserver()
    {
        LLGroupMgr::getInstance()->removeObserver(this);
    }

    void changed(LLGroupChange gc)
    {
        if (gc == GC_PROPERTIES)
        {
            LLGroupMgrGroupData* group_data = LLGroupMgr::getInstance()->getGroupData(mID);
            mParent->displayGroupDetails(group_data);
            LLGroupMgr::getInstance()->removeObserver(this);
        }
    }
private:
    FSFloaterSearch*    mParent;
    LLUUID              mID;
};

///// Silly Classified Clickthrough Class /////
// fsdispatchclassifiedclickthrough.h: "classifiedclickthrough"
// strings[0] = classified_id
// strings[1] = teleport_clicks
// strings[2] = map_clicks
// strings[3] = profile_clicks
class FSDispatchClassifiedClickThrough : public LLDispatchHandler
{
public:
    virtual bool operator()(
        const LLDispatcher* dispatcher,
        const std::string& key,
        const LLUUID& invoice,
        const sparam_t& strings)
    {
        if (strings.size() != 4) return false;
        LLUUID classified_id(strings[0]);
        S32 teleport_clicks = atoi(strings[1].c_str());
        S32 map_clicks = atoi(strings[2].c_str());
        S32 profile_clicks = atoi(strings[3].c_str());

        // libcrystalfrost: LLPanelProfileClassified::setClickThrough (port/cf_profile_model.h)
        cf::profile::classifiedSetClickThrough(
            classified_id, teleport_clicks, map_clicks, profile_clicks, false);

        return true;
    }
};
static FSDispatchClassifiedClickThrough sClassifiedClickThrough;

////////////////////////////////////////
//         The floater itself         //
////////////////////////////////////////

FSFloaterSearch::FSFloaterSearch(const LLSD& key)
:   ModelWindow(CHANNEL, LLSD::emptyMap())
{
    mRemoteParcelObserver = new FSSearchRemoteParcelInfoObserver(this, false);
    mRemoteParcelEventLocationObserver = new FSSearchRemoteParcelInfoObserver(this, true);
    mAvatarPropertiesObserver = new FSSearchAvatarPropertiesObserver(this);
    setTitle(cf::group::xuiTitle(FLOATER_XML));
}

FSFloaterSearch::~FSFloaterSearch()
{
    if (sInstance == this)
    {
        sInstance = nullptr;
    }
    if (mEventInfoConnection.connected())
    {
        mEventInfoConnection.disconnect();
    }
    mGroupPropertiesRequest.reset();
    delete mRemoteParcelObserver;
    delete mRemoteParcelEventLocationObserver;
    delete mAvatarPropertiesObserver;
    gGenericDispatcher.addHandler("classifiedclickthrough", nullptr);
}

// virtual
void FSFloaterSearch::onOpen(const LLSD& key)
{
    SearchQuery p(key);
    mPanelWeb->loadURL(p);
    // CF-DEVIATION: the renderer owns the shown tab. Firestorm selects the web tab for a query and the groups tab for
    // {tab: "groups"} here; the "open" message carries that request as data (has_query, category) and the renderer
    // picks its tab. Every tab's search editor asks for the keyboard; the renderer focuses the one on its tab.
    for (FSSearchPanelBase* panel : mTabs.mPanels)
    {
        panel->focusDefaultElement();
    }

    if (mEventInfoConnection.connected())
    {
        mEventInfoConnection.disconnect();  // libcrystalfrost: onOpen runs again for an open floater (showInstance)
    }
    mEventInfoConnection = gEventNotifier.setEventInfoCallback(boost::bind(&FSFloaterSearch::displayEventDetails, this, _1));
}

//virtual
void FSFloaterSearch::onClose(bool app_quitting)
{
    // CF-DEVIATION: FSLastSearchTab is the renderer's (it remembers its own tab); not written here

    if (mEventInfoConnection.connected())
    {
        mEventInfoConnection.disconnect();
    }
}

void FSFloaterSearch::closeFloater()
{
    // libcrystalfrost: LLFloater::closeFloater -> onClose, then the floater is destroyed (removed in the next flush)
    if (isDead())
    {
        return;
    }
    onClose(false);
    ModelWindow::closeFloater();
}

bool FSFloaterSearch::postBuild()
{
    // libcrystalfrost: the floater's and the panels' widgets, with the types Firestorm's XUI gives them (created first:
    // the model widgets are created on first use with the type asked)
    for (const char* name : { "people_profile_btn", "people_message_btn", "people_friend_btn", "group_profile_btn",
                              "group_message_btn", "group_join_btn", "event_reminder_btn", "teleport_btn", "map_btn" })
    {
        getChild<LLButton>(name)->setLabel(cf::group::xuiLabel(FLOATER_XML, name));
    }
    getChild<LLView>("panel_ls_details");
    for (const char* name : { "title", "desc", "aux1", "aux2", "location" })
    {
        getChild<LLTextEditor>(name)->setParseURLs(true);
        getChild<LLTextEditor>(name)->setEnabled(false);   // read only
    }
    getChild<LLTextureCtrl>("snapshot");
    getChild<LLTextureCtrl>("snapshot_parcel");
    getChild<LLIconCtrl>("maturity_icon");
    getChild<LLLoadingIndicator>("loading")->setVisible(false);

    childSetAction("people_profile_btn", boost::bind(&FSFloaterSearch::onBtnPeopleProfile, this));
    childSetAction("people_message_btn", boost::bind(&FSFloaterSearch::onBtnPeopleIM, this));
    childSetAction("people_friend_btn", boost::bind(&FSFloaterSearch::onBtnPeopleFriend, this));
    childSetAction("group_profile_btn", boost::bind(&FSFloaterSearch::onBtnGroupProfile, this));
    childSetAction("group_message_btn", boost::bind(&FSFloaterSearch::onBtnGroupChat, this));
    childSetAction("group_join_btn", boost::bind(&FSFloaterSearch::onBtnGroupJoin, this));
    childSetAction("event_reminder_btn", boost::bind(&FSFloaterSearch::onBtnEventReminder, this));
    childSetAction("teleport_btn", boost::bind(&FSFloaterSearch::onBtnTeleport, this));
    childSetAction("map_btn", boost::bind(&FSFloaterSearch::onBtnMap, this));
    resetVerbs();

    // libcrystalfrost: the tab panels (LLPanelInjector, the XUI's tab order) and their postBuild
    mPanelWeb           = new FSPanelSearchWeb(this, &mWidgets);
    mPanelPeople        = new FSPanelSearchPeople(this, &mWidgets);
    mPanelGroups        = new FSPanelSearchGroups(this, &mWidgets);
    mPanelPlaces        = new FSPanelSearchPlaces(this, &mWidgets);
    mPanelLand          = new FSPanelSearchLand(this, &mWidgets);
    mPanelEvents        = new FSPanelSearchEvents(this, &mWidgets);
    mPanelClassifieds   = new FSPanelSearchClassifieds(this, &mWidgets);
    for (FSSearchPanelBase* panel : std::initializer_list<FSSearchPanelBase*>{ mPanelWeb, mPanelPeople, mPanelGroups,
                                                                             mPanelPlaces, mPanelLand, mPanelEvents,
                                                                             mPanelClassifieds })
    {
        mOwnedPanels.emplace_back(panel);
        mTabs.mPanels.push_back(panel);
        panel->postBuild();
    }

    mDetailsPanel =     getChild<LLView>("panel_ls_details");
    mDetailTitle =      getChild<LLTextEditor>("title");
    mDetailDesc =       getChild<LLTextEditor>("desc");
    mDetailAux1 =       getChild<LLTextEditor>("aux1");
    mDetailAux2 =       getChild<LLTextEditor>("aux2");
    mDetailLocation =   getChild<LLTextEditor>("location");
    mDetailSnapshot =   getChild<LLTextureCtrl>("snapshot");
    mDetailSnapshotParcel = getChild<LLTextureCtrl>("snapshot_parcel");
    mDetailMaturity =   getChild<LLIconCtrl>("maturity_icon");
    mTabContainer =     &mTabs;

    // CF-DEVIATION: no tab commit callback: the renderer owns the shown tab and never reports it. onTabChange's
    // snapshot choice follows the details' own category instead (setDetailsTabs), the details pane's hiding on the
    // web tab is the renderer's.

    flushDetails();

    mDetailsPanel->setVisible(false);

    mHasSelection = false;

    // CF-DEVIATION: FSLastSearchTab (the tab restored on open) is applied by the renderer

    return true;
}

// CF-DEVIATION: Firestorm's onTabChange (unused: the renderer owns the tab). Its web-tab and people-tab details
// visibility is the renderer's rule; its snapshot choice is made for the tabs the shown details belong to.
void FSFloaterSearch::setDetailsTabs(std::initializer_list<FSSearchPanelBase*> panels)
{
    mDetailsTabs = LLSD::emptyArray();
    for (FSSearchPanelBase* panel : panels)
    {
        mDetailsTabs.append(panel->getName());
    }
    FSSearchPanelBase* active_panel = *panels.begin();

    if (active_panel == mPanelPeople || active_panel == mPanelGroups)
    {
        mDetailSnapshotParcel->setVisible(false);
        mDetailSnapshot->setVisible(true);
    }
    else if (active_panel == mPanelPlaces || active_panel == mPanelLand ||
        active_panel == mPanelEvents || active_panel == mPanelClassifieds)
    {
        mDetailSnapshot->setVisible(false);
        mDetailSnapshotParcel->setVisible(true);
    }
}

//static
template <class T>
T* FSFloaterSearch::getSearchPanel(std::string_view panel_name)
{
    // libcrystalfrost: LLFloaterReg::findTypedInstance<FSFloaterSearch>("search")
    FSFloaterSearch* search_instance = sInstance;
    if (search_instance && search_instance->mTabContainer)
    {
        return dynamic_cast<T*>(search_instance->mTabContainer->getPanelByName(panel_name));
    }
    else
    {
        return nullptr;
    }
}

void FSFloaterSearch::onSelectedItem(const LLUUID& selected_item, ESearchCategory type)
{
    if (!selected_item.isNull())
    {
        mSelectedID = selected_item;
        resetVerbs();
        flushDetails();
        switch (type)
        {
            case SC_AVATAR:
                LLAvatarPropertiesProcessor::getInstance()->addObserver(selected_item, mAvatarPropertiesObserver);
                if (!gAgent.getRegionCapability("AgentProfile").empty())
                LLAvatarPropertiesProcessor::getInstance()->sendAvatarPropertiesRequest(selected_item);
                else
                    LLAvatarPropertiesProcessor::getInstance()->sendAvatarLegacyPropertiesRequest(selected_item);
                break;
            case SC_GROUP:
                mGroupPropertiesRequest.reset(new FSSearchGroupInfoObserver(selected_item, this));
                break;
            case SC_PLACE:
                mRemoteParcelObserver->setParcelID(selected_item);
                break;
            case SC_CLASSIFIED:
                LLAvatarPropertiesProcessor::getInstance()->addObserver(selected_item, mAvatarPropertiesObserver);
                LLAvatarPropertiesProcessor::getInstance()->sendClassifiedInfoRequest(selected_item);
                gGenericDispatcher.addHandler("classifiedclickthrough", &sClassifiedClickThrough);
                break;
        }
        setLoadingProgress(true);
    }
}

void FSFloaterSearch::onSelectedEvent(const S32 selected_event)
{
    resetVerbs();
    flushDetails();
    mEventID = selected_event;

    gMessageSystem->newMessageFast(_PREHASH_EventInfoRequest);
    gMessageSystem->nextBlockFast(_PREHASH_AgentData);
    gMessageSystem->addUUIDFast(_PREHASH_AgentID, gAgentID);
    gMessageSystem->addUUIDFast(_PREHASH_SessionID, gAgentSessionID);
    gMessageSystem->nextBlockFast(_PREHASH_EventData);
    gMessageSystem->addU32Fast(_PREHASH_EventID, selected_event);
    gAgent.sendReliableMessage();
}

void FSFloaterSearch::displayParcelDetails(const LLParcelData& parcel_data)
{
    S32 region_x;
    S32 region_y;
    S32 region_z;
    region_x = ll_round(parcel_data.global_x) % REGION_WIDTH_UNITS;
    region_y = ll_round(parcel_data.global_y) % REGION_WIDTH_UNITS;
    region_z = ll_round(parcel_data.global_z);
    // HACK: Flag 0x2 == adult region,
    // Flag 0x1 == mature region, otherwise assume PG
    if (parcel_data.flags & 0x2)
    {
        mDetailMaturity->setValue("Parcel_R_Dark");
    }
    else if (parcel_data.flags & 0x1)
    {
        mDetailMaturity->setValue("Parcel_M_Dark");
    }
    else
    {
        mDetailMaturity->setValue("Parcel_PG_Dark");
    }

    LLStringUtil::format_map_t map;
    map["DWELL"] = llformat("%.0f", (F64)parcel_data.dwell);
    map["AREA"] = llformat("%d m²", parcel_data.actual_area);
    map["LOCATION"] = llformat("%s (%d, %d, %d)", parcel_data.sim_name.c_str(), region_x, region_y, region_z);

    mParcelGlobal = LLVector3d(parcel_data.global_x, parcel_data.global_y, parcel_data.global_z);
    // CF-DEVIATION: shown whatever the tab; the renderer shows the details on the tabs they belong to
    mDetailsPanel->setVisible(true);
    setDetailsTabs({ mPanelPlaces, mPanelLand });
    mHasSelection = true;
    mDetailMaturity->setVisible(true);
    mDetailTitle->setValue(parcel_data.name);
    mDetailDesc->setValue(parcel_data.desc);
    mDetailAux1->setValue(getString("string.traffic", map));
    mDetailAux2->setValue(getString("string.area", map));
    mDetailLocation->setValue(getString("string.location", map));
    mDetailSnapshotParcel->setValue(parcel_data.snapshot_id);
    childSetVisible("teleport_btn", true);
    childSetVisible("map_btn", true);
    setLoadingProgress(false);
}

void FSFloaterSearch::displayAvatarDetails(LLAvatarData* avatar_data)
{
    if (avatar_data)
    {
        LLStringUtil::format_map_t map;
        map["AGE"] = LLDateUtil::ageFromDate(avatar_data->born_on, LLDate::now());
        if (avatar_data->partner_id.notNull())
        {
            map["PARTNER"] = LLSLURL("agent", avatar_data->partner_id, "inspect").getSLURLString();
            mDetailAux2->setValue(getString("string.partner", map));
        }

        // CF-DEVIATION: shown whatever the tab; the renderer shows the details on the tabs they belong to
        mDetailsPanel->setVisible(true);
        setDetailsTabs({ mPanelPeople });
        mHasSelection = true;
        mDetailTitle->setValue(LLTrans::getString("LoadingData"));
        mDetailDesc->setValue(avatar_data->about_text);
        mDetailSnapshot->setValue(avatar_data->image_id);
        mDetailAux1->setValue(avatar_data->hide_age ? "" : getString("string.age", map));
        LLAvatarNameCache::get(avatar_data->avatar_id, boost::bind(&FSFloaterSearch::avatarNameUpdatedCallback,this, _1, _2));
        childSetVisible("people_profile_btn", true);
        childSetVisible("people_message_btn", true);
        childSetVisible("people_friend_btn", true);
        getChildView("people_friend_btn")->setEnabled(!LLAvatarActions::isFriend(avatar_data->avatar_id));
    }
}

void FSFloaterSearch::displayGroupDetails(LLGroupMgrGroupData*& group_data)
{
    if (group_data)
    {
        LLStringUtil::format_map_t map;
        map["MEMBER_COUNT"] = llformat("%d",group_data->mMemberCount);
        map["FOUNDER"] = LLSLURL("agent", group_data->mFounderID, "inspect").getSLURLString();

        // CF-DEVIATION: shown whatever the tab; the renderer shows the details on the tabs they belong to
        mDetailsPanel->setVisible(true);
        setDetailsTabs({ mPanelGroups });
        mHasSelection = true;
        mDetailTitle->setValue(LLTrans::getString("LoadingData"));
        mDetailDesc->setValue(group_data->mCharter);
        mDetailSnapshot->setValue(group_data->mInsigniaID);
        mDetailAux1->setValue(getString("string.members", map));
        mDetailAux2->setValue(getString("string.founder", map));
        LLGroupData agent_gdatap;
        bool is_member = gAgent.getGroupData(getSelectedID(),agent_gdatap) || gAgent.isGodlike();
        bool join_btn_enabled = !is_member && group_data->mOpenEnrollment;
        childSetVisible("group_profile_btn", true);
        childSetVisible("group_message_btn", true);
        childSetVisible("group_join_btn", true);
        getChildView("group_join_btn")->setEnabled(join_btn_enabled);
        getChildView("group_message_btn")->setEnabled(is_member);
        gCacheName->getGroup(getSelectedID(), boost::bind(&FSFloaterSearch::groupNameUpdatedCallback, this, _1, _2, _3));
    }
}

void FSFloaterSearch::displayClassifiedDetails(LLAvatarClassifiedInfo*& c_info)
{
    if (c_info)
    {
        if (c_info->flags & CLASSIFIED_FLAG_MATURE)
        {
            mDetailMaturity->setValue("Parcel_M_Dark");
        }
        else
        {
            mDetailMaturity->setValue("Parcel_PG_Dark");
        }

        LLStringUtil::format_map_t map;
        map["LISTING_PRICE"] = llformat("L$%d", c_info->price_for_listing);
        map["SLURL"] = LLSLURL("parcel", c_info->parcel_id, "about").getSLURLString();

        // CF-DEVIATION: shown whatever the tab; the renderer shows the details on the tabs they belong to
        mDetailsPanel->setVisible(true);
        setDetailsTabs({ mPanelClassifieds });
        mHasSelection = true;
        mDetailMaturity->setVisible(true);
        mParcelGlobal = c_info->pos_global;
        mDetailTitle->setValue(c_info->name);
        mDetailDesc->setValue(c_info->description);
        mDetailSnapshotParcel->setValue(c_info->snapshot_id);
        mDetailAux1->setValue(getString("string.listing_price", map));
        mDetailLocation->setValue(getString("string.slurl", map));
        childSetVisible("teleport_btn", true);
        childSetVisible("map_btn", true);
        setLoadingProgress(false);
    }
}

bool FSFloaterSearch::displayEventDetails(LLEventInfo event)
{
    if (event.mID != mEventID)
        return false;

    switch (event.mEventFlags)
    {
        case EVENT_FLAG_ADULT:
            mDetailMaturity->setValue("Parcel_R_Dark");
            break;
        case EVENT_FLAG_MATURE:
            mDetailMaturity->setValue("Parcel_M_Dark");
            break;
        default:
            mDetailMaturity->setValue("Parcel_PG_Dark");
            break;
    }

    S32 region_x;
    S32 region_y;
    S32 region_z;
    region_x = (S64)ll_round(event.mPosGlobal.mdV[VX]) % REGION_WIDTH_UNITS;
    region_y = (S64)ll_round(event.mPosGlobal.mdV[VY]) % REGION_WIDTH_UNITS;
    region_z = (S32)ll_round(event.mPosGlobal.mdV[VZ]);
    LLStringUtil::format_map_t map;
    map["DURATION"] = llformat("%d:%.2d", event.mDuration / 60, event.mDuration % 60);
    map["LOCATION"] = llformat("%s (%d, %d, %d)", event.mSimName.c_str(), region_x, region_y, region_z);
    if (event.mHasCover)
    {
        map["COVERCHARGE"] = llformat("L$%d", event.mCover);
        mDetailAux2->setValue(getString("string.covercharge", map));
    }

    mParcelGlobal = event.mPosGlobal;
    mEventID = event.mID;
    // CF-DEVIATION: shown whatever the tab; the renderer shows the details on the tabs they belong to
    mDetailsPanel->setVisible(true);
    setDetailsTabs({ mPanelEvents });
    mHasSelection = true;
    mDetailMaturity->setVisible(true);
    mDetailTitle->setValue(event.mName);
    mDetailDesc->setValue(event.mDesc);
    mDetailAux1->setValue(getString("string.duration", map));
    mDetailLocation->setValue(getString("string.location", map));
    mDetailSnapshotParcel->setValue(LLUUID::null);
    childSetVisible("teleport_btn", true);
    childSetVisible("map_btn", true);
    childSetVisible("event_reminder_btn", true);

    LLWorldMapMessage::getInstance()->sendNamedRegionRequest(event.mSimName, boost::bind(&FSFloaterSearch::regionHandleCallback, this, _1, event.mPosGlobal), "", false);
    setLoadingProgress(false);

    return true;
}

void FSFloaterSearch::regionHandleCallback(U64 region_handle, LLVector3d pos_global)
{
    std::string url = gAgent.getRegionCapability("RemoteParcelRequest");
    if (!url.empty())
    {
        auto region_origin = from_region_handle(region_handle);
        LLVector3 pos_region(LLVector3(pos_global - region_origin));

        LLRemoteParcelInfoProcessor::getInstance()->requestRegionParcelInfo(url,
            LLUUID::null, pos_region, pos_global, mRemoteParcelEventLocationObserver->getObserverHandle());
    }
    else
    {
        setLoadingProgress(false);
    }
}

void FSFloaterSearch::displayEventParcelImage(const LLParcelData& parcel_data)
{
    mDetailSnapshotParcel->setValue(parcel_data.snapshot_id);
    setLoadingProgress(false);
}

void FSFloaterSearch::avatarNameUpdatedCallback(const LLUUID& id, const LLAvatarName& av_name)
{
    if (id == getSelectedID())
    {
        mDetailTitle->setValue(av_name.getCompleteName());
        setLoadingProgress(false);
    }
    // Otherwise possibly a request for an older selection, ignore it.
}

void FSFloaterSearch::groupNameUpdatedCallback(const LLUUID& id, const std::string& name, bool is_group)
{
    if (id == getSelectedID())
    {
        mDetailTitle->setValue( LLSD(name) );
        setLoadingProgress(false);
    }
    // Otherwise possibly a request for an older selection, ignore it.
}

void FSFloaterSearch::setLoadingProgress(bool started)
{
    LLLoadingIndicator* indicator = getChild<LLLoadingIndicator>("loading");

    indicator->setVisible(started);

    if (started)
    {
        indicator->start();
    }
    else
    {
        indicator->stop();
    }
}

void FSFloaterSearch::resetVerbs()
{
    childSetVisible("people_profile_btn", false);
    childSetVisible("people_message_btn", false);
    childSetVisible("people_friend_btn", false);
    childSetVisible("group_profile_btn", false);
    childSetVisible("group_message_btn", false);
    childSetVisible("group_join_btn", false);
    childSetVisible("event_reminder_btn", false);
    childSetVisible("teleport_btn", false);
    childSetVisible("map_btn", false);
}

void FSFloaterSearch::flushDetails()
{
    mDetailTitle->setValue("");
    mDetailDesc->setValue("");
    mDetailAux1->setValue("");
    mDetailAux2->setValue("");
    mDetailLocation->setValue("");
    mDetailSnapshot->setValue(LLSD());
    mDetailMaturity->setVisible(false);
    mParcelGlobal.setZero();
}

void FSFloaterSearch::onBtnPeopleProfile()
{
    LLAvatarActions::showProfile(getSelectedID());
}

void FSFloaterSearch::onBtnPeopleIM()
{
    LLAvatarActions::startIM(getSelectedID());
}

void FSFloaterSearch::onBtnPeopleFriend()
{
    LLAvatarActions::requestFriendshipDialog(getSelectedID());
}

void FSFloaterSearch::onBtnGroupProfile()
{
    LLGroupActions::show(getSelectedID());
}

void FSFloaterSearch::onBtnGroupChat()
{
    LLGroupActions::startIM(getSelectedID());
}

void FSFloaterSearch::onBtnGroupJoin()
{
    LLGroupActions::join(getSelectedID());
}

namespace
{
    // libcrystalfrost: a global position for the map's channel ([x, y, z] metres, port/cf_chat_model.h)
    LLSD posSD(const LLVector3d& pos)
    {
        LLSD p = LLSD::emptyArray();
        p.append(pos.mdV[VX]);
        p.append(pos.mdV[VY]);
        p.append(pos.mdV[VZ]);
        return p;
    }
}

void FSFloaterSearch::onBtnTeleport()
{
    if (!mParcelGlobal.isExactlyZero())
    {
        gAgent.teleportViaLocation(mParcelGlobal);
        // libcrystalfrost: LLFloaterWorldMap::getInstance()->trackLocation(mParcelGlobal) -> the map's tracking
        cf::chat::requestWindow("map", LLSD().with("kind", "track_location").with("pos", posSD(mParcelGlobal)));
        /// <FS:CR> What should we do when when we teleport? The default (1) is to close the floater,
        /// the user may elect to minimize the floater (2), or to do nothing (any other setting)
        static LLCachedControl<U32> teleport_action(gSavedSettings, "FSLegacySearchActionOnTeleport");
        if (teleport_action == 1)
        {
            closeFloater();
        }
        else if (teleport_action == 2)
        {
            setMinimized(true);
        }
    }
}

void FSFloaterSearch::onBtnMap()
{
    if (!mParcelGlobal.isExactlyZero())
    {
        // libcrystalfrost: LLFloaterWorldMap::getInstance()->trackLocation(mParcelGlobal);
        // LLFloaterReg::showInstance("world_map", "center"); -> the renderer's world map (channel "map")
        cf::chat::requestWindow("map", LLSD().with("kind", "show_location").with("pos", posSD(mParcelGlobal)));
    }
}

void FSFloaterSearch::onBtnEventReminder()
{
    gEventNotifier.add(mEventID);
}

// libcrystalfrost: the renderer's input
void FSFloaterSearch::onAction(const LLSD& in)
{
    const std::string action = in["action"].asString();
    if (action == "close")
    {
        closeFloater();
        return;
    }
    if (action == "refresh")
    {
        forceRepublish();
        return;
    }
    applyInput(in);
}

LLSD FSFloaterSearch::extraState()
{
    LLSD extra;
    LLSD tabs = LLSD::emptyArray();
    for (FSSearchPanelBase* panel : mTabs.mPanels)
    {
        LLSD tab;
        tab["name"] = panel->getName();
        tab["label"] = cf::group::xuiLabel(FLOATER_XML, panel->getName());
        tabs.append(tab);
    }
    extra["tabs"] = tabs;
    extra["details_tabs"] = mDetailsTabs;
    // the search editors that asked for the keyboard (LLSearchComboBox::focusTextEntry)
    LLSD focus = LLSD::emptyArray();
    for (FSSearchPanelBase* panel : mTabs.mPanels)
    {
        for (const char* name : { "people_edit", "groups_edit", "places_edit", "events_edit", "classifieds_edit" })
        {
            if (SSearchCombo* combo = mWidgets.find<SSearchCombo>(panel->widgetName(name)))
            {
                if (combo->takeFocusRequest())
                {
                    focus.append(panel->widgetName(name));
                }
            }
        }
    }
    if (focus.size() > 0)
    {
        extra["focus"] = focus;
    }
    return extra;
}

void FSFloaterSearch::draw()
{
    // CF-DEVIATION: LLTabContainer draws its current panel; the renderer owns the tab, so every panel's draw runs
    for (FSSearchPanelBase* panel : mTabs.mPanels)
    {
        panel->draw();
    }
}

////////////////////////////////////////
//         People Search Panel        //
////////////////////////////////////////

// libcrystalfrost: static LLPanelInjector<FSPanelSearchPeople> t_panel_fs_search_people("panel_ls_people");

FSPanelSearchPeople::FSPanelSearchPeople(FSFloaterSearch* floater, WidgetSet* widgets)
: FSSearchPanelBase(floater, "panel_ls_people", "panel_fs_search_legacy_people.xml", widgets)
, mQueryID(nullptr)
, mStartSearch(0)
, mResultsReceived(0)
, mResultsContent()
, mAvatarNameCallbackConnection()
{
}

FSPanelSearchPeople::~FSPanelSearchPeople()
{
    if (mAvatarNameCallbackConnection.connected())
    {
        mAvatarNameCallbackConnection.disconnect();
    }
}

bool FSPanelSearchPeople::postBuild()
{
    // libcrystalfrost: the XUI's texts and columns
    getChild<LLTextBox>("search_text")->setText(cf::group::xuiLabel(mXmlFile, "search_text"));
    getChild<FSScrollListCtrl>("search_results_people")->setColumnOrder({ "icon", "username" });
    getChild<LLSearchComboBox>("people_edit");
    getChild<LLButton>("people_back")->setLabel(cf::group::xuiLabel(mXmlFile, "people_back"));
    getChild<LLButton>("people_next")->setLabel(cf::group::xuiLabel(mXmlFile, "people_next"));

    mSearchComboBox =   findChild<LLSearchComboBox>("people_edit");
    mSearchResults =    findChild<FSScrollListCtrl>("search_results_people");
    if (mSearchComboBox)
    {
        mSearchComboBox->setCommitCallback(boost::bind(&FSPanelSearchPeople::onBtnFind, this));
        fillSearchComboBox(mSearchComboBox);
    }
    if (mSearchResults)
    {
        mSearchResults->setCommitCallback(boost::bind(&FSPanelSearchPeople::onSelectItem, this));
        mSearchResults->setEnabled(false);
        mSearchResults->setCommentText(LLTrans::getString("no_results"));
        // CF-CUT(UI): mSearchResults->setContextMenu(&gFSAvatarSearchMenu) (the renderer's name menu)
    }

    childSetAction("people_next", boost::bind(&FSPanelSearchPeople::onBtnNext, this));
    childSetAction("people_back", boost::bind(&FSPanelSearchPeople::onBtnBack, this));
    getChildView("people_next")->setEnabled(false);
    getChildView("people_back")->setEnabled(false);

    return true;
}

void FSPanelSearchPeople::focusDefaultElement()
{
    mSearchComboBox->focusTextEntry();
}

void FSPanelSearchPeople::find()
{
    std::string text = mSearchComboBox->getSimple();
    boost::trim(text);
    if (text.size() <= MIN_SEARCH_STRING_SIZE)
    {
        mSearchResults->setCommentText(LLTrans::getString("search_short"));
        return;
    }

    if (LLUUID::validate(text))
    {
        LLUUID id(text);

        mSearchResults->deleteAllItems();
        mSearchResults->setCommentText(LLTrans::getString("searching"));
        mResultsReceived = 0;
        mNumResultsReturned = 0;

        if (mAvatarNameCallbackConnection.connected())
        {
            mAvatarNameCallbackConnection.disconnect();
        }
        mAvatarNameCallbackConnection = LLAvatarNameCache::get(id, boost::bind(&FSPanelSearchPeople::onAvatarNameCallback, this, _1, _2));

        return;
    }

    LLStringUtil::replaceChar(text, '.', ' ');

    mResultsReceived = 0;
    if (mQueryID.notNull())
    {
        mQueryID.setNull();
    }
    mQueryID.generate();

    if (mStartSearch < 0)
    {
        mStartSearch = 0;
    }

    gMessageSystem->newMessage("DirFindQuery");
    gMessageSystem->nextBlock("AgentData");
    gMessageSystem->addUUID("AgentID", gAgentID);
    gMessageSystem->addUUID("SessionID", gAgentSessionID);
    gMessageSystem->nextBlock("QueryData");
    gMessageSystem->addUUID("QueryID", getQueryID());
    gMessageSystem->addString("QueryText", text);
    gMessageSystem->addU32("QueryFlags", DFQ_PEOPLE);
    gMessageSystem->addS32("QueryStart", mStartSearch);
    gAgent.sendReliableMessage();
    LL_DEBUGS("Search") << "Firing off search request: " << getQueryID() << LL_ENDL;

    mSearchResults->deleteAllItems();
    mSearchResults->setCommentText(LLTrans::getString("searching"));
    mNumResultsReturned = 0;
}

void FSPanelSearchPeople::onBtnFind()
{
    std::string text = mSearchComboBox->getSimple();
    if (!text.empty())
    {
        LLSearchHistory::getInstance()->addEntry(text);
    }

    resetSearch();

    find();
}

void FSPanelSearchPeople::onBtnNext()
{
    mStartSearch += RESULT_PAGE_SIZE;
    getChildView("people_back")->setEnabled(true);

    find();
}

void FSPanelSearchPeople::onBtnBack()
{
    mStartSearch -= RESULT_PAGE_SIZE;
    getChildView("people_back")->setEnabled(mStartSearch > 0);

    find();
}

void FSPanelSearchPeople::resetSearch()
{
    mStartSearch = 0;
    getChildView("people_back")->setEnabled(false);
    getChildView("people_next")->setEnabled(false);
}

S32 FSPanelSearchPeople::showNextButton(S32 rows)
{
    bool show_next_button = (mResultsReceived > RESULT_PAGE_SIZE);
    getChildView("people_next")->setEnabled(show_next_button);
    if (show_next_button)
    {
        rows -= (mResultsReceived - RESULT_PAGE_SIZE);
    }
    return rows;
}

void FSPanelSearchPeople::onSelectItem()
{
    if (!mSearchResults)
    {
        return;
    }
    FSFloaterSearch* search_instance = FSFloaterSearch::sInstance;  // libcrystalfrost: LLFloaterReg::findTypedInstance
    if (search_instance)
    {
        search_instance->FSFloaterSearch::onSelectedItem(mSearchResults->getSelectedValue(), FSFloaterSearch::SC_AVATAR);
    }
}

// static
void FSPanelSearchPeople::processSearchReply(LLMessageSystem* msg, void**)
{
    LLUUID query_id;
    std::string first_name;
    std::string last_name;
    LLUUID agent_id;

    msg->getUUIDFast(_PREHASH_QueryData,    _PREHASH_QueryID,   query_id);
    msg->getUUIDFast(_PREHASH_AgentData,    _PREHASH_AgentID,   agent_id);

    // This result is not for us.
    if (agent_id != gAgentID)
    {
        return;
    }
    LL_DEBUGS("Search") << "received search results - QueryID: " << query_id << " AgentID: " << agent_id << LL_ENDL;

    FSPanelSearchPeople* self = FSFloaterSearch::getSearchPanel<FSPanelSearchPeople>("panel_ls_people");

    // floater is closed or these are not results from our last request
    if (!self || query_id != self->getQueryID())
    {
        return;
    }

    LLScrollListCtrl* search_results = self->getChild<LLScrollListCtrl>("search_results_people");

    if (self->mNumResultsReturned++ == 0)
    {
        search_results->deleteAllItems();
    }

    // Check for status messages
    if (msg->getNumberOfBlocks("StatusData"))
    {
        U32 status;
        msg->getU32("StatusData", "Status", status);
        if (status & STATUS_SEARCH_PLACES_FOUNDNONE)
        {
            LLStringUtil::format_map_t map;
            map["[TEXT]"] = self->childGetValue("people_edit").asString();
            search_results->setEnabled(false);
            search_results->setCommentText(LLTrans::getString("not_found", map));
            return;
        }
        else if (status & STATUS_SEARCH_PLACES_SHORTSTRING)
        {
            search_results->setEnabled(false);
            search_results->setCommentText(LLTrans::getString("search_short"));
            return;
        }
        else if (status & STATUS_SEARCH_PLACES_BANNEDWORD)
        {
            search_results->setEnabled(false);
            search_results->setCommentText(LLTrans::getString("search_banned"));
            return;
        }
        else if (status & STATUS_SEARCH_PLACES_SEARCHDISABLED)
        {
            search_results->setEnabled(false);
            search_results->setCommentText(LLTrans::getString("search_disabled"));
            return;
        }
    }

    bool found_one = false;
    S32 num_new_rows = msg->getNumberOfBlocksFast(_PREHASH_QueryReplies);
    if (num_new_rows == 0 && self->mResultsReceived == 0)
    {
        LLStringUtil::format_map_t map;
        map["[TEXT]"] = self->childGetValue("people_edit").asString();
        search_results->setEnabled(false);
        search_results->setCommentText(LLTrans::getString("not_found", map));
    }

    self->mResultsReceived += num_new_rows;
    num_new_rows = self->showNextButton(num_new_rows);

    for (S32 i = 0; i < num_new_rows; i++)
    {
        msg->getStringFast( _PREHASH_QueryReplies,  _PREHASH_FirstName, first_name, i);
        msg->getStringFast( _PREHASH_QueryReplies,  _PREHASH_LastName,  last_name, i);
        msg->getUUIDFast(   _PREHASH_QueryReplies,  _PREHASH_AgentID,   agent_id, i);
        //msg->getU8Fast(   _PREHASH_QueryReplies,  _PREHASH_Online,    online, i);

        if (agent_id.isNull())
        {
            LL_INFOS("Search") << "Null result returned for QueryID: " << query_id << LL_ENDL;
            LLStringUtil::format_map_t map;
            map["[TEXT]"] = self->childGetValue("people_edit").asString();
            search_results->setEnabled(false);
            search_results->setCommentText(LLTrans::getString("not_found", map));
        }
        else
        {
            LL_DEBUGS("Search") << "Got: " << first_name << " " << last_name << " AgentID: " << agent_id << LL_ENDL;
            search_results->setEnabled(true);
            found_one = true;

            std::string avatar_name;
            avatar_name = LLCacheName::buildFullName(first_name, last_name);

            LLSD content;
            LLSD element;

            element["id"] = agent_id;

            element["columns"][0]["column"] = "icon";
            element["columns"][0]["type"]   = "icon";
            element["columns"][0]["value"]  = "icon_avatar_offline.tga";

            element["columns"][1]["column"] = "username";
            element["columns"][1]["value"]  = avatar_name;

            content["name"] = avatar_name;

            search_results->addElement(element, ADD_BOTTOM);
            self->mResultsContent[agent_id.asString()] = content;
        }
    }
    if (found_one)
    {
        search_results->selectFirstItem();
        search_results->setFocus(true);
        self->onSelectItem();
    }
}

void FSPanelSearchPeople::onAvatarNameCallback(const LLUUID& id, const LLAvatarName& av_name)
{
    if (mAvatarNameCallbackConnection.connected())
    {
        mAvatarNameCallbackConnection.disconnect();
    }

    LLScrollListCtrl* search_results = getChild<LLScrollListCtrl>("search_results_people");

    if (av_name.getAccountName() != "(?\?\?).(?\?\?)")
    {
        LLSD content;
        LLSD data;
        data["id"] = id;

        data["columns"][0]["column"] = "icon";
        data["columns"][0]["type"] = "icon";
        data["columns"][0]["value"] = "icon_avatar_offline.tga";

        data["columns"][1]["name"] = "username";
        data["columns"][1]["value"] = av_name.getUserName();

        content["name"] = av_name.getUserName();

        search_results->addElement(data);

        mResultsContent[id.asString()] = content;
        mResultsReceived = 1;
        mNumResultsReturned = 1;

        search_results->setEnabled(true);
        search_results->selectFirstItem();
        search_results->setFocus(true);
        onSelectItem();
    }
    else
    {
        LLStringUtil::format_map_t map;
        map["[TEXT]"] = childGetValue("people_edit").asString();
        search_results->setEnabled(false);
        search_results->setCommentText(LLTrans::getString("not_found", map));
    }
}

////////////////////////////////////////
//         Groups Search Panel        //
////////////////////////////////////////

// libcrystalfrost: static LLPanelInjector<FSPanelSearchGroups> t_panel_fs_search_groups("panel_ls_groups");

FSPanelSearchGroups::FSPanelSearchGroups(FSFloaterSearch* floater, WidgetSet* widgets)
: FSSearchPanelBase(floater, "panel_ls_groups", "panel_fs_search_legacy_groups.xml", widgets)
, mQueryID(nullptr)
, mStartSearch(0)
, mResultsReceived(0)
, mResultsContent()
{
}

FSPanelSearchGroups::~FSPanelSearchGroups()
{
}

bool FSPanelSearchGroups::postBuild()
{
    // libcrystalfrost: the XUI's texts, columns and the maturity combo box (control_name FSSearchGroupMaturity)
    getChild<LLTextBox>("search_text")->setText(cf::group::xuiLabel(mXmlFile, "search_text"));
    getChild<LLScrollListCtrl>("search_results_groups")->setColumnOrder({ "icon", "group_name", "members", "score" });
    getChild<LLSearchComboBox>("groups_edit");
    getChild<LLButton>("groups_back")->setLabel(cf::group::xuiLabel(mXmlFile, "groups_back"));
    getChild<LLButton>("groups_next")->setLabel(cf::group::xuiLabel(mXmlFile, "groups_next"));
    getChild<LLComboBox>("groups_maturity")->addXuiItems(mXmlFile, "groups_maturity");
    mFloater->bindControl(widgetName("groups_maturity"), "FSSearchGroupMaturity");

    mSearchComboBox =   findChild<LLSearchComboBox>("groups_edit");
    mSearchResults =    findChild<LLScrollListCtrl>("search_results_groups");
    if (mSearchComboBox)
    {
        mSearchComboBox->setCommitCallback(boost::bind(&FSPanelSearchGroups::onBtnFind, this));
        fillSearchComboBox(mSearchComboBox);
    }
    if (mSearchResults)
    {
        mSearchResults->setCommitCallback(boost::bind(&FSPanelSearchGroups::onSelectItem, this));
        mSearchResults->setEnabled(false);
        mSearchResults->setCommentText(LLTrans::getString("no_results"));
    }

    childSetAction("groups_next", boost::bind(&FSPanelSearchGroups::onBtnNext, this));
    childSetAction("groups_back", boost::bind(&FSPanelSearchGroups::onBtnBack, this));
    getChildView("groups_next")->setEnabled(false);
    getChildView("groups_back")->setEnabled(false);

    return true;
}

void FSPanelSearchGroups::focusDefaultElement()
{
    mSearchComboBox->focusTextEntry();
}

void FSPanelSearchGroups::find()
{
    std::string text = filterShortWords(mSearchComboBox->getSimple());
    if (text.size() == 0)
    {
        mSearchResults->setCommentText(LLTrans::getString("search_short"));
        return;
    }

    static LLUICachedControl<U32> search_maturity("FSSearchGroupMaturity", SIM_ACCESS_PG);
    if (!search_maturity())
    {
        LLNotificationsUtil::add("NoContentToSearch");
        return;
    }

    U32 scope = DFQ_GROUPS;
    if (gAgent.wantsPGOnly())
    {
        scope |= DFQ_PG_SIMS_ONLY;
    }
    bool adult_enabled = gAgent.canAccessAdult();
    bool mature_enabled = gAgent.canAccessMature();
    if (search_maturity >= SIM_ACCESS_PG)
    {
        scope |= DFQ_INC_PG;
    }
    if (mature_enabled && search_maturity >= SIM_ACCESS_MATURE)
    {
        scope |= DFQ_INC_MATURE;
    }
    if (adult_enabled && search_maturity >= SIM_ACCESS_ADULT)
    {
        scope |= DFQ_INC_ADULT;
    }

    mResultsReceived = 0;
    if (mQueryID.notNull())
    {
        mQueryID.setNull();
    }
    mQueryID.generate();

    if (mStartSearch < 0)
    {
        mStartSearch = 0;
    }

    gMessageSystem->newMessage("DirFindQuery");
    gMessageSystem->nextBlock("AgentData");
    gMessageSystem->addUUID("AgentID", gAgentID);
    gMessageSystem->addUUID("SessionID", gAgentSessionID);
    gMessageSystem->nextBlock("QueryData");
    gMessageSystem->addUUID("QueryID", getQueryID());
    gMessageSystem->addString("QueryText", text);
    gMessageSystem->addU32("QueryFlags", scope);
    gMessageSystem->addS32("QueryStart", mStartSearch);
    gAgent.sendReliableMessage();
    LL_DEBUGS("Search") << "Firing off search request: " << getQueryID() << LL_ENDL;

    mSearchResults->deleteAllItems();
    mSearchResults->setCommentText(LLTrans::getString("searching"));
    mNumResultsReturned = 0;
}

void FSPanelSearchGroups::onBtnFind()
{
    std::string text = mSearchComboBox->getSimple();
    if (!text.empty())
    {
        LLSearchHistory::getInstance()->addEntry(text);
    }

    resetSearch();

    find();
}

void FSPanelSearchGroups::onBtnNext()
{
    mStartSearch += RESULT_PAGE_SIZE;
    getChildView("groups_back")->setEnabled(true);

    find();
}

void FSPanelSearchGroups::onBtnBack()
{
    mStartSearch -= RESULT_PAGE_SIZE;
    getChildView("groups_back")->setEnabled(mStartSearch > 0);

    find();
}

void FSPanelSearchGroups::resetSearch()
{
    mStartSearch = 0;
    getChildView("groups_back")->setEnabled(false);
    getChildView("groups_next")->setEnabled(false);
}

S32 FSPanelSearchGroups::showNextButton(S32 rows)
{
    bool show_next_button = (mResultsReceived > RESULT_PAGE_SIZE);
    getChildView("groups_next")->setEnabled(show_next_button);
    if (show_next_button)
    {
        rows -= (mResultsReceived - RESULT_PAGE_SIZE);
    }
    return rows;
}

void FSPanelSearchGroups::onSelectItem()
{
    if (!mSearchResults)
    {
        return;
    }
    FSFloaterSearch* search_instance = FSFloaterSearch::sInstance;  // libcrystalfrost: LLFloaterReg::findTypedInstance
    if (search_instance)
    {
        search_instance->FSFloaterSearch::onSelectedItem(mSearchResults->getSelectedValue(), FSFloaterSearch::SC_GROUP);
    }
}

// static
void FSPanelSearchGroups::processSearchReply(LLMessageSystem* msg, void**)
{
    LLUUID query_id;
    LLUUID group_id;
    LLUUID agent_id;
    std::string group_name;
    S32 members;
    F32 search_order;

    msg->getUUIDFast(   _PREHASH_QueryData, _PREHASH_QueryID,   query_id);
    msg->getUUIDFast(   _PREHASH_AgentData, _PREHASH_AgentID,   agent_id);

    // Not for us
    if (agent_id != gAgentID)
    {
        return;
    }
    LL_DEBUGS("Search") << "received directory request - QueryID: " << query_id << " AgentID: " << agent_id << LL_ENDL;

    FSPanelSearchGroups* self = FSFloaterSearch::getSearchPanel<FSPanelSearchGroups>("panel_ls_groups");

    // floater is closed or these are not results from our last request
    if (!self || query_id != self->mQueryID)
    {
        return;
    }

    LLScrollListCtrl* search_results = self->getChild<LLScrollListCtrl>("search_results_groups");

    // Clear "Searching" label on first results
    if (self->mNumResultsReturned++ == 0)
    {
        search_results->deleteAllItems();
    }

    // Check for status messages
    if (msg->getNumberOfBlocks("StatusData"))
    {
        U32 status;
        msg->getU32("StatusData", "Status", status);
        if (status & STATUS_SEARCH_PLACES_FOUNDNONE)
        {
            LLStringUtil::format_map_t map;
            map["[TEXT]"] = self->childGetValue("groups_edit").asString();
            search_results->setEnabled(false);
            search_results->setCommentText(LLTrans::getString("not_found", map));
            return;
        }
        else if(status & STATUS_SEARCH_PLACES_SHORTSTRING)
        {
            search_results->setEnabled(false);
            search_results->setCommentText(LLTrans::getString("search_short"));
            return;
        }
        else if (status & STATUS_SEARCH_PLACES_BANNEDWORD)
        {
            search_results->setEnabled(false);
            search_results->setCommentText(LLTrans::getString("search_banned"));
            return;
        }
        else if (status & STATUS_SEARCH_PLACES_SEARCHDISABLED)
        {
            search_results->setEnabled(false);
            search_results->setCommentText(LLTrans::getString("search_disabled"));
            return;
        }
    }

    bool found_one = false;
    S32 num_new_rows = msg->getNumberOfBlocksFast(_PREHASH_QueryReplies);
    if (num_new_rows == 0 && self->mResultsReceived == 0)
    {
        LLStringUtil::format_map_t map;
        map["[TEXT]"] = self->childGetValue("groups_edit").asString();
        search_results->setEnabled(false);
        search_results->setCommentText(LLTrans::getString("not_found", map));
    }

    self->mResultsReceived += num_new_rows;
    num_new_rows = self->showNextButton(num_new_rows);

    for (S32 i = 0; i < num_new_rows; i++)
    {
        msg->getUUIDFast(   _PREHASH_QueryReplies,  _PREHASH_GroupID,       group_id,   i);
        msg->getStringFast( _PREHASH_QueryReplies,  _PREHASH_GroupName,     group_name, i);
        msg->getS32Fast(    _PREHASH_QueryReplies,  _PREHASH_Members,       members,    i);
        msg->getF32Fast(    _PREHASH_QueryReplies,  _PREHASH_SearchOrder,   search_order,i);
        if (group_id.isNull())
        {
            LL_DEBUGS("Search") << "No results returned for QueryID: " << query_id << LL_ENDL;
            LLStringUtil::format_map_t map;
            map["[TEXT]"] = self->childGetValue("groups_edit").asString();
            search_results->setEnabled(false);
            search_results->setCommentText(LLTrans::getString("not_found", map));
        }
        else
        {
            LL_DEBUGS("Search") << "Got: " << group_name << " GroupID: " << group_id << LL_ENDL;
            search_results->setEnabled(true);
            found_one = true;

            LLSD content;
            LLSD element;

            element["id"] = group_id;

            element["columns"][0]["column"] = "icon";
            element["columns"][0]["type"]   = "icon";
            element["columns"][0]["value"]  = "Icon_Group";

            element["columns"][1]["column"] = "group_name";
            element["columns"][1]["value"]  = group_name;

            element["columns"][2]["column"] = "members";
            element["columns"][2]["value"]  = members;

            element["columns"][3]["column"] = "score";
            element["columns"][3]["value"]  = search_order;

            content["name"] = group_name;

            search_results->addElement(element, ADD_BOTTOM);
            self->mResultsContent[group_id.asString()] = content;
        }
    }
    if (found_one)
    {
        search_results->selectFirstItem();
        search_results->setFocus(true);
        self->onSelectItem();
    }
}

////////////////////////////////////////
//         Places Search Panel        //
////////////////////////////////////////

// libcrystalfrost: static LLPanelInjector<FSPanelSearchPlaces> t_panel_fs_search_places("panel_ls_places");

FSPanelSearchPlaces::FSPanelSearchPlaces(FSFloaterSearch* floater, WidgetSet* widgets)
: FSSearchPanelBase(floater, "panel_ls_places", "panel_fs_search_legacy_places.xml", widgets)
, mQueryID(nullptr)
, mStartSearch(0)
, mResultsReceived(0)
, mResultsContent()
{
    // libcrystalfrost: mCommitCallbackRegistrar.add("CommitSearch", ...): the XUI's "CommitSearch" widgets (below)
}

FSPanelSearchPlaces::~FSPanelSearchPlaces()
{
}

bool FSPanelSearchPlaces::postBuild()
{
    // libcrystalfrost: the XUI's texts, columns and its "CommitSearch" widgets (the maturity check boxes bound to
    // ShowPGSims / ShowMatureSims / ShowAdultSims, the category)
    getChild<LLTextBox>("search_text")->setText(cf::group::xuiLabel(mXmlFile, "search_text"));
    getChild<LLScrollListCtrl>("search_results_places")->setColumnOrder({ "icon", "place_name", "dwell" });
    getChild<LLSearchComboBox>("places_edit");
    getChild<LLButton>("places_back")->setLabel(cf::group::xuiLabel(mXmlFile, "places_back"));
    getChild<LLButton>("places_next")->setLabel(cf::group::xuiLabel(mXmlFile, "places_next"));
    getChild<LLComboBox>("places_category")->setCommitCallback(boost::bind(&FSPanelSearchPlaces::find, this));
    const std::pair<const char*, const char*> checks[] = { { "pg_all", "ShowPGSims" }, { "mature_all", "ShowMatureSims" },
                                                           { "adult_all", "ShowAdultSims" } };
    for (const auto& check : checks)
    {
        getChild<LLCheckBoxCtrl>(check.first)->setCommitCallback(boost::bind(&FSPanelSearchPlaces::find, this));
        mFloater->bindControl(widgetName(check.first), check.second);
    }

    mSearchComboBox =   findChild<LLSearchComboBox>("places_edit");
    mSearchResults =    findChild<LLScrollListCtrl>("search_results_places");
    mPlacesCategory =   findChild<LLComboBox>("places_category");
    if (mSearchComboBox)
    {
        mSearchComboBox->setCommitCallback(boost::bind(&FSPanelSearchPlaces::onBtnFind, this));
        fillSearchComboBox(mSearchComboBox);
    }
    if (mSearchResults)
    {
        mSearchResults->setCommitCallback(boost::bind(&FSPanelSearchPlaces::onSelectItem, this));
        mSearchResults->setEnabled(false);
        mSearchResults->setCommentText(LLTrans::getString("no_results"));
    }
    if (mPlacesCategory)
    {
        mPlacesCategory->add(LLTrans::getString("all_categories"), LLSD("any"));
        mPlacesCategory->addSeparator();
        for (int category = LLParcel::C_LINDEN; category < LLParcel::C_COUNT; category++)
        {
            LLParcel::ECategory eCategory = (LLParcel::ECategory)category;
            mPlacesCategory->add(LLTrans::getString(LLParcel::getCategoryUIString(eCategory)), LLParcel::getCategoryString(eCategory));
        }
        mPlacesCategory->selectFirstItem();     // libcrystalfrost: an LLComboBox shows its first item
    }
    childSetAction("places_next", boost::bind(&FSPanelSearchPlaces::onBtnNext, this));
    childSetAction("places_back", boost::bind(&FSPanelSearchPlaces::onBtnBack, this));
    getChildView("places_next")->setEnabled(false);
    getChildView("places_back")->setEnabled(false);

    return true;
}

void FSPanelSearchPlaces::focusDefaultElement()
{
    mSearchComboBox->focusTextEntry();
}

void FSPanelSearchPlaces::find()
{
    std::string text = filterShortWords(mSearchComboBox->getSimple());
    if (text.size() == 0)
    {
        mSearchResults->setCommentText(LLTrans::getString("search_short"));
        return;
    }

    static LLUICachedControl<bool> inc_pg("ShowPGSims", 1);
    static LLUICachedControl<bool> inc_mature("ShowMatureSims", 0);
    static LLUICachedControl<bool> inc_adult("ShowAdultSims", 0);
    if (!(inc_pg || inc_mature || inc_adult))
    {
        LLNotificationsUtil::add("NoContentToSearch");
        return;
    }
    S8 category;
    std::string category_string = mPlacesCategory->getSelectedValue();
    if (category_string == "any")
    {
        category = LLParcel::C_ANY;
    }
    else
    {
        category = LLParcel::getCategoryFromString(category_string);
    }
    U32 scope = 0;
    if (gAgent.wantsPGOnly())
    {
        scope |= DFQ_PG_SIMS_ONLY;
    }
    bool adult_enabled = gAgent.canAccessAdult();
    bool mature_enabled = gAgent.canAccessMature();
    if (inc_pg)
    {
        scope |= DFQ_INC_PG;
    }
    if (inc_mature && mature_enabled)
    {
        scope |= DFQ_INC_MATURE;
    }
    if (inc_adult && adult_enabled)
    {
        scope |= DFQ_INC_ADULT;
    }
    scope |= DFQ_DWELL_SORT;

    mResultsReceived = 0;
    if (mQueryID.notNull())
    {
        mQueryID.setNull();
    }
    mQueryID.generate();

    if (mStartSearch < 0)
    {
        mStartSearch = 0;
    }

    gMessageSystem->newMessage("DirPlacesQuery");
    gMessageSystem->nextBlock("AgentData");
    gMessageSystem->addUUID("AgentID", gAgentID);
    gMessageSystem->addUUID("SessionID", gAgentSessionID);
    gMessageSystem->nextBlock("QueryData");
    gMessageSystem->addUUID("QueryID", getQueryID());
    gMessageSystem->addString("QueryText", text);
    gMessageSystem->addU32("QueryFlags", scope);
    gMessageSystem->addS8("Category", category);
    // TODO: Search filter by region name.
    gMessageSystem->addString("SimName", "");
    gMessageSystem->addS32("QueryStart", mStartSearch);
    gAgent.sendReliableMessage();
    LL_DEBUGS("Search") << "Firing off places search request: " << getQueryID() << LL_ENDL;

    mSearchResults->deleteAllItems();
    mSearchResults->setCommentText(LLTrans::getString("searching"));
    mNumResultsReturned = 0;
}

void FSPanelSearchPlaces::onBtnFind()
{
    std::string text = mSearchComboBox->getSimple();
    if (!text.empty())
    {
        LLSearchHistory::getInstance()->addEntry(text);
    }

    resetSearch();

    find();
}

void FSPanelSearchPlaces::onBtnNext()
{
    mStartSearch += RESULT_PAGE_SIZE;
    getChildView("places_back")->setEnabled(true);

    find();
}

void FSPanelSearchPlaces::onBtnBack()
{
    mStartSearch -= RESULT_PAGE_SIZE;
    getChildView("places_back")->setEnabled(mStartSearch > 0);

    find();
}

void FSPanelSearchPlaces::resetSearch()
{
    mStartSearch = 0;
    getChildView("places_back")->setEnabled(false);
    getChildView("places_next")->setEnabled(false);
}

S32 FSPanelSearchPlaces::showNextButton(S32 rows)
{
    bool show_next_button = (mResultsReceived > RESULT_PAGE_SIZE);
    getChildView("places_next")->setEnabled(show_next_button);
    if (show_next_button)
    {
        rows -= (mResultsReceived - RESULT_PAGE_SIZE);
    }
    return rows;
}

void FSPanelSearchPlaces::onSelectItem()
{
    if (!mSearchResults)
    {
        return;
    }
    FSFloaterSearch* search_instance = FSFloaterSearch::sInstance;  // libcrystalfrost: LLFloaterReg::findTypedInstance
    if (search_instance)
    {
        search_instance->FSFloaterSearch::onSelectedItem(mSearchResults->getSelectedValue(), FSFloaterSearch::SC_PLACE);
    }
}

// static
void FSPanelSearchPlaces::processSearchReply(LLMessageSystem* msg, void**)
{
    LLUUID      agent_id;
    LLUUID      query_id;
    LLUUID      parcel_id;
    std::string name;
    bool        for_sale;
    bool        auction;
    F32         dwell;

    msg->getUUID("AgentData", "AgentID", agent_id);
    msg->getUUID("QueryData", "QueryID", query_id);

    // Not for us
    if (agent_id != gAgentID)
    {
        return;
    }
    LL_DEBUGS("Search") << "received directory request - QueryID: " << query_id << " AgentID: " << agent_id << LL_ENDL;

    FSPanelSearchPlaces* self = FSFloaterSearch::getSearchPanel<FSPanelSearchPlaces>("panel_ls_places");

    // floater is closed or these are not results from our last request
    if (!self || query_id != self->getQueryID())
    {
        return;
    }

    LLScrollListCtrl* search_results = self->getChild<LLScrollListCtrl>("search_results_places");

    // Clear "Searching" label on first results
    if (self->mNumResultsReturned++ == 0)
    {
        search_results->deleteAllItems();
    }

    // Check for status messages
    if (msg->getNumberOfBlocks("StatusData"))
    {
        U32 status;
        msg->getU32("StatusData", "Status", status);
        if (status & STATUS_SEARCH_PLACES_FOUNDNONE)
        {
            LLStringUtil::format_map_t map;
            map["[TEXT]"] = self->childGetValue("places_edit").asString();
            search_results->setEnabled(false);
            search_results->setCommentText(LLTrans::getString("not_found", map));
            return;
        }
        else if(status & STATUS_SEARCH_PLACES_SHORTSTRING)
        {
            search_results->setEnabled(false);
            search_results->setCommentText(LLTrans::getString("search_short"));
            return;
        }
        else if (status & STATUS_SEARCH_PLACES_BANNEDWORD)
        {
            search_results->setEnabled(false);
            search_results->setCommentText(LLTrans::getString("search_banned"));
            return;
        }
        else if (status & STATUS_SEARCH_PLACES_SEARCHDISABLED)
        {
            search_results->setEnabled(false);
            search_results->setCommentText(LLTrans::getString("search_disabled"));
            return;
        }
        else if (status & STATUS_SEARCH_PLACES_ESTATEEMPTY)
        {
            search_results->setEnabled(false);
            search_results->setCommentText(LLTrans::getString("search_disabled"));
            return;
        }
    }

    bool found_one = false;
    S32 num_new_rows = msg->getNumberOfBlocks("QueryReplies");
    if (num_new_rows == 0 && self->mResultsReceived == 0)
    {
        LLStringUtil::format_map_t map;
        map["[TEXT]"] = self->childGetValue("places_edit").asString();
        search_results->setEnabled(false);
        search_results->setCommentText(LLTrans::getString("not_found", map));
    }

    self->mResultsReceived += num_new_rows;
    num_new_rows = self->showNextButton(num_new_rows);

    for (S32 i = 0; i < num_new_rows; i++)
    {
        msg->getUUID(   "QueryReplies", "ParcelID", parcel_id,  i);
        msg->getString( "QueryReplies", "Name",     name,       i);
        msg->getBOOL(   "QueryReplies", "ForSale",  for_sale,i);
        msg->getBOOL(   "QueryReplies", "Auction",  auction,    i);
        msg->getF32(    "QueryReplies", "Dwell",    dwell,      i);
        if (parcel_id.isNull())
        {
            LL_DEBUGS("Search") << "Null result returned for QueryID: " << query_id << LL_ENDL;
            LLStringUtil::format_map_t map;
            map["[TEXT]"] = self->childGetValue("places_edit").asString();
            search_results->setEnabled(false);
            search_results->setCommentText(LLTrans::getString("not_found", map));
        }
        else
        {
            LL_DEBUGS("Search") << "Got: " << name << " ParcelID: " << parcel_id << LL_ENDL;
            search_results->setEnabled(true);
            found_one = true;

            LLSD content;
            LLSD element;

            element["id"] = parcel_id;

            if (auction)
            {
                element["columns"][0]["column"] = "icon";
                element["columns"][0]["type"]   = "icon";
                element["columns"][0]["value"]  = "Icon_Auction";
            }
            else if (for_sale)
            {
                element["columns"][0]["column"] = "icon";
                element["columns"][0]["type"]   = "icon";
                element["columns"][0]["value"]  = "Icon_For_Sale";
            }
            else
            {
                element["columns"][0]["column"] = "icon";
                element["columns"][0]["type"]   = "icon";
                element["columns"][0]["value"]  = "Icon_Place";
            }

            element["columns"][1]["column"] = "place_name";
            element["columns"][1]["value"]  = name;

            content["name"] = name;

            std::string buffer = llformat("%.0f", (F64)dwell);
            element["columns"][2]["column"] = "dwell";
            element["columns"][2]["value"]  = buffer;

            search_results->addElement(element, ADD_BOTTOM);
            self->mResultsContent[parcel_id.asString()] = content;
        }
    }
    if (found_one)
    {
        search_results->selectFirstItem();
        search_results->setFocus(true);
        self->onSelectItem();
    }
}

////////////////////////////////////////
//          Land Search Panel         //
////////////////////////////////////////

// libcrystalfrost: static LLPanelInjector<FSPanelSearchLand> t_panel_fs_search_land("panel_ls_land");

FSPanelSearchLand::FSPanelSearchLand(FSFloaterSearch* floater, WidgetSet* widgets)
: FSSearchPanelBase(floater, "panel_ls_land", "panel_fs_search_legacy_land.xml", widgets)
, mQueryID(nullptr)
, mStartSearch(0)
, mResultsReceived(0)
, mResultsContent()
{
    // libcrystalfrost: mCommitCallbackRegistrar.add("CommitSearch", ...): the XUI's "CommitSearch" widgets (below)
}

FSPanelSearchLand::~FSPanelSearchLand()
{
}

bool FSPanelSearchLand::postBuild()
{
    // libcrystalfrost: the XUI's texts, columns, items and its "CommitSearch" widgets with their control_name /
    // enabled_control settings
    getChild<LLTextBox>("search_text")->setText(cf::group::xuiLabel(mXmlFile, "search_text"));
    getChild<LLTextBox>("sort_text")->setText(cf::group::xuiLabel(mXmlFile, "sort_text"));
    getChild<LLScrollListCtrl>("search_results_land")->setColumnOrder({ "icon", "land_name", "price", "area", "ppm", "land_type" });
    for (const char* name : { "land_find", "land_back", "land_next" })
    {
        getChild<LLButton>(name)->setLabel(cf::group::xuiLabel(mXmlFile, name));
    }
    for (const char* name : { "price_check", "area_check", "ascending_check" })
    {
        getChild<LLCheckBoxCtrl>(name)->setLabel(cf::group::xuiLabel(mXmlFile, name));
    }
    getChild<LLComboBox>("land_category")->addXuiItems(mXmlFile, "land_category");
    getChild<LLComboBox>("land_sort_combo")->addXuiItems(mXmlFile, "land_sort_combo");
    getChild<LLComboBox>("land_sort_combo")->selectFirstItem();
    getChild<LLLineEditor>("edit_price");
    getChild<LLLineEditor>("edit_area");
    const std::pair<const char*, const char*> controls[] = { { "pg_all", "ShowPGLand" }, { "mature_all", "ShowMatureLand" },
                                                             { "adult_all", "ShowAdultLand" }, { "land_category", "FindLandType" },
                                                             { "price_check", "FindLandPrice" }, { "area_check", "FindLandArea" } };
    for (const auto& control : controls)
    {
        mFloater->bindControl(widgetName(control.first), control.second);
    }
    mFloater->bindEnabled(widgetName("edit_price"), "FindLandPrice");
    mFloater->bindEnabled(widgetName("edit_area"), "FindLandArea");
    for (const char* name : { "pg_all", "mature_all", "adult_all", "price_check", "area_check", "ascending_check" })
    {
        getChild<LLCheckBoxCtrl>(name)->setCommitCallback(boost::bind(&FSPanelSearchLand::find, this));
    }
    getChild<LLComboBox>("land_category")->setCommitCallback(boost::bind(&FSPanelSearchLand::find, this));
    getChild<LLComboBox>("land_sort_combo")->setCommitCallback(boost::bind(&FSPanelSearchLand::find, this));

    mSearchResults  = getChild<LLScrollListCtrl>("search_results_land");
    mPriceEditor    = findChild<LLLineEditor>("price_edit");
    mAreaEditor     = findChild<LLLineEditor>("area_edit");
    if (mSearchResults)
    {
        mSearchResults->setCommitCallback(boost::bind(&FSPanelSearchLand::onSelectItem, this));
        mSearchResults->setEnabled(false);
        mSearchResults->setCommentText(LLTrans::getString("no_results"));
    }
    // libcrystalfrost: Firestorm looks up "price_edit" / "area_edit", which its XUI doesn't have (the editors are
    // "edit_price" / "edit_area", whose XUI commit callback is CommitSearch): kept as Firestorm has it
    if (mPriceEditor)
    {
        mPriceEditor->setCommitCallback(boost::bind(&FSPanelSearchLand::onBtnFind, this));
    }
    if (mAreaEditor)
    {
        mAreaEditor->setCommitCallback(boost::bind(&FSPanelSearchLand::find, this));
    }
    getChild<LLLineEditor>("edit_price")->setCommitCallback(boost::bind(&FSPanelSearchLand::find, this));
    getChild<LLLineEditor>("edit_area")->setCommitCallback(boost::bind(&FSPanelSearchLand::find, this));
    childSetAction("land_find", boost::bind(&FSPanelSearchLand::onBtnFind, this));
    childSetAction("land_next", boost::bind(&FSPanelSearchLand::onBtnNext, this));
    childSetAction("land_back", boost::bind(&FSPanelSearchLand::onBtnBack, this));

    getChildView("land_next")->setEnabled(false);
    getChildView("land_back")->setEnabled(false);

    return true;
}

void FSPanelSearchLand::find()
{
    static LLUICachedControl<bool> inc_pg("ShowPGLand", 1);
    static LLUICachedControl<bool> inc_mature("ShowMatureLand", 0);
    static LLUICachedControl<bool> inc_adult("ShowAdultLand", 0);
    static LLUICachedControl<bool> limit_price("FindLandPrice", 1);
    static LLUICachedControl<bool> limit_area("FindLandArea", 1);
    if (!(inc_pg || inc_mature || inc_adult))
    {
        LLNotificationsUtil::add("NoContentToSearch");
        return;
    }

    U32 category = ST_ALL;
    const std::string& selection = findChild<LLComboBox>("land_category")->getSelectedValue().asString();
    if (!selection.empty())
    {
        if (selection == "Auction")
        {
            category = ST_AUCTION;
        }
        else if (selection == "Mainland")
        {
            category = ST_MAINLAND;
        }
        else if (selection == "Estate")
        {
            category = ST_ESTATE;
        }
    }

    U32 scope = 0;
    if (gAgent.wantsPGOnly())
    {
        scope |= DFQ_PG_SIMS_ONLY;
    }
    bool mature_enabled = gAgent.canAccessMature();
    bool adult_enabled = gAgent.canAccessAdult();
    if (inc_pg)
    {
        scope |= DFQ_INC_PG;
    }
    if (inc_mature && mature_enabled)
    {
        scope |= DFQ_INC_MATURE;
    }
    if (inc_adult && adult_enabled)
    {
        scope |= DFQ_INC_ADULT;
    }
    const std::string& sort = findChild<LLComboBox>("land_sort_combo")->getSelectedValue().asString();
    if (!sort.empty())
    {
        if (sort == "Name")
        {
            scope |= DFQ_NAME_SORT;
        }
        else if (sort == "Price")
        {
            scope |= DFQ_PRICE_SORT;
        }
        else if (sort == "PPM")
        {
            scope |= DFQ_PER_METER_SORT;
        }
        else if (sort == "Area")
        {
            scope |= DFQ_AREA_SORT;
        }
    }
    else
    {
        scope |= DFQ_PRICE_SORT;
    }
    if (childGetValue("ascending_check").asBoolean())
    {
        scope |= DFQ_SORT_ASC;
    }
    if (limit_price)
    {
        scope |= DFQ_LIMIT_BY_PRICE;
    }
    if (limit_area)
    {
        scope |= DFQ_LIMIT_BY_AREA;
    }
    S32 price = childGetValue("edit_price").asInteger();
    S32 area = childGetValue("edit_area").asInteger();

    mResultsReceived = 0;
    if (mQueryID.notNull())
    {
        mQueryID.setNull();
    }
    mQueryID.generate();

    if (mStartSearch < 0)
    {
        mStartSearch = 0;
    }

    gMessageSystem->newMessage("DirLandQuery");
    gMessageSystem->nextBlock("AgentData");
    gMessageSystem->addUUID("AgentID", gAgentID);
    gMessageSystem->addUUID("SessionID", gAgentSessionID);
    gMessageSystem->nextBlock("QueryData");
    gMessageSystem->addUUID("QueryID", getQueryID());
    gMessageSystem->addU32("QueryFlags", scope);
    gMessageSystem->addU32("SearchType", category);
    gMessageSystem->addS32("Price", price);
    gMessageSystem->addS32("Area", area);
    gMessageSystem->addS32("QueryStart", mStartSearch);
    gAgent.sendReliableMessage();
    LL_DEBUGS("Search") << "Firing off places search request: " << getQueryID() << category << LL_ENDL;

    mSearchResults->deleteAllItems();
    mSearchResults->setCommentText(LLTrans::getString("searching"));
    mNumResultsReturned = 0;
}

void FSPanelSearchLand::onBtnFind()
{
    resetSearch();

    find();
}

void FSPanelSearchLand::onBtnNext()
{
    mStartSearch += RESULT_PAGE_SIZE;
    getChildView("land_back")->setEnabled(true);

    find();
}

void FSPanelSearchLand::onBtnBack()
{
    mStartSearch -= RESULT_PAGE_SIZE;
    getChildView("land_back")->setEnabled(mStartSearch > 0);

    find();
}

void FSPanelSearchLand::resetSearch()
{
    mStartSearch = 0;
    getChildView("land_back")->setEnabled(false);
    getChildView("land_next")->setEnabled(false);
}

S32 FSPanelSearchLand::showNextButton(S32 rows)
{
    bool show_next_button = (mResultsReceived > RESULT_PAGE_SIZE);
    getChildView("land_next")->setEnabled(show_next_button);
    if (show_next_button)
    {
        rows -= (mResultsReceived - RESULT_PAGE_SIZE);
    }
    return rows;
}

void FSPanelSearchLand::onSelectItem()
{
    if (!mSearchResults)
    {
        return;
    }
    FSFloaterSearch* search_instance = FSFloaterSearch::sInstance;  // libcrystalfrost: LLFloaterReg::findTypedInstance
    if (search_instance)
    {
        search_instance->FSFloaterSearch::onSelectedItem(mSearchResults->getSelectedValue(), FSFloaterSearch::SC_PLACE);
    }
}

// static
void FSPanelSearchLand::processSearchReply(LLMessageSystem* msg, void**)
{
    LLUUID      agent_id;
    LLUUID      query_id;
    LLUUID      parcel_id;
    std::string name;
    std::string land_sku;
    std::string land_type;
    bool        auction;
    bool        for_sale;
    S32         price;
    S32         area;

    msg->getUUID("AgentData", "AgentID", agent_id);
    msg->getUUID("QueryData", "QueryID", query_id);

    // Not for us
    if (agent_id != gAgentID)
    {
        return;
    }
    LL_DEBUGS("Search") << "received directory request - QueryID: " << query_id << " AgentID: " << agent_id << LL_ENDL;

    FSPanelSearchLand* self = FSFloaterSearch::getSearchPanel<FSPanelSearchLand>("panel_ls_land");

    // floater is closed or these are not results from our last request
    if (!self || query_id != self->mQueryID)
    {
        return;
    }

    LLScrollListCtrl* search_results = self->getChild<LLScrollListCtrl>("search_results_land");
    // clear "Searching" label on first results
    if (self->mNumResultsReturned++ == 0)
    {
        search_results->deleteAllItems();
    }

    static LLUICachedControl<bool> use_price("FindLandPrice", 1);
    static LLUICachedControl<bool> use_area("FindLandArea", 1);
    S32 limit_price = self->childGetValue("edit_price").asInteger();
    S32 limit_area = self->childGetValue("edit_area").asInteger();

    bool found_one = false;
    S32 num_new_rows = msg->getNumberOfBlocks("QueryReplies");
    if (num_new_rows == 0 && self->mResultsReceived == 0)
    {
        LLStringUtil::format_map_t map;
        map["[TEXT]"] = self->childGetValue("events_edit").asString();
        search_results->setEnabled(false);
        search_results->setCommentText(LLTrans::getString("not_found", map));
    }
    self->mResultsReceived += num_new_rows;

    S32 not_auction = 0;
    for (S32 i = 0; i < num_new_rows; i++)
    {
        msg->getUUID(   "QueryReplies", "ParcelID",     parcel_id,  i);
        msg->getString( "QueryReplies", "Name",         name,       i);
        msg->getBOOL(   "QueryReplies", "Auction",      auction,    i);
        msg->getBOOL(   "QueryReplies", "ForSale",      for_sale,   i);
        msg->getS32(    "QueryReplies", "SalePrice",    price,      i);
        msg->getS32(    "QueryReplies", "ActualArea",   area,       i);
        if (parcel_id.isNull())
        {
            LL_DEBUGS("Search") << "Null result returned for QueryID: " << query_id << LL_ENDL;
            search_results->setEnabled(false);
            search_results->setCommentText(LLTrans::getString("no_results"));
        }
        else
        {
            LL_DEBUGS("Search") << "Got: " << name << " ClassifiedID: " << parcel_id << LL_ENDL;
            search_results->setEnabled(true);
            found_one = true;
            if (msg->getSizeFast(_PREHASH_QueryReplies, i, _PREHASH_ProductSKU) > 0)
            {
                msg->getStringFast( _PREHASH_QueryReplies, _PREHASH_ProductSKU, land_sku, i);
                land_type = LLProductInfoRequestManager::instance().getDescriptionForSku(land_sku);
            }
            else
            {
                land_sku.clear();
                land_type = LLTrans::getString("land_type_unknown");
            }
            if (parcel_id.isNull())
            {
                continue;
            }
            if (use_price && (price > limit_price))
            {
                continue;
            }
            if (use_area && (area < limit_area))
            {
                continue;
            }

            LLSD content;
            LLSD element;

            element["id"] = parcel_id;
            if (auction)
            {
                element["columns"][0]["column"] = "icon";
                element["columns"][0]["type"]   = "icon";
                element["columns"][0]["value"]  = "Icon_Auction";
            }
            else if (for_sale)
            {
                element["columns"][0]["column"] = "icon";
                element["columns"][0]["type"]   = "icon";
                element["columns"][0]["value"]  = "Icon_For_Sale";
            }
            else
            {
                element["columns"][0]["column"] = "icon";
                element["columns"][0]["type"]   = "icon";
                element["columns"][0]["value"]  = "Icon_Place";
            }

            element["columns"][1]["column"] = "land_name";
            element["columns"][1]["value"]  = name;

            content["place_name"] = name;

            std::string buffer = "Auction";
            if (!auction)
            {
                buffer = llformat("%d", price);
                not_auction++;
            }
            element["columns"][2]["column"] = "price";
            element["columns"][2]["value"]  = price;

            element["columns"][3]["column"] = "area";
            element["columns"][3]["value"]  = area;
            if (!auction)
            {
                F32 ppm;
                if (area > 0)
                {
                    ppm = (F32)price / (F32)area;
                }
                else
                {
                    ppm = 0.f;
                }
                std::string ppm_buffer = llformat("%.1f", ppm);
                element["columns"][4]["column"] = "ppm";
                element["columns"][4]["value"] = ppm_buffer;
            }
            else
            {
                element["columns"][4]["column"] = "ppm";
                element["columns"][4]["value"]  = "1.0";
            }

            element["columns"][5]["column"] = "land_type";
            element["columns"][5]["value"]  = land_type;

            search_results->addElement(element, ADD_BOTTOM);
            self->mResultsContent[parcel_id.asString()] = content;
        }
        // We test against non-auction properties because they don't count towards the page limit.
        self->showNextButton(not_auction);
    }
    if (found_one)
    {
        search_results->selectFirstItem();
        search_results->setFocus(true);
        self->onSelectItem();
    }
}

////////////////////////////////////////
//      Classifieds Search Panel      //
////////////////////////////////////////

// libcrystalfrost: static LLPanelInjector<FSPanelSearchClassifieds> t_panel_fs_search_classifieds("panel_ls_classifieds");

FSPanelSearchClassifieds::FSPanelSearchClassifieds(FSFloaterSearch* floater, WidgetSet* widgets)
: FSSearchPanelBase(floater, "panel_ls_classifieds", "panel_fs_search_legacy_classifieds.xml", widgets)
, mQueryID(nullptr)
, mStartSearch(0)
, mResultsReceived(0)
, mResultsContent()
{
    // libcrystalfrost: mCommitCallbackRegistrar.add("CommitSearch", ...): the XUI's "CommitSearch" widgets (below)
}

FSPanelSearchClassifieds::~FSPanelSearchClassifieds()
{
}

bool FSPanelSearchClassifieds::postBuild()
{
    // libcrystalfrost: the XUI's texts, columns and its "CommitSearch" widgets (the maturity check boxes bound to
    // ShowPGClassifieds / ShowMatureClassifieds / ShowAdultClassifieds, the category)
    getChild<LLTextBox>("search_text")->setText(cf::group::xuiLabel(mXmlFile, "search_text"));
    getChild<LLScrollListCtrl>("search_results_classifieds")->setColumnOrder({ "icon", "classified_name", "price" });
    getChild<LLSearchComboBox>("classifieds_edit");
    getChild<LLButton>("classifieds_back")->setLabel(cf::group::xuiLabel(mXmlFile, "classifieds_back"));
    getChild<LLButton>("classifieds_next")->setLabel(cf::group::xuiLabel(mXmlFile, "classifieds_next"));
    getChild<LLComboBox>("classifieds_category")->setCommitCallback(boost::bind(&FSPanelSearchClassifieds::find, this));
    const std::pair<const char*, const char*> checks[] = { { "pg_all", "ShowPGClassifieds" },
                                                           { "mature_all", "ShowMatureClassifieds" },
                                                           { "adult_all", "ShowAdultClassifieds" } };
    for (const auto& check : checks)
    {
        getChild<LLCheckBoxCtrl>(check.first)->setCommitCallback(boost::bind(&FSPanelSearchClassifieds::find, this));
        mFloater->bindControl(widgetName(check.first), check.second);
    }

    mSearchComboBox = findChild<LLSearchComboBox>("classifieds_edit");
    mSearchResults = getChild<LLScrollListCtrl>("search_results_classifieds");
    if (mSearchComboBox)
    {
        mSearchComboBox->setCommitCallback(boost::bind(&FSPanelSearchClassifieds::onBtnFind, this));
        fillSearchComboBox(mSearchComboBox);
    }
    if (mSearchResults)
    {
        mSearchResults->setCommitCallback(boost::bind(&FSPanelSearchClassifieds::onSelectItem, this));
        mSearchResults->setEnabled(false);
        mSearchResults->setCommentText(LLTrans::getString("no_results"));
    }

    mClassifiedsCategory = getChild<LLComboBox>("classifieds_category");
    if (mClassifiedsCategory)
    {
        LLClassifiedInfo::cat_map::iterator iter;
        mClassifiedsCategory->add(LLTrans::getString("all_categories"), LLSD(0));
        mClassifiedsCategory->addSeparator();
        for (iter = LLClassifiedInfo::sCategories.begin();
             iter != LLClassifiedInfo::sCategories.end();
             iter++)
        {
            mClassifiedsCategory->add(LLTrans::getString(iter->second), LLSD((S32)iter->first));
        }
        mClassifiedsCategory->selectFirstItem();    // libcrystalfrost: an LLComboBox shows its first item
    }
    childSetAction("classifieds_next", boost::bind(&FSPanelSearchClassifieds::onBtnNext, this));
    childSetAction("classifieds_back", boost::bind(&FSPanelSearchClassifieds::onBtnBack, this));

    getChildView("classifieds_next")->setEnabled(false);
    getChildView("classifieds_back")->setEnabled(false);

    return true;
}

void FSPanelSearchClassifieds::focusDefaultElement()
{
    mSearchComboBox->focusTextEntry();
}

void FSPanelSearchClassifieds::find()
{
    std::string text = filterShortWords(mSearchComboBox->getSimple());
    if (text.size() == 0)
    {
        mSearchResults->setCommentText(LLTrans::getString("search_short"));
        return;
    }

    static LLUICachedControl<bool> inc_pg("ShowPGClassifieds", 1);
    static LLUICachedControl<bool> inc_mature("ShowMatureClassifieds", 0);
    static LLUICachedControl<bool> inc_adult("ShowAdultClassifieds", 0);
    if (!(inc_pg || inc_mature || inc_adult))
    {
        LLNotificationsUtil::add("NoContentToSearch");
        return;
    }
    U32 category = mClassifiedsCategory->getValue().asInteger();
    bool auto_renew = false;
    U32 flags = pack_classified_flags_request(auto_renew, inc_pg, inc_mature, inc_adult);

    mResultsReceived = 0;
    if (mQueryID.notNull())
    {
        mQueryID.setNull();
    }
    mQueryID.generate();

    if (mStartSearch < 0)
    {
        mStartSearch = 0;
    }

    gMessageSystem->newMessageFast(_PREHASH_DirClassifiedQuery);
    gMessageSystem->nextBlockFast(_PREHASH_AgentData);
    gMessageSystem->addUUIDFast(_PREHASH_AgentID, gAgentID);
    gMessageSystem->addUUIDFast(_PREHASH_SessionID, gAgentSessionID);
    gMessageSystem->nextBlockFast(_PREHASH_QueryData);
    gMessageSystem->addUUIDFast(_PREHASH_QueryID, getQueryID());
    gMessageSystem->addStringFast(_PREHASH_QueryText, text);
    gMessageSystem->addU32Fast(_PREHASH_QueryFlags, flags);
    gMessageSystem->addU32Fast(_PREHASH_Category, category);
    gMessageSystem->addS32Fast(_PREHASH_QueryStart, mStartSearch);
    gAgent.sendReliableMessage();
    LL_DEBUGS("Search") << "Firing off classified ad search request: " << getQueryID() << LL_ENDL;

    mSearchResults->deleteAllItems();
    mSearchResults->setCommentText(LLTrans::getString("searching"));
    mNumResultsReturned = 0;
}

void FSPanelSearchClassifieds::onBtnFind()
{
    std::string text = mSearchComboBox->getSimple();
    if (!text.empty())
    {
        LLSearchHistory::getInstance()->addEntry(text);
    }

    resetSearch();

    find();
}

void FSPanelSearchClassifieds::onBtnNext()
{
    mStartSearch += RESULT_PAGE_SIZE;
    getChildView("classifieds_back")->setEnabled(true);

    find();
}

void FSPanelSearchClassifieds::onBtnBack()
{
    mStartSearch -= RESULT_PAGE_SIZE;
    getChildView("classifieds_back")->setEnabled(mStartSearch > 0);

    find();
}

void FSPanelSearchClassifieds::resetSearch()
{
    mStartSearch = 0;
    getChildView("classifieds_back")->setEnabled(false);
    getChildView("classifieds_next")->setEnabled(false);
}

S32 FSPanelSearchClassifieds::showNextButton(S32 rows)
{
    bool show_next_button = (mResultsReceived > RESULT_PAGE_SIZE);
    getChildView("classifieds_next")->setEnabled(show_next_button);
    if (show_next_button)
    {
        rows -= (mResultsReceived - RESULT_PAGE_SIZE);
    }
    return rows;
}

void FSPanelSearchClassifieds::onSelectItem()
{
    if (!mSearchResults)
    {
        return;
    }
    FSFloaterSearch* search_instance = FSFloaterSearch::sInstance;  // libcrystalfrost: LLFloaterReg::findTypedInstance
    if (search_instance)
    {
        search_instance->FSFloaterSearch::onSelectedItem(mSearchResults->getSelectedValue(), FSFloaterSearch::SC_CLASSIFIED);
    }
}

// static
void FSPanelSearchClassifieds::processSearchReply(LLMessageSystem* msg, void**)
{
    LLUUID      agent_id;
    LLUUID      query_id;
    LLUUID      classified_id;
    std::string name;
    U32         creation_date;
    U32         expiration_date;
    S32         price_for_listing;

    msg->getUUID("AgentData", "AgentID", agent_id);
    msg->getUUID("QueryData", "QueryID", query_id);

    // Not for us
    if (agent_id != gAgentID)
    {
        return;
    }
    LL_DEBUGS("Search") << "received directory request - QueryID: " << query_id << " AgentID: " << agent_id << LL_ENDL;

    FSPanelSearchClassifieds* self = FSFloaterSearch::getSearchPanel<FSPanelSearchClassifieds>("panel_ls_classifieds");

    if (msg->getNumberOfBlocks("StatusData"))
    {
        U32 status;
        msg->getU32("StatusData", "Status", status);
        if (status & STATUS_SEARCH_CLASSIFIEDS_BANNEDWORD)
        {
            LLNotificationsUtil::add("SearchWordBanned");
        }
    }

    // floater is closed or these are not results from our last request
    if (!self || query_id != self->mQueryID)
    {
        return;
    }

    LLScrollListCtrl* search_results = self->getChild<LLScrollListCtrl>("search_results_classifieds");

    // Clear "Searching" label on first results
    if (self->mNumResultsReturned++ == 0)
    {
        search_results->deleteAllItems();
    }

    // Check for status messages
    if (msg->getNumberOfBlocks("StatusData"))
    {
        U32 status;
        msg->getU32("StatusData", "Status", status);
        if (status & STATUS_SEARCH_PLACES_FOUNDNONE)
        {
            LLStringUtil::format_map_t map;
            map["[TEXT]"] = self->childGetValue("classifieds_edit").asString();
            search_results->setEnabled(false);
            search_results->setCommentText(LLTrans::getString("not_found", map));
            return;
        }
        else if(status & STATUS_SEARCH_PLACES_SHORTSTRING)
        {
            search_results->setEnabled(false);
            search_results->setCommentText(LLTrans::getString("search_short"));
            return;
        }
        else if (status & STATUS_SEARCH_CLASSIFIEDS_BANNEDWORD)
        {
            search_results->setEnabled(false);
            search_results->setCommentText(LLTrans::getString("search_banned"));
            return;
        }
        else if (status & STATUS_SEARCH_PLACES_SEARCHDISABLED)
        {
            search_results->setEnabled(false);
            search_results->setCommentText(LLTrans::getString("search_disabled"));
            return;
        }
    }

    bool found_one = false;
    S32 num_new_rows = msg->getNumberOfBlocks("QueryReplies");
    if (num_new_rows == 0 && self->mResultsReceived == 0)
    {
        LLStringUtil::format_map_t map;
        map["[TEXT]"] = self->childGetValue("classifieds_edit").asString();
        search_results->setEnabled(false);
        search_results->setCommentText(LLTrans::getString("not_found", map));
    }
    self->mResultsReceived += num_new_rows;
    num_new_rows = self->showNextButton(num_new_rows);

    for (S32 i = 0; i < num_new_rows; i++)
    {
        msg->getUUID(   "QueryReplies", "ClassifiedID",     classified_id,  i);
        msg->getString( "QueryReplies", "Name",             name,           i);
        msg->getU32(    "QueryReplies", "CreationDate",     creation_date,  i);
        msg->getU32(    "QueryReplies", "ExpirationDate",   expiration_date,i);
        msg->getS32(    "QueryReplies", "PriceForListing",  price_for_listing,i);
        if (classified_id.isNull())
        {
            LL_DEBUGS("Search") << "Null result returned for QueryID: " << query_id << LL_ENDL;
            LLStringUtil::format_map_t map;
            map["[TEXT]"] = self->childGetValue("classifieds_edit").asString();
            search_results->setEnabled(false);
            search_results->setCommentText(LLTrans::getString("not_found", map));
        }
        else
        {
            LL_DEBUGS("Search") << "Got: " << name << " ClassifiedID: " << classified_id << LL_ENDL;
            search_results->setEnabled(true);
            found_one = true;

            LLSD content;
            LLSD element;

            element["id"] = classified_id;

            element["columns"][0]["column"] = "icon";
            element["columns"][0]["type"]   = "icon";
            element["columns"][0]["value"]  = "icon_top_pick.tga";

            element["columns"][1]["column"] = "classified_name";
            element["columns"][1]["value"]  = name;

            element["columns"][2]["column"] = "price";
            element["columns"][2]["value"]  = price_for_listing;

            content["name"] = name;

            search_results->addElement(element, ADD_BOTTOM);
            self->mResultsContent[classified_id.asString()] = content;
        }
    }
    if (found_one)
    {
        search_results->selectFirstItem();
        search_results->setFocus(true);
        self->onSelectItem();
    }
}

////////////////////////////////////////
//        Events Search Panel         //
////////////////////////////////////////

// libcrystalfrost: static LLPanelInjector<FSPanelSearchEvents> t_panel_fs_search_events("panel_ls_events");

FSPanelSearchEvents::FSPanelSearchEvents(FSFloaterSearch* floater, WidgetSet* widgets)
: FSSearchPanelBase(floater, "panel_ls_events", "panel_fs_search_legacy_events.xml", widgets)
, mQueryID(nullptr)
, mResultsReceived(0)
, mStartSearch(0)
, mDay(0)
, mResultsContent()
{
    // libcrystalfrost: mCommitCallbackRegistrar.add("CommitSearch", ...): the XUI's "CommitSearch" widgets (below)
}

FSPanelSearchEvents::~FSPanelSearchEvents()
{
}

namespace
{
    // libcrystalfrost: the radio group's items (radio_item: label, value) from the XUI
    void addRadioItems(SRadio* radio, const std::string& xml_file, const std::string& widget)
    {
        LLXMLNodePtr root;
        if (!LLUICtrlFactory::getLayeredXMLNode(xml_file, root) || root.isNull())
        {
            return;
        }
        std::function<LLXMLNodePtr(const LLXMLNodePtr&)> find_named = [&](const LLXMLNodePtr& node) -> LLXMLNodePtr
        {
            for (LLXMLNodePtr child = node->getFirstChild(); child.notNull(); child = child->getNextSibling())
            {
                std::string name;
                if (child->getAttributeString("name", name) && name == widget)
                {
                    return child;
                }
                LLXMLNodePtr found = find_named(child);
                if (found.notNull())
                {
                    return found;
                }
            }
            return LLXMLNodePtr();
        };
        LLXMLNodePtr group = find_named(root);
        if (group.isNull())
        {
            return;
        }
        for (LLXMLNodePtr child = group->getFirstChild(); child.notNull(); child = child->getNextSibling())
        {
            const std::string tag = child->getName() ? child->getName()->mString : std::string();
            if (tag != "radio_item")
            {
                continue;
            }
            std::string label;
            std::string value;
            child->getAttributeString("label", label);
            if (!child->getAttributeString("value", value))
            {
                child->getAttributeString("name", value);
            }
            radio->add(label, LLSD(value));
        }
    }
}

bool FSPanelSearchEvents::postBuild()
{
    // libcrystalfrost: the XUI's texts, columns, items and its "CommitSearch" widgets (the category, the maturity check
    // boxes bound to ShowPGEvents / ShowMatureEvents / ShowAdultEvents); the list sorts by its "time" column
    getChild<LLTextBox>("search_text")->setText(cf::group::xuiLabel(mXmlFile, "search_text"));
    getChild<LLTextBox>("events_date");
    getChild<LLScrollListCtrl>("search_results_events")->setColumnOrder({ "icon", "name", "date", "time" });
    getChild<LLSearchComboBox>("events_edit");
    getChild<LLScrollListCtrl>("search_results_events")->sortByColumn("time", true);
    for (const char* name : { "events_back", "events_next", "events_yesterday", "events_today", "events_tomorrow" })
    {
        getChild<LLButton>(name)->setLabel(cf::group::xuiLabel(mXmlFile, name));
    }
    addRadioItems(getChild<LLRadioGroup>("events_search_mode"), mXmlFile, "events_search_mode");
    getChild<LLComboBox>("events_category")->addXuiItems(mXmlFile, "events_category");
    getChild<LLComboBox>("events_category")->selectFirstItem();
    getChild<LLComboBox>("events_category")->setCommitCallback(boost::bind(&FSPanelSearchEvents::find, this));
    const std::pair<const char*, const char*> checks[] = { { "pg_all", "ShowPGEvents" }, { "mature_all", "ShowMatureEvents" },
                                                           { "adult_all", "ShowAdultEvents" } };
    for (const auto& check : checks)
    {
        getChild<LLCheckBoxCtrl>(check.first)->setCommitCallback(boost::bind(&FSPanelSearchEvents::find, this));
        mFloater->bindControl(widgetName(check.first), check.second);
    }

    mSearchComboBox = findChild<LLSearchComboBox>("events_edit");
    mSearchResults = getChild<LLScrollListCtrl>("search_results_events");
    mEventsMode = findChild<LLRadioGroup>("events_search_mode");
    if (mSearchComboBox)
    {
        mSearchComboBox->setCommitCallback(boost::bind(&FSPanelSearchEvents::onBtnFind, this));
        fillSearchComboBox(mSearchComboBox);
    }
    if (mSearchResults)
    {
        mSearchResults->setCommitCallback(boost::bind(&FSPanelSearchEvents::onSelectItem, this));
        mSearchResults->setEnabled(false);
        mSearchResults->setCommentText(LLTrans::getString("no_results"));
    }
    if (mEventsMode)
    {
        mEventsMode->setCommitCallback(boost::bind(&FSPanelSearchEvents::onSearchModeChanged, this));
        mEventsMode->selectFirstItem();
    }

    childSetAction("events_next", boost::bind(&FSPanelSearchEvents::onBtnNext, this));
    childSetAction("events_back", boost::bind(&FSPanelSearchEvents::onBtnBack, this));
    childSetAction("events_tomorrow", boost::bind(&FSPanelSearchEvents::onBtnTomorrow, this));
    childSetAction("events_yesterday", boost::bind(&FSPanelSearchEvents::onBtnYesterday, this));
    childSetAction("events_today", boost::bind(&FSPanelSearchEvents::onBtnToday, this));

    getChildView("events_next")->setEnabled(false);
    getChildView("events_back")->setEnabled(false);
    getChildView("events_tomorrow")->setEnabled(false);
    getChildView("events_yesterday")->setEnabled(false);
    getChildView("events_today")->setEnabled(false);
    setDay(0);

    return true;
}

void FSPanelSearchEvents::focusDefaultElement()
{
    mSearchComboBox->focusTextEntry();
}

void FSPanelSearchEvents::find()
{
    std::string text = filterShortWords(mSearchComboBox->getSimple());

    static LLUICachedControl<bool> inc_pg("ShowPGEvents", 1);
    static LLUICachedControl<bool> inc_mature("ShowMatureEvents", 0);
    static LLUICachedControl<bool> inc_adult("ShowAdultEvents", 0);
    if (!(inc_pg || inc_mature || inc_adult))
    {
        LLNotificationsUtil::add("NoContentToSearch");
        return;
    }

    U32 category = findChild<LLComboBox>("events_category")->getSelectedValue().asInteger();
    U32 scope = DFQ_DATE_EVENTS;
    if (gAgent.wantsPGOnly())
    {
        scope |= DFQ_PG_SIMS_ONLY;
    }
    bool mature_enabled = gAgent.canAccessMature();
    bool adult_enabled = gAgent.canAccessAdult();
    if (inc_pg)
    {
        scope |= DFQ_INC_PG;
    }
    if (inc_mature && mature_enabled)
    {
        scope |= DFQ_INC_MATURE;
    }
    if (inc_adult && adult_enabled)
    {
        scope |= DFQ_INC_ADULT;
    }

    std::ostringstream string;

    if ("current" == childGetValue("events_search_mode").asString())
    {
        string << "u|";
    }
    else
    {
        string << mDay << "|";
    }
    string << category << "|";
    string << text;

    mResultsReceived = 0;
    if (mQueryID.notNull())
    {
        mQueryID.setNull();
    }
    mQueryID.generate();

    if (mStartSearch < 0)
    {
        mStartSearch = 0;
    }

    gMessageSystem->newMessage("DirFindQuery");
    gMessageSystem->nextBlock("AgentData");
    gMessageSystem->addUUID("AgentID", gAgentID);
    gMessageSystem->addUUID("SessionID", gAgentSessionID);
    gMessageSystem->nextBlock("QueryData");
    gMessageSystem->addUUID("QueryID", getQueryID());
    gMessageSystem->addString("QueryText", string.str());
    gMessageSystem->addU32("QueryFlags", scope);
    gMessageSystem->addS32("QueryStart", mStartSearch);
    gAgent.sendReliableMessage();
    LL_DEBUGS("Search") << "Firing off search request: " << getQueryID() << " Search Text: " << string.str() << LL_ENDL;

    mSearchResults->deleteAllItems();
    mSearchResults->setCommentText(LLTrans::getString("searching"));
    mNumResultsReturned = 0;
}

void FSPanelSearchEvents::onBtnFind()
{
    std::string text = mSearchComboBox->getSimple();
    if (!text.empty())
    {
        LLSearchHistory::getInstance()->addEntry(text);
    }

    resetSearch();

    find();
}

void FSPanelSearchEvents::onBtnNext()
{
    mStartSearch += RESULT_PAGE_SIZE;
    getChildView("events_back")->setEnabled(true);

    find();
}

void FSPanelSearchEvents::onBtnBack()
{
    mStartSearch -= RESULT_PAGE_SIZE;
    getChildView("events_back")->setEnabled(mStartSearch > 0);

    find();
}

void FSPanelSearchEvents::onBtnTomorrow()
{
    resetSearch();
    setDay(mDay + 1);

    find();
}

void FSPanelSearchEvents::onBtnYesterday()
{
    resetSearch();
    setDay(mDay - 1);

    find();
}

void FSPanelSearchEvents::onBtnToday()
{
    resetSearch();
    setDay(0);

    find();
}

void FSPanelSearchEvents::resetSearch()
{
    mStartSearch = 0;
    getChildView("events_back")->setEnabled(false);
    getChildView("events_next")->setEnabled(false);
}

void FSPanelSearchEvents::onSearchModeChanged()
{
    if (mEventsMode->getValue().asString() == "current")
    {
        getChildView("events_yesterday")->setEnabled(false);
        getChildView("events_tomorrow")->setEnabled(false);
        getChildView("events_today")->setEnabled(false);
    }
    else
    {
        getChildView("events_yesterday")->setEnabled(true);
        getChildView("events_tomorrow")->setEnabled(true);
        getChildView("events_today")->setEnabled(true);
    }
}

void FSPanelSearchEvents::setDay(S32 day)
{
    mDay = day;
    struct tm* internal_time;

    time_t utc = time_corrected();
    utc += day * 24 * 60 * 60;
    internal_time = utc_to_pacific_time(utc, is_daylight_savings());
    std::string buffer = llformat("%d/%d", 1 + internal_time->tm_mon, internal_time->tm_mday);
    childSetValue("events_date", buffer);
}

S32 FSPanelSearchEvents::showNextButton(S32 rows)
{
    bool show_next_button = (mResultsReceived > RESULT_PAGE_SIZE);
    getChildView("events_next")->setEnabled(show_next_button);
    if (show_next_button)
    {
        rows -= (mResultsReceived - RESULT_PAGE_SIZE);
    }
    return rows;
}

void FSPanelSearchEvents::onSelectItem()
{
    if (!mSearchResults)
    {
        return;
    }

    if (FSFloaterSearch* search_instance = FSFloaterSearch::sInstance)  // libcrystalfrost: LLFloaterReg::findTypedInstance
    {
        S32 event_id = mSearchResults->getSelectedValue();
        search_instance->FSFloaterSearch::onSelectedEvent(event_id);
    }
}

// static
void FSPanelSearchEvents::processSearchReply(LLMessageSystem* msg, void**)
{
    LLUUID      agent_id;
    LLUUID      query_id;
    LLUUID      owner_id;
    std::string name;
    std::string date;

    msg->getUUID("AgentData", "AgentID", agent_id);
    msg->getUUID("QueryData", "QueryID", query_id);

    // Not for us
    if (agent_id != gAgentID)
    {
        return;
    }
    LL_DEBUGS("Search") << "received directory request - QueryID: " << query_id << " AgentID: " << agent_id << LL_ENDL;

    FSPanelSearchEvents* self = FSFloaterSearch::getSearchPanel<FSPanelSearchEvents>("panel_ls_events");

    // floater is closed or these are not results from our last request
    if (!self || query_id != self->mQueryID)
    {
        return;
    }

    LLScrollListCtrl* search_results = self->getChild<LLScrollListCtrl>("search_results_events");

    // Clear "Searching" label on first results
    if (self->mNumResultsReturned++ == 0)
    {
        search_results->deleteAllItems();
    }
    // Check for status messages
    if (msg->getNumberOfBlocks("StatusData"))
    {
        U32 status;
        msg->getU32("StatusData", "Status", status);
        if (status & STATUS_SEARCH_EVENTS_FOUNDNONE)
        {
            LLStringUtil::format_map_t map;
            map["[TEXT]"] = self->childGetValue("events_edit").asString();
            search_results->setEnabled(false);
            search_results->setCommentText(LLTrans::getString("not_found", map));
            return;
        }
        else if(status & STATUS_SEARCH_EVENTS_SHORTSTRING)
        {
            search_results->setEnabled(false);
            search_results->setCommentText(LLTrans::getString("search_short"));
            return;
        }
        else if (status & STATUS_SEARCH_EVENTS_BANNEDWORD)
        {
            search_results->setEnabled(false);
            search_results->setCommentText(LLTrans::getString("search_banned"));
            return;
        }
        else if (status & STATUS_SEARCH_EVENTS_SEARCHDISABLED)
        {
            search_results->setEnabled(false);
            search_results->setCommentText(LLTrans::getString("search_disabled"));
            return;
        }
        else if (status & STATUS_SEARCH_EVENTS_NODATEOFFSET)
        {
            search_results->setEnabled(false);
            search_results->setCommentText(LLTrans::getString("search_no_date_offset"));
            return;
        }
        else if (status & STATUS_SEARCH_EVENTS_NOCATEGORY)
        {
            search_results->setEnabled(false);
            search_results->setCommentText(LLTrans::getString("search_no_events_category"));
            return;
        }
        else if (status & STATUS_SEARCH_EVENTS_NOQUERY)
        {
            search_results->setEnabled(false);
            search_results->setCommentText(LLTrans::getString("search_no_query"));
            return;
        }
    }

    S32 num_new_rows = msg->getNumberOfBlocks("QueryReplies");
    if (num_new_rows == 0 && self->mResultsReceived == 0)
    {
        LLStringUtil::format_map_t map;
        map["[TEXT]"] = self->childGetValue("events_edit").asString();
        search_results->setEnabled(false);
        search_results->setCommentText(LLTrans::getString("not_found", map));
    }

    self->mResultsReceived += num_new_rows;
    num_new_rows = self->showNextButton(num_new_rows);
    static LLUICachedControl<bool> inc_pg("ShowPGEvents", 1);
    static LLUICachedControl<bool> inc_mature("ShowMatureEvents", 0);
    static LLUICachedControl<bool> inc_adult("ShowAdultEvents", 0);
    bool found_one = false;

    for (S32 i = 0; i < num_new_rows; i++)
    {
        U32 event_id;
        U32 unix_time;
        U32 event_flags;

        msg->getUUID(   "QueryReplies", "OwnerID",      owner_id,   i);
        msg->getString( "QueryReplies", "Name",         name,       i);
        msg->getU32(    "QueryReplies", "EventID",      event_id,   i);
        msg->getString( "QueryReplies", "Date",         date,       i);
        msg->getU32(    "QueryReplies", "UnixTime",     unix_time,  i);
        msg->getU32(    "QueryReplies", "EventFlags",   event_flags,i);

        // Skip empty events...
        if (owner_id.isNull())
        {
            LL_INFOS("Search") << "Skipped " << event_id << " because of a nullptr owner result" << LL_ENDL;
            continue;
        }
        // Skips events that don't match our scope...
        if (((event_flags & (EVENT_FLAG_ADULT | EVENT_FLAG_MATURE)) == EVENT_FLAG_NONE) && !inc_pg)
        {
            LL_INFOS("Search") << "Skipped " << event_id << " because it was out of scope" << LL_ENDL;
            continue;
        }
        if ((event_flags & EVENT_FLAG_MATURE) && !inc_mature)
        {
            LL_INFOS("Search") << "Skipped " << event_id << " because it was out of scope" << LL_ENDL;
            continue;
        }
        if ((event_flags & EVENT_FLAG_ADULT) && !inc_adult)
        {
            LL_INFOS("Search") << "Skipped " << event_id << " because it was out of scope" << LL_ENDL;
            continue;
        }
        search_results->setEnabled(true);
        found_one = true;

        LLSD content;
        LLSD element;

        element["id"] = llformat("%u", event_id);

        if (event_flags == EVENT_FLAG_ADULT)
        {
            element["columns"][0]["column"] = "icon";
            element["columns"][0]["type"] = "icon";
            element["columns"][0]["value"] = "Icon_Legacy_Event_Adult";
        }
        else if (event_flags == EVENT_FLAG_MATURE)
        {
            element["columns"][0]["column"] = "icon";
            element["columns"][0]["type"] = "icon";
            element["columns"][0]["value"] = "Icon_Legacy_Event_Mature";
        }
        else
        {
            element["columns"][0]["column"] = "icon";
            element["columns"][0]["type"] = "icon";
            element["columns"][0]["value"] = "Icon_Legacy_Event_PG";
        }
        element["columns"][1]["column"] = "name";
        element["columns"][1]["value"] = name;

        element["columns"][2]["column"] = "date";
        element["columns"][2]["value"] = date;

        element["columns"][3]["column"] = "time";
        element["columns"][3]["value"] = llformat("%u", unix_time);

        content["name"] = name;
        content["event_id"] = (S32)event_id;

        search_results->addElement(element, ADD_BOTTOM);
        std::string event = llformat("%u", event_id);
        self->mResultsContent[event] = content;
    }
    if (found_one)
    {
        search_results->selectFirstItem();
        search_results->setFocus(true);
        self->onSelectItem();
    }
}

////////////////////////////////////////
//          WebSearch Panel           //
////////////////////////////////////////

// libcrystalfrost: static LLPanelInjector<FSPanelSearchWeb> t_panel_fs_search_web("panel_ls_web");

FSPanelSearchWeb::FSPanelSearchWeb(FSFloaterSearch* floater, WidgetSet* widgets)
: FSSearchPanelBase(floater, "panel_ls_web", "panel_fs_search_legacy_web.xml", widgets)
, mWebBrowser(nullptr)
, mResetFocusOnLoad(false)
{
    // Second Life grids use a different URL format now
    mCategoryPaths = LLSD::emptyMap();
    if (LLGridManager::getInstance()->isInSecondLife())
    {
        // declare a map that transforms a category name into
        // the parameter list that is used to search that category
        mCategoryPaths["people"]       = "collection_chosen=people";
        mCategoryPaths["places"]       = "collection_chosen=places";
        mCategoryPaths["events"]       = "collection_chosen=events";
        mCategoryPaths["groups"]       = "collection_chosen=groups";
        mCategoryPaths["destinations"] = "collection_chosen=destinations";

        mCategoryPaths["classifieds"]  = "search_type=classified";
        mCategoryPaths["wiki"]         = "search/wiki";                     // not sure if this is still a thing in the new search

        mCategoryPaths["all"]          = mCategoryPaths["people"].asString() + "&" +
                                        mCategoryPaths["places"].asString() + "&" +
                                        mCategoryPaths["events"].asString() + "&" +
                                        mCategoryPaths["groups"].asString() + "&" +
                                        mCategoryPaths["destinations"].asString();
    }
    // OpenSim currently still uses the old URL format
    else
    {
        // declare a map that transforms a category name into
        // the URL suffix that is used to search that category
        mCategoryPaths["all"]          = "search";
        mCategoryPaths["people"]       = "search/people";
        mCategoryPaths["places"]       = "search/places";
        mCategoryPaths["events"]       = "search/events";
        mCategoryPaths["groups"]       = "search/groups";
        mCategoryPaths["wiki"]         = "search/wiki";
        mCategoryPaths["destinations"] = "destinations";
        mCategoryPaths["classifieds"]  = "classifieds";
    }
}

bool FSPanelSearchWeb::postBuild()
{
    mWebBrowser = getChild<LLTextBox>("webbrowser");
    // CF-PORT-NEXT(MEDIA): mWebBrowser->setErrorPageURL(gSavedSettings.getString("GenericErrorPageURL"));
    // LLViewerMedia::getInstance()->getOpenIDCookie(mWebBrowser);
    // libcrystalfrost: "web_open" (ours): the page in the system browser
    childSetAction("web_open", [this]()
    {
        const std::string url = mWebBrowser->getText();
        if (!url.empty())
        {
            LLWeb::loadURLExternal(url);
        }
    });
    loadURL(SearchQuery());

    return true;
}

void FSPanelSearchWeb::loadURL(const SearchQuery &p)
{
    if (!mWebBrowser || !p.validateBlock())
    {
        return;
    }

    // CATEGORY is no longer used as part of the path on Second Life grids
    LLSD subs = LLSD().with("CATEGORY", "");

    // on OpenSim grids it probably is currently still being used, so keep the old behavior
    if (!LLGridManager::getInstance()->isInSecondLife())
    {
        // work out the subdir to use based on the requested category
        LLSD subs = LLSD().with("CATEGORY", (mCategoryPaths.has(p.category) ? mCategoryPaths[p.category].asString() : mCategoryPaths["all"].asString()));
    }

    // add the search query string
    subs["QUERY"] = LLURI::escape(p.query);

    // add the permissions token that login.cgi gave us
    // We use "search_token", and fallback to "auth_token" if not present.
    LLSD search_token = LLLoginInstance::getInstance()->getResponse("search_token");
    if (search_token.asString().empty())
    {
        search_token = LLLoginInstance::getInstance()->getResponse("auth_token");
    }
    subs["AUTH_TOKEN"] = search_token.asString();

    // add the user's preferred maturity (can be changed via prefs)
    std::string maturity;

    // on Second Life grids, the maturity level is now a "&maturity" parameter that's not in the provided search URL
    if (LLGridManager::getInstance()->isInSecondLife())
    {
        if (gAgent.prefersAdult())
        {
            maturity = "gma";  // PG,Mature,Adult
        }
        else if (gAgent.prefersMature())
        {
            maturity = "gm";  // PG,Mature
        }
        else
        {
            maturity = "g";  // PG
        }

        // not used on the SL search anymore, so clear out the respective parameter
        subs["MATURITY"] = "";
    }
    // OpenSim probably still uses the old maturity variant, so keep the old behavior here
    else
    {
        if (gAgent.prefersAdult())
        {
            maturity = "42";  // PG,Mature,Adult
        }
        else if (gAgent.prefersMature())
        {
            maturity = "21";  // PG,Mature
        }
        else
        {
            maturity = "13";  // PG
        }
        subs["MATURITY"] = maturity;
    }

    // add the user's god status
    subs["GODLIKE"] = gAgent.isGodlike() ? "1" : "0";

    // Get the search URL and expand all of the substitutions
    // (also adds things like [LANGUAGE], [VERSION], [OS], etc.)
    std::string url = LFSimFeatureHandler::instance().searchURL();
    if (url.empty())
    {
        url = LLGridManager::getInstance()->isInSecondLife() ? gSavedSettings.getString("SearchURL") : gSavedSettings.getString("SearchURLOpenSim");
    }

    // add the maturity and category variables to the new Second Life search URL
    if (LLGridManager::getInstance()->isInSecondLife())
    {
        url += "&maturity=" + maturity + "&" + mCategoryPaths[p.category].asString();
    }
    // for OpenSim, do the same as in earlier versions
    else
    {
        std::string debug_url = gSavedSettings.getString("SearchURLDebug");
        if (gSavedSettings.getBOOL("DebugSearch") && !debug_url.empty())
        {
            url = debug_url;
        }
    }

    url = LLWeb::expandURLSubstitutions(url, subs);

    // Finally, load the URL in the webpanel
    // libcrystalfrost: CF-PORT-NEXT(MEDIA): mWebBrowser->navigateTo(url, HTTP_CONTENT_TEXT_HTML): the URL the renderer
    // offers to open in the system browser
    mWebBrowser->setText(url);
}

void FSPanelSearchWeb::focusDefaultElement()
{
    // CF-CUT(UI): mWebBrowser->setFocus(true);
}

void FSPanelSearchWeb::draw()
{
    if (mResetFocusOnLoad)
    {
        focusDefaultElement();
        mResetFocusOnLoad = false;
    }

    // CF-CUT(UI): FSSearchPanelBase::draw();
}

////////////////////////////////////////
//           Local functions          //
////////////////////////////////////////

std::string filterShortWords(std::string query_string)
{
    if (query_string.length() < 1)
    {
        return "";
    }

    std::string final_query;
    bool filtered = false;
    boost::char_separator<char> sep(" ");
    boost::tokenizer<boost::char_separator<char> > tokens(query_string, sep);
    boost::tokenizer<boost::char_separator<char> >::iterator iter = tokens.begin();
    boost::tokenizer<boost::char_separator<char> >::iterator last = tokens.end();
    boost::tokenizer<boost::char_separator<char> >::iterator temp;
    for (; iter != last; ++iter)
    {
        if ((*iter).length() > MIN_SEARCH_STRING_SIZE)
        {
            final_query.append((*iter));
            temp = iter; ++temp;
            if (temp != last)
            {
                final_query.append(" ");
            }
        }
        else
        {
            filtered = true;
        }
    }

    if (filtered)
    {
        LLSD args = LLSD().with("FINALQUERY", final_query);
        LLNotificationsUtil::add("SeachFilteredOnShortWords", args);
    }

    return final_query;
}

void fillSearchComboBox(LLSearchComboBox* search_combo)
{
    if (search_combo == nullptr)
    {
        return;
    }

    LLSearchHistory::getInstance()->load();

    LLSearchHistory::search_history_list_t search_list =
    LLSearchHistory::getInstance()->getSearchHistoryList();
    LLSearchHistory::search_history_list_t::const_iterator it = search_list.begin();
    for ( ; search_list.end() != it; ++it)
    {
        LLSearchHistory::LLSearchHistoryItem item = *it;
        search_combo->add(item.search_query);
    }
}

//////////////////////////////////////////////////////////////////////////
// libcrystalfrost: the model's API (port/cf_search_model.h)

namespace
{
    // LLFloaterReg::showInstance("search", key): build the single instance if needed, open it, onOpen(key)
    void showSearch(const LLSD& key)
    {
        if (!sFloater || sFloater->isDead())
        {
            sFloater.reset();
            sFloater.reset(new FSFloaterSearch(key));
            FSFloaterSearch::sInstance = sFloater.get();
            sFloater->postBuild();
        }
        // CF-DEVIATION: the request as data, not a tab: the renderer picks its tab (Firestorm's onOpen: the web tab
        // for a query, the groups tab for {tab: "groups"})
        LLSD open = LLSD::emptyMap();
        if (key.has("query"))
        {
            open["has_query"] = true;
        }
        if (key.has("category"))
        {
            open["category"] = key["category"];
        }
        // compatible with the earlier open request (LLGroupActions::search): {category: "groups", legacy}
        if (key.has("tab") && key["tab"].asString() == "groups")
        {
            open["category"] = "groups";
        }
        if (key.has("legacy"))
        {
            open["legacy"] = key["legacy"];
        }
        sFloater->mOpenMessage = open;
        sFloater->openFloater();
        sFloater->onOpen(key);
    }

    bool searchShown()
    {
        return sFloater && sFloater->isShown();
    }
}

bool isRendererWindow(const std::string& floater_name)
{
    // "search": FSFloaterSearch (Firestorm registers it at login while FSData allows legacy search, the default);
    // "legacy_search": LLFloaterDirectory (!FSUseFSLegacySearch) is not ported: the same window shows.
    // CF-PORT-NEXT(SEARCH): LLFloaterSearch (the web search floater Firestorm registers as "search" when FSData
    // disables legacy search) and LLFloaterDirectory.
    return floater_name == "search" || floater_name == "legacy_search" || floater_name == "avatar_picker";
}

void showWindow(const std::string& floater_name, const LLSD& key, bool toggle)
{
    if (floater_name == "avatar_picker")
    {
        // the picker opens only through LLFloaterAvatarPicker::show() (it needs a callback); a toggle closes it
        if (toggle)
        {
            pickerHideAll();
        }
        return;
    }
    if (toggle && searchShown())
    {
        sFloater->closeFloater();
        return;
    }
    LLSD open_key = key.isMap() ? key : LLSD::emptyMap();
    if (floater_name == "legacy_search")
    {
        open_key["legacy"] = true;
    }
    showSearch(open_key);
}

void hideWindow(const std::string& floater_name, const LLSD& key)
{
    if (floater_name == "avatar_picker")
    {
        pickerHideAll();
        return;
    }
    if (searchShown())
    {
        sFloater->closeFloater();
    }
}

bool windowVisible(const std::string& floater_name, const LLSD& key)
{
    if (floater_name == "avatar_picker")
    {
        return pickerVisible();
    }
    return searchShown();
}

void toggleSearch(const std::string& floater_name)
{
    // llviewermenu.cpp LLAvatarToggleSearch: minimized -> restore and focus; closed -> show; shown but not focused ->
    // focus; else close. The renderer knows its window's minimized and focus state: it gets "toggle" and answers
    // "close" when the window has the focus.
    if (!searchShown())
    {
        showWindow(floater_name, LLSD(), false);
        return;
    }
    LLSD message;
    message["kind"] = "toggle";
    cf::uimodel::publish(CHANNEL, message);
}

void processDirPeopleReply(LLMessageSystem* msg, void** data)       { FSPanelSearchPeople::processSearchReply(msg, data); }
void processDirGroupsReply(LLMessageSystem* msg, void** data)       { FSPanelSearchGroups::processSearchReply(msg, data); }
void processDirPlacesReply(LLMessageSystem* msg, void** data)       { FSPanelSearchPlaces::processSearchReply(msg, data); }
void processDirLandReply(LLMessageSystem* msg, void** data)         { FSPanelSearchLand::processSearchReply(msg, data); }
void processDirEventsReply(LLMessageSystem* msg, void** data)       { FSPanelSearchEvents::processSearchReply(msg, data); }
void processDirClassifiedReply(LLMessageSystem* msg, void** data)   { FSPanelSearchClassifieds::processSearchReply(msg, data); }

namespace
{
    void searchAction(const LLSD& in)
    {
        if (in["action"].asString() == "open")
        {
            // CF-DEVIATION: the renderer opened its search window (it owns the window's visibility); the floater
            // follows so its state is published
            if (!sFloater || sFloater->isDead())     // a closed search floater is destroyed (closeFloater)
            {
                showSearch(LLSD());
            }
            return;
        }
        if (sFloater && !sFloater->isDead())
        {
            sFloater->onAction(in);
        }
    }

    void flush()
    {
        if (sFloater)
        {
            if (sFloater->isDead())
            {
                sFloater.reset();
            }
            else
            {
                sFloater->draw();
                sFloater->publish();
            }
        }
        pickerFlush();
    }
}

void init()
{
    static bool sDone = false;
    if (sDone)
    {
        return;
    }
    sDone = true;
    cf::uimodel::registerHandler(CHANNEL, &searchAction);
    cf::uimodel::registerHandler(PICKER_CHANNEL, &pickerAction);
    cf::uimodel::registerFlush(&flush);
}

void logout()
{
    // the floater closes with the session (Firestorm's quit; the library outlives sessions)
    if (sFloater && !sFloater->isDead())
    {
        sFloater->onClose(true);
    }
    sFloater.reset();
    pickerLogout();
    LLSD message;
    message["kind"] = "reset";
    cf::uimodel::publish(CHANNEL, message);
    cf::uimodel::publish(PICKER_CHANNEL, message);
}

void test(const LLSD& in)
{
    // {"op":"search_test","what":...}: test harnesses only. A headless run has no region, so these stand in for the
    // server's replies (the reply handlers read UDP messages, which a test can't make):
    //   "open" {tab?}                       LLFloaterReg::showInstance("search", {tab})
    //   "toggle"                            the menu's Avatar.ToggleSearch
    //   "rows" {tab, rows:[{id, cols{}}]}   results in the tab's list as its reply handler adds them, then the first
    //                                       is selected (the reply's found_one)
    //   "person" {id, about, born, partner, image}   the selected person's properties (displayAvatarDetails)
    //   "group" {id, charter, members, founder, open}  the selected group's properties (displayGroupDetails)
    //   "parcel" {id, name, desc, sim, x, y, z, area, dwell, flags, snapshot}  displayParcelDetails
    //   "event" {id, name, desc, sim, x, y, z, duration, cover, flags}  displayEventDetails (EventInfoReply)
    //   "classified" {id, name, desc, price, parcel, x, y, z, snapshot, mature}  displayClassifiedDetails
    //   "picker" ...                        the avatar picker (llfloateravatarpicker.cpp pickerTest)
    const std::string what = in["what"].asString();
    if (what == "picker")
    {
        pickerTest(in);
        return;
    }
    if (what == "open")
    {
        showSearch(in.has("tab") ? LLSD().with("tab", in["tab"]) : LLSD::emptyMap());
        return;
    }
    if (what == "toggle")
    {
        toggleSearch("search");
        return;
    }
    FSFloaterSearch* floater = FSFloaterSearch::sInstance;
    if (!floater)
    {
        LL_WARNS("Search") << "search_test: the search floater is not open" << LL_ENDL;
        return;
    }
    if (what == "rows")
    {
        FSSearchPanelBase* panel = floater->mTabs.getPanelByName(in["tab"].asString());
        if (!panel)
        {
            return;
        }
        static const std::map<std::string, std::string> lists = {
            { "panel_ls_people", "search_results_people" }, { "panel_ls_groups", "search_results_groups" },
            { "panel_ls_places", "search_results_places" }, { "panel_ls_land", "search_results_land" },
            { "panel_ls_events", "search_results_events" }, { "panel_ls_classifieds", "search_results_classifieds" } };
        auto found = lists.find(panel->getName());
        if (found == lists.end())
        {
            return;
        }
        LLScrollListCtrl* list = panel->getChild<LLScrollListCtrl>(found->second);
        list->deleteAllItems();
        for (const LLSD& row : llsd::inArray(in["rows"]))
        {
            LLSD element;
            element["id"] = row["id"];
            S32 i = 0;
            for (LLSD::map_const_iterator col = row["cols"].beginMap(); col != row["cols"].endMap(); ++col, ++i)
            {
                element["columns"][i]["column"] = col->first;
                element["columns"][i]["value"] = col->second;
                if (col->first == "icon")
                {
                    element["columns"][i]["type"] = "icon";
                }
            }
            list->addElement(element, ADD_BOTTOM);
        }
        list->setEnabled(true);
        // the reply handler's selectFirstItem() and onSelectItem(): the first row as the user would select it
        list->selectFirstItem();
        if (WRow* first = list->getFirstSelected())
        {
            list->userSelect({ first->mValue });
        }
    }
    else if (what == "person")
    {
        LLAvatarData data;
        data.avatar_id = in["id"].asUUID();
        data.about_text = in["about"].asString();
        data.born_on = LLDate(in["born"].asString());
        data.partner_id = in["partner"].asUUID();
        data.image_id = in["image"].asUUID();
        data.hide_age = false;
        floater->mSelectedID = data.avatar_id;
        floater->displayAvatarDetails(&data);
    }
    else if (what == "group")
    {
        LLGroupMgrGroupData data(in["id"].asUUID());
        data.mCharter = in["charter"].asString();
        data.mMemberCount = in["members"].asInteger();
        data.mFounderID = in["founder"].asUUID();
        data.mOpenEnrollment = in["open"].asBoolean();
        floater->mSelectedID = in["id"].asUUID();
        LLGroupMgrGroupData* ptr = &data;
        floater->displayGroupDetails(ptr);
    }
    else if (what == "parcel")
    {
        LLParcelData data;
        data.parcel_id = in["id"].asUUID();
        data.name = in["name"].asString();
        data.desc = in["desc"].asString();
        data.sim_name = in["sim"].asString();
        data.global_x = (F32)in["x"].asReal();
        data.global_y = (F32)in["y"].asReal();
        data.global_z = (F32)in["z"].asReal();
        data.actual_area = in["area"].asInteger();
        data.dwell = (F32)in["dwell"].asReal();
        data.flags = (U8)in["flags"].asInteger();
        data.snapshot_id = in["snapshot"].asUUID();
        floater->displayParcelDetails(data);
    }
    else if (what == "event")
    {
        LLEventInfo info;
        info.mID = (U32)in["id"].asInteger();
        info.mName = in["name"].asString();
        info.mDesc = in["desc"].asString();
        info.mSimName = in["sim"].asString();
        info.mPosGlobal = LLVector3d(in["x"].asReal(), in["y"].asReal(), in["z"].asReal());
        info.mDuration = (U32)in["duration"].asInteger();
        info.mHasCover = in["cover"].asInteger() > 0;
        info.mCover = (U32)in["cover"].asInteger();
        info.mEventFlags = (U32)in["flags"].asInteger();
        info.mUnixTime = 0;
        floater->mEventID = info.mID;
        gEventNotifier.add(info);   // LLEventNotifier::processEventInfoReply: the floater's callback shows it
    }
    else if (what == "classified")
    {
        LLAvatarClassifiedInfo info;
        info.classified_id = in["id"].asUUID();
        info.name = in["name"].asString();
        info.description = in["desc"].asString();
        info.price_for_listing = in["price"].asInteger();
        info.parcel_id = in["parcel"].asUUID();
        info.pos_global = LLVector3d(in["x"].asReal(), in["y"].asReal(), in["z"].asReal());
        info.snapshot_id = in["snapshot"].asUUID();
        info.flags = in["mature"].asBoolean() ? CLASSIFIED_FLAG_MATURE : 0;
        LLAvatarClassifiedInfo* ptr = &info;
        floater->displayClassifiedDetails(ptr);
    }
}

} // namespace search
} // namespace cf
