/*
 * libcrystalfrost - Firestorm's group panels as models (private to port/cf_group_*.cpp; protocol in cf_group_model.h).
 *
 * The classes keep Firestorm's names, members and code (llpanelgroup.h, llpanelgroupgeneral.h, llpanelgrouproles.h,
 * llpanelgroupnotices.h, llpanelgrouplandmoney.h, llpanelgroupexperiences.h, llpanelgroupcreate.h, fsfloatergroup.h,
 * llpanelgroupinvite.h, llpanelgroupbulk*.h, llfloatergroupinvite.h, llfloatergroupbulkban.h, fsfloatergrouptitles.h,
 * llfloatergroups.h). They are not llui panels: their widgets are the models of port/cf_group_widgets.h, owned by the
 * window by Firestorm's widget names. The classes live in cf::group so that the seams' classes of the same name
 * (port/seams/llpanelgroup.h, llfloatergroupinvite.h ...) can forward to them.
 *
 * This library is derived from the Firestorm viewer and is licensed under
 * the GNU Lesser General Public License, version 2.1.
 */
#ifndef CF_GROUP_PANELS_H
#define CF_GROUP_PANELS_H

#include "cf_group_widgets.h"

#include "llgroupmgr.h"
#include "llvoiceclient.h"   // LLVoiceClientStatusObserver (the call button)
#include "llevent.h"
#include "llinventory.h"
#include "llpointer.h"
#include "lltimer.h"
#include "llavatarname.h"

#include <boost/signals2.hpp>
#include <unordered_map>

class LLAgent;
class LLOfferInfo;
class LLMessageSystem;

namespace cf
{
namespace group
{
    // llpanelgroup.h
    const F32 UPDATE_MEMBERS_SECONDS_PER_FRAME = 0.005f; // 5ms

    typedef WCtrl     LLUICtrl;
    typedef WButton   LLButton;
    typedef WText     LLTextBox;
    typedef WText     LLTextBase;
    typedef WEditor   LLLineEditor;
    typedef WEditor   LLTextEditor;
    typedef WCheck    LLCheckBoxCtrl;
    typedef WSpin     LLSpinCtrl;
    typedef WCombo    LLComboBox;
    typedef WTexture  LLTextureCtrl;
    typedef WList     LLScrollListCtrl;
    typedef WList     LLNameListCtrl;
    typedef WRow      LLScrollListItem;
    typedef WCtrl     LLIconCtrl;
    typedef WCtrl     LLPanel_;

    // libcrystalfrost: the LLPanel parts the group panels use: their window's widgets by name, their XUI strings
    class GPanel
    {
    public:
        GPanel(WidgetSet* widgets, const std::string& xml_file, const std::string& panel_name)
            : mWidgets(widgets), mXmlFile(xml_file), mPanelName(panel_name) {}
        virtual ~GPanel() {}

        template<class T> T* getChild(const std::string& name, bool recurse = true) { return mWidgets->get<T>(name); }
        template<class T> T* findChild(const std::string& name, bool recurse = true) { return mWidgets->get<T>(name); }
        std::string getString(const std::string& name, const LLStringUtil::format_map_t& args = LLStringUtil::format_map_t()) const
        {
            return xuiString(mXmlFile, name, mPanelName, args);
        }
        bool hasString(const std::string& name) const { return !getString(name).empty(); }
        void childSetEnabled(const std::string& name, bool enabled) { mWidgets->get<WCtrl>(name)->setEnabled(enabled); }
        void childSetVisible(const std::string& name, bool visible) { mWidgets->get<WCtrl>(name)->setVisible(visible); }
        WidgetSet* widgets() const { return mWidgets; }

    protected:
        WidgetSet*  mWidgets;
        std::string mXmlFile;
        std::string mPanelName;
    };

    class LLPanelGroupTab;
    class LLPanelGroupGeneral;
    class LLPanelGroupRoles;
    class LLPanelGroupNotices;
    class LLPanelGroupLandMoney;
    class LLPanelGroupExperiences;
    class FSFloaterGroup;

    // ---- llpanelgroup.h --------------------------------------------------------------------------------------------

    class LLPanelGroup : public GPanel,
                         public LLGroupMgrObserver,
                         public LLVoiceClientStatusObserver,
                         public LLOldEvents::LLSimpleListener
    {
    public:
        LLPanelGroup(FSFloaterGroup* floater);
        virtual ~LLPanelGroup();

        virtual bool postBuild();

        void setGroupID(const LLUUID& group_id);

        void draw();

        void onOpen(const LLSD& key);

        // Group manager observer trigger.
        virtual void changed(LLGroupChange gc);

        // Implements LLVoiceClientStatusObserver::onChange() to enable the call
        // button when voice is available
        /*virtual*/ void onChange(EStatusType status, const LLSD& channelInfo, bool proximal);

        void showNotice(const std::string& subject,
                        const std::string& message,
                        const bool& has_inventory,
                        const std::string& inventory_name,
                        LLOfferInfo* inventory_offer);

        void notifyObservers();

        bool apply();
        void refreshData();
        void callGroup();
        void chatGroup();

        static void showNotice(const std::string& subject,
                               const std::string& message,
                               const LLUUID& group_id,
                               const bool& has_inventory,
                               const std::string& inventory_name,
                               LLOfferInfo* inventory_offer);

        const LLUUID& getID() const { return mID; }

        // libcrystalfrost: the renderer's input
        void onAction(const LLSD& in);
        LLSD getState() const;
        // CF-DEVIATION: the renderer owns the shown tab; "show_notices" is published as an event (FSFloaterGroup::publish)
        bool takeNoticesRequested() { bool r = mNoticesRequested; mNoticesRequested = false; return r; }

        WidgetSet mOwnWidgets;  // libcrystalfrost: declared first: the tabs read their widgets until they are destroyed
        std::unique_ptr<LLPanelGroupGeneral>     mPanelGeneral;
        std::unique_ptr<LLPanelGroupRoles>       mPanelRoles;
        std::unique_ptr<LLPanelGroupNotices>     mPanelNotices;
        std::unique_ptr<LLPanelGroupLandMoney>   mPanelLand;
        std::unique_ptr<LLPanelGroupExperiences> mPanelExperiences;

    protected:
        virtual void update(LLGroupChange gc);

        void onBtnJoin();
        void onBtnActivate();

        static void onBtnApply(void*);
        static void onBtnRefresh(void*);
        static void onBtnGroupCallClicked(void*);
        static void onBtnGroupChatClicked(void*);

    protected:
        bool    apply(LLPanelGroupTab* tab);

        LLTimer mRefreshTimer;

        bool mSkipRefresh;

        std::string mDefaultNeedsApplyMesg;
        std::string mWantApplyMesg;

        std::vector<LLPanelGroupTab* > mTabs;

        LLTextBox*      mGroupNameCtrl = nullptr;
        LLButton*       mButtonJoin = nullptr;
        LLButton*       mButtonActivate = nullptr;
        LLButton*       mButtonApply = nullptr;
        LLButton*       mButtonCall = nullptr;
        LLButton*       mButtonChat = nullptr;
        LLButton*       mButtonRefresh = nullptr;
        LLTextBox*      mJoinText;

        // <FS:Ansariel> TabContainer switch
        bool    mIsUsingTabContainer;

        // libcrystalfrost: the tab container ("groups_accordion"): the hidden tabs; whether the container is enabled
        // (refreshData disables it for 5 seconds). CF-DEVIATION: the selected tab is the renderer's; onOpen's
        // "show_notices" only raises mNoticesRequested (published as the "notices_requested" event)
        bool mNoticesRequested = false;
        std::map<std::string, bool> mTabVisible;
        bool mTabsEnabled = true;
        FSFloaterGroup* mFloater;

    private:
        bool handleEvent(LLPointer<LLOldEvents::LLEvent> event, const LLSD& userdata); // for agent group list changes
    };

    class LLPanelGroupTab : public GPanel
    {
    public:
        LLPanelGroupTab(WidgetSet* widgets, const std::string& xml_file, const std::string& panel_name);
        virtual ~LLPanelGroupTab();

        // Triggered when the tab becomes active.
        virtual void activate() { }

        // Triggered when the tab becomes inactive.
        virtual void deactivate() { }

        // Asks if something needs to be applied.
        // If returning true, this function should modify the message to the user.
        virtual bool needsApply(std::string& mesg) { return false; }

        // Asks if there is currently a modal dialog being shown.
        virtual bool hasModal() { return mHasModal; }

        // Request to apply current data.
        // If returning fail, this function should modify the message to the user.
        virtual bool apply(std::string& mesg) { return true; }

        // Request a cancel of changes
        virtual void cancel() { }

        // Triggered when group information changes in the group manager.
        virtual void update(LLGroupChange gc) { }

        // This just connects the help button callback.
        virtual bool postBuild();

        virtual bool isVisibleByAgent(LLAgent* agentp);

        virtual void setGroupID(const LLUUID& id) {mGroupID = id;};

        void notifyObservers() {};

        const LLUUID& getGroupID() const { return mGroupID;}

        virtual void setupCtrls (LLPanelGroup* parent) {};

        virtual void onFilterChanged() { }

        // libcrystalfrost: LLPanel::draw() each frame while shown
        virtual void draw() {}

    protected:
        LLUUID  mGroupID;
        bool mAllowEdit;
        bool mHasModal;
    };

    // ---- llpanelgroupgeneral.h -------------------------------------------------------------------------------------

    class LLPanelGroupGeneral : public LLPanelGroupTab
    {
    public:
        LLPanelGroupGeneral(WidgetSet* widgets);
        virtual ~LLPanelGroupGeneral();

        // LLPanelGroupTab
        virtual void activate();
        virtual bool needsApply(std::string& mesg);
        virtual bool apply(std::string& mesg);
        virtual void cancel();

        virtual void update(LLGroupChange gc);

        virtual bool postBuild();

        virtual void draw();

        virtual void setGroupID(const LLUUID& id);

        virtual void setupCtrls (LLPanelGroup* parent);

        // <FS:Ansariel> Re-add group member list on general panel
        void onNameCache(const LLUUID& update_id, LLGroupMemberData* member, const LLAvatarName& av_name, const LLUUID& av_id);

        // <FS:Ansariel> FIRE-20149: Refresh insignia texture when clicking the refresh button
        void refreshInsigniaTexture();

        // libcrystalfrost: the renderer's input
        void onAction(const std::string& what, const LLSD& in);

    // <FS> Copy button callbacks
    protected:
        void onCopyURI();
        void onCopyName();
    // </FS>

    private:
        void    reset();

        void    resetDirty();

        static void onFocusEdit(LLUICtrl* ctrl, void* data);
        static void onCommitAny(LLUICtrl* ctrl, void* data);
        static void onCommitUserOnly(LLUICtrl* ctrl, void* data);
        static void onCommitEnrollment(LLUICtrl* ctrl, void* data);
        static void onClickInfo(void* userdata);

        void updateChanged();
        bool confirmMatureApply(const LLSD& notification, const LLSD& response);

        bool            mChanged;
        bool            mFirstUse;
        std::string     mIncompleteMemberDataStr;

        // Group information (include any updates in updateChanged)
        LLLineEditor        *mGroupNameEditor;
        LLTextBox           *mFounderName;
        LLTextureCtrl       *mInsignia;
        LLTextEditor        *mEditCharter;

        // Options (include any updates in updateChanged)
        LLCheckBoxCtrl  *mCtrlShowInGroupList;
        LLCheckBoxCtrl  *mCtrlOpenEnrollment;
        LLCheckBoxCtrl  *mCtrlEnrollmentFee;
        LLSpinCtrl      *mSpinEnrollmentFee;
        LLCheckBoxCtrl  *mCtrlReceiveNotices;
        LLCheckBoxCtrl  *mCtrlListGroup;
        LLTextBox       *mActiveTitleLabel;
        LLComboBox      *mComboActiveTitle;
        LLComboBox      *mComboMature;
        LLCheckBoxCtrl  *mCtrlReceiveGroupChat; // <exodus/>

        LLUUID mIteratorGroup; // <FS:ND/> FIRE-6074; UUID of the group mMemberProgress belongs to.

        // <FS:Ansariel> For storing group name for copy name button
        std::string     mGroupName;

        // <FS:Ansariel> Re-add group member list on general panel
        static void openProfile(void* data);
        void addMember(LLGroupMemberData* member);
        void updateMembers();

        LLGroupMgrGroupData::member_list_t::iterator mMemberProgress;
        typedef std::unordered_map<LLUUID, boost::signals2::connection> avatar_name_cache_connection_map_t;
        avatar_name_cache_connection_map_t mAvatarNameCacheConnections;

        bool            mPendingMemberUpdate;
        LLNameListCtrl* mListVisibleMembers;
        // </FS:Ansariel>

        // libcrystalfrost: the founder (the text box shows "secondlife:///app/agent/<id>/inspect", its name)
    public:
        LLUUID mFounderID;
    };

    // ---- llpanelgrouproles.h ---------------------------------------------------------------------------------------

    class LLPanelGroupSubTab;
    class LLPanelGroupMembersSubTab;
    class LLPanelGroupRolesSubTab;
    class LLPanelGroupActionsSubTab;
    class LLPanelGroupBanListSubTab;

    typedef std::map<std::string,std::string> icon_map_t;

    class LLPanelGroupRoles : public LLPanelGroupTab
    {
    public:
        LLPanelGroupRoles(WidgetSet* widgets);
        virtual ~LLPanelGroupRoles();

        // Allow sub tabs to ask for sibling controls.
        friend class LLPanelGroupMembersSubTab;
        friend class LLPanelGroupRolesSubTab;
        friend class LLPanelGroupActionsSubTab;

        virtual bool postBuild();
        virtual bool isVisibleByAgent(LLAgent* agentp);


        bool handleSubTabSwitch(const LLSD& data);

        // Checks if the current tab needs to be applied, and tries to switch to the requested tab.
        bool attemptTransition();

        // Switches to the requested tab (will close() if requested is NULL)
        void transitionToTab();

        // Used by attemptTransition to query the user's response to a tab that needs to apply.
        bool handleNotifyCallback(const LLSD& notification, const LLSD& response);
        bool onModalClose(const LLSD& notification, const LLSD& response);

        // Most of these messages are just passed on to the current sub-tab.
        virtual void activate();
        virtual void deactivate();
        virtual bool needsApply(std::string& mesg);
        virtual bool hasModal();
        virtual bool apply(std::string& mesg);
        virtual void cancel();
        virtual void update(LLGroupChange gc);

        virtual void setGroupID(const LLUUID& id);

        // <FS:Ansariel> CTRL-F focusses local search editor
        LLPanelGroupSubTab* getCurrentTab() const;

        // libcrystalfrost: the sub tab container ("roles_tab_container"): LLTabContainer::selectTab / getCurrentPanel
        bool selectTab(S32 which);
        bool selectTabByName(const std::string& name);
        void selectTabPanel(LLPanelGroupTab* panel);
        LLPanelGroupTab* getCurrentPanel() const;
        LLPanelGroupTab* getPanelByName(const std::string& name) const;
        const std::string& getCurrentTabName() const;
        void draw();
        // CF-DEVIATION: the renderer owns the shown sub tab; its "fetch_*" requests activate a sub tab here
        // (mRendererSubTab: the last one asked for, kept across setGroupID); the PanelGroupApply answer is published
        // as the "leave_answer" event
        std::string mRendererSubTab;
        void publishLeaveAnswer(bool proceed);
        void onAction(const std::string& what, const LLSD& in);

        std::unique_ptr<LLPanelGroupMembersSubTab>  mMembersTab;
        std::unique_ptr<LLPanelGroupRolesSubTab>    mRolesTab;
        std::unique_ptr<LLPanelGroupActionsSubTab>  mActionsTab;
        std::unique_ptr<LLPanelGroupBanListSubTab>  mBanTab;

    protected:
        LLPanelGroupTab*        mCurrentTab;
        LLPanelGroupTab*        mRequestedTab;
        bool                    mFirstUse;

        std::string             mDefaultNeedsApplyMesg;
        std::string             mWantApplyMesg;

        // libcrystalfrost: the sub tabs in their container's order, and the shown one
        std::vector<std::pair<std::string, LLPanelGroupTab*>> mSubTabs;
        S32 mSubTabIndex = 0;
    };


    class LLPanelGroupSubTab : public LLPanelGroupTab
    {
    public:
        LLPanelGroupSubTab(WidgetSet* widgets, const std::string& panel_name);
        virtual ~LLPanelGroupSubTab();

        virtual bool postBuild();

        // This allows sub-tabs to collect child widgets from a higher level in the view hierarchy.
        virtual bool postBuildSubTab(LLPanelGroupRoles* root);

        virtual void setSearchFilter( const std::string& filter );

        virtual void activate();
        virtual void deactivate();

        // Helper functions
        bool matchesActionSearchFilter(std::string action);


        void setFooterEnabled(bool enable);

        virtual void setGroupID(const LLUUID& id);

        // libcrystalfrost: the footer's widgets (LLView::setAllChildrenEnabled on the footer panel)
        std::vector<std::string> mFooterWidgets;
        bool mFooterEnabled = true;
        const std::string& getSearchFilter() const { return mSearchFilter; }

    protected:
        void buildActionsList(LLScrollListCtrl* ctrl,
                                     U64 allowed_by_some,
                                     U64 allowed_by_all,
                                     std::function<void(LLCheckBoxCtrl*)> commit_callback,
                                     bool show_all,
                                     bool filter,
                                     bool is_owner_role);
        void buildActionCategory(LLScrollListCtrl* ctrl,
                                        U64 allowed_by_some,
                                        U64 allowed_by_all,
                                        LLRoleActionSet* action_set,
                                        std::function<void(LLCheckBoxCtrl*)> commit_callback,
                                        bool show_all,
                                        bool filter,
                                        bool is_owner_role);

    protected:
        std::string mSearchFilter;

        icon_map_t  mActionIcons;

        bool mActivated;

        bool mHasGroupBanPower; // Used to communicate between action sets due to the dependency between
                                // GP_GROUP_BAN_ACCESS and GP_EJECT_MEMBER and GP_ROLE_REMOVE_MEMBER

        void setOthersVisible(bool b);
    };


    class LLPanelGroupMembersSubTab : public LLPanelGroupSubTab
    {
    public:
        LLPanelGroupMembersSubTab(WidgetSet* widgets);
        virtual ~LLPanelGroupMembersSubTab();

        virtual bool postBuildSubTab(LLPanelGroupRoles* root);

        static void onMemberSelect(LLUICtrl*, void*);
        void handleMemberSelect();

        static void onMemberDoubleClick(void*);
        void handleMemberDoubleClick();

        static void onInviteMember(void*);
        void handleInviteMember();

        static void onEjectMembers(void*);
        void handleEjectMembers();
        void sendEjectNotifications(const LLUUID& group_id, const uuid_vec_t& selected_members);
        bool handleEjectCallback(const LLSD& notification, const LLSD& response);
        void confirmEjectMembers();

        static void onRoleCheck(LLUICtrl* check, void* user_data);
        void handleRoleCheck(const LLUUID& role_id,
                             LLRoleMemberChangeType type);

        static void onBanMember(void* user_data);
        void handleBanMember();
        bool handleBanCallback(const LLSD& notification, const LLSD& response);
        void confirmBanMembers();

        void applyMemberChanges();
        bool addOwnerCB(const LLSD& notification, const LLSD& response);

        virtual void activate();
        virtual void deactivate();
        virtual void cancel();
        virtual bool needsApply(std::string& mesg);
        virtual bool apply(std::string& mesg);
        virtual void update(LLGroupChange gc);
        void updateMembers();

        virtual void draw();

        virtual void setGroupID(const LLUUID& id);

        void addMemberToList(LLGroupMemberData* data);
        void onNameCache(const LLUUID& update_id, LLGroupMemberData* member, const LLAvatarName& av_name, const LLUUID& av_id);

    protected:
        typedef std::map<LLUUID, LLRoleMemberChangeType> role_change_data_map_t;
        typedef std::map<LLUUID, role_change_data_map_t*> member_role_changes_map_t;

        bool matchesSearchFilter(const std::string& fullname);

        U64  getAgentPowersBasedOnRoleChanges(const LLUUID& agent_id);
        bool getRoleChangeType(const LLUUID& member_id,
                               const LLUUID& role_id,
                               LLRoleMemberChangeType& type);

        LLNameListCtrl*     mMembersList;
        LLScrollListCtrl*   mAssignedRolesList;
        LLScrollListCtrl*   mAllowedActionsList;
        LLButton*           mEjectBtn;
        LLButton*           mBanBtn;

        bool mChanged;
        bool mPendingMemberUpdate;
        bool mHasMatch;

        member_role_changes_map_t mMemberRoleChangeData;
        U32 mNumOwnerAdditions;

        LLGroupMgrGroupData::member_list_t::iterator mMemberProgress;
        typedef std::map<LLUUID, boost::signals2::connection> avatar_name_cache_connection_map_t;
        avatar_name_cache_connection_map_t mAvatarNameCacheConnections;

    // [FS:CR] FIRE-12276
    public:
        void onExportMembersToXML();
    };


    class LLPanelGroupRolesSubTab : public LLPanelGroupSubTab
    {
    public:
        LLPanelGroupRolesSubTab(WidgetSet* widgets);
        virtual ~LLPanelGroupRolesSubTab();

        virtual bool postBuildSubTab(LLPanelGroupRoles* root);

        virtual void activate();
        virtual void deactivate();
        virtual bool needsApply(std::string& mesg);
        virtual bool apply(std::string& mesg);
        virtual void cancel();
        bool matchesSearchFilter(std::string rolename, std::string roletitle);
        virtual void update(LLGroupChange gc);

        static void onRoleSelect(LLUICtrl*, void*);
        void handleRoleSelect();
        void buildMembersList();

        bool addActionCB(const LLSD& notification, const LLSD& response, U64 power);

        static void onPropertiesKey(LLLineEditor*, void*);

        void onDescriptionKeyStroke(LLTextEditor* caller);

        static void onDescriptionCommit(LLUICtrl*, void*);

        static void onMemberVisibilityChange(LLUICtrl*, void*);
        void handleMemberVisibilityChange(bool value);

        static void onCreateRole(void*);
        void handleCreateRole();

        static void onCopyRole(void*);
        void handleCopyRole();

        static void onDeleteRole(void*);
        void handleDeleteRole();

        void saveRoleChanges(bool select_saved_role);

        virtual void setGroupID(const LLUUID& id);

        bool    mFirstOpen;

        // libcrystalfrost: the role editors' commits (setCommitOnFocusLost) and keystrokes
        void onAction(const std::string& what, const LLSD& in);

    protected:
        void handleActionCheck(LLCheckBoxCtrl* ctrl, bool force);
        LLSD createRoleItem(const LLUUID& role_id, std::string name, std::string title, S32 members);

        LLScrollListCtrl* mRolesList;
        LLNameListCtrl* mAssignedMembersList;
        LLScrollListCtrl* mAllowedActionsList;

        LLLineEditor* mRoleName;
        LLLineEditor* mRoleTitle;
        LLTextEditor* mRoleDescription;

        LLUICtrl*       mMembersNotLoadedLbl;
        LLCheckBoxCtrl* mMemberVisibleCheck;
        LLButton*       mDeleteRoleButton;
        LLButton*       mCreateRoleButton;
        LLButton*       mCopyRoleButton;

        LLUUID  mSelectedRole;
        bool    mHasRoleChange;
        std::string mRemoveEveryoneTxt;
    };


    class LLPanelGroupActionsSubTab : public LLPanelGroupSubTab
    {
    public:
        LLPanelGroupActionsSubTab(WidgetSet* widgets);
        virtual ~LLPanelGroupActionsSubTab();

        virtual bool postBuildSubTab(LLPanelGroupRoles* root);


        virtual void activate();
        virtual void deactivate();
        virtual bool needsApply(std::string& mesg);
        virtual bool apply(std::string& mesg);
        virtual void update(LLGroupChange gc);
        virtual void onFilterChanged();

        void handleActionSelect();

        virtual void setGroupID(const LLUUID& id);
    protected:
        LLScrollListCtrl*   mActionList;
        LLScrollListCtrl*   mActionRoles;
        LLNameListCtrl*     mActionMembers;

        LLTextEditor*   mActionDescription;
    };


    class LLPanelGroupBanListSubTab : public LLPanelGroupSubTab
    {
    public:
        LLPanelGroupBanListSubTab(WidgetSet* widgets);
        virtual ~LLPanelGroupBanListSubTab() {}

        virtual bool postBuildSubTab(LLPanelGroupRoles* root);

        virtual void activate();
        virtual void update(LLGroupChange gc);
        virtual void onFilterChanged();             // <FS:Zi> FIRE-31653: add banlist filter editor
        virtual void draw();

        static void onBanEntrySelect(LLUICtrl* ctrl, void* user_data);
        void handleBanEntrySelect();

        static void onCreateBanEntry(void* user_data);
        void handleCreateBanEntry();

        static void onDeleteBanEntry(void* user_data);
        void handleDeleteBanEntry();

        static void onRefreshBanList(void* user_data);
        void handleRefreshBanList();

    protected:
        void setBanCount(U32 ban_count);
        void populateBanList();

    public:
        virtual void setGroupID(const LLUUID& id);

    protected:
        LLNameListCtrl* mBanList;
        LLButton* mCreateBanButton;
        LLButton* mDeleteBanButton;
        LLButton* mRefreshBanListButton;
        LLTextBase* mBanCountText;

    };

    // ---- llpanelgroupnotices.h -------------------------------------------------------------------------------------

    class LLPanelGroupNotices : public LLPanelGroupTab
    {
    public:
        LLPanelGroupNotices(WidgetSet* widgets);
        virtual ~LLPanelGroupNotices();

        // LLPanelGroupTab
        virtual void activate();

        virtual bool postBuild();
        virtual bool isVisibleByAgent(LLAgent* agentp);

        void setItem(LLPointer<LLInventoryItem> inv_item);

        static void processGroupNoticesListReply(LLMessageSystem* msg, void** data);

        void showNotice(const std::string& subject,
                        const std::string& message,
                        const bool& has_inventory,
                        const std::string& inventory_name,
                        LLOfferInfo* inventory_offer);

        void refreshNotices();
        void updateSelected(); // FS:Beq FIRE-30667 group notices hang

        void clearNoticeList();

        virtual void setGroupID(const LLUUID& id);

        // libcrystalfrost: the renderer's input; the drop target ("drop_target", LLGroupDropTarget::handleDragAndDrop)
        void onAction(const std::string& what, const LLSD& in);
        bool dropItem(const LLUUID& item_id);
        LLSD getState() const;

    private:
        static void onClickRemoveAttachment(void* data);
        static void onClickOpenAttachment(void* data);
        static void onClickSendMessage(void* data);
        static void onClickNewMessage(void* data);
        static void onClickRefreshNotices(void* data);

        void processNotices(LLMessageSystem* msg);
        static void onSelectNotice(LLUICtrl* ctrl, void* data);

        enum ENoticeView
        {
            VIEW_PAST_NOTICE,
            CREATE_NEW_NOTICE
        };

        void arrangeNoticeView(ENoticeView view_type);

        LLPointer<LLInventoryItem>  mInventoryItem;

        LLLineEditor        *mCreateSubject;
        LLLineEditor        *mCreateInventoryName;
        LLTextEditor        *mCreateMessage;

        LLLineEditor        *mViewSubject;
        LLLineEditor        *mViewInventoryName;
        LLTextEditor        *mViewMessage;

        LLButton            *mBtnSendMessage;
        LLButton            *mBtnNewMessage;
        LLButton            *mBtnRemoveAttachment;
        LLButton            *mBtnOpenAttachment;
        LLButton            *mBtnGetPastNotices;

        LLUICtrl            *mPanelCreateNotice;
        LLUICtrl            *mPanelViewNotice;

        LLScrollListCtrl *mNoticesList;
        std::set<LLUUID>  mKnownNoticeIds; // Dupplicate avoidance, to avoid searching and inserting dupplciates into mNoticesList

        std::string     mNoNoticesStr;

        LLOfferInfo* mInventoryOffer;

        LLUUID mPrevSelectedNotice;

        static std::map<LLUUID,LLPanelGroupNotices*>    sInstances;

        // libcrystalfrost: the attachment's inventory icon (the drop target's item, the viewed notice's offer)
        std::string mCreateInventoryIcon;
        std::string mViewInventoryIcon;
    };

    // ---- llpanelgrouplandmoney.h -----------------------------------------------------------------------------------

    class LLPanelGroupLandMoney : public LLPanelGroupTab
    {
    public:
        LLPanelGroupLandMoney(WidgetSet* widgets);
        virtual ~LLPanelGroupLandMoney();
        virtual bool postBuild();
        virtual bool isVisibleByAgent(LLAgent* agentp);

        virtual void activate();
        virtual bool needsApply(std::string& mesg);
        virtual bool apply(std::string& mesg);
        virtual void cancel();
        virtual void update(LLGroupChange gc);

        static void processPlacesReply(LLMessageSystem* msg, void**);

        typedef std::map<LLUUID, LLPanelGroupLandMoney*> group_id_map_t;
        static group_id_map_t sGroupIDs;

        static void processGroupAccountDetailsReply(LLMessageSystem* msg,  void** data);
        static void processGroupAccountTransactionsReply(LLMessageSystem* msg, void** data);
        static void processGroupAccountSummaryReply(LLMessageSystem* msg, void** data);

        virtual void setGroupID(const LLUUID& id);

        virtual void onLandSelectionChanged();

        // libcrystalfrost: the renderer's input; the L$ tab container ("group_money_tab_container")
        void onAction(const std::string& what, const LLSD& in);
        LLSD getState() const;

        class impl;
        impl* mImplementationp;

        std::string mMoneyTab = "group_money_planning_tab";
        std::map<std::string, bool> mMoneyTabEnabled;
    };

    // ---- llpanelgroupexperiences.h ---------------------------------------------------------------------------------

    class LLPanelGroupExperiences : public LLPanelGroupTab
    {
    public:
        LLPanelGroupExperiences(WidgetSet* widgets);
        virtual ~LLPanelGroupExperiences();

        // LLPanelGroupTab
        virtual void activate();

        virtual bool postBuild();

        virtual void setGroupID(const LLUUID& id);

        void setExperienceList(const LLSD& experiences);

    protected:
        LLScrollListCtrl* mExperiencesList;

    private:
        static void groupExperiencesResults(LLUUID group_id, const LLSD &);
    };

    // ---- llpanelgroupcreate.h --------------------------------------------------------------------------------------

    class LLPanelGroupCreate : public GPanel
    {
    public:
        LLPanelGroupCreate();
        virtual ~LLPanelGroupCreate();

        bool postBuild();

        void onOpen(const LLSD& key);

        static void refreshCreatedGroup(const LLUUID& group_id);

        // libcrystalfrost: the renderer's input
        void onAction(const LLSD& in);
        WidgetSet mOwnWidgets;

    private:
        void addMembershipRow(const std::string &name);
        bool confirmMatureApply(const LLSD& notification, const LLSD& response);
        void onBtnCreate();
        void onBackBtnClick();
        void createGroup();

        LLComboBox       *mComboMature;
        LLButton         *mCreateButton;
        LLCheckBoxCtrl   *mCtrlOpenEnrollment;
        LLCheckBoxCtrl   *mCtrlEnrollmentFee;
        LLTextEditor     *mEditCharter;
        LLTextureCtrl    *mInsignia;
        LLLineEditor     *mGroupNameEditor;
        LLScrollListCtrl *mMembershipList;
        LLSpinCtrl       *mSpinEnrollmentFee;
    };

    // ---- fsfloatergroup.h ------------------------------------------------------------------------------------------

    class FSFloaterGroup
    {
    public:
        FSFloaterGroup(const LLSD& seed);
        ~FSFloaterGroup();
        void onOpen(const LLSD& key);

        bool postBuild();

        void setGroup(const LLUUID& group_id);

        void setGroupName(const std::string& group_name);
        LLPanelGroup* getGroupPanel() const { return mGroupPanel; };
        LLPanelGroupCreate* getCreatePanel() const { return mGroupCreatePanel; }   // libcrystalfrost

        static FSFloaterGroup* openGroupFloater(const LLUUID& group_id);
        static FSFloaterGroup* openGroupFloater(const LLSD& params);
        static void closeGroupFloater(const LLUUID& group_id);
        static bool isFloaterVisible(const LLUUID& group_id);
        static FSFloaterGroup* getInstance(const LLUUID& group_id);
        static FSFloaterGroup* findInstance(const LLUUID& group_id);

        // libcrystalfrost: the floater's life and its publishing (LLFloater's parts the renderer replaces)
        const LLSD& getKey() const { return mKey; }
        LLUUID getGroupID() const { return mKey["group_id"].asUUID(); }
        bool isCreate() const { return mIsCreateGroup; }
        void setTitle(const std::string& title) { mTitle = title; }
        const std::string& getTitle() const { return mTitle; }
        bool getVisible() const { return mShown; }
        void openFloater(const LLSD& key);
        void closeFloater();
        bool isDead() const { return mClosed; }
        void publish();
        void draw();
        void onAction(const LLSD& in);
        void forceRepublish() { mPublisher.forceAll(); mOpenPending = true; }

    private:
        LLPanelGroup*       mGroupPanel;
        LLPanelGroupCreate* mGroupCreatePanel;
        bool                mIsCreateGroup;

        std::unique_ptr<LLPanelGroup>       mGroupPanelOwned;
        std::unique_ptr<LLPanelGroupCreate> mGroupCreatePanelOwned;
        LLSD                mKey;
        std::string         mTitle;
        bool                mShown = false;
        bool                mClosed = false;
        bool                mOpenPending = false;
        std::string         mSelectTabPending;
        WindowPublisher     mPublisher;
    };

    FSFloaterGroup* findGroupFloater(const LLUUID& group_id);

    // the windows of cf_group_windows.cpp (invite, ban, titles, group picker)
    void flushWindows();
    void windowsLogout();
    void inviteAction(const LLSD& in);
    void banAction(const LLSD& in);
    void titlesAction(const LLSD& in);
    void pickerAction(const LLSD& in);
    bool titlesVisible();
    void showTitles(bool toggle);
    void hideTitles();
    void testWindows(const LLSD& in);
} // namespace group
} // namespace cf

#endif // CF_GROUP_PANELS_H
