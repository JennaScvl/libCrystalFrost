/**
 * @file llfloaterworldmap.h
 * @brief LLFloaterWorldMap class definition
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
 *
 * libcrystalfrost: Firestorm's llfloaterworldmap.h as the model of the renderer's world map window (channel "map",
 * port/cf_world_map_model.h). LLFloaterWorldMap is not an llui floater: it is a renderer window's model
 * (cf::search::ModelWindow, port/cf_model_window.h) whose widgets are the widget models published by Firestorm's
 * names (floater_world_map.xml). It exists from the world UI's start (LLViewerWindow::initWorldUI: "Force
 * gFloaterWorldMap to initialize") to the library's end; showing and hiding it is the renderer's window opening and
 * closing. Edits are marked `// libcrystalfrost:`.
 */

/*
 * Map of the entire world, with multiple background images,
 * avatar tracking, teleportation by double-click, etc.
 */

#ifndef LL_LLFLOATERWORLDMAP_H
#define LL_LLFLOATERWORLDMAP_H

#include "cf_model_window.h"    // libcrystalfrost: the window model and its widgets (for llfloater.h)
#include "llmapimagetype.h"
#include "llremoteparcelrequest.h"
#include "llslurl.h"
#include "lltracker.h"

#include <memory>

// <FS:Ansariel> Parcel details on map
#include "llremoteparcelrequest.h"

class LLCtrlListInterface;
class LLFriendObserver;
class LLInventoryModel;
class LLInventoryObserver;
class LLItemInfo;
class LLLineEditor;
class LLTabContainer;
class LLWorldMapView;
class LLButton;
class LLCheckBoxCtrl;
class LLSliderCtrl;
class LLSpinCtrl;
class LLSearchEditor;
class LLComboBox;
class LLScrollListCtrl;
class LLUICtrl;     // libcrystalfrost
class LLPanel;      // libcrystalfrost
class LLView;       // libcrystalfrost

// libcrystalfrost: the widget models standing in for the floater's llui widgets (getChild<LLButton>("...") gives a
// cf::worldmap::Button), port/cf_model_window.h
namespace cf
{
namespace worldmap
{
    // LLUICtrl / LLIconCtrl: an icon's colour (LLUICtrl::setColor: the tracking icons)
    class Ctrl : public cf::search::WCtrl
    {
    public:
        void setColor(const LLColor4& color) { mColor = color; mHasColor = true; }
        void setThrob(bool throb) { mThrob = throb; }   // libcrystalfrost: the renderer throbs the colour's brightness
        LLSD sd() const override;
    private:
        LLColor4 mColor = LLColor4::white;
        bool mHasColor = false;
        bool mThrob = false;
    };
    // LLSpinCtrl / LLSliderCtrl (the coordinates, the zoom slider)
    class Spin : public cf::search::WSpin
    {
    public:
        void setValue(const LLSD& value) { set(llclamp((F32)value.asReal(), mMin, mMax)); }
        LLSD getValue() const { return LLSD((F64)get()); }
        void setMinValue(F32 min_value) { mMin = min_value; }
        void setMaxValue(F32 max_value) { mMax = max_value; }
        F32 getMinValue() const { return mMin; }
    };
    // LLComboBox (the friend and landmark combo boxes)
    class Combo : public cf::search::SCombo
    {
    public:
        void addSimpleElement(const std::string& label, EAddPosition pos, const LLSD& value) { add(label, value, pos); }
        // libcrystalfrost: selectItemRange(1, -1) + operateOnSelection(OP_DELETE): every item but the first
        void deleteAllButFirst();
        std::function<void()> mPrearrange;  // setPrearrangeCallback (the renderer's "prearrange" before the list opens)
        template<class F> void setPrearrangeCallback(F cb) { mPrearrange = cb; }
        template<class F> void setTextChangedCallback(F) {}    // CF-CUT(UI): no text entry in the renderer's combo box
    };
    // LLSearchEditor (the region name)
    class SearchEditor : public cf::search::WEditor
    {
    public:
        template<class F> void setFocusChangedCallback(F) {}   // CF-CUT(UI): the keyboard focus is the renderer's
        template<class F> void setTextChangedCallback(F cb) { mKeystroke = cb; }
    };
    // LLScrollListCtrl (the search results)
    class List : public cf::search::SList
    {
    public:
        enum EOperation { OP_DELETE = 1, OP_SELECT, OP_DESELECT };   // LLCtrlListInterface::EOperation
        void operateOnAll(int op)  // LLCtrlListInterface::EOperation
        {
            if (op == OP_DELETE) deleteAllItems();
            else if (op == OP_DESELECT) deselectAllItems();
        }
    };
    // LLPanel (the track controls' panel: its default button is the renderer's Enter handling)
    class Panel : public cf::search::WCtrl
    {
    public:
        void setDefaultBtn(cf::search::WButton* button) { mDefault = button; }
        cf::search::WButton* mDefault = nullptr;
    };

    template<class T> struct WidgetOf;
    template<> struct WidgetOf<LLButton>        { typedef cf::search::WButton type; };
    template<> struct WidgetOf<LLCheckBoxCtrl>  { typedef cf::search::WCheck type; };
    template<> struct WidgetOf<LLUICtrl>        { typedef Ctrl type; };
    template<> struct WidgetOf<LLView>          { typedef Ctrl type; };
    template<> struct WidgetOf<LLSpinCtrl>      { typedef Spin type; };
    template<> struct WidgetOf<LLSliderCtrl>    { typedef Spin type; };
    template<> struct WidgetOf<LLComboBox>      { typedef Combo type; };
    template<> struct WidgetOf<LLSearchEditor>  { typedef SearchEditor type; };
    template<> struct WidgetOf<LLScrollListCtrl> { typedef List type; };
    template<> struct WidgetOf<LLPanel>         { typedef Panel type; };
}
}

class LLWorldMapParcelInfoObserver : public LLRemoteParcelInfoObserver
{
public:
    LLWorldMapParcelInfoObserver(const LLVector3d& pos_global);
    ~LLWorldMapParcelInfoObserver();

    void processParcelInfo(const LLParcelData& parcel_data);
    void setParcelID(const LLUUID& parcel_id);
    void setErrorStatus(S32 status, const std::string& reason);

protected:
    LLVector3d  mPosGlobal;
    LLUUID      mParcelID;
};

class LLFloaterWorldMap : public cf::search::ModelWindow    // libcrystalfrost: public LLFloater
{
public:
    LLFloaterWorldMap(const LLSD& key);
    virtual ~LLFloaterWorldMap();

    // Prefer this to gFloaterWorldMap
    static LLFloaterWorldMap* getInstance();

    // CF-CUT(UI): createWorldMapView (the map view is the floater's model, made in postBuild)
    bool postBuild();

    /*virtual*/ void onOpen(const LLSD& key);
    /*virtual*/ void onClose(bool app_quitting);

    static void reloadIcons(void*);

    // CF-CUT(UI): reshape, handleHover, handleScrollWheel (the renderer zooms with the wheel: see cf_world_map_model.h)
    /*virtual*/ void draw() override;

    // CF-CUT(UI): onFocusLost (the cursor and the drag are the renderer's)

    // methods for dealing with inventory. The observe() method is
    // called during program startup. inventoryUpdated() will be
    // called by a helper object when an interesting change has
    // occurred.
    void observeInventory(LLInventoryModel* inventory);
    void inventoryChanged();

    // Calls for dealing with changes in friendship
    void observeFriends();
    void friendsChanged();

    // tracking methods
    void            trackAvatar( const LLUUID& avatar_id, const std::string& name );
    void            trackLandmark( const LLUUID& landmark_item_id );
    void            trackLocation(const LLVector3d& pos);
    void            trackEvent(const LLItemInfo &event_info);
    void            trackGenericItem(const LLItemInfo &item);
    void            trackURL(const std::string& region_name, S32 x_coord, S32 y_coord, S32 z_coord);

    static const LLUUID& getHomeID() { return sHomeID; }

    // A z_attenuation of 0.0f collapses the distance into the X-Y plane
    F32             getDistanceToDestination(const LLVector3d& pos_global, F32 z_attenuation = 0.5f) const;

    void            clearLocationSelection(bool clear_ui = false, bool dest_reached = false);
    void            clearAvatarSelection(bool clear_ui = false);
    void            clearLandmarkSelection(bool clear_ui = false);

    // Adjust the maximally zoomed out limit of the zoom slider so you can
    // see the whole world, plus a little.
    void            adjustZoomSliderBounds();

    // Catch changes in the sim list
    void            updateSims(bool found_null_sim);

    // teleport to the tracked item, if there is one
    void            teleport();
    void            onChangeMaturity();

    void            onClearBtn();

    //Slapp instigated avatar tracking
    void            avatarTrackFromSlapp( const LLUUID& id );

    void            processParcelInfo(const LLParcelData& parcel_data, const LLVector3d& pos_global) const;

    // ---- libcrystalfrost: the renderer's window ----
    void            onAction(const LLSD& in);       // its input (port/cf_world_map_model.h)
    LLSD            extraState() override;
    LLSD            openMessage() override { return mOpenMessage; }
    LLSD            mOpenMessage;
    bool            mViewSized = false;             // the renderer reported its canvas size since the floater opened
    void            closeFloater() override;        // LLFloater::closeFloater: onClose, then the renderer hides it
    LLWorldMapView* getMapView() const { return mMapView.get(); }
    bool            isInVisibleChain() const { return isShown(); }
    std::string     getString(const std::string& name, const LLStringUtil::format_map_t& args = LLStringUtil::format_map_t()) const;
    template<class T> typename cf::worldmap::WidgetOf<T>::type* getChild(const std::string& name)
    {
        return mWidgets.get<typename cf::worldmap::WidgetOf<T>::type>(name);
    }
    // LLView::getChildView: any widget by name (a check box too), a plain one when there is none yet
    cf::search::WCtrl* getChildView(const std::string& name)
    {
        if (cf::search::WCtrl* ctrl = mWidgets.findCtrl(name))
        {
            return ctrl;
        }
        return getChild<LLView>(name);
    }
    bool            childHasKeyboardFocus(const std::string&) const { return false; }  // CF-CUT(UI): the renderer's focus
    bool            hasFocus() const { return false; }                                  // CF-CUT(UI)
    // the session ends (Firestorm's quit): tracking and the region data go (the floater stays, as Firestorm's for the
    // process)
    void            logout();

protected:
    void            onGoHome();

    void            onLandmarkComboPrearrange();
    void            onLandmarkComboCommit();

    void            onAvatarComboPrearrange();
    void            onAvatarComboCommit();

    void            onComboTextEntry( );
    void            onSearchTextEntry( );

    void            onClickTeleportBtn();
    void            onShowTargetBtn();
    void            onShowAgentBtn();
    void            onCopySLURL();
    // <FS:Ansariel> Alchemy region tracker
    void            onTrackRegion();

    // <FS:Ansariel> Use own expand/collapse function
    //void            onExpandCollapseBtn();

    void            centerOnTarget(bool animate);
    void            updateLocation();

    // fly to the tracked item, if there is one
    void            fly();

    void            buildLandmarkIDLists();
    void            flyToLandmark();
    void            teleportToLandmark();

    void            buildAvatarIDList();
    void            flyToAvatar();
    void            teleportToAvatar();

    void            updateSearchEnabled();
    // CF-CUT(UI): onLocationFocusChanged (the keyboard focus is the renderer's)
    void            onLocationCommit();
    void            onCoordinatesCommit();
    void            onCommitSearchResult(bool from_search);

    void            onTeleportFinished();

private:
    std::unique_ptr<LLWorldMapView> mMapView; // Panel displaying the map (libcrystalfrost: owned; not a child view)

    // update display of teleport destination coordinates - pos is in global coordinates
    void updateTeleportCoordsDisplay( const LLVector3d& pos );

    // enable/disable teleport destination coordinates
    void enableTeleportCoordsDisplay( bool enabled );

    void            requestParcelInfo(const LLVector3d& pos_global, const LLVector3d& region_origin);
    LLVector3d      mRequestedGlobalPos;
    bool            mShowParcelInfo;
    LLWorldMapParcelInfoObserver* mParcelInfoObserver;

    uuid_vec_t      mLandmarkAssetIDList;
    uuid_vec_t      mLandmarkItemIDList;

    static const LLUUID sHomeID;

    LLInventoryModel* mInventory;
    LLInventoryObserver* mInventoryObserver;
    LLFriendObserver* mFriendObserver;

    std::string             mCompletingRegionName;
    // Local position from trackURL() request, used to select final
    // position once region lookup complete.
    LLVector3               mCompletingRegionPos;

    std::string             mLastRegionName;
    bool                    mWaitingForTracker;

    bool                    mIsClosing;
    bool                    mSetToUserPosition;
    bool                    mProcessingSearchUpdate; // Don't update search string from what user set it to

    LLVector3d              mTrackedLocation;
    LLTracker::ETrackingStatus mTrackedStatus;
    std::string             mTrackedSimName;
    LLUUID                  mTrackedAvatarID;
    LLSLURL                 mSLURL;

    // libcrystalfrost: the widget models (cf::worldmap::WidgetOf) of the llui widgets
    cf::search::WButton*    mTeleportButton = nullptr;
    cf::search::WButton*    mShowDestinationButton = nullptr;
    cf::search::WButton*    mCopySlurlButton = nullptr;
    cf::search::WButton*    mGoHomeButton = nullptr;
    cf::search::WButton*    mSearchButton = nullptr;

    cf::search::WCheck*     mPeopleCheck = nullptr;
    cf::search::WCheck*     mInfohubCheck = nullptr;
    cf::search::WCheck*     mLandSaleCheck = nullptr;
    cf::search::WCheck*     mEventsCheck = nullptr;
    cf::search::WCheck*     mEventsMatureCheck = nullptr;
    cf::search::WCheck*     mEventsAdultCheck = nullptr;

    cf::worldmap::Ctrl*     mFriendAvatarIcon = nullptr;
    cf::worldmap::Ctrl*     mLandmarkIcon = nullptr;
    cf::worldmap::Ctrl*     mLocationIcon = nullptr;

    cf::worldmap::SearchEditor* mLocationEditor = nullptr;
    // <FS> [FIRE-35333] OpenSim needs to be able to adjust the minValue
    /*
    LLUICtrl*               mTeleportCoordSpinX = nullptr;
    LLUICtrl*               mTeleportCoordSpinY = nullptr;
    LLUICtrl*               mTeleportCoordSpinZ = nullptr;
    */
    cf::worldmap::Spin*     mTeleportCoordSpinX = nullptr;
    cf::worldmap::Spin*     mTeleportCoordSpinY = nullptr;
    cf::worldmap::Spin*     mTeleportCoordSpinZ = nullptr;
    // </FS>

    cf::worldmap::Spin*     mZoomSlider = nullptr;

    cf::worldmap::Combo*    mLandmarkCombo = nullptr;
    cf::worldmap::Combo*    mFriendCombo = nullptr;

    cf::worldmap::List*     mSearchResults = nullptr;

    cf::worldmap::Panel*    mTrackCtrlsPanel = nullptr;

    boost::signals2::connection mTeleportFinishConnection;
};

extern LLFloaterWorldMap* gFloaterWorldMap;


// libcrystalfrost: CF-CUT(UI): LLPanelHideBeacon (Firestorm creates none: llviewerwindow.cpp has it commented out)

#endif

