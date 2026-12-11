/**
 * @file cf_profile_model.cpp
 * @brief libcrystalfrost: Firestorm's avatar profile (llfloaterprofile.cpp, llpanelprofile.cpp, llpanelavatar.cpp,
 *        llpanelprofilepicks.cpp, llpanelprofileclassifieds.cpp) as a model for the renderer's profile windows.
 *
 * The classes keep Firestorm's names and code. They are not llui panels: each widget a panel reads or sets is a
 * member holding that widget's value (an editor's text, a button's visibility and enabled state, a check box), and
 * the floater publishes them to the renderer (UI model channel "profile", protocol in port/cf_profile_model.h).
 * The renderer's input calls the callbacks Firestorm's widgets call (onSaveDescriptionChanges, onCommitMenu,
 * onClickNewBtn ...). Drawing, layout, focus, tooltips, loading indicators' animation and the LLTextEditor URL
 * parsing are CF-CUT(UI) (the renderer's); marked edits are `// libcrystalfrost:`; gaps CF-PORT-NEXT.
 *
 * Lifetimes: llui deletes floaters and panels at the end of the frame; here a closed floater, and the pick and
 * classified panels a tab container drops, are deleted at the next flush (they may be on the call stack, or in the
 * observer list LLAvatarPropertiesProcessor::notifyObservers walks). Notification callbacks that Firestorm binds to
 * a panel's `this` are bound to the avatar id and find the panel again (the window may have closed meanwhile).
 *
 * $LicenseInfo:firstyear=2022&license=viewerlgpl$
 * Second Life Viewer Source Code
 * Copyright (C) 2022, Linden Research, Inc.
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
#include "cf_profile_model.h"

#include "llavatarnamecache.h"
#include "llsdutil.h"
#include "llslurl.h"
#include "lldateutil.h" //ageFromDate

#include "llclipboard.h"
#include "llurlaction.h"
#include "lluicolortable.h"

#include "llagent.h" //gAgent
#include "llagentbenefits.h"
#include "llagentpicksinfo.h"
#include "llavataractions.h"
#include "llvoiceclient.h"       // LLVoiceClientStatusObserver (the call menu item)
#include "llavatariconctrl.h"   // LLAvatarIconIDCache
#include "llavatarpropertiesprocessor.h"
#include "llcallingcard.h"
#include "llclassifiedflags.h"
#include "llclassifiedinfo.h"
#include "llcorehttputil.h"
#include "lldispatcher.h"
#include "llfloaterreg.h"
#include "llgroupactions.h"
#include "lllogchat.h"
#include "llmutelist.h"
#include "llnotificationsutil.h"
#include "llparcel.h"
#include "llregionhandle.h"
#include "llremoteparcelrequest.h"
#include "llstartup.h"
#include "llstatusbar.h"
#include "lltrans.h"
#include "llviewercontrol.h"
#include "llviewergenericmessage.h" // gGenericDispatcher
#include "llviewermenu.h" //is_agent_mappable
#include "llviewernetwork.h"
#include "llviewerparcelmgr.h"
#include "llviewerregion.h"
#include "llweb.h"
#include "llcommandhandler.h"
#include "llpanelblockedlist.h"     // LLPanelBlockedList::showPanelAndSelect
#include "lluri.h"
#include "lggcontactsets.h" // <FS:PP> FIRE-32401: Contact Sets on groups list in profile
#include "fsfavoritegroups.h"   // libcrystalfrost: LLGroupList's for-agent mode (group favorites / pinning)
#include "llevent.h"            // libcrystalfrost: LLGroupList listens to gAgent's "new group"
#include "fsdata.h"
#include "fsradar.h"        // <FS:Zi> Update notes in radar when edited
#include "rlvactions.h"
#include "rlvhandler.h"

#include "llappcorehttp.h"          // libcrystalfrost: cf::http (the User-Agent, callbackHttpPost)
#include "../../client/cf_coro.h"   // libcrystalfrost: cf::launchCoro (the library's coroutines)
#include "cf_chat_model.h"          // libcrystalfrost: floaterString(), colorString(), requestWindow()
#include "cf_ui_model.h"

#include <list>
#include <map>
#include <memory>
#include <set>
#include <vector>

namespace cf
{
namespace profile
{
const std::string CHANNEL = "profile";

namespace
{
    const std::string PROFILE_PROPERTIES_CAP = "AgentProfile";
    const std::string PROFILE_IMAGE_UPLOAD_CAP = "UploadAgentProfileImage";

    //*TODO: verify this limit
    const S32 MAX_AVATAR_CLASSIFIEDS = 100;
    const S32 MINIMUM_PRICE_FOR_LISTING = 50; // L$

    constexpr F32 REQUEST_TIMEOUT = 60;
    constexpr F32 LOCATION_CACHE_TIMOUT = 900;

    static const S32 CB_ITEM_MATURE = 0;
    static const S32 CB_ITEM_PG    = 1;

    // libcrystalfrost: LLPanel::getString() - the panel's XUI <string>s, formatted with args
    std::string panelString(const char* xml_file, const std::string& name,
                            const LLStringUtil::format_map_t& args = LLStringUtil::format_map_t())
    {
        std::string value = cf::chat::floaterString(xml_file, name);
        LLStringUtil::trim(value);
        if (!args.empty())
        {
            LLStringUtil::format(value, args);
        }
        return value;
    }

    LLSD widget(bool visible, bool enabled)
    {
        LLSD w;
        w["visible"] = visible;
        w["enabled"] = enabled;
        return w;
    }

    LLSD posSD(const LLVector3d& pos)
    {
        LLSD p = LLSD::emptyArray();
        p.append(pos.mdV[VX]);
        p.append(pos.mdV[VY]);
        p.append(pos.mdV[VZ]);
        return p;
    }

    // libcrystalfrost: a text editor's value as the renderer sees it: "rev" changes when the library sets the value
    struct EditorValue
    {
        std::string mText;
        S32         mRev = 0;
        bool        mDirty = false;     // LLUICtrl::isDirty(): the user edited it since resetDirty()

        void setValue(const std::string& text) { mText = text; ++mRev; }
        void resetDirty() { mDirty = false; }
        LLSD sd() const
        {
            LLSD v;
            v["text"] = mText;
            v["rev"] = mRev;
            return v;
        }
    };
}

class LLFloaterProfile;
class LLPanelProfileSecondLife;
static LLFloaterProfile* findProfile(const LLUUID& avatar_id);

// libcrystalfrost: the secondlife:///app/profile, /agent, /agentself (llpanelprofile.cpp), /pick
// (llpanelprofilepicks.cpp) and /classified (llpanelprofileclassifieds.cpp) command handlers, verbatim

//////////////////////////////////////////////////////////////////////////
// LLProfileHandler

class LLProfileHandler : public LLCommandHandler
{
public:
    // requires trusted browser to trigger
    LLProfileHandler() : LLCommandHandler("profile", UNTRUSTED_THROTTLE) { }

    bool handle(const LLSD& params,
                const LLSD& query_map,
                const std::string& grid,
                LLMediaCtrl* web)
    {
        if (params.size() < 1) return false;
        std::string agent_name = params[0];
        LL_INFOS() << "Profile, agent_name " << agent_name << LL_ENDL;
        std::string url = getProfileURL(agent_name);
        LLWeb::loadURLInternal(url);

        return true;
    }
};
LLProfileHandler gProfileHandler;


//////////////////////////////////////////////////////////////////////////
// LLAgentHandler

class LLAgentHandler : public LLCommandHandler
{
public:
    // requires trusted browser to trigger
    LLAgentHandler() : LLCommandHandler("agent", UNTRUSTED_THROTTLE) { }

    virtual bool canHandleUntrusted(
        const LLSD& params,
        const LLSD& query_map,
        LLMediaCtrl* web,
        const std::string& nav_type)
    {
        if (params.size() < 2)
        {
            return true; // don't block, will fail later
        }

        if (nav_type == NAV_TYPE_CLICKED
            || nav_type == NAV_TYPE_EXTERNAL)
        {
            return true;
        }

        const std::string verb = params[1].asString();
        if (verb == "about" || verb == "inspect" || verb == "reportAbuse")
        {
            return true;
        }
        return false;
    }

    bool handle(const LLSD& params,
                const LLSD& query_map,
                const std::string& grid,
                LLMediaCtrl* web)
    {
        if (params.size() < 2) return false;
        LLUUID avatar_id;
        if (!avatar_id.set(params[0], false))
        {
            return false;
        }

        const std::string verb = params[1].asString();
        // <FS:Ansariel> FIRE-9045: Inspect links always open full profile
        //if (verb == "about" || verb == "mention")
        if (verb == "about" || verb == "mention" || (gSavedSettings.getBOOL("FSInspectAvatarSlurlOpensProfile") && verb == "inspect"))
        // </FS:Ansariel>
        {
            LLAvatarActions::showProfile(avatar_id);
            return true;
        }

        if (verb == "inspect")
        {
            // libcrystalfrost: CF-PORT-NEXT(INSPECTORS): "inspect_avatar" is not registered, so this shows nothing yet
            LLFloaterReg::showInstance("inspect_avatar", LLSD().with("avatar_id", avatar_id));
            return true;
        }

        if (verb == "im")
        {
            LLAvatarActions::startIM(avatar_id);
            return true;
        }

        if (verb == "pay")
        {
            if (!LLUI::getInstance()->mSettingGroups["config"]->getBOOL("EnableAvatarPay"))
            {
                LLNotificationsUtil::add("NoAvatarPay", LLSD(), LLSD(), std::string("SwitchToStandardSkinAndQuit"));
                return true;
            }

            LLAvatarActions::pay(avatar_id);
            return true;
        }

        if (verb == "offerteleport")
        {
            LLAvatarActions::offerTeleport(avatar_id);
            return true;
        }

        if (verb == "requestfriend")
        {
            LLAvatarActions::requestFriendshipDialog(avatar_id);
            return true;
        }

        if (verb == "removefriend")
        {
            LLAvatarActions::removeFriendDialog(avatar_id);
            return true;
        }

        if (verb == "mute")
        {
            if (! LLAvatarActions::isBlocked(avatar_id))
            {
                LLAvatarActions::toggleBlock(avatar_id);
            }
            return true;
        }

        if (verb == "unmute")
        {
            if (LLAvatarActions::isBlocked(avatar_id))
            {
                LLAvatarActions::toggleBlock(avatar_id);
            }
            return true;
        }

        if (verb == "block")
        {
            if (params.size() > 2)
            {
                const std::string object_name = LLURI::unescape(params[2].asString());
                LLMute mute(avatar_id, object_name, LLMute::OBJECT);
                LLMuteList::getInstance()->add(mute);
                LLPanelBlockedList::showPanelAndSelect(mute.mID);
            }
            return true;
        }

        if (verb == "unblock")
        {
            if (params.size() > 2)
            {
                const std::string object_name = params[2].asString();
                LLMute mute(avatar_id, object_name, LLMute::OBJECT);
                LLMuteList::getInstance()->remove(mute);
            }
            return true;
        }

        // reportAbuse is here due to convoluted avatar handling
        // in LLScrollListCtrl and LLTextBase
        if (verb == "reportAbuse" && web == NULL)
        {
            // CF-PORT-NEXT(REPORTER): LLFloaterReporter::showFromAvatar (the Report Abuse floater is not ported)
            // LLAvatarName av_name;
            // if (LLAvatarNameCache::get(avatar_id, &av_name))
            // {
            //     LLFloaterReporter::showFromAvatar(avatar_id, av_name.getCompleteName());
            // }
            // else
            // {
            //     LLFloaterReporter::showFromAvatar(avatar_id, "not avaliable");
            // }
            return true;
        }
        return false;
    }
};
LLAgentHandler gAgentHandler;

// <FS:Ansariel> FIRE-30611: "You" in transcript is underlined
class FSAgentSelfHandler : public LLCommandHandler
{
public:
    // requires trusted browser to trigger
    FSAgentSelfHandler() : LLCommandHandler("agentself", UNTRUSTED_THROTTLE) { }

    bool handle(const LLSD& params, const LLSD& query_map, const std::string& grid, LLMediaCtrl* web)
    {
        return gAgentHandler.handle(params, query_map, grid, web);
    }
};
FSAgentSelfHandler gAgentSelfHandler;
// </FS:Ansariel>


class LLPickHandler : public LLCommandHandler
{
public:

    // requires trusted browser to trigger
    LLPickHandler() : LLCommandHandler("pick", UNTRUSTED_THROTTLE) { }

    virtual bool canHandleUntrusted(
        const LLSD& params,
        const LLSD& query_map,
        LLMediaCtrl* web,
        const std::string& nav_type)
    {
        if (params.size() < 1)
        {
            return true; // don't block, will fail later
        }

        if (nav_type == NAV_TYPE_CLICKED
            || nav_type == NAV_TYPE_EXTERNAL)
        {
            return true;
        }

        const std::string verb = params[0].asString();
        if (verb == "create")
        {
            return false;
        }
        return true;
    }

    bool handle(const LLSD& params,
                const LLSD& query_map,
                const std::string& grid,
                LLMediaCtrl* web)
    {
        if (LLStartUp::getStartupState() < STATE_STARTED)
        {
            return true;
        }

        // handle app/pick/create urls first
        if (params.size() == 1 && params[0].asString() == "create")
        {
            LLAvatarActions::createPick();
            return true;
        }

        // then handle the general app/pick/{UUID}/{CMD} urls
        if (params.size() < 2)
        {
            return false;
        }

        // get the ID for the pick_id
        LLUUID pick_id;
        if (!pick_id.set(params[0], false))
        {
            return false;
        }

        // edit the pick in the side tray.
        // need to ask the server for more info first though...
        const std::string verb = params[1].asString();
        if (verb == "edit")
        {
            LLAvatarActions::showPick(gAgent.getID(), pick_id);
            return true;
        }
        else
        {
            LL_WARNS() << "unknown verb " << verb << LL_ENDL;
            return false;
        }
    }
};
LLPickHandler gPickHandler;

class LLClassifiedHandler : public LLCommandHandler, public LLAvatarPropertiesObserver
{
public:
    // throttle calls from untrusted browsers
    LLClassifiedHandler() : LLCommandHandler("classified", UNTRUSTED_THROTTLE) {}

    std::set<LLUUID> mClassifiedIds;
    std::string mRequestVerb;

    virtual bool canHandleUntrusted(
        const LLSD& params,
        const LLSD& query_map,
        LLMediaCtrl* web,
        const std::string& nav_type)
    {
        if (params.size() < 1)
        {
            return true; // don't block, will fail later
        }

        if (nav_type == NAV_TYPE_CLICKED
            || nav_type == NAV_TYPE_EXTERNAL)
        {
            return true;
        }

        const std::string verb = params[0].asString();
        if (verb == "create")
        {
            return false;
        }
        return true;
    }

    bool handle(const LLSD& params, const LLSD& query_map, const std::string& grid, LLMediaCtrl* web)
    {
        if (LLStartUp::getStartupState() < STATE_STARTED)
        {
            return true;
        }

        if (!LLUI::getInstance()->mSettingGroups["config"]->getBOOL("EnableClassifieds"))
        {
            LLNotificationsUtil::add("NoClassifieds", LLSD(), LLSD(), std::string("SwitchToStandardSkinAndQuit"));
            return true;
        }

        // handle app/classified/create urls first
        if (params.size() == 1 && params[0].asString() == "create")
        {
            LLAvatarActions::createClassified();
            return true;
        }

        // then handle the general app/classified/{UUID}/{CMD} urls
        if (params.size() < 2)
        {
            return false;
        }

        // get the ID for the classified
        LLUUID classified_id;
        if (!classified_id.set(params[0], false))
        {
            return false;
        }

        // show the classified in the side tray.
        // need to ask the server for more info first though...
        const std::string verb = params[1].asString();
        if (verb == "about")
        {
            mRequestVerb = verb;
            mClassifiedIds.insert(classified_id);
            LLAvatarPropertiesProcessor::getInstance()->addObserver(LLUUID(), this);
            LLAvatarPropertiesProcessor::getInstance()->sendClassifiedInfoRequest(classified_id);
            return true;
        }
        else if (verb == "edit")
        {
            LLAvatarActions::showClassified(gAgent.getID(), classified_id, true);
            return true;
        }

        return false;
    }

    void openClassified(LLAvatarClassifiedInfo* c_info)
    {
        if (mRequestVerb == "about")
        {
            if (c_info->creator_id == gAgent.getID())
            {
                LLAvatarActions::showClassified(gAgent.getID(), c_info->classified_id, false);
            }
            else
            {
                LLSD params;
                params["id"] = c_info->creator_id;
                params["classified_id"] = c_info->classified_id;
                params["classified_creator_id"] = c_info->creator_id;
                params["classified_snapshot_id"] = c_info->snapshot_id;
                params["classified_name"] = c_info->name;
                params["classified_desc"] = c_info->description;
                params["from_search"] = true;

                // CF-PORT-NEXT(UI): LLFloaterClassified ("classified") is not ported:
                // LLFloaterClassified* floaterp = LLFloaterReg::getTypedInstance<LLFloaterClassified>("classified", params);
                // if (floaterp)
                // {
                //     floaterp->openFloater(params);
                //     floaterp->setVisibleAndFrontmost();
                // }
                // CF-DEVIATION: until it is, the creator's profile opens on this classified (the renderer's profile)
                (void)params;
                LLAvatarActions::showClassified(c_info->creator_id, c_info->classified_id, false);
            }
        }
    }

    void processProperties(void* data, EAvatarProcessorType type)
    {
        if (APT_CLASSIFIED_INFO != type)
        {
            return;
        }

        // is this the classified that we asked for?
        LLAvatarClassifiedInfo* c_info = static_cast<LLAvatarClassifiedInfo*>(data);
        if (!c_info || mClassifiedIds.find(c_info->classified_id) == mClassifiedIds.end())
        {
            return;
        }

        // open the detail side tray for this classified
        openClassified(c_info);

        // remove our observer now that we're done
        mClassifiedIds.erase(c_info->classified_id);
        LLAvatarPropertiesProcessor::getInstance()->removeObserver(LLUUID(), this);
    }
};
LLClassifiedHandler gClassifiedHandler;

//////////////////////////////////////////////////////////////////////////
// LLPanelProfileTab (llpanelavatar.cpp)

class LLPanelProfileTab
{
public:
    virtual ~LLPanelProfileTab() {}

    virtual void setAvatarId(const LLUUID& avatar_id);
    virtual const LLUUID& getAvatarId() const { return mAvatarId; }
    virtual void updateData() {};
    virtual void onOpen(const LLSD& key);
    virtual void resetData(){};

    void setIsLoading() { mLoadingState = PROFILE_LOADING; }
    void resetLoading() { mLoadingState = PROFILE_INIT; }
    bool getStarted() { return mLoadingState != PROFILE_INIT; }
    bool getIsLoaded() { return mLoadingState == PROFILE_LOADED; }
    virtual bool hasUnsavedChanges() { return false; }
    virtual void commitUnsavedChanges() {}

    // libcrystalfrost: the loading indicator ("progress_indicator") for the renderer
    bool getApplyProgress() const { return mApplyProgress; }

protected:
    LLPanelProfileTab(LLFloaterProfile* owner) : mOwner(owner) {}

    enum ELoadingState
    {
        PROFILE_INIT,
        PROFILE_LOADING,
        PROFILE_LOADED,
    };

    ELoadingState getLoadingState() { return mLoadingState; }
    virtual void setLoaded();
    void setApplyProgress(bool started);
    const bool getSelfProfile() const { return mSelfProfile; }
    bool saveAgentUserInfoCoro(std::string name, LLSD value, std::function<void(bool)> callback = nullptr) const;

    // libcrystalfrost: the floater republishes its state at the next flush (not "changed": LLFriendObserver's name)
    void touch() const;

    LLFloaterProfile* mOwner;

private:
    LLUUID  mAvatarId;
    ELoadingState    mLoadingState = PROFILE_INIT;
    bool    mSelfProfile = false;
    bool    mApplyProgress = false;
};

class LLPanelProfilePropertiesProcessorTab
    : public LLPanelProfileTab
    , public LLAvatarPropertiesObserver
{
public:
    LLPanelProfilePropertiesProcessorTab(LLFloaterProfile* owner) : LLPanelProfileTab(owner) {}
    ~LLPanelProfilePropertiesProcessorTab();

    void setAvatarId(const LLUUID& avatar_id) override;
    void updateData() override;
    virtual void processProperties(void* data, EAvatarProcessorType type) override = 0;
};

//////////////////////////////////////////////////////////////////////////
// LLFloaterProfilePermissions (llpanelprofile.cpp)

class LLFloaterProfilePermissions
    : public LLFriendObserver
{
public:
    LLFloaterProfilePermissions(LLFloaterProfile* owner, const LLUUID &avatar_id);
    ~LLFloaterProfilePermissions();
    bool postBuild();
    void onOpen(const LLSD& key);
    void changed(U32 mask) override; // LLFriendObserver

    void onAvatarNameCache(const LLUUID& agent_id, const LLAvatarName& av_name);
    bool hasUnsavedChanges() { return mHasUnsavedPermChanges; }

    void onApplyRights();

    // libcrystalfrost: the renderer's dialog
    void onAction(const std::string& what, const LLSD& value);
    LLSD getState() const;
    void closeFloater();

private:
    void fillRightsData();
    static void rightsConfirmationCallback(const LLSD& notification, const LLSD& response, LLUUID avatar_id);
    void confirmModifyRights(bool grant);
    void onCommitSeeOnlineRights();
    void onCommitEditRights();
    void onCancel();

    // libcrystalfrost: the widgets' values
    std::string         mDescription;       // "perm_description"
    bool                mOnlineStatus = false;  // "online_check"
    bool                mMapRights = false;     // "map_check"
    bool                mMapRightsEnabled = true;
    bool                mEditObjectRights = false;  // "objects_check"

    LLUUID              mAvatarID;
    bool                mHasUnsavedPermChanges;
    LLFloaterProfile*   mOwner;
    bool                mClosed = false;    // libcrystalfrost: closed, deleted at the next flush

    boost::signals2::connection mAvatarNameCacheConnection;
};

//////////////////////////////////////////////////////////////////////////
// FSPanelPropertiesObserver (llpanelprofile.h, <FS:Zi> FIRE-32184)

class FSPanelPropertiesObserver : public LLAvatarPropertiesObserver
{
public:
    FSPanelPropertiesObserver() : LLAvatarPropertiesObserver(), mPanelProfile(nullptr) {}
    void processProperties(void* data, EAvatarProcessorType type) override;

    LLPanelProfileSecondLife* mPanelProfile;
    LLUUID mRequester;
};

//////////////////////////////////////////////////////////////////////////
// LLPanelProfileSecondLife

class LLPanelProfileSecondLife
    : public LLPanelProfilePropertiesProcessorTab
    , public LLFriendObserver
    , public LLVoiceClientStatusObserver
    , public LLOldEvents::LLSimpleListener  // libcrystalfrost: mGroupList's (LLGroupList::handleEvent)
{
public:
    LLPanelProfileSecondLife(LLFloaterProfile* owner);
    ~LLPanelProfileSecondLife();
    // Implements LLVoiceClientStatusObserver::onChange() to enable the call
    // button when voice is available
    void onChange(EStatusType status, const LLSD& channelInfo, bool proximal) override;
    bool handleEvent(LLPointer<LLOldEvents::LLEvent> event, const LLSD& userdata) override;  // LLGroupList

    void onOpen(const LLSD& key) override;
    void changed(U32 mask) override;    // LLFriendObserver
    void setAvatarId(const LLUUID& avatar_id) override;
    bool postBuild();
    void resetData() override;
    void processProperties(void* data, EAvatarProcessorType type) override;
    void refreshName();
    void setProfileImageUploading(bool loading);
    void setProfileImageUploaded(const LLUUID &image_asset_id);
    bool hasUnsavedChanges() override;
    void commitUnsavedChanges() override;
    void onAvatarProperties(const LLAvatarData* data);  // <FS:Zi> FIRE-32184

    void onCommitMenu(const LLSD& userdata);
    bool onEnableMenu(const LLSD& userdata);
    bool onCheckMenu(const LLSD& userdata);
    void openGroupProfile(const LLUUID& selected_id, const std::string& selected_name);  // libcrystalfrost: the selection
    void onSetDescriptionDirty();
    void onShowInSearchCallback();
    void onHideAgeCallback();
    void onSaveDescriptionChanges();
    void onDiscardDescriptionChanges();
    void onShowAgentPermissionsDialog();

    // libcrystalfrost
    LLSD getState() const;
    void editDescription(const std::string& text) { mDescriptionEdit.mText = text; mDescriptionEdit.mDirty = true; onSetDescriptionDirty(); }
    void setShowInSearch(bool value) { mShowInSearchValue = value; onShowInSearchCallback(); }
    void setHideAgeChecked(bool value) { mHideAgeValue = value; onHideAgeCallback(); }
    LLFloaterProfilePermissions* getPermissions() { return mFloaterPermissions.get(); }
    void closePermissions() { mDeadPermissions.push_back(std::move(mFloaterPermissions)); touch(); }
    void collectDead() { mDeadPermissions.clear(); }

protected:
    void processProfileProperties(const LLAvatarData* avatar_data);
    void processGroupProperties(const LLAvatarGroups* avatar_groups);
    void refreshGroupAndContactSetList();   // <FS:PP> FIRE-32401
    void fillCommonData(const LLAvatarData* avatar_data);
    void fillPartnerData(const LLAvatarData* avatar_data);
    void fillAccountStatus(const LLAvatarData* avatar_data);
    enum class BadgeLocation { top, bottom };
    void setBadge(std::string_view icon_name, std::string_view tooltip, BadgeLocation location);
    void fillRightsData();
    void fillAgeData(const LLAvatarData* avatar_data);
    void onAvatarNameCache(const LLUUID& agent_id, const LLAvatarName& av_name);
    void updateOnlineStatus();
    void processOnlineStatus(bool is_friend, bool show_online, bool online);
    void setLoaded() override;
    void updateButtons();
    void onAvatarNameCacheSetName(const LLUUID& id, const LLAvatarName& av_name);
    void setDescriptionText(const std::string &text);
    void onCommitProfileImage(const LLUUID& id);
    void updateRlvRestrictions(ERlvBehaviour behavior);
    std::string getString(const std::string& name, const LLStringUtil::format_map_t& args = LLStringUtil::format_map_t()) const
    {
        return panelString("panel_profile_secondlife.xml", name, args);
    }

private:
    typedef std::map<std::string, LLUUID> group_map_t;
    group_map_t             mGroups;
    std::set<std::string>   mProfileContactSets;    // <FS:PP> FIRE-32401
    std::vector<std::pair<std::string, std::string>> mContactSetRows;   // libcrystalfrost: (name, colour) rows

    // libcrystalfrost: the widgets' values
    LLUUID          mSecondLifePicValue;    // "2nd_life_pic" (null: Generic_Person_Large)
    EditorValue     mDescriptionEdit;       // "sl_description_edit"
    bool            mDescriptionEnabled = false;
    bool            mDescriptionParseHTML = true;
    bool            mSaveDescriptionEnabled = false;    // "save_description_changes"
    bool            mSaveDescriptionVisible = false;
    bool            mDiscardDescriptionEnabled = false; // "discard_description_changes"
    bool            mShowInSearchValue = false;         // "show_in_search"
    bool            mShowInSearchVisible = false;
    bool            mShowInSearchEnabled = false;
    bool            mHideAgeValue = false;              // "hide_sl_age"
    bool            mHideAgeVisible = false;
    bool            mHideAgeEnabled = false;
    bool            mPreviewVisible = false;            // "btn_preview"
    bool            mPreviewEnabled = false;
    bool            mImageMenuVisible = false;          // "image_action_btn"
    bool            mImageUploading = false;            // "image_upload_indicator"
    std::string     mCompleteName;                      // "complete_name"
    bool            mCopyMenuVisible = false;           // "copy_btn"
    std::string     mUserKey;                           // "user_key"
    std::string     mUserAge;                           // "user_age"
    std::string     mAccountInfo;                       // "account_info"
    LLUUID          mPartnerId;
    std::string     mPartnerText;                       // "partner_link"
    struct Badge { std::string mIcon; std::string mTooltip; bool mVisible = false; };
    Badge           mTopBadge, mBottomBadge;            // "top_badge_icon" / "bottom_badge_icon"
    bool            mBadgeLayoutVisible = false;
    std::string     mStatusText;                        // "status"
    LLColor4        mStatusColor;
    bool            mRightsVisible = false;             // the can/can't see online, on map, edit objects icons
    bool            mCanSeeOnline = false, mCanSeeOnMap = false, mCanEditObjects = false;
    struct Button { bool mVisible = false; bool mEnabled = true; };
    Button          mGroupInviteButton, mDisplayNameButton, mTeleportButton, mShowOnMapButton, mBlockButton,
                    mUnblockButton, mAddFriendButton, mRemoveFriendButton, mPayButton, mIMButton, mOverflowButton;
    bool            mGroupListShowNone = false;
    // libcrystalfrost: mGroupList->enableForAgent(false) (the own profile): the list shows gAgent.mGroups
    // (LLGroupList::refresh's mForAgent branch) instead of mGroups; its listeners republish the profile
    bool            mGroupListForAgent = false;
    boost::signals2::connection mGroupFavoritesChangedConnection;
    void enableGroupListForAgent();
    LLSD groupListRows() const;

    boost::signals2::connection mAvatarNameCacheConnection;
    boost::signals2::connection mMenuNameCacheConnection;
    std::unique_ptr<LLFloaterProfilePermissions> mFloaterPermissions;   // mFloaterPermissionsHandle
    std::vector<std::unique_ptr<LLFloaterProfilePermissions>> mDeadPermissions;    // libcrystalfrost: closed ones

    bool            mHasUnsavedDescriptionChanges;
    bool            mVoiceStatus = false;
    bool            mWaitingForImageUpload;
    bool            mAllowPublish;
    bool            mHideAge;
    std::string     mDescriptionText;
    LLUUID          mImageId;
    bool            mAllowEdit;
    boost::signals2::connection mRlvBehaviorCallbackConnection;    // <FS:Ansariel> RLVa support
    bool            mPreview;                           // <AS:Chanayane> Preview button
    std::string     mOriginalDescriptionText;

    FSPanelPropertiesObserver mPropertiesObserver;      // <FS:Zi> FIRE-32184
};

//////////////////////////////////////////////////////////////////////////
// LLPanelProfileWeb

class LLPanelProfileWeb
    : public LLPanelProfileTab
{
public:
    LLPanelProfileWeb(LLFloaterProfile* owner) : LLPanelProfileTab(owner) {}
    ~LLPanelProfileWeb();

    void onOpen(const LLSD& key) override;
    void resetData() override;
    void updateData() override;
    void onAvatarNameCache(const LLUUID& agent_id, const LLAvatarName& av_name);
    void openExternal();    // libcrystalfrost: the renderer's "open in browser"
    LLSD getState() const;

private:
    std::string mURLWebProfile;
    bool        mFirstNavigate = false;
    boost::signals2::connection mAvatarNameCacheConnection;
};

//////////////////////////////////////////////////////////////////////////
// LLPanelProfilePick / LLPanelProfilePicks (llpanelprofilepicks.cpp)

class LLPanelProfilePick
    : public LLPanelProfilePropertiesProcessorTab
    , public LLRemoteParcelInfoObserver
{
public:
    // Creates new panel
    static LLPanelProfilePick* create(LLFloaterProfile* owner);
    LLPanelProfilePick(LLFloaterProfile* owner);
    ~LLPanelProfilePick();

    void setAvatarId(const LLUUID& avatar_id) override;
    void setPickId(const LLUUID& id) { mPickId = id; }
    virtual LLUUID& getPickId() { return mPickId; }
    void setPickName(const std::string& name);
    const std::string getPickName();
    void processProperties(void* data, EAvatarProcessorType type) override;
    void processProperties(const LLPickData* pick_data);
    void apply();
    void setSnapshotId(const LLUUID& id);
    void setPickDesc(const std::string& desc);
    void setPickLocation(const LLUUID &parcel_id, const std::string& location);
    std::string getPickLocation() { return mPickLocationStr; };
    LLUUID getParcelID() const { return mParcelId; }
    void setParcelID(const LLUUID& parcel_id) override;
    void processParcelInfo(const LLParcelData& parcel_data) override;
    void setErrorStatus(S32 status, const std::string& reason) override {};
    bool isDirty() const;
    void resetDirty();
    void addLocationChangedCallbacks();
    void onClickMap();
    void onClickTeleport();
    void onClickSetLocation();
    void onClickSave();
    void onClickCancel();
    void onClickPreview();
    void onPickNameChanged(const std::string& text);  // libcrystalfrost: onPickChanged(mPickName)
    void onPickDescChanged(const std::string& text);  // libcrystalfrost: onPickChanged(mPickDescription)

    // libcrystalfrost
    S32 getKey() const { return mKey; }
    const std::string& getLabel() const { return mLabel; }
    LLSD getState() const;

protected:
    void setPickLocation(const std::string& location);
    void setPosGlobal(const LLVector3d& pos) { mPosGlobal = pos; }
    const LLVector3d& getPosGlobal() { return mPosGlobal; }
    void enableSaveButton(bool enable);
    void onSnapshotChanged();
    void sendParcelInfoRequest();
    void sendUpdate();
    void updateTabLabel(const std::string& title);
    std::string getLocationNotice();
    static std::string createLocationText(const std::string& owner_name, const std::string& original_name,
                                          const std::string& sim_name, const LLVector3d& pos_global);
    void updateButtons();
    void updateRlvRestrictions(ERlvBehaviour behavior);

    // libcrystalfrost: the widgets' values
    EditorValue mPickName;          // "pick_name"
    bool        mPickNameEnabled = false;
    EditorValue mPickDescription;   // "pick_desc"
    bool        mPickDescriptionEnabled = true;
    std::string mPickLocation;      // "pick_location"
    LLUUID      mSnapshotId;        // "pick_snapshot"
    bool        mSnapshotDirty = false;
    bool        mSnapshotEnabled = true;
    bool        mSaveLayoutVisible = false, mSaveButtonVisible = false, mCreateButtonVisible = false,
                mCancelButtonVisible = false;
    bool        mSetCurrentLocationVisible = true, mSetCurrentLocationEnabled = true;
    bool        mPreviewVisible = false, mPreviewEnabled = false;
    std::string mLabel;             // the tab label
    S32         mKey;

    LLVector3d mPosGlobal;
    LLUUID mParcelId;
    LLUUID mPickId;
    LLUUID mRequestedId;
    std::string mPickNameStr;

    boost::signals2::connection mRegionCallbackConnection;
    boost::signals2::connection mParcelCallbackConnection;
    boost::signals2::connection mRlvBehaviorCallbackConnection;    //<FS:Trish/> RLVa showloc

    bool mLocationChanged;
    bool mNewPick;
    bool mIsEditing;
    bool mPreview;                  // <AS:Chanayane> Preview button
    std::string mOriginalPickText;

    std::string mPickLocationStr;
    LLTimer mLastRequestTimer;

    static S32 sNextKey;
};
S32 LLPanelProfilePick::sNextKey = 1;

// libcrystalfrost: LLTabContainer's part the picks and classifieds lists use (a tab per panel, the selected tab)
template <class T>
class ProfileTabs
{
public:
    S32 getTabCount() const { return (S32)mTabs.size(); }
    T* getPanelByIndex(S32 index) const { return (index >= 0 && index < getTabCount()) ? mTabs[index] : nullptr; }
    T* getCurrentPanel() const { return getPanelByIndex(mCurrent); }
    S32 getCurrentPanelIndex() const { return mCurrent; }
    S32 indexOf(const T* panel) const
    {
        for (S32 i = 0; i < getTabCount(); ++i)
        {
            if (mTabs[i] == panel)
            {
                return i;
            }
        }
        return -1;
    }
    void addTabPanel(T* panel, bool select)
    {
        mTabs.push_back(panel);
        if (select || mCurrent < 0)
        {
            mCurrent = getTabCount() - 1;
        }
    }
    void selectTabPanel(T* panel)
    {
        for (S32 i = 0; i < getTabCount(); ++i)
        {
            if (mTabs[i] == panel)
            {
                mCurrent = i;
            }
        }
    }
    void selectFirstTab() { mCurrent = mTabs.empty() ? -1 : 0; }
    // removeTabPanel / deleteAllTabs: the panel goes to the floater's dead list (deleted at the next flush)
    T* removeTabPanel(T* panel)
    {
        for (S32 i = 0; i < getTabCount(); ++i)
        {
            if (mTabs[i] == panel)
            {
                mTabs.erase(mTabs.begin() + i);
                if (mCurrent >= getTabCount())
                {
                    mCurrent = getTabCount() - 1;
                }
                return panel;
            }
        }
        return nullptr;
    }
    std::vector<T*> deleteAllTabs()
    {
        std::vector<T*> removed;
        removed.swap(mTabs);
        mCurrent = -1;
        return removed;
    }
    const std::vector<T*>& tabs() const { return mTabs; }
private:
    std::vector<T*> mTabs;
    S32             mCurrent = -1;
};

class LLPanelProfilePicks
    : public LLPanelProfilePropertiesProcessorTab
{
public:
    LLPanelProfilePicks(LLFloaterProfile* owner);
    ~LLPanelProfilePicks();

    void onOpen(const LLSD& key) override;
    void createPick(const LLPickData &data);
    void selectPick(const LLUUID& pick_id);
    void processProperties(void* data, EAvatarProcessorType type) override;
    void processProperties(const LLAvatarData* avatar_picks);
    void resetData() override;
    void updateButtons();
    void apply();
    void updateData() override;
    bool hasUnsavedChanges() override;
    void commitUnsavedChanges() override;

    void onClickNewBtn();
    void onClickDelete(LLPanelProfilePick* pick_panel);
    static void callbackDeletePick(const LLSD& notification, const LLSD& response, LLUUID avatar_id);
    void deletePick(const LLSD& notification);

    // libcrystalfrost
    LLPanelProfilePick* findPick(S32 key) const;
    LLSD getState() const;

private:
    void updateRlvRestrictions(ERlvBehaviour behavior);
    bool canAddNewPick();
    bool canDeletePick();

    ProfileTabs<LLPanelProfilePick> mTabContainer;
    std::string mNoItemsLabel;              // "picks_panel_text"
    bool        mNoItemsVisible = false;
    bool        mNewVisible = false, mNewEnabled = false, mDeleteVisible = false, mDeleteEnabled = false;
    bool        mButtonsHeaderVisible = false;
    LLUUID mPickToSelectOnLoad;
    std::list<LLPickData> mSheduledPickCreation;
    boost::signals2::connection mRlvBehaviorCallbackConnection;
};

//////////////////////////////////////////////////////////////////////////
// LLPanelProfileClassified / LLPanelProfileClassifieds (llpanelprofileclassifieds.cpp)

class LLPanelProfileClassified
    : public LLPanelProfilePropertiesProcessorTab
{
public:
    static LLPanelProfileClassified* create(LLFloaterProfile* owner);
    LLPanelProfileClassified(LLFloaterProfile* owner);
    ~LLPanelProfileClassified();

    void onOpen(const LLSD& key) override;
    void processProperties(void* data, EAvatarProcessorType type) override;
    void setSnapshotId(const LLUUID& id);
    LLUUID getSnapshotId();
    void setClassifiedId(const LLUUID& id) { mClassifiedId = id; }
    LLUUID& getClassifiedId() { return mClassifiedId; }
    void setClassifiedName(const std::string& name);
    std::string getClassifiedName();
    void setDescription(const std::string& desc);
    std::string getDescription();
    void setClassifiedLocation(const std::string& location);
    std::string getClassifiedLocation();
    void setPosGlobal(const LLVector3d& pos) { mPosGlobal = pos; }
    LLVector3d& getPosGlobal() { return mPosGlobal; }
    void setParcelId(const LLUUID& id) { mParcelId = id; }
    LLUUID getParcelId() { return mParcelId; }
    void setSimName(const std::string& sim_name) { mSimName = sim_name; }
    std::string getSimName() { return mSimName; }
    void setFromSearch(bool val) { mFromSearch = val; }
    bool fromSearch() { return mFromSearch; }
    bool getInfoLoaded() { return mInfoLoaded; }
    void setInfoLoaded(bool loaded) { mInfoLoaded = loaded; }
    bool isDirty() const;
    void resetDirty();
    bool isNew() { return mIsNew; }
    bool isNewWithErrors() { return mIsNewWithErrors; }
    bool canClose();
    U32 getCategory();
    void setCategory(U32 category);
    U32 getContentType();
    void setContentType(bool mature);
    bool getAutoRenew();
    S32 getPriceForListing() { return mPriceForListing; }
    void setEditMode(bool edit_mode);
    bool getEditMode() {return mEditMode;}
    static void setClickThrough(const LLUUID& classified_id, S32 teleport, S32 map, S32 profile, bool from_new_table);
    static void sendClickMessage(const std::string& type, bool from_search, const LLUUID& classified_id,
                                 const LLUUID& parcel_id, const LLVector3d& global_pos, const std::string& sim_name);
    void doSave();
    void onEditClick();
    void onCancelClick();
    void onSaveClick();
    void onMapClick();
    void onTeleportClick();
    void onSetLocationClick();
    void onChange();
    void onTitleChange();
    void onPublishFloaterPublishClicked(S32 price);     // libcrystalfrost: the renderer's price (mPublishFloater->getPrice())

    // libcrystalfrost: the edit widgets
    void editName(const std::string& text) { mClassifiedNameEdit.mText = text; mClassifiedNameEdit.mDirty = true; onTitleChange(); }
    void editDesc(const std::string& text) { mClassifiedDescEdit.mText = text; mClassifiedDescEdit.mDirty = true; onChange(); }
    void editCategory(S32 index) { if (index != mCategoryIndex) { mCategoryIndex = index; mCategoryDirty = true; } onChange(); }
    void editContentType(S32 index) { if (index != mContentTypeIndex) { mContentTypeIndex = index; mContentTypeDirty = true; } onChange(); }
    void editAutoRenew(bool value) { if (value != mAutoRenewEdit) { mAutoRenewEdit = value; mAutoRenewDirty = true; } onChange(); }
    S32 getKey() const { return mKey; }
    const std::string& getLabel() const { return mLabel; }
    LLSD getState() const;

protected:
    void resetData() override;
    void resetControls();
    void updateButtons();
    void updateInfoRect() {}    // CF-CUT(UI): sizes the info scroll panel
    void enableEditing(bool enable);
    std::string makeClassifiedName();
    void setPriceForListing(S32 price) { mPriceForListing = price; }
    U8 getFlags();
    std::string getLocationNotice();
    bool isValidName();
    void notifyInvalidName();
    void sendUpdate();
    void enableSave(bool enable);
    void scrollToTop() {}       // CF-CUT(UI)
    void sendClickMessage(const std::string& type);
    void updateTabLabel(const std::string& title);
    S32 getClassifiedFee();     // <FS:CR> FIRE-9814
    static std::string createLocationText(const std::string& original_name, const std::string& sim_name,
                                          const LLVector3d& pos_global);
    static void handleSearchStatResponse(LLUUID classifiedId, LLSD result);
    // libcrystalfrost: the search window's classifieds (port/fsfloatersearch.cpp) use it
    friend void classifiedSearchStatResponse(const LLUUID& classified_id, const LLSD& result);
    std::string getString(const std::string& name) const { return panelString("panel_profile_classified.xml", name); }

private:
    // libcrystalfrost: the widgets' values (info panel: the *Text members; edit panel: the *Edit members)
    std::string mClassifiedNameText, mClassifiedDescText, mLocationText, mCategoryText, mContentTypeText,
                mPriceText, mAutoRenewText, mCreationDate, mClickThroughText;
    EditorValue mClassifiedNameEdit, mClassifiedDescEdit;
    std::string mLocationEdit;
    S32         mCategoryIndex = 0;     bool mCategoryDirty = false;
    S32         mContentTypeIndex = 0;  bool mContentTypeDirty = false;
    bool        mAutoRenewEdit = false; bool mAutoRenewDirty = false;
    LLUUID      mSnapshotValue;         bool mSnapshotDirty = false;
    bool        mContentTypeMVisible = false, mContentTypeGVisible = false;
    bool        mSaveEnabled = false;
    bool        mSaveLabelPublish = false;  // "[LABEL]": publish_label / save_label
    bool        mEditingEnabled = false;
    bool        mUtilityVisible = true, mCancelVisible = false, mPublishVisible = false, mSaveVisible = false,
                mEditVisible = false;
    bool        mAutoRenewVisible = false, mClickThroughVisible = false;
    std::string mLabel;
    S32         mKey;

    LLUUID mClassifiedId;
    LLVector3d mPosGlobal;
    LLUUID mParcelId;
    std::string mSimName;
    bool mFromSearch = false;
    bool mInfoLoaded;
    bool mEditMode;

    // Needed for stat tracking
    S32 mTeleportClicksOld;
    S32 mMapClicksOld;
    S32 mProfileClicksOld;
    S32 mTeleportClicksNew;
    S32 mMapClicksNew;
    S32 mProfileClicksNew;

    S32 mPriceForListing;

    // CF-CUT(UI): LLPublishClassifiedFloater* mPublishFloater (the renderer asks the price: "publish_classified")

    bool mIsNew;
    bool mIsNewWithErrors;
    bool mCanClose;
    bool mEditOnLoad;

    typedef std::list<LLPanelProfileClassified*> panel_list_t;
    static panel_list_t sAllPanels;
    static S32 sNextKey;
};
LLPanelProfileClassified::panel_list_t LLPanelProfileClassified::sAllPanels;
S32 LLPanelProfileClassified::sNextKey = 1;

class LLPanelProfileClassifieds
    : public LLPanelProfilePropertiesProcessorTab
{
public:
    LLPanelProfileClassifieds(LLFloaterProfile* owner);
    ~LLPanelProfileClassifieds();

    void onOpen(const LLSD& key) override;
    void selectClassified(const LLUUID& classified_id, bool edit);
    void createClassified();
    void processProperties(void* data, EAvatarProcessorType type) override;
    void resetData() override;
    void updateButtons();
    void updateData() override;
    bool hasNewClassifieds();
    bool hasUnsavedChanges() override;
    void commitUnsavedChanges() override;

    void onClickNewBtn();
    void onClickDelete(LLPanelProfileClassified* classified_panel);
    static void callbackDeleteClassified(const LLSD& notification, const LLSD& response, LLUUID avatar_id);
    void deleteClassified(const LLSD& notification);

    // libcrystalfrost
    LLPanelProfileClassified* findClassified(S32 key) const;
    LLSD getState() const;

private:
    void updateRlvRestrictions(ERlvBehaviour behavior);
    bool canAddNewClassified();
    bool canDeleteClassified();

    ProfileTabs<LLPanelProfileClassified> mTabContainer;
    std::string mNoItemsLabel;      // "classifieds_panel_text"
    bool        mNoItemsVisible = false;
    bool        mNewVisible = false, mNewEnabled = false, mDeleteVisible = false, mDeleteEnabled = false;
    bool        mButtonsHeaderVisible = false;

    LLUUID mClassifiedToSelectOnLoad;
    bool mClassifiedEditOnLoad;
    bool mSheduledClassifiedCreation;
    boost::signals2::connection mRlvBehaviorCallbackConnection;
};

//////////////////////////////////////////////////////////////////////////
// LLPanelProfileFirstLife / LLPanelProfileNotes

class LLPanelProfileFirstLife
    : public LLPanelProfilePropertiesProcessorTab
{
public:
    LLPanelProfileFirstLife(LLFloaterProfile* owner);
    ~LLPanelProfileFirstLife() {}

    void onOpen(const LLSD& key) override;
    void processProperties(void * data, EAvatarProcessorType type) override;
    void processProperties(const LLAvatarData* avatar_data);
    void resetData() override;
    void setProfileImageUploading(bool loading);
    void setProfileImageUploaded(const LLUUID &image_asset_id);
    bool hasUnsavedChanges() override { return mHasUnsavedChanges; }
    void commitUnsavedChanges() override;

    void onUploadPhoto();
    void onChangePhoto();
    void onRemovePhoto();
    void onCommitPhoto(const LLUUID& id);
    void setDescriptionText(const std::string &text);
    void onSetDescriptionDirty();
    void onSaveDescriptionChanges();
    void onDiscardDescriptionChanges();
    void onClickPreview();  // <AS:Chanayane> Preview button

    // libcrystalfrost
    void editDescription(const std::string& text) { mDescriptionEdit.mText = text; mDescriptionEdit.mDirty = true; onSetDescriptionDirty(); }
    LLSD getState() const;

protected:
    void setLoaded() override;

    // libcrystalfrost: the widgets' values
    EditorValue mDescriptionEdit;       // "fl_description_edit"
    bool        mDescriptionEnabled = false;
    LLUUID      mPictureValue;          // "real_world_pic"
    bool        mUploadVisible = false, mUploadEnabled = true, mChangeVisible = false, mChangeEnabled = true,
                mRemoveVisible = false, mRemoveEnabled = true;
    bool        mSaveVisible = false, mSaveEnabled = false, mDiscardEnabled = false;
    bool        mPreviewVisible = false, mPreviewEnabled = false;
    bool        mImageUploading = false;

    std::string mCurrentDescription;
    LLUUID mImageId;
    bool mHasUnsavedChanges;
    bool mPreview;
    std::string mOriginalDescription;
};

class LLPanelProfileNotes
    : public LLPanelProfilePropertiesProcessorTab
{
public:
    LLPanelProfileNotes(LLFloaterProfile* owner);
    ~LLPanelProfileNotes() {}

    void onOpen(const LLSD& key) override;
    void updateData() override;
    void processProperties(void * data, EAvatarProcessorType type) override;
    void processProperties(const LLAvatarData* avatar_data);
    void resetData() override;
    bool hasUnsavedChanges() override { return mHasUnsavedChanges; }
    void commitUnsavedChanges() override;

    void setNotesText(const std::string &text);
    void onSetNotesDirty();
    void onSaveNotesChanges();
    void onDiscardNotesChanges();

    // libcrystalfrost
    void editNotes(const std::string& text) { mNotesEditor.mText = text; mNotesEditor.mDirty = true; onSetNotesDirty(); }
    LLSD getState() const;

protected:
    EditorValue mNotesEditor;           // "notes_edit"
    bool        mNotesEnabled = false;
    bool        mSaveEnabled = false, mDiscardEnabled = false;
    std::string mCurrentNotes;
    bool mHasUnsavedChanges;
};

//////////////////////////////////////////////////////////////////////////
// LLPanelProfile

class LLPanelProfile
    : public LLPanelProfileTab
{
public:
    LLPanelProfile(LLFloaterProfile* owner);
    ~LLPanelProfile() {}

    void onOpen(const LLSD& key) override;
    void updateData() override;
    void refreshName();
    void createPick(const LLPickData &data);
    void showPick(const LLUUID& pick_id = LLUUID::null);
    bool isPickTabSelected();
    bool isNotesTabSelected();
    bool hasUnsavedChanges() override;
    bool hasUnpublishedClassifieds();
    void commitUnsavedChanges() override;
    void showClassified(const LLUUID& classified_id = LLUUID::null, bool edit = false);
    void createClassified();
    // CF-DEVIATION: onTabChange() read the tab container's current panel; the renderer owns the tab and asks for
    // a tab's data by key ("load_tab_data")
    void onTabChange(const std::string& tab);

    std::unique_ptr<LLPanelProfileSecondLife>  mPanelSecondlife;
    std::unique_ptr<LLPanelProfileWeb>         mPanelWeb;
    std::unique_ptr<LLPanelProfilePicks>       mPanelPicks;
    std::unique_ptr<LLPanelProfileClassifieds> mPanelClassifieds;
    std::unique_ptr<LLPanelProfileFirstLife>   mPanelFirstlife;
    std::unique_ptr<LLPanelProfileNotes>       mPanelNotes;
};

//////////////////////////////////////////////////////////////////////////
// LLFloaterProfile (llfloaterprofile.cpp)

class LLFloaterProfile
{
public:
    LLFloaterProfile(const LLSD& key);
    ~LLFloaterProfile();

    bool postBuild();
    void onOpen(const LLSD& key);
    void onClickCloseBtn(bool app_quitting = false);
    void createPick(const LLPickData &data);
    void showPick(const LLUUID& pick_id = LLUUID::null);
    bool isPickTabSelected();
    void refreshName();
    void showClassified(const LLUUID& classified_id = LLUUID::null, bool edit = false);
    void createClassified();

    // libcrystalfrost
    static void onUnsavedChangesCallback(const LLSD& notification, const LLSD& response, bool can_save, LLUUID avatar_id);
    void closeFloater();
    void setTitle(const std::string& title) { mTitle = title; touch(); }
    void changed() { mChanged = true; }
    void touch() { mChanged = true; }
    void bury(LLPanelProfileTab* panel) { mDead.emplace_back(panel); }   // deleted at the next flush
    void onAction(const LLSD& in);
    LLSD getState() const;
    void publishEvent(const LLSD& event);  // libcrystalfrost: a neutral "event" message after the next "state"
    const LLUUID& getAvatarId() const { return mAvatarId; }
    bool isDead() const { return mClosed; }
    bool isShown() const { return !mClosed; }
    void setOpenPending(bool focus) { mOpenPending = true; mOpenFocus = mOpenFocus || focus; touch(); }
    void publish();
    void collectDead()
    {
        mDead.clear();
        if (mPanelProfile && mPanelProfile->mPanelSecondlife)
        {
            mPanelProfile->mPanelSecondlife->collectDead();
        }
    }

    LLPanelProfile* mPanelProfile;

private:
    void onAvatarNameCache(const LLUUID& agent_id, const LLAvatarName& av_name);

    LLUUID mAvatarId;
    boost::signals2::connection mNameCallbackConnection;
    std::unique_ptr<LLPanelProfile> mPanel;
    std::vector<std::unique_ptr<LLPanelProfileTab>> mDead;
    std::string mTitle;
    bool mChanged = true;
    bool mClosed = false;
    bool mOpenPending = false;
    bool mOpenFocus = false;
    LLSD mEvents = LLSD::emptyArray();
};

// ---- the floater registry stand-in ------------------------------------------------------------------------------

namespace
{
    typedef std::map<LLUUID, std::unique_ptr<LLFloaterProfile>> floater_map_t;
    floater_map_t sFloaters;
}

static LLFloaterProfile* findProfile(const LLUUID& avatar_id)
{
    auto found = sFloaters.find(avatar_id);
    return (found != sFloaters.end() && !found->second->isDead()) ? found->second.get() : nullptr;
}

// LLFloaterReg::showInstance("profile", LLSD().with("id", avatar_id))
static LLFloaterProfile* showProfileInstance(const LLUUID& avatar_id, bool focus = true)
{
    if (avatar_id.isNull())
    {
        return nullptr;
    }
    LLFloaterProfile* floater = findProfile(avatar_id);
    const LLSD key = LLSD().with("id", avatar_id);
    if (!floater)
    {
        sFloaters.erase(avatar_id); // a closed one waiting for its deletion
        std::unique_ptr<LLFloaterProfile> created(new LLFloaterProfile(key));
        floater = created.get();
        sFloaters[avatar_id] = std::move(created);
        floater->postBuild();
    }
    floater->setOpenPending(focus);
    floater->onOpen(key);
    return floater;
}

void LLPanelProfileTab::touch() const
{
    if (mOwner)
    {
        mOwner->changed();
    }
}

//////////////////////////////////////////////////////////////////////////
// LLPanelProfileTab (llpanelavatar.cpp)

void LLPanelProfileTab::setAvatarId(const LLUUID& avatar_id)
{
    if (avatar_id.notNull())
    {
        mAvatarId = avatar_id;
        mSelfProfile = (getAvatarId() == gAgentID);

        // <FS:Zi> FIRE-32179: Make drag-n-drop sharing of items possible again
        // CF-PORT-NEXT(DRAG-DROP): the profile's drop target (LLProfileDropTarget, giving inventory by dropping it on
        // the profile): the renderer's windows have no inventory drag and drop yet
    }
}

void LLPanelProfileTab::onOpen(const LLSD& key)
{
    // Update data even if we are viewing same avatar profile as some data might been changed.
    setAvatarId(key.asUUID());

    setApplyProgress(true);
}

void LLPanelProfileTab::setLoaded()
{
    setApplyProgress(false);

    mLoadingState = PROFILE_LOADED;
    touch();
}

void LLPanelProfileTab::setApplyProgress(bool started)
{
    // libcrystalfrost: "progress_indicator" / "indicator_stack" -> the renderer's loading indicator
    mApplyProgress = started;
    touch();
}

static void put_avatar_properties_coro(std::string cap_url, LLUUID agent_id, LLSD data, std::function<void(bool)> callback)
{
    LLCore::HttpRequest::policy_t httpPolicy(LLCore::HttpRequest::DEFAULT_POLICY_ID);
    LLCoreHttpUtil::HttpCoroutineAdapter::ptr_t
        httpAdapter = std::make_shared<LLCoreHttpUtil::HttpCoroutineAdapter>("put_avatar_properties_coro", httpPolicy);
    LLCore::HttpRequest::ptr_t httpRequest = std::make_shared<LLCore::HttpRequest>();
    // libcrystalfrost: was default-constructed; every library request carries the User-Agent (client/cf_http.h)
    LLCore::HttpHeaders::ptr_t httpHeaders = cf::http::newHeaders();

    LLCore::HttpOptions::ptr_t httpOpts = std::make_shared<LLCore::HttpOptions>();
    httpOpts->setFollowRedirects(true);

    std::string finalUrl = cap_url + "/" + agent_id.asString();

    LLSD result = httpAdapter->putAndSuspend(httpRequest, finalUrl, data, httpOpts, httpHeaders);

    LLSD httpResults = result[LLCoreHttpUtil::HttpCoroutineAdapter::HTTP_RESULTS];
    LLCore::HttpStatus status = LLCoreHttpUtil::HttpCoroutineAdapter::getStatusFromLLSD(httpResults);

    if (!status)
    {
        LL_WARNS("AvatarProperties") << "Failed to put agent information " << data << " for id " << agent_id << LL_ENDL;
    }
    else
    {
        LL_DEBUGS("AvatarProperties") << "Agent id: " << agent_id << " Data: " << data << " Result: " << httpResults << LL_ENDL;
    }

    if (callback)
    {
        callback(status);
    }
}

bool LLPanelProfileTab::saveAgentUserInfoCoro(std::string name, LLSD value, std::function<void(bool)> callback) const
{
    std::string cap_url = gAgent.getRegionCapability("AgentProfile");
    if (cap_url.empty())
    {
        LL_WARNS("AvatarProperties") << "Failed to update profile data, no cap found" << LL_ENDL;
        return false;
    }

    // libcrystalfrost: started through cf::launchCoro (client/cf_coro.h), not LLCoros::instance().launch
    cf::launchCoro("putAgentUserInfoCoro",
        boost::bind(put_avatar_properties_coro, cap_url, getAvatarId(), LLSD().with(name, value), callback));

    return true;
}

LLPanelProfilePropertiesProcessorTab::~LLPanelProfilePropertiesProcessorTab()
{
    if (getAvatarId().notNull())
    {
        LLAvatarPropertiesProcessor::getInstance()->removeObserver(getAvatarId(), this);
    }
}

void LLPanelProfilePropertiesProcessorTab::setAvatarId(const LLUUID & avatar_id)
{
    if (avatar_id.notNull())
    {
        if (getAvatarId().notNull())
        {
            LLAvatarPropertiesProcessor::getInstance()->removeObserver(getAvatarId(), this);
        }
        LLPanelProfileTab::setAvatarId(avatar_id);
        LLAvatarPropertiesProcessor::getInstance()->addObserver(getAvatarId(), this);
    }
}

void LLPanelProfilePropertiesProcessorTab::updateData()
{
    LLUUID avatar_id = getAvatarId();
    // <FS> OpenSim
    //if (!getStarted() && avatar_id.notNull())
    if (!getStarted() && avatar_id.notNull() && !gAgent.getRegionCapability("AgentProfile").empty())
    // </FS>
    {
        setIsLoading();
        LLAvatarPropertiesProcessor::getInstance()->sendAvatarPropertiesRequest(getAvatarId());
    }
}

///----------------------------------------------------------------------------
/// LLFloaterProfilePermissions
///----------------------------------------------------------------------------

LLFloaterProfilePermissions::LLFloaterProfilePermissions(LLFloaterProfile* owner, const LLUUID &avatar_id)
    : mAvatarID(avatar_id)
    , mHasUnsavedPermChanges(false)
    , mOwner(owner)
{
    // libcrystalfrost: buildFromFile("floater_profile_permissions.xml") -> the renderer's dialog
    postBuild();
}

LLFloaterProfilePermissions::~LLFloaterProfilePermissions()
{
    mAvatarNameCacheConnection.disconnect();
    if (mAvatarID.notNull())
    {
        LLAvatarTracker::instance().removeParticularFriendObserver(mAvatarID, this);
    }
}

bool LLFloaterProfilePermissions::postBuild()
{
    // libcrystalfrost: the check boxes' and buttons' commit callbacks -> onAction()
    return true;
}

void LLFloaterProfilePermissions::onOpen(const LLSD& key)
{
    if (LLAvatarActions::isFriend(mAvatarID))
    {
        LLAvatarTracker::instance().addParticularFriendObserver(mAvatarID, this);
        fillRightsData();
    }

    // CF-CUT(UI): mCancelBtn->setFocus(true);

    mAvatarNameCacheConnection = LLAvatarNameCache::get(mAvatarID, boost::bind(&LLFloaterProfilePermissions::onAvatarNameCache, this, _1, _2));
}

void LLFloaterProfilePermissions::changed(U32 mask)
{
    if (mClosed)
    {
        return;     // libcrystalfrost: closed, waiting for its deletion
    }
    if (mask != LLFriendObserver::ONLINE)
    {
        fillRightsData();
    }
}

void LLFloaterProfilePermissions::onAvatarNameCache(const LLUUID& agent_id, const LLAvatarName& av_name)
{
    mAvatarNameCacheConnection.disconnect();

    LLStringUtil::format_map_t args;
    // <FS:Ansariel> Fix LL UI/UX design accident
    //args["[AGENT_NAME]"] = av_name.getDisplayName();
    args["[AGENT_NAME]"] = av_name.getCompleteName();
    std::string descritpion = panelString("floater_profile_permissions.xml", "description_string", args);
    mDescription = descritpion;     // mDescription->setValue(descritpion);
    if (mOwner) mOwner->changed();
}

void LLFloaterProfilePermissions::fillRightsData()
{
    const LLRelationship* relation = LLAvatarTracker::instance().getBuddyInfo(mAvatarID);
    // If true - we are viewing friend's profile, enable check boxes and set values.
    if (relation)
    {
        S32 rights = relation->getRightsGrantedTo();

        bool see_online = LLRelationship::GRANT_ONLINE_STATUS & rights;
        mOnlineStatus = see_online;
        mMapRightsEnabled = see_online;
        mMapRights = LLRelationship::GRANT_MAP_LOCATION & rights;
        mEditObjectRights = LLRelationship::GRANT_MODIFY_OBJECTS & rights;
        if (mOwner) mOwner->changed();
    }
    else
    {
        closeFloater();
        LL_INFOS("ProfilePermissions") << "Floater closing since agent is no longer a friend" << LL_ENDL;
    }
}

// static, libcrystalfrost: bound to the avatar (was this): the dialog may be gone when the answer comes
void LLFloaterProfilePermissions::rightsConfirmationCallback(const LLSD& notification,
    const LLSD& response, LLUUID avatar_id)
{
    LLFloaterProfile* floater = findProfile(avatar_id);
    LLFloaterProfilePermissions* self = (floater && floater->mPanelProfile && floater->mPanelProfile->mPanelSecondlife)
        ? floater->mPanelProfile->mPanelSecondlife->getPermissions() : nullptr;
    if (!self)
    {
        return;
    }
    S32 option = LLNotificationsUtil::getSelectedOption(notification, response);
    if (option != 0) // canceled
    {
        self->mEditObjectRights = !self->mEditObjectRights;
    }
    else
    {
        self->mHasUnsavedPermChanges = true;
    }
    if (self->mOwner) self->mOwner->changed();
}

void LLFloaterProfilePermissions::confirmModifyRights(bool grant)
{
    LLSD args;
    args["NAME"] = LLSLURL("agent", mAvatarID, "completename").getSLURLString();
    LLNotificationsUtil::add(grant ? "GrantModifyRights" : "RevokeModifyRights", args, LLSD(),
        boost::bind(&LLFloaterProfilePermissions::rightsConfirmationCallback, _1, _2, mAvatarID));
}

void LLFloaterProfilePermissions::onCommitSeeOnlineRights()
{
    bool see_online = mOnlineStatus;    // mOnlineStatus->getValue().asBoolean()
    mMapRightsEnabled = see_online;
    if (see_online)
    {
        const LLRelationship* relation = LLAvatarTracker::instance().getBuddyInfo(mAvatarID);
        if (relation)
        {
            S32 rights = relation->getRightsGrantedTo();
            mMapRights = LLRelationship::GRANT_MAP_LOCATION & rights;
        }
        else
        {
            closeFloater();
            LL_INFOS("ProfilePermissions") << "Floater closing since agent is no longer a friend" << LL_ENDL;
            return;     // libcrystalfrost: the dialog is gone
        }
    }
    else
    {
        mMapRights = false;
    }
    mHasUnsavedPermChanges = true;
    if (mOwner) mOwner->changed();
}

void LLFloaterProfilePermissions::onCommitEditRights()
{
    const LLRelationship* buddy_relationship = LLAvatarTracker::instance().getBuddyInfo(mAvatarID);

    if (!buddy_relationship)
    {
        LL_WARNS("ProfilePermissions") << "Trying to modify rights for non-friend avatar. Closing floater." << LL_ENDL;
        closeFloater();
        return;
    }

    bool allow_modify_objects = mEditObjectRights;

    // if modify objects checkbox clicked
    if (buddy_relationship->isRightGrantedTo(
        LLRelationship::GRANT_MODIFY_OBJECTS) != allow_modify_objects)
    {
        confirmModifyRights(allow_modify_objects);
    }
}

void LLFloaterProfilePermissions::onApplyRights()
{
    const LLRelationship* buddy_relationship = LLAvatarTracker::instance().getBuddyInfo(mAvatarID);

    if (!buddy_relationship)
    {
        LL_WARNS("ProfilePermissions") << "Trying to modify rights for non-friend avatar. Skipped." << LL_ENDL;
        return;
    }

    S32 rights = 0;

    if (mOnlineStatus)
    {
        rights |= LLRelationship::GRANT_ONLINE_STATUS;
    }
    if (mMapRights)
    {
        rights |= LLRelationship::GRANT_MAP_LOCATION;
    }
    if (mEditObjectRights)
    {
        rights |= LLRelationship::GRANT_MODIFY_OBJECTS;
    }

    LLAvatarPropertiesProcessor::getInstance()->sendFriendRights(mAvatarID, rights);

    closeFloater();
}

void LLFloaterProfilePermissions::onCancel()
{
    closeFloater();
}

void LLFloaterProfilePermissions::closeFloater()
{
    // libcrystalfrost: LLFloater::closeFloater(): the dialog closes now and is deleted at the next flush (it may be on
    // the call stack, or in LLAvatarTracker's observer walk)
    if (mClosed)
    {
        return;
    }
    mClosed = true;
    if (mOwner && mOwner->mPanelProfile && mOwner->mPanelProfile->mPanelSecondlife)
    {
        mOwner->mPanelProfile->mPanelSecondlife->closePermissions();
    }
}

void LLFloaterProfilePermissions::onAction(const std::string& what, const LLSD& value)
{
    // the dialog's widgets: the check boxes' commit callbacks and the buttons
    if (what == "online")
    {
        mOnlineStatus = value.asBoolean();
        onCommitSeeOnlineRights();
    }
    else if (what == "map")
    {
        mMapRights = value.asBoolean();
        mHasUnsavedPermChanges = true;
        if (mOwner) mOwner->changed();
    }
    else if (what == "objects")
    {
        mEditObjectRights = value.asBoolean();
        if (mOwner) mOwner->changed();
        onCommitEditRights();
    }
    else if (what == "apply")
    {
        onApplyRights();
    }
    else if (what == "cancel")
    {
        onCancel();
    }
}

LLSD LLFloaterProfilePermissions::getState() const
{
    LLSD state;
    state["open"] = true;
    state["description"] = mDescription;
    state["online"] = mOnlineStatus;
    state["map"] = mMapRights;
    state["map_enabled"] = mMapRightsEnabled;
    state["objects"] = mEditObjectRights;
    return state;
}

//////////////////////////////////////////////////////////////////////////
// LLPanelProfileSecondLife

LLPanelProfileSecondLife::LLPanelProfileSecondLife(LLFloaterProfile* owner)
    : LLPanelProfilePropertiesProcessorTab(owner)
    , mAvatarNameCacheConnection()
    , mHasUnsavedDescriptionChanges(false)
    , mWaitingForImageUpload(false)
    , mAllowPublish(false)
    , mHideAge(false)
    , mAllowEdit(true)
    , mRlvBehaviorCallbackConnection() // <FS:Ansariel> RLVa support
    , mPreview(false)                  // <AS:Chanayane> Preview button
{
}

LLPanelProfileSecondLife::~LLPanelProfileSecondLife()
{
    mFloaterPermissions.reset();    // libcrystalfrost: a dependent floater of the profile
    mDeadPermissions.clear();
    // libcrystalfrost: LLGroupList::~LLGroupList (if (mForAgent) gAgent.removeListener(this)) and its favorites connection
    if (mGroupListForAgent)
    {
        gAgent.removeListener(this);
    }
    if (mGroupFavoritesChangedConnection.connected())
    {
        mGroupFavoritesChangedConnection.disconnect();
    }
    if (getAvatarId().notNull())
    {
        LLAvatarTracker::instance().removeParticularFriendObserver(getAvatarId(), this);
        // <FS:Zi> FIRE-32184: Online/Offline status not working for non-friends
        LLAvatarPropertiesProcessor::getInstance()->removeObserver(getAvatarId(), &mPropertiesObserver);
    }

    LLVoiceClient::removeObserver((LLVoiceClientStatusObserver*)this);

    if (mAvatarNameCacheConnection.connected())
    {
        mAvatarNameCacheConnection.disconnect();
    }
    if (mMenuNameCacheConnection.connected())
    {
        mMenuNameCacheConnection.disconnect();
    }

    // <FS:Ansariel> RLVa support
    if (mRlvBehaviorCallbackConnection.connected())
    {
        mRlvBehaviorCallbackConnection.disconnect();
    }
    // </FS:Ansariel>
}

bool LLPanelProfileSecondLife::postBuild()
{
    // libcrystalfrost: the widgets are the members above; their commit callbacks are the renderer's actions
    // (LLFloaterProfile::onAction): show_in_search / hide_age -> onShowInSearchCallback / onHideAgeCallback, the
    // buttons -> onCommitMenu(...), the group list's double click -> openGroupProfile, save / discard ->
    // onSaveDescriptionChanges / onDiscardDescriptionChanges, the description's keystroke -> onSetDescriptionDirty,
    // the rights icons -> onShowAgentPermissionsDialog, the picture -> onSecondLifePicChanged (CF-PORT-NEXT: the
    // texture picker)

    // <FS:Ansariel> RLVa support
    mRlvBehaviorCallbackConnection = gRlvHandler.setBehaviourCallback(boost::bind(&LLPanelProfileSecondLife::updateRlvRestrictions, this, _1));

    return true;
}

// <FS:Zi> FIRE-32184: Online/Offline status not working for non-friends
void LLPanelProfileSecondLife::onAvatarProperties(const LLAvatarData* data)
{
    // only update the "unknown" status if they are showing as online, otherwise
    // we still don't know their true status
    if (data->agent_id == gAgentID && data->flags & AVATAR_ONLINE)
    {
        processOnlineStatus(false, true, true);
    }
}
// </FS:Zi>

void LLPanelProfileSecondLife::onOpen(const LLSD& key)
{
    LLPanelProfilePropertiesProcessorTab::onOpen(key); // <FS:Beq/> alter ancestry to re-enable UDP
    resetData();

    LLUUID avatar_id = getAvatarId();

    bool own_profile = getSelfProfile();
    bool allow_edit = own_profile && mAllowEdit;

    mGroupListShowNone = !own_profile;      // mGroupList->setShowNone(!own_profile);

    // <FS:Ansariel> Fix LL UI/UX design accident
    mSaveDescriptionVisible = allow_edit;   // mSaveDescriptionChanges / mDiscardDescriptionChanges ->setVisible
    mShowInSearchVisible = allow_edit;
    // </FS:Ansariel>
    mPreviewVisible = allow_edit; // <AS:Chanayane> Preview button

    if (allow_edit)
    {
        // Group list control cannot toggle ForAgent loading
        // Less than ideal, but viewing own profile via search is edge case
        enableGroupListForAgent();  // mGroupList->enableForAgent(false);
    }

    // CF-CUT(UI): the menus are created in the scope of the "Profile.Commit" / "Profile.EnableItem" /
    // "Profile.CheckItem" registrars -> the renderer's menus call onCommitMenu ("command") and ask onEnableMenu /
    // onCheckMenu ("menu_query")

    if (own_profile)
    {
        mImageMenuVisible = true;   // mImageActionMenuButton (menu_fs_profile_image_actions.xml)
    }
    else
    {
        mImageMenuVisible = false;  // the overflow menu (menu_fs_profile_overflow.xml) on mOverflowButton
    }

    // mCopyMenuButton->setMenu("menu_fs_profile_name_field.xml", ...)

    mDescriptionParseHTML = !allow_edit;    // mDescriptionEdit->setParseHTML(!allow_edit);

    if (!own_profile)
    {
        mVoiceStatus = LLAvatarActions::canCall() && (LLAvatarActions::isFriend(avatar_id) ? LLAvatarTracker::instance().isBuddyOnline(avatar_id) : true);
        updateOnlineStatus();
        fillRightsData();
    }

    // <FS:Ansariel> Display agent ID
    mUserKey = avatar_id.asString();

    // <FS:Zi> Allow proper texture swatch handling: mSecondLifePic->setEnabled(own_profile);

    mAvatarNameCacheConnection = LLAvatarNameCache::get(getAvatarId(), boost::bind(&LLPanelProfileSecondLife::onAvatarNameCache, this, _1, _2));
    touch();
}

void LLPanelProfileSecondLife::refreshName()
{
    if (!mAvatarNameCacheConnection.connected())
    {
        mAvatarNameCacheConnection = LLAvatarNameCache::get(getAvatarId(), boost::bind(&LLPanelProfileSecondLife::onAvatarNameCache, this, _1, _2));
    }
}

void LLPanelProfileSecondLife::resetData()
{
    resetLoading();

    // Set default image and 1:1 dimensions for it
    // <FS:Ansariel> Retain texture picker for profile images
    mSecondLifePicValue.setNull();  // mSecondLifePic->setImageAssetID(LLUUID::null);
    mImageId = LLUUID::null;

    setDescriptionText(LLStringUtil::null);
    mGroups.clear();
    // <FS:PP> FIRE-32401: Contact Sets on groups list in profile
    refreshGroupAndContactSetList();
    // </FS:PP>

    bool own_profile = getSelfProfile();
    mRightsVisible = false;     // the can / can't icons: all hidden and disabled

    // <FS:Zi> Always show the online status text, just set it to "offline" when a friend is hiding
    mCopyMenuVisible = false;
    mGroupInviteButton.mVisible = !own_profile;
    if (own_profile && LLAvatarName::useDisplayNames())
    {
        mDisplayNameButton.mVisible = mAllowEdit;
        mDisplayNameButton.mEnabled = mAllowEdit;
    }
    mShowOnMapButton.mVisible = !own_profile;
    mPayButton.mVisible = !own_profile;
    mTeleportButton.mVisible = !own_profile;
    mIMButton.mVisible = !own_profile;
    mAddFriendButton.mVisible = !own_profile;
    mRemoveFriendButton.mVisible = !own_profile;   // <FS:Zi> Add "Remove Friend" button to profile
    mBlockButton.mVisible = !own_profile;
    mUnblockButton.mVisible = !own_profile;
    mGroupListShowNone = !own_profile;
    mOverflowButton.mVisible = !own_profile;

    updateButtons();
    // </FS:Ansariel>
}

void LLPanelProfileSecondLife::processProperties(void* data, EAvatarProcessorType type)
{
    if (APT_PROPERTIES == type)
    {
        LLAvatarData* avatar_data = static_cast<LLAvatarData*>(data);
        if (avatar_data && getAvatarId() == avatar_data->avatar_id)
        {
            processProfileProperties(avatar_data);
        }
    }

    // <FS:Beq> Restore UDP profiles
    // discard UDP replies for profile data if profile capability is available
    // otherwise we will truncate profile descriptions to the old UDP limits
    if (!gAgent.getRegionCapability(PROFILE_PROPERTIES_CAP).empty())
    {
        return;
    }

    if (data && APT_PROPERTIES_LEGACY == type)
    {
        const LLAvatarData avatar_data(*static_cast<const LLAvatarLegacyData*>(data));
        if (getAvatarId() == avatar_data.avatar_id)
        {
            processProfileProperties(&avatar_data);
        }
    }
    else if (APT_GROUPS == type)
    {
        LLAvatarGroups* avatar_groups = static_cast<LLAvatarGroups*>(data);
        if (avatar_groups && getAvatarId() == avatar_groups->avatar_id)
        {
            processGroupProperties(avatar_groups);
        }
    }
    // </FS:Beq>
}

void LLPanelProfileSecondLife::processProfileProperties(const LLAvatarData* avatar_data)
{
    const LLRelationship* relationship = LLAvatarTracker::instance().getBuddyInfo(getAvatarId());
    if ((relationship != NULL || gAgent.isGodlike()) && !getSelfProfile())
    {
        // Relies onto friend observer to get information about online status updates.
        // Once SL-17506 gets implemented, condition might need to become:
        // (gAgent.isGodlike() || isRightGrantedFrom || flags & AVATAR_ONLINE)
        processOnlineStatus(relationship != NULL,
                            gAgent.isGodlike() || relationship->isRightGrantedFrom(LLRelationship::GRANT_ONLINE_STATUS),
                            (avatar_data->flags & AVATAR_ONLINE));
    }
    // <FS:Zi> FIRE-32184: Online/Offline status not working for non-friends
    else if (avatar_data->flags & AVATAR_ONLINE_UNDEFINED)
    {
        // being a friend who doesn't show online status and appears online can't happen
        // so this is our marker for "undefined"
        processOnlineStatus(true, false, true);
    }
    // </FS:Zi>

    fillCommonData(avatar_data);

    fillPartnerData(avatar_data);

    fillAccountStatus(avatar_data);

    if (!gAgent.getRegionCapability(PROFILE_PROPERTIES_CAP).empty()) { // <FS>
    LLAvatarData::group_list_t::const_iterator it = avatar_data->group_list.begin();
    const LLAvatarData::group_list_t::const_iterator it_end = avatar_data->group_list.end();

    for (; it_end != it; ++it)
    {
        LLAvatarData::LLGroupData group_data = *it;
        mGroups[group_data.group_name] = group_data.group_id;
    }

    // <FS:PP> FIRE-32401: Contact Sets on groups list in profile
    refreshGroupAndContactSetList();
    // </FS:PP>

    } // </FS>

    setLoaded();

    // <FS:Ansariel> Fix LL UI/UX design accident
    updateButtons();
}

// <FS> OpenSim
// libcrystalfrost: LLGroupList::enableForAgent(show_icons) for the profile's group list (the renderer draws the rows;
// the icons and the item context menu are the renderer's)
void LLPanelProfileSecondLife::enableGroupListForAgent()
{
    if (!mGroupListForAgent)
    {
        mGroupListForAgent = true;

        // Listen for agent group changes.
        gAgent.addListener(this, "new group");

        // <FS:PP> Group favorites / pinning
        mGroupFavoritesChangedConnection = FSFavoriteGroups::getInstance()->setFavoritesChangedCallback([this]() { touch(); });
        // </FS:PP>
    }
    touch();
}

// LLGroupList::handleEvent: its setDirty() -> the profile republishes (the rows are built in publish)
bool LLPanelProfileSecondLife::handleEvent(LLPointer<LLOldEvents::LLEvent> event, const LLSD& userdata)
{
    // "new group" is sufficient because update_group_floaters always calls that on group changes
    if (event->desc() == "new group")
    {
        touch();
        return true;
    }

    if (event->desc() == "value_changed")
    {
        LLSD data = event->getValue();
        if (data.has("group_id") && data.has("visible"))
        {
            touch();    // item->setVisibleInProfile(visible)
        }
        return true;
    }

    return false;
}

// libcrystalfrost: the rows LLGroupList::refresh() adds, in its comparator's order. For the agent (the own profile):
// gAgent.mGroups, favorites first then by name (GROUP_COMPARATOR), the active group bold, "none" on top only with
// mShowNone. Otherwise: mGroups, the groups shared with the agent first then by name (SHARED_GROUP_COMPARATOR),
// the shared ones bold. Each row: {id, name, bold, favorite, visible_in_profile}.
LLSD LLPanelProfileSecondLife::groupListRows() const
{
    struct Row
    {
        LLUUID      mID;
        std::string mName;
        std::string mNameUpper;
        bool        mFavorite = false;
        bool        mShared = false;
        bool        mVisibleInProfile = true;
    };
    std::vector<Row> rows;

    if (mGroupListForAgent)
    {
        S32 count = static_cast<S32>(gAgent.mGroups.size());
        for (S32 i = 0; i < count; ++i)
        {
            const LLGroupData& group_data = gAgent.mGroups.at(i);
            Row row;
            row.mID = group_data.mID;
            row.mName = group_data.mName;
            row.mFavorite = FSFavoriteGroups::getInstance()->isFavorite(group_data.mID);   // <FS:PP>
            row.mVisibleInProfile = group_data.mListInProfile;
            rows.push_back(row);
        }
    }
    else
    {
        for (const auto& group : mGroups)
        {
            Row row;
            row.mID = group.second;
            row.mName = group.first;
            row.mShared = gAgent.isInGroup(group.second, true);
            rows.push_back(row);
        }
    }

    for (Row& row : rows)
    {
        row.mNameUpper = row.mName;
        LLStringUtil::toUpper(row.mNameUpper);
    }

    // Sort the list.
    const bool for_agent = mGroupListForAgent;
    std::stable_sort(rows.begin(), rows.end(), [for_agent](const Row& item1, const Row& item2)
    {
        if (for_agent)
        {
            // <FS:PP> Group favorites / pinning
            if (item1.mFavorite != item2.mFavorite)
            {
                return item1.mFavorite > item2.mFavorite;
            }
            // </FS:PP>
        }
        else if (item2.mShared != item1.mShared)
        {
            return item1.mShared;
        }
        return item1.mNameUpper < item2.mNameUpper;
    });

    // CF-CUT(UI): the favorites separator (mShowFavoritesSeparator is !getSelfProfile(): never with for-agent)

    LLSD out = LLSD::emptyArray();
    // Add "none" to list at top if filter not set (what's the point of filtering "none"?).
    // but only if some real groups exists. EXT-4838
    if (for_agent && !rows.empty() && mGroupListShowNone)
    {
        out.append(LLSD().with("id", LLUUID::null).with("name", LLTrans::getString("GroupsNone")).with("bold", false)
                         .with("favorite", false).with("visible_in_profile", true));
    }
    const LLUUID& highlight_id = gAgent.getGroupID();
    for (const Row& row : rows)
    {
        // LLGroupListItem::setGroupID: the active group (for the agent) / the shared groups bold
        bool bold = for_agent ? row.mID == highlight_id : row.mShared;
        out.append(LLSD().with("id", row.mID).with("name", row.mName).with("bold", bold)
                         .with("favorite", row.mFavorite).with("visible_in_profile", row.mVisibleInProfile));
    }
    return out;
}

void LLPanelProfileSecondLife::processGroupProperties(const LLAvatarGroups* avatar_groups)
{
    LLAvatarGroups::group_list_t::const_iterator it = avatar_groups->group_list.begin();
    const LLAvatarGroups::group_list_t::const_iterator it_end = avatar_groups->group_list.end();

    for (; it_end != it; ++it)
    {
        LLAvatarGroups::LLGroupData group_data = *it;
        mGroups[group_data.group_name] = group_data.group_id;
    }

    // <FS:PP> FIRE-32401: Contact Sets on groups list in profile
    refreshGroupAndContactSetList();
    // </FS:PP>
}
// </FS>

// <FS:PP> FIRE-32401: Contact Sets on groups list in profile
void LLPanelProfileSecondLife::refreshGroupAndContactSetList()
{
    std::vector<std::string> profile_contact_sets = LGGContactSets::instance().getFriendSets(getAvatarId());
    std::vector<std::string> filtered_contact_sets;
    std::map<std::string, LLColor4> profile_contact_set_colors;

    mProfileContactSets.clear();
    for (const std::string& set_name : profile_contact_sets)
    {
        if (set_name.empty() || LGGContactSets::instance().isInternalSetName(set_name))
        {
            continue;
        }
        filtered_contact_sets.push_back(set_name);
        mProfileContactSets.insert(set_name);
    }

    static LLCachedControl<bool> fsContactSetsColorizeFriends(gSavedSettings, "FSContactSetsColorizeFriends", false);
    if (fsContactSetsColorizeFriends)
    {
        for (const std::string& set_name : filtered_contact_sets)
        {
            profile_contact_set_colors[set_name] = LGGContactSets::instance().getSetColor(set_name);
        }
    }

    // libcrystalfrost: mGroupList->setShowFavoritesSeparator(!getSelfProfile()); mGroupList->setGroups(mGroups);
    // mGroupList->setSecondaryGroups(filtered_contact_sets, profile_contact_set_colors) -> the rows the renderer lists
    mContactSetRows.clear();
    for (const std::string& set_name : filtered_contact_sets)
    {
        auto colour = profile_contact_set_colors.find(set_name);
        mContactSetRows.emplace_back(set_name, colour != profile_contact_set_colors.end() ? cf::chat::colorString(colour->second) : std::string());
    }
    touch();
}

void LLPanelProfileSecondLife::openGroupProfile(const LLUUID& selected_id, const std::string& selected_name)
{
    // libcrystalfrost: mGroupList->getSelectedGroupName() / getSelectedUUID() -> the renderer's selected row
    if (selected_name.empty())
    {
        return;
    }

    LLUUID group_id = selected_id;
    if (group_id.notNull())
    {
        LLGroupActions::show(group_id);
        return;
    }

    if (!selected_name.empty() && mProfileContactSets.find(selected_name) != mProfileContactSets.end())
    {
        LLFloaterReg::showInstance("imcontacts", LLSD("contact_sets"));
    }
}
// </FS:PP>

void LLPanelProfileSecondLife::onAvatarNameCache(const LLUUID& agent_id, const LLAvatarName& av_name)
{
    mAvatarNameCacheConnection.disconnect();
    // <FS:Ansariel> Fix LL UI/UX design accident
    mCompleteName = av_name.getCompleteName();  // getChild<LLUICtrl>("complete_name")->setValue(...)
    mCopyMenuVisible = true;
    // </FS:Ansariel>
    touch();
}

void LLPanelProfileSecondLife::setProfileImageUploading(bool loading)
{
    mImageUploading = loading;  // "image_upload_indicator"
    mWaitingForImageUpload = loading;
    touch();
}

void LLPanelProfileSecondLife::setProfileImageUploaded(const LLUUID &image_asset_id)
{
    mSecondLifePicValue = image_asset_id;
    mImageId = image_asset_id;

    // CF-CUT(UI): onImageLoaded (the picture's aspect: the renderer's), the profile texture floater's asset

    setProfileImageUploading(false);
}

bool LLPanelProfileSecondLife::hasUnsavedChanges()
{
    LLFloaterProfilePermissions* perm = mFloaterPermissions.get();
    if (perm && perm->hasUnsavedChanges())
    {
        return true;
    }
    // if floater
    return mHasUnsavedDescriptionChanges;
}

void LLPanelProfileSecondLife::commitUnsavedChanges()
{
    LLFloaterProfilePermissions* perm = mFloaterPermissions.get();
    if (perm && perm->hasUnsavedChanges())
    {
        perm->onApplyRights();
    }
    if (mHasUnsavedDescriptionChanges)
    {
        onSaveDescriptionChanges();
    }
}

void LLPanelProfileSecondLife::fillCommonData(const LLAvatarData* avatar_data)
{
    // Refresh avatar id in cache with new info to prevent re-requests
    // and to make sure icons in text will be up to date
    LLAvatarIconIDCache::getInstance()->add(avatar_data->avatar_id, avatar_data->image_id);

    fillAgeData(avatar_data);

    setDescriptionText(avatar_data->about_text);

    if (avatar_data->image_id.notNull())
    {
        mSecondLifePicValue = avatar_data->image_id;
        mImageId = avatar_data->image_id;
    }
    else
    {
        mSecondLifePicValue.setNull();  // "Generic_Person_Large"
        mImageId = LLUUID::null;
    }

    // CF-CUT(UI): the picture's loaded callback (onImageLoaded: square or 4:3, the renderer's)

    if (getSelfProfile())
    {
        mAllowPublish = avatar_data->flags & AVATAR_ALLOW_PUBLISH;
        // <FS:Ansariel> Fix LL UI/UX design accident
        mShowInSearchValue = mAllowPublish;     // mShowInSearchCheckbox->setValue(mAllowPublish);
        // </FS:Ansariel>
    }
    touch();
}

void LLPanelProfileSecondLife::fillPartnerData(const LLAvatarData* avatar_data)
{
    // <FS:Ansariel> Fix LL UI/UX design accident
    mPartnerId = avatar_data->partner_id;
    if (avatar_data->partner_id.notNull())
    {
        mPartnerText = LLSLURL("agent", avatar_data->partner_id, "inspect").getSLURLString();
    }
    else
    {
        mPartnerText = getString("no_partner_text");
    }
    touch();
}

void LLPanelProfileSecondLife::fillAccountStatus(const LLAvatarData* avatar_data)
{
    LLStringUtil::format_map_t args;
    args["[ACCTTYPE]"] = LLAvatarPropertiesProcessor::accountType(avatar_data);
    args["[PAYMENTINFO]"] = LLAvatarPropertiesProcessor::paymentInfo(avatar_data);

    // <FS:Ansariel> FSData support
    args["[FIRESTORM]"] = "";
    args["[FSSUPP]"] = "";
    args["[FSDEV]"] = "";
    args["[FSQA]"] = "";
    args["[FSGW]"] = "";
    S32 flags = FSData::getInstance()->getAgentFlags(avatar_data->avatar_id);
    if (flags != -1)
    {
        bool separator = false;
        std::string text;
        if (flags & (FSData::DEVELOPER | FSData::SUPPORT | FSData::QA | FSData::GATEWAY))
        {
            args["[FIRESTORM]"] = LLTrans::getString("APP_NAME");
        }

        if (flags & FSData::DEVELOPER)
        {
            text = getString("FSDev");
            args["[FSDEV]"] = text;
            separator = true;
        }

        if (flags & FSData::SUPPORT)
        {
            text = getString("FSSupp");
            if (separator)
            {
                text = " /" + text;
            }
            args["[FSSUPP]"] = text;
            separator = true;
        }

        if (flags & FSData::QA)
        {
            text = getString("FSQualityAssurance");
            if (separator)
            {
                text = " /" + text;
            }
            args["[FSQA]"] = text;
            separator = true;
        }

        if (flags & FSData::GATEWAY)
        {
            text = getString("FSGW");
            if (separator)
            {
                text = " /" + text;
            }
            args["[FSGW]"] = text;
        }
    }
    // </FS:Ansariel>

    std::string caption_text = getString("CaptionTextAcctInfo", args);
    mAccountInfo = caption_text;    // getChild<LLUICtrl>("account_info")->setValue(caption_text);

    constexpr S32 LINDEN_EMPLOYEE_INDEX = 3;
    LLDate sl_release;
    sl_release.fromYMDHMS(2003, 6, 23, 0, 0, 0);
    std::string customer_lower = avatar_data->customer_type;
    LLStringUtil::toLower(customer_lower);
    if (avatar_data->caption_index == LINDEN_EMPLOYEE_INDEX)
    {
        setBadge("Profile_Badge_Linden", "BadgeLinden", BadgeLocation::bottom);
    }
    else if (avatar_data->born_on < sl_release)
    {
        setBadge("Profile_Badge_Beta", "BadgeBeta", BadgeLocation::bottom);
    }
    else if (customer_lower == "beta_lifetime")
    {
        setBadge("Profile_Badge_Beta_Lifetime", "BadgeBetaLifetime", BadgeLocation::bottom);
    }
    else if (customer_lower == "lifetime")
    {
        setBadge("Profile_Badge_Lifetime", "BadgeLifetime", BadgeLocation::bottom);
    }
    else if (customer_lower == "secondlifetime_premium")
    {
        setBadge("Profile_Badge_Premium_Lifetime", "BadgePremiumLifetime", BadgeLocation::bottom);
    }
    else if (customer_lower == "secondlifetime_premium_plus")
    {
        setBadge("Profile_Badge_Pplus_Lifetime", "BadgePremiumPlusLifetime", BadgeLocation::bottom);
    }
    else
    {
        mBadgeLayoutVisible = false;    // childSetVisible("badge_layout", false);
    }

    // <FS:Ansariel> Add Firestorm team badge
    if (FSData::getInstance()->getAgentFlags(avatar_data->avatar_id) != -1)
    {
        setBadge("Profile_Badge_Team", "BadgeTeam", BadgeLocation::top);
    }
    // </FS:Ansariel>
    touch();
}

// <FS:Ansariel> Fix LL UI/UX design accident
void LLPanelProfileSecondLife::setBadge(std::string_view icon_name, std::string_view tooltip, BadgeLocation location)
{
    Badge& badge = location == BadgeLocation::top ? mTopBadge : mBottomBadge;
    badge.mIcon = std::string(icon_name);
    badge.mTooltip = getString(std::string(tooltip));
    badge.mVisible = true;  // childSetVisible("top_badge_layout" / "bottom_badge_layout", true)
    mBadgeLayoutVisible = true;
}
// </FS:Ansariel>

void LLPanelProfileSecondLife::fillRightsData()
{
    if (getSelfProfile())
    {
        return;
    }

    const LLRelationship* relation = LLAvatarTracker::instance().getBuddyInfo(getAvatarId());
    // If true - we are viewing friend's profile, enable check boxes and set values.
    if (relation)
    {
        const S32 rights = relation->getRightsGrantedTo();
        mCanSeeOnline = LLRelationship::GRANT_ONLINE_STATUS & rights;
        mCanSeeOnMap = LLRelationship::GRANT_MAP_LOCATION & rights;
        mCanEditObjects = LLRelationship::GRANT_MODIFY_OBJECTS & rights;
        mRightsVisible = true;  // the can / can't icons, enabled
    }
    else
    {
        mRightsVisible = false;
    }
    touch();
}

void LLPanelProfileSecondLife::fillAgeData(const LLAvatarData* avatar_data)
{
    std::string register_date = getString((!getSelfProfile() && avatar_data->hide_age) ? "age_format_short" : "age_format_full");
    LLSD args_age;
    std::string birth_date = LLTrans::getString(!gAgent.getRegionCapability(PROFILE_PROPERTIES_CAP).empty() ? ((!getSelfProfile() && avatar_data->hide_age) ? "AvatarBirthDateFormatShort" : "AvatarBirthDateFormatFull") : "AvatarBirthDateFormat_legacy");
    LLStringUtil::format(birth_date, LLSD().with("datetime", (S32)avatar_data->born_on.secondsSinceEpoch()));
    args_age["[REG_DATE]"] = birth_date;
    args_age["[AGE]"] = LLDateUtil::ageFromDate(avatar_data->born_on, LLDate::now());
    LLStringUtil::format(register_date, args_age);
    mUserAge = register_date;   // getChild<LLUICtrl>("user_age")->setValue(register_date);
    // </FS:Ansariel>

    bool showHideAgeCombo = false;
    if (getSelfProfile())
    {
        if (LLAvatarPropertiesProcessor::getInstance()->isHideAgeSupportedByServer())
        {
            F64 birth = avatar_data->born_on.secondsSinceEpoch();
            F64 now = LLDate::now().secondsSinceEpoch();
            if (now - birth > 365 * 24 * 60 * 60)
            {
                mHideAge = avatar_data->hide_age;
                // <FS:Ansariel> Fix LL UI/UX design accident
                //mHideAgeCombo->setValue(mHideAge);
                mHideAgeValue = mHideAge;   // mHideAgeCheckbox->setValue(mHideAge);
                showHideAgeCombo = true;
            }
        }
    }
    // <FS:Ansariel> Fix LL UI/UX design accident
    mHideAgeVisible = showHideAgeCombo;     // mHideAgeCheckbox->setVisible(showHideAgeCombo);
    touch();
}

// virtual, called by LLAvatarTracker
void LLPanelProfileSecondLife::changed(U32 mask)
{
    updateOnlineStatus();
    if (mask != LLFriendObserver::ONLINE)
    {
        fillRightsData();
    }

    updateButtons(); // <FS:Ansariel> Fix LL UI/UX design accident
}

// virtual, called by LLVoiceClient
void LLPanelProfileSecondLife::onChange(EStatusType status, const LLSD& channelInfo, bool proximal)
{
    if(status == STATUS_JOINING || status == STATUS_LEFT_CHANNEL)
    {
        return;
    }

    mVoiceStatus = LLAvatarActions::canCall() && (LLAvatarActions::isFriend(getAvatarId()) ? LLAvatarTracker::instance().isBuddyOnline(getAvatarId()) : true);
}

void LLPanelProfileSecondLife::setAvatarId(const LLUUID& avatar_id)
{
    if (avatar_id.notNull())
    {
        if (getAvatarId().notNull())
        {
            LLAvatarTracker::instance().removeParticularFriendObserver(getAvatarId(), this);
        }

        LLPanelProfilePropertiesProcessorTab::setAvatarId(avatar_id);

        if (LLAvatarActions::isFriend(getAvatarId()))
        {
            LLAvatarTracker::instance().addParticularFriendObserver(getAvatarId(), this);
        }
    }
}

// method was disabled according to EXT-2022. Re-enabled & improved according to EXT-3880
void LLPanelProfileSecondLife::updateOnlineStatus()
{
    const LLRelationship* relationship = LLAvatarTracker::instance().getBuddyInfo(getAvatarId());
    if (relationship)
    {
        // For friend let check if he allowed me to see his status
        bool online = relationship->isOnline();
        bool perm_granted = relationship->isRightGrantedFrom(LLRelationship::GRANT_ONLINE_STATUS);
        processOnlineStatus(true, perm_granted, online);
    }
}

void LLPanelProfileSecondLife::processOnlineStatus(bool is_friend, bool show_online, bool online)
{
    // <FS:Zi> FIRE-32184: Online/Offline status not working for non-friends
    // being a friend who doesn't show online status and appears online can't happen
    // so this is our marker for "undefined"
    if (is_friend && !show_online && online)
    {
        mStatusText = getString("status_unknown");
        mStatusColor = LLUIColorTable::getInstance()->getColor("StatusUserUnknown");

        mPropertiesObserver.mPanelProfile = this;
        mPropertiesObserver.mRequester = gAgentID;
        LLAvatarPropertiesProcessor::getInstance()->addObserver(getAvatarId(), &mPropertiesObserver);
        LLAvatarPropertiesProcessor::getInstance()->sendAvatarLegacyPropertiesRequest(getAvatarId());

        touch();
        return;
    }
    // </FS:Zi>

    std::string status = getString(online ? "status_online" : "status_offline");

    mStatusText = status;
    mStatusColor = online ?
        LLUIColorTable::instance().getColor("StatusUserOnline") :
        LLUIColorTable::instance().getColor("StatusUserOffline");
    touch();
    // </FS:Ansariel>
}

void LLPanelProfileSecondLife::setLoaded()
{
    LLPanelProfileTab::setLoaded();

    if (getSelfProfile())
    {
        mShowInSearchEnabled = mAllowEdit;
        mPreviewEnabled = mAllowEdit; // <AS:Chanayane> Preview button
        if (mHideAgeVisible)
        {
            mHideAgeEnabled = mAllowEdit;
        }
        mDescriptionEnabled = mAllowEdit;
    }
    touch();
}

// <FS:Ansariel> Fix LL UI/UX design accident
void LLPanelProfileSecondLife::updateButtons()
{
    if (getSelfProfile())
    {
        mShowInSearchVisible = mAllowEdit;
        mShowInSearchEnabled = mAllowEdit;
// <AS:Chanayane> Preview button
        mPreviewVisible = mAllowEdit;
        mPreviewEnabled = mAllowEdit;
// </AS:Chanayane>
        mDescriptionEnabled = mAllowEdit;
    }
    else
    {
        LLUUID av_id = getAvatarId();
        bool is_buddy_online = LLAvatarTracker::instance().isBuddyOnline(getAvatarId());

        if (LLAvatarActions::isFriend(av_id))
        {
            // <FS:Ansariel> RLVa support
            const LLRelationship* friend_status = LLAvatarTracker::instance().getBuddyInfo(av_id);
            bool can_offer_tp = (!gRlvHandler.hasBehaviour(RLV_BHVR_SHOWLOC) ||
                (gRlvHandler.isException(RLV_BHVR_TPLURE, av_id, ERlvExceptionCheck::Permissive) ||
                    friend_status->isRightGrantedTo(LLRelationship::GRANT_MAP_LOCATION)));

            mTeleportButton.mEnabled = is_buddy_online && can_offer_tp;
            // </FS:Ansariel>
            // <FS:Zi> Add "Remove Friend" button to profile
            mAddFriendButton.mVisible = false;
            mRemoveFriendButton.mVisible = true;
            // </FS:Zi>
        }
        else
        {
            // <FS:Ansariel> RLVa support
            bool can_offer_tp = (!gRlvHandler.hasBehaviour(RLV_BHVR_SHOWLOC) ||
                gRlvHandler.isException(RLV_BHVR_TPLURE, av_id, ERlvExceptionCheck::Permissive));
            mTeleportButton.mEnabled = can_offer_tp;
            // </FS:Ansariel>
            // <FS:Zi> Add "Remove Friend" button to profile
            mAddFriendButton.mVisible = true;
            mRemoveFriendButton.mVisible = false;
            // </FS:Zi>
        }

        // <FS:Ansariel> RLVa support
        //bool enable_map_btn = (is_buddy_online && is_agent_mappable(av_id)) || gAgent.isGodlike();
        bool enable_map_btn = ((is_buddy_online && is_agent_mappable(av_id)) || gAgent.isGodlike()) && !gRlvHandler.hasBehaviour(RLV_BHVR_SHOWWORLDMAP);
        // </FS:Ansariel>
        mShowOnMapButton.mEnabled = enable_map_btn;

        bool enable_block_btn = LLAvatarActions::canBlock(av_id) && !LLAvatarActions::isBlocked(av_id);
        mBlockButton.mVisible = enable_block_btn;

        bool enable_unblock_btn = LLAvatarActions::isBlocked(av_id);
        mUnblockButton.mVisible = enable_unblock_btn;
    }
    touch();
}
// </FS:Ansariel>

// CF-PORT-NEXT(UPLOAD): LLProfileImagePicker (an image file picked with the OS file picker, converted with
// LLViewerTextureList::createUploadFile and posted to UploadAgentProfileImage by post_profile_image_coro): the OS
// file picker (LLFilePickerThread) is not ported.

void LLPanelProfileSecondLife::onCommitMenu(const LLSD& userdata)
{
    const std::string item_name = userdata.asString();
    const LLUUID agent_id = getAvatarId();
    // todo: consider moving this into LLAvatarActions::onCommit(name, id)
    // and making all other flaoters, like people menu do the same
    if (item_name == "im")
    {
        LLAvatarActions::startIM(agent_id);
    }
    else if (item_name == "offer_teleport")
    {
        LLAvatarActions::offerTeleport(agent_id);
    }
    else if (item_name == "request_teleport")
    {
        LLAvatarActions::teleportRequest(agent_id);
    }
    else if (item_name == "voice_call")
    {
        LLAvatarActions::startCall(agent_id);
    }
    else if (item_name == "chat_history")
    {
        LLAvatarActions::viewChatHistory(agent_id);
    }
    else if (item_name == "add_friend")
    {
        LLAvatarActions::requestFriendshipDialog(agent_id);
    }
    else if (item_name == "remove_friend")
    {
        LLAvatarActions::removeFriendDialog(agent_id);
    }
    else if (item_name == "invite_to_group")
    {
        LLAvatarActions::inviteToGroup(agent_id);
    }
    else if (item_name == "can_show_on_map")
    {
        LLAvatarActions::showOnMap(agent_id);
    }
    else if (item_name == "share")
    {
        LLAvatarActions::share(agent_id);           // CF-PORT-NEXT(INVENTORY): the share floater (seam no-op)
    }
    else if (item_name == "pay")
    {
        LLAvatarActions::pay(agent_id);
    }
    else if (item_name == "toggle_block_agent")
    {
        // <FS:PP> Swap block/unblock buttons properly
        bool is_blocked = LLAvatarActions::toggleBlock(agent_id);
        mBlockButton.mVisible = !is_blocked;
        mUnblockButton.mVisible = is_blocked;
        touch();
        // </FS:PP>
    }
    else if (item_name == "copy_user_id")
    {
        LLWString wstr = utf8str_to_wstring(getAvatarId().asString());
        LLClipboard::instance().copyToClipboard(wstr, 0, static_cast<S32>(wstr.size()));
    }
    else if (item_name == "agent_permissions")
    {
        onShowAgentPermissionsDialog();
    }
    else if (item_name == "copy_display_name"
        || item_name == "copy_username")
    {
        LLAvatarName av_name;
        if (!LLAvatarNameCache::get(getAvatarId(), &av_name))
        {
            // shouldn't happen, option is supposed to be invisible while name is fetching
            LL_WARNS() << "Failed to get agent data" << LL_ENDL;
            return;
        }
        LLWString wstr;
        if (item_name == "copy_display_name")
        {
            wstr = utf8str_to_wstring(av_name.getDisplayName(true));
        }
        else if (item_name == "copy_username")
        {
            wstr = utf8str_to_wstring(av_name.getUserName());
        }
        LLClipboard::instance().copyToClipboard(wstr, 0, static_cast<S32>(wstr.size()));
    }
    else if (item_name == "edit_display_name")
    {
        mMenuNameCacheConnection = LLAvatarNameCache::get(getAvatarId(), boost::bind(&LLPanelProfileSecondLife::onAvatarNameCacheSetName, this, _1, _2));
        // CF-CUT(UI): LLFirstUse::setDisplayName(false); (a first-use hint)
    }
    else if (item_name == "edit_partner")
    {
        std::string url = "https://[GRID]/my/account/partners.php";
        LLSD subs;
        url = LLWeb::expandURLSubstitutions(url, subs);
        LLUrlAction::openURL(url);
    }
    else if (item_name == "upload_photo")
    {
        // CF-PORT-NEXT(UPLOAD): (new LLProfileImagePicker(PROFILE_IMAGE_SL, new LLHandle<LLPanel>(getHandle())))->getFile();
        LL_WARNS("AvatarProperties") << "Uploading a profile picture is not ported yet (the OS file picker)" << LL_ENDL;
    }
    else if (item_name == "change_photo")
    {
        // CF-PORT-NEXT(TEXTURE-PICKER): onShowTexturePicker() (LLFloaterTexturePicker, then onCommitProfileImage)
        LL_WARNS("AvatarProperties") << "Choosing a profile picture from inventory is not ported yet (the texture picker)" << LL_ENDL;
    }
    else if (item_name == "remove_photo")
    {
        onCommitProfileImage(LLUUID::null);
    }
    // <FS:Ansariel> Fix LL UI/UX design accident
    else if (item_name == "add_to_contact_set")
    {
        LLAvatarActions::addToContactSet(agent_id);
    }
    else if (item_name == "copy_uri")
    {
        LLWString wstr = utf8str_to_wstring(LLSLURL("agent", agent_id, "about").getSLURLString());
        LLClipboard::instance().copyToClipboard(wstr, 0, static_cast<S32>(wstr.size()));
    }
    else if (item_name == "kick" || item_name == "freeze" || item_name == "unfreeze" || item_name == "csr")
    {
        // CF-PORT-NEXT(GOD): LLAvatarActions::kick / freeze / unfreeze / csr (god tools)
        LL_WARNS("AvatarProperties") << "Profile command not ported yet: " << item_name << LL_ENDL;
    }
    else if (item_name == "report")
    {
        LLAvatarActions::report(agent_id);          // CF-PORT-NEXT(REPORT): the abuse report floater (seam no-op)
    }
    // </FS:Ansariel>
    // <FS:PP> Ban from all groups
    else if (item_name == "ban_from_all_groups")
    {
        LLGroupActions::banFromAllGroups(agent_id);
    }
    else if (item_name == "unban_from_all_groups")
    {
        LLGroupActions::unbanFromAllGroups(agent_id);
    }
    // </FS:PP>
    // <AS:Chanayane> Preview button
    else if (item_name == "preview")
    {
        mPreview = !mPreview;

        mDescriptionEnabled = !mPreview;    // mDescriptionEdit->setEnabled(!mPreview);
        mDescriptionParseHTML = mPreview;   // mDescriptionEdit->setParseHTML(mPreview);

        if (mPreview) {
            // mPreviewButton->setImageOverlay("Profile_Group_Visibility_Off");
            if (mHasUnsavedDescriptionChanges) {
                mSaveDescriptionEnabled = false;
                mDiscardDescriptionEnabled = false;
            }
            mOriginalDescriptionText = mDescriptionEdit.mText;
            // reparseDescriptionText(mOriginalDescriptionText);
        } else {
            // mPreviewButton->setImageOverlay("Profile_Group_Visibility_On");
            if (mHasUnsavedDescriptionChanges) {
                mSaveDescriptionEnabled = true;
                mDiscardDescriptionEnabled = true;
            }
            // reparseDescriptionText(mOriginalDescriptionText);
        }
        touch();
    }
    // </AS:Chanayane>
}

bool LLPanelProfileSecondLife::onEnableMenu(const LLSD& userdata)
{
    const std::string item_name = userdata.asString();
    const LLUUID agent_id = getAvatarId();
    if (item_name == "offer_teleport" || item_name == "request_teleport")
    {
        return LLAvatarActions::canOfferTeleport(agent_id);
    }
    else if (item_name == "voice_call")
    {
        return mVoiceStatus;
    }
    else if (item_name == "chat_history")
    {
        return LLLogChat::isTranscriptExist(agent_id);
    }
    else if (item_name == "add_friend")
    {
        return !LLAvatarActions::isFriend(agent_id);
    }
    else if (item_name == "remove_friend")
    {
        return LLAvatarActions::isFriend(agent_id);
    }
    else if (item_name == "can_show_on_map")
    {
        // <FS:Ansariel> RLVa
         return ((LLAvatarTracker::instance().isBuddyOnline(agent_id) && is_agent_mappable(agent_id))
        || gAgent.isGodlike()) && !gRlvHandler.hasBehaviour(RLV_BHVR_SHOWWORLDMAP);
        // </FS:Ansariel>
   }
    else if (item_name == "toggle_block_agent")
    {
        return LLAvatarActions::canBlock(agent_id);
    }
    else if (item_name == "agent_permissions")
    {
        return LLAvatarActions::isFriend(agent_id);
    }
    // <FS:PP> Ban from all groups
    else if (item_name == "ban_from_all_groups" || item_name == "unban_from_all_groups")
    {
        return LLGroupActions::canBanFromAnyGroup(agent_id);
    }
    // </FS:PP>
    else if (item_name == "copy_display_name"
        || item_name == "copy_username")
    {
        return !mAvatarNameCacheConnection.connected();
    }
    else if (item_name == "upload_photo"
        || item_name == "change_photo")
    {
        std::string cap_url = gAgent.getRegionCapability(PROFILE_IMAGE_UPLOAD_CAP);
        return !cap_url.empty() && !mWaitingForImageUpload && getIsLoaded();
    }
    else if (item_name == "remove_photo")
    {
        std::string cap_url = gAgent.getRegionCapability(PROFILE_PROPERTIES_CAP);
        return mImageId.notNull() && !cap_url.empty() && !mWaitingForImageUpload && getIsLoaded();
    }
    // <FS:Ansariel> Fix LL UI/UX design accident
    else if (item_name == "kick" || item_name == "freeze" || item_name == "unfreeze" || item_name == "csr")
    {
        return gAgent.isGodlike();
    }
    // </FS:Ansariel>

    return false;
}

bool LLPanelProfileSecondLife::onCheckMenu(const LLSD& userdata)
{
    const std::string item_name = userdata.asString();
    const LLUUID agent_id = getAvatarId();
    if (item_name == "toggle_block_agent")
    {
        return LLAvatarActions::isBlocked(agent_id);
    }
    return false;
}

void LLPanelProfileSecondLife::onAvatarNameCacheSetName(const LLUUID& agent_id, const LLAvatarName& av_name)
{
    if (av_name.getDisplayName().empty())
    {
        // something is wrong, tell user to try again later
        LLNotificationsUtil::add("SetDisplayNameFailedGeneric");
        return;
    }

    LL_INFOS("LegacyProfile") << "name-change now " << LLDate::now() << " next_update "
        << LLDate(av_name.mNextUpdate) << LL_ENDL;
    F64 now_secs = LLDate::now().secondsSinceEpoch();

    if (now_secs < av_name.mNextUpdate)
    {
        // if the update time is more than a year in the future, it means updates have been blocked
        // show a more general message
        static const S32 YEAR = 60*60*24*365;
        if (now_secs + YEAR < av_name.mNextUpdate)
        {
            LLNotificationsUtil::add("SetDisplayNameBlocked");
            return;
        }
    }

    // CF-PORT-NEXT(DISPLAY-NAME): LLFloaterReg::showInstance("display_name") (the display name floater)
    LL_WARNS("LegacyProfile") << "The display name floater is not ported yet" << LL_ENDL;
}

void LLPanelProfileSecondLife::setDescriptionText(const std::string &text)
{
    mSaveDescriptionEnabled = false;
    mDiscardDescriptionEnabled = false;
    mHasUnsavedDescriptionChanges = false;

    mDescriptionText = text;
    mDescriptionEdit.setValue(mDescriptionText);
    mDescriptionEdit.resetDirty();
    touch();
}

void LLPanelProfileSecondLife::onSetDescriptionDirty()
{
    const bool was = mHasUnsavedDescriptionChanges && mSaveDescriptionEnabled;
    mSaveDescriptionEnabled = true;
    mDiscardDescriptionEnabled = true;
    mHasUnsavedDescriptionChanges = true;
    if (!was)
    {
        touch();  // libcrystalfrost: republished when the buttons change, not on every keystroke
    }
}

void LLPanelProfileSecondLife::onShowInSearchCallback()
{
    // <FS:Ansariel> Fix LL UI/UX design accident
    bool value = mShowInSearchValue;
    // </FS:Ansariel>
    if (mAllowPublish == value)
        return;

    mAllowPublish = value;
    saveAgentUserInfoCoro("allow_publish", value);
    touch();
}

void LLPanelProfileSecondLife::onHideAgeCallback()
{
    // <FS:Ansariel> Fix LL UI/UX design accident
    bool value = !mHideAgeValue;
    // </FS:Ansariel>
    if (value == mHideAge)
        return;

    mHideAge = value;
    saveAgentUserInfoCoro("hide_age", value);
    touch();
}

void LLPanelProfileSecondLife::onSaveDescriptionChanges()
{
    // <FS:Trish> Fix applying changes when exiting profile causing the preview text to apply if preview mode is active
    if (mPreview)
    {
        onCommitMenu(LLSD("preview"));
    }
    // </FS:Trish>

    mDescriptionText = mDescriptionEdit.mText;  // mDescriptionEdit->getValue().asString()
    if (!gAgent.getRegionCapability(PROFILE_PROPERTIES_CAP).empty())
    {
        saveAgentUserInfoCoro("sl_about_text", mDescriptionText);
    }

    mSaveDescriptionEnabled = false;
    mDiscardDescriptionEnabled = false;
    mHasUnsavedDescriptionChanges = false;
    mDescriptionEdit.resetDirty();
    touch();
}

void LLPanelProfileSecondLife::onDiscardDescriptionChanges()
{
    setDescriptionText(mDescriptionText);
}

void LLPanelProfileSecondLife::onShowAgentPermissionsDialog()
{
    LLFloaterProfilePermissions* floater = mFloaterPermissions.get();
    if (!floater)
    {
        // libcrystalfrost: new LLFloaterProfilePermissions(parent_floater, getAvatarId()); openFloater(); a dependent
        // floater of the profile -> the renderer's dialog over the profile window
        mFloaterPermissions.reset(new LLFloaterProfilePermissions(mOwner, getAvatarId()));
        mFloaterPermissions->onOpen(LLSD());
    }
    // else already open: setMinimized(false); setVisibleAndFrontmost(true)
    touch();
}

// CF-PORT-NEXT(TEXTURE-VIEW): onShowAgentProfileTexture (LLFloaterProfileTexture, the picture at full size)
// CF-PORT-NEXT(TEXTURE-PICKER): onShowTexturePicker / onSecondLifePicChanged (LLFloaterTexturePicker)

void LLPanelProfileSecondLife::onCommitProfileImage(const LLUUID& id)
{
    if (mImageId == id)
        return;

    if (!gAgent.getRegionCapability(PROFILE_PROPERTIES_CAP).empty())
    {
        std::function<void(bool)> callback = [id](bool result)
        {
            if (result)
            {
                LLAvatarIconIDCache::getInstance()->add(gAgentID, id);
                // Should trigger callbacks in icon controls
                LLAvatarPropertiesProcessor::getInstance()->sendAvatarPropertiesRequest(gAgentID);
            }
        };

        if (!saveAgentUserInfoCoro("sl_image_id", id, callback))
            return;

        mImageId = id;
        mSecondLifePicValue = mImageId;     // null: "Generic_Person_Large"

        // CF-CUT(UI): onImageLoaded (the picture's aspect), the profile texture floater
        touch();
    }
}

// <FS:Ansariel> RLVa support
void LLPanelProfileSecondLife::updateRlvRestrictions(ERlvBehaviour behavior)
{
    if (behavior == RLV_BHVR_SHOWLOC || behavior == RLV_BHVR_SHOWWORLDMAP)
    {
        updateButtons();
    }
}
// </FS:Ansariel>

LLSD LLPanelProfileSecondLife::getState() const
{
    LLSD s;
    s["loaded"] = const_cast<LLPanelProfileSecondLife*>(this)->getIsLoaded();
    s["progress"] = getApplyProgress();
    s["complete_name"] = mCompleteName;
    s["user_key"] = mUserKey;
    s["image_id"] = mSecondLifePicValue;
    s["image_menu"] = mImageMenuVisible;
    s["image_uploading"] = mImageUploading;
    LLSD about = mDescriptionEdit.sd();
    about["enabled"] = mDescriptionEnabled;
    about["dirty"] = mHasUnsavedDescriptionChanges;
    about["save_enabled"] = mSaveDescriptionEnabled;
    about["save_visible"] = mSaveDescriptionVisible;
    about["discard_enabled"] = mDiscardDescriptionEnabled;
    about["preview"] = mPreview;
    about["preview_visible"] = mPreviewVisible;
    about["preview_enabled"] = mPreviewEnabled;
    about["parse_html"] = mDescriptionParseHTML;
    s["about"] = about;
    LLSD show_in_search;
    show_in_search["value"] = mShowInSearchValue;
    show_in_search["visible"] = mShowInSearchVisible;
    show_in_search["enabled"] = mShowInSearchEnabled;
    s["show_in_search"] = show_in_search;
    LLSD hide_age;
    hide_age["value"] = mHideAgeValue;
    hide_age["visible"] = mHideAgeVisible;
    hide_age["enabled"] = mHideAgeEnabled;
    s["hide_age"] = hide_age;
    s["user_age"] = mUserAge;
    s["account_info"] = mAccountInfo;
    s["partner_id"] = mPartnerId;
    s["partner_text"] = mPartnerText;
    LLSD badges = LLSD::emptyArray();
    if (mBadgeLayoutVisible)
    {
        if (mTopBadge.mVisible)
        {
            badges.append(LLSD().with("icon", mTopBadge.mIcon).with("tooltip", mTopBadge.mTooltip).with("location", "top"));
        }
        if (mBottomBadge.mVisible)
        {
            badges.append(LLSD().with("icon", mBottomBadge.mIcon).with("tooltip", mBottomBadge.mTooltip).with("location", "bottom"));
        }
    }
    s["badges"] = badges;
    LLSD status;
    status["text"] = mStatusText;
    status["color"] = cf::chat::colorString(mStatusColor);
    s["status"] = status;
    LLSD rights;
    rights["visible"] = mRightsVisible;
    rights["see_online"] = mCanSeeOnline;
    rights["see_on_map"] = mCanSeeOnMap;
    rights["edit_objects"] = mCanEditObjects;
    s["rights"] = rights;
    s["groups"] = groupListRows();
    s["groups_show_none"] = mGroupListShowNone;
    s["no_group_text"] = getString("no_group_text");
    LLSD sets = LLSD::emptyArray();
    for (const auto& row : mContactSetRows)
    {
        if (mGroupListForAgent)
        {
            break;  // LLGroupList::refresh: the for-agent list adds no secondary (contact set) rows
        }
        sets.append(LLSD().with("name", row.first).with("color", row.second));
    }
    s["contact_sets"] = sets;
    LLSD buttons;
    auto button = [&buttons](const char* name, const Button& b) { buttons[name] = widget(b.mVisible, b.mEnabled); };
    button("im", mIMButton);
    button("offer_teleport", mTeleportButton);
    button("show_on_map", mShowOnMapButton);
    button("pay", mPayButton);
    button("add_friend", mAddFriendButton);
    button("remove_friend", mRemoveFriendButton);
    button("block", mBlockButton);
    button("unblock", mUnblockButton);
    button("group_invite", mGroupInviteButton);
    button("set_name", mDisplayNameButton);
    button("overflow", mOverflowButton);
    buttons["copy"] = widget(mCopyMenuVisible, true);
    s["buttons"] = buttons;
    return s;
}

// <FS:Zi> FIRE-32184: Online/Offline status not working for non-friends
void FSPanelPropertiesObserver::processProperties(void* data, EAvatarProcessorType type)
{
    if (data && type == APT_PROPERTIES_LEGACY && mPanelProfile)
    {
        LLAvatarData avatardata(*static_cast<LLAvatarLegacyData*>(data));
        mPanelProfile->onAvatarProperties(&avatardata);
    }
}
// </FS:Zi>

//////////////////////////////////////////////////////////////////////////
// LLPanelProfileWeb

LLPanelProfileWeb::~LLPanelProfileWeb()
{
    if (mAvatarNameCacheConnection.connected())
    {
        mAvatarNameCacheConnection.disconnect();
    }
}

void LLPanelProfileWeb::onOpen(const LLSD& key)
{
    LLPanelProfileTab::onOpen(key);

    resetData();

    mAvatarNameCacheConnection = LLAvatarNameCache::get(getAvatarId(), boost::bind(&LLPanelProfileWeb::onAvatarNameCache, this, _1, _2));
}

void LLPanelProfileWeb::resetData()
{
    // CF-PORT-NEXT(MEDIA): mWebBrowser->navigateHome() (the embedded browser, LLMediaCtrl "profile_html")
}

void LLPanelProfileWeb::updateData()
{
    LLUUID avatar_id = getAvatarId();
    if (!getStarted() && avatar_id.notNull() && !mURLWebProfile.empty())
    {
        setIsLoading();

        // CF-PORT-NEXT(MEDIA): mWebBrowser->navigateTo(mURLWebProfile, HTTP_CONTENT_TEXT_HTML) - the embedded
        // browser; MEDIA_EVENT_NAVIGATE_COMPLETE (handleMediaEvent) calls setLoaded(). The renderer shows the page's
        // address and opens it in the system browser on request.
        setLoaded();
    }
}

void LLPanelProfileWeb::onAvatarNameCache(const LLUUID& agent_id, const LLAvatarName& av_name)
{
    mAvatarNameCacheConnection.disconnect();

    std::string username = av_name.getAccountName();
    if (username.empty())
    {
        username = LLCacheName::buildUsername(av_name.getDisplayName());
    }
    else
    {
        LLStringUtil::replaceChar(username, ' ', '.');
    }

    mURLWebProfile = getProfileURL(username, true);
    touch();
    if (mURLWebProfile.empty())
    {
        return;
    }

    //if the tab was opened before name was resolved, load the panel now
    // libcrystalfrost: Firestorm loads the page when the tab is current (onTabChange); updateData() here as upstream
    updateData();
}

void LLPanelProfileWeb::openExternal()
{
    if (!mURLWebProfile.empty())
    {
        LLWeb::loadURLExternal(mURLWebProfile);
    }
}

LLSD LLPanelProfileWeb::getState() const
{
    LLSD s;
    s["url"] = mURLWebProfile;
    s["loaded"] = const_cast<LLPanelProfileWeb*>(this)->getIsLoaded();
    return s;
}

//-----------------------------------------------------------------------------
// LLPanelProfilePicks
//-----------------------------------------------------------------------------

LLPanelProfilePicks::LLPanelProfilePicks(LLFloaterProfile* owner)
 : LLPanelProfilePropertiesProcessorTab(owner)
 , mPickToSelectOnLoad(LLUUID::null)
 , mRlvBehaviorCallbackConnection() // <FS:Ansariel> FIRE-15556: Picks can circumvent RLVa @showloc restriction
{
    // postBuild():
    // <FS:Ansariel> FIRE-15556: Picks can circumvent RLVa @showloc restriction
    mRlvBehaviorCallbackConnection = gRlvHandler.setBehaviourCallback(boost::bind(&LLPanelProfilePicks::updateRlvRestrictions, this, _1));
    // CF-CUT(UI): "header_text" [GRID] (the renderer's header)
}

LLPanelProfilePicks::~LLPanelProfilePicks()
{
    // <FS:Ansariel> FIRE-15556: Picks can circumvent RLVa @showloc restriction
    if (mRlvBehaviorCallbackConnection.connected())
    {
        mRlvBehaviorCallbackConnection.disconnect();
    }
    // </FS:Ansariel>
    for (LLPanelProfilePick* pick : mTabContainer.deleteAllTabs())
    {
        delete pick;    // libcrystalfrost: the tabs' panels go with the panel
    }
}

void LLPanelProfilePicks::onOpen(const LLSD& key)
{
    LL_INFOS("profiles") << "Inside onOpen picks panel" << LL_ENDL;

    LLPanelProfilePropertiesProcessorTab::onOpen(key);

    resetData();

    bool own_profile = getSelfProfile();
    if (own_profile)
    {
        mNewVisible = true;
        mNewEnabled = false;

        mDeleteVisible = true;
        mDeleteEnabled = false;
    }

    mButtonsHeaderVisible = own_profile;    // childSetVisible("buttons_header", own_profile);
    touch();
}

void LLPanelProfilePicks::createPick(const LLPickData &data)
{
    if (getIsLoaded())
    {
        if (canAddNewPick())
        {
            mNoItemsVisible = false;
            LLPanelProfilePick* pick_panel = LLPanelProfilePick::create(mOwner);
            pick_panel->setAvatarId(getAvatarId());
            pick_panel->processProperties(&data);
            mTabContainer.addTabPanel(pick_panel, true);    // label(pick_panel->getPickName())
            updateButtons();
        }
        else
        {
            // This means that something doesn't properly check limits
            // before creating a pick
            LL_WARNS() << "failed to add pick" << LL_ENDL;
        }
    }
    else
    {
        mSheduledPickCreation.push_back(data);
    }
    touch();
}

void LLPanelProfilePicks::selectPick(const LLUUID& pick_id)
{
    if (getIsLoaded())
    {
        for (S32 tab_idx = 0; tab_idx < mTabContainer.getTabCount(); ++tab_idx)
        {
            LLPanelProfilePick* pick_panel = mTabContainer.getPanelByIndex(tab_idx);
            if (pick_panel)
            {
                if (pick_panel->getPickId() == pick_id)
                {
                    mTabContainer.selectTabPanel(pick_panel);
                    break;
                }
            }
        }
    }
    else
    {
        mPickToSelectOnLoad = pick_id;
    }
    touch();
}

void LLPanelProfilePicks::onClickNewBtn()
{
    mNoItemsVisible = false;
    LLPanelProfilePick* pick_panel = LLPanelProfilePick::create(mOwner);
    pick_panel->setAvatarId(getAvatarId());
    mTabContainer.addTabPanel(pick_panel, true);
    updateButtons();

    pick_panel->addLocationChangedCallbacks();
    touch();
}

// CF-DEVIATION: the pick to delete comes from the renderer (the pick its window shows), not
// mTabContainer->getCurrentPanel(): the renderer owns which pick is shown
void LLPanelProfilePicks::onClickDelete(LLPanelProfilePick* pick_panel)
{
    if (pick_panel)
    {
        LLUUID pick_id = pick_panel->getPickId();
        LLSD args;
        args["PICK"] = pick_panel->getPickName();
        LLSD payload;
        payload["pick_id"] = pick_id;
        payload["tab_idx"] = mTabContainer.indexOf(pick_panel);
        // libcrystalfrost: bound to the avatar (was this): the profile may close before the answer
        LLNotificationsUtil::add("ProfileDeletePick", args, payload,
            boost::bind(&LLPanelProfilePicks::callbackDeletePick, _1, _2, getAvatarId()));
    }
}

// static
void LLPanelProfilePicks::callbackDeletePick(const LLSD& notification, const LLSD& response, LLUUID avatar_id)
{
    LLFloaterProfile* floater = findProfile(avatar_id);
    if (!floater || !floater->mPanelProfile)
    {
        return;
    }
    S32 option = LLNotificationsUtil::getSelectedOption(notification, response);

    if (0 == option)
    {
        floater->mPanelProfile->mPanelPicks->deletePick(notification);
    }
}

void LLPanelProfilePicks::deletePick(const LLSD& notification)
{
    LLUUID pick_id = notification["payload"]["pick_id"].asUUID();
    S32 tab_idx = notification["payload"]["tab_idx"].asInteger();

    LLPanelProfilePick* pick_panel = mTabContainer.getPanelByIndex(tab_idx);
    if (pick_panel && pick_panel->getPickId() == pick_id)
    {
        mOwner->bury(mTabContainer.removeTabPanel(pick_panel));
    }

    if (pick_id.notNull())
    {
        LLAvatarPropertiesProcessor::getInstance()->sendPickDelete(pick_id);
    }

    updateButtons();
    touch();
}

void LLPanelProfilePicks::processProperties(void* data, EAvatarProcessorType type)
{
    if (APT_PROPERTIES == type)
    {
        LLAvatarData* avatar_picks = static_cast<LLAvatarData*>(data);
        if (avatar_picks && getAvatarId() == avatar_picks->avatar_id)
        {
            if (getSelfProfile())
            {
                LLAgentPicksInfo::getInstance()->onServerRespond(avatar_picks);
            }
            processProperties(avatar_picks);
        }
    }
    // <FS> OpenSim
    else if (APT_PICKS == type)
    {
        LLAvatarPicks* avatar_picks = static_cast<LLAvatarPicks*>(data);
        if (avatar_picks && getAvatarId() == avatar_picks->target_id)
        {
            LLAvatarData avatardata;
            avatardata.picks_list = avatar_picks->picks_list;
            processProperties(&avatardata);
        }
    }
    // </FS>
}

void LLPanelProfilePicks::processProperties(const LLAvatarData* avatar_picks)
{
    LL_DEBUGS("PickInfo") << "Processing picks for avatar " << getAvatarId() << LL_ENDL;
    LLUUID selected_id = mPickToSelectOnLoad;
    bool has_selection = false;
    if (mPickToSelectOnLoad.isNull())
    {
        if (mTabContainer.getTabCount() > 0)
        {
            LLPanelProfilePick* active_pick_panel = mTabContainer.getCurrentPanel();
            if (active_pick_panel)
            {
                selected_id = active_pick_panel->getPickId();
            }
        }
    }

    // Avoid pointlesly requesting parcel data,
    // store previous values
    std::map<LLUUID, std::string> parcelid_location_map;
    std::map<LLUUID, LLUUID> pickid_parcelid_map;

    for (S32 tab_idx = 0; tab_idx < mTabContainer.getTabCount(); ++tab_idx)
    {
        LLPanelProfilePick* pick_panel = mTabContainer.getPanelByIndex(tab_idx);
        if (pick_panel && pick_panel->getPickId().notNull())
        {
            std::string location = pick_panel->getPickLocation();
            if (!location.empty())
            {
                parcelid_location_map[pick_panel->getParcelID()] = pick_panel->getPickLocation();
                pickid_parcelid_map[pick_panel->getPickId()] = pick_panel->getParcelID();
            }
        }
    }

    // libcrystalfrost: Firestorm's deleteAllTabs() unlinks the panels (never deletes them; they stay observers); here
    // they are deleted at the next flush
    for (LLPanelProfilePick* old_pick : mTabContainer.deleteAllTabs())
    {
        mOwner->bury(old_pick);
    }

    LLAvatarData::picks_list_t::const_iterator it = avatar_picks->picks_list.begin();
    for (; avatar_picks->picks_list.end() != it; ++it)
    {
        LLUUID pick_id = it->first;
        std::string pick_name = it->second;

        LLPanelProfilePick* pick_panel = LLPanelProfilePick::create(mOwner);

        pick_panel->setPickId(pick_id);
        pick_panel->setPickName(pick_name);
        pick_panel->setAvatarId(getAvatarId());

        std::map<LLUUID, LLUUID>::const_iterator found_pick = pickid_parcelid_map.find(pick_id);
        if (found_pick != pickid_parcelid_map.end())
        {
            std::map<LLUUID, std::string>::const_iterator found = parcelid_location_map.find(found_pick->second);
            if (found != parcelid_location_map.end() && !found->second.empty())
            {
                pick_panel->setPickLocation(found_pick->second, found->second);
            }
        }
        mTabContainer.addTabPanel(pick_panel, selected_id == pick_id);

        if (selected_id == pick_id)
        {
            has_selection = true;
        }
    }

    while (!mSheduledPickCreation.empty() && canAddNewPick())
    {
        const LLPickData data =
            mSheduledPickCreation.back();

        LLPanelProfilePick* pick_panel = LLPanelProfilePick::create(mOwner);
        pick_panel->setAvatarId(getAvatarId());
        std::map<LLUUID, std::string>::const_iterator found = parcelid_location_map.find(data.parcel_id);
        if (found != parcelid_location_map.end() && !found->second.empty())
        {
            pick_panel->setPickLocation(data.parcel_id, found->second);
        }
        pick_panel->processProperties(&data);
        mTabContainer.addTabPanel(pick_panel, !has_selection);

        mSheduledPickCreation.pop_back();
        has_selection = true;
    }

    // reset 'do on load' values
    mPickToSelectOnLoad = LLUUID::null;
    mSheduledPickCreation.clear();

    if (getSelfProfile())
    {
        mNoItemsLabel = LLTrans::getString("NoPicksText");
    }
    else
    {
        mNoItemsLabel = LLTrans::getString("NoAvatarPicksText");
    }

    bool has_data = mTabContainer.getTabCount() > 0;
    mNoItemsVisible = !has_data;
    if (has_data && !has_selection)
    {
        mTabContainer.selectFirstTab();
    }

    setLoaded();
    updateButtons();
}

void LLPanelProfilePicks::resetData()
{
    resetLoading();
    for (LLPanelProfilePick* old_pick : mTabContainer.deleteAllTabs())
    {
        mOwner->bury(old_pick);
    }
    touch();
}

void LLPanelProfilePicks::updateButtons()
{
    if (getSelfProfile())
    {
        // <FS:Ansariel> RLVa support
        mNewEnabled = canAddNewPick() && !gRlvHandler.hasBehaviour(RLV_BHVR_SHOWLOC);
        // </FS:Ansariel>
        mDeleteEnabled = canDeletePick();
    }
    touch();
}

void LLPanelProfilePicks::apply()
{
    if (getIsLoaded())
    {
        for (S32 tab_idx = 0; tab_idx < mTabContainer.getTabCount(); ++tab_idx)
        {
            LLPanelProfilePick* pick_panel = mTabContainer.getPanelByIndex(tab_idx);
            if (pick_panel)
            {
                pick_panel->apply();
            }
        }
    }
}

void LLPanelProfilePicks::updateData()
{
    // Send picks request only once
    LLUUID avatar_id = getAvatarId();
    if (!getStarted() && avatar_id.notNull())
    {
        setIsLoading();

        // <FS> OpenSim
        if (!gAgent.getRegionCapability("AgentProfile").empty())
            LLAvatarPropertiesProcessor::getInstance()->sendAvatarPropertiesRequest(avatar_id);
        else
        LLAvatarPropertiesProcessor::getInstance()->sendAvatarPicksRequest(avatar_id);
        // </FS>
    }
    if (!getIsLoaded())
    {
        mNoItemsLabel = LLTrans::getString("PicksClassifiedsLoadingText");
        mNoItemsVisible = true;
    }
    touch();
}

bool LLPanelProfilePicks::hasUnsavedChanges()
{
    for (S32 tab_idx = 0; tab_idx < mTabContainer.getTabCount(); ++tab_idx)
    {
        LLPanelProfilePick* pick_panel = mTabContainer.getPanelByIndex(tab_idx);
        if (pick_panel && (pick_panel->isDirty() || pick_panel->isDirty()))
        {
            return true;
        }
    }
    return false;
}

void LLPanelProfilePicks::commitUnsavedChanges()
{
    for (S32 tab_idx = 0; tab_idx < mTabContainer.getTabCount(); ++tab_idx)
    {
        LLPanelProfilePick* pick_panel = mTabContainer.getPanelByIndex(tab_idx);
        if (pick_panel)
        {
            pick_panel->apply();
        }
    }
}

// <FS:Ansariel> FIRE-15556: Picks can circumvent RLVa @showloc restriction
void LLPanelProfilePicks::updateRlvRestrictions(ERlvBehaviour behavior)
{
    if (behavior == RLV_BHVR_SHOWLOC)
    {
        updateButtons();
    }
}

bool LLPanelProfilePicks::canAddNewPick()
{
    return (!LLAgentPicksInfo::getInstance()->isPickLimitReached() &&
        // <FS:Ansariel> FIRE-15556: Picks can circumvent RLVa @showloc restriction
        mTabContainer.getTabCount() < LLAgentBenefitsMgr::current().getPicksLimit() &&
        !gRlvHandler.hasBehaviour(RLV_BHVR_SHOWLOC));
        // </FS:Ansariel>
}

bool LLPanelProfilePicks::canDeletePick()
{
    return (mTabContainer.getTabCount() > 0);
}

LLPanelProfilePick* LLPanelProfilePicks::findPick(S32 key) const
{
    for (LLPanelProfilePick* pick : mTabContainer.tabs())
    {
        if (pick->getKey() == key)
        {
            return pick;
        }
    }
    return nullptr;
}

LLSD LLPanelProfilePicks::getState() const
{
    LLSD s;
    s["loaded"] = const_cast<LLPanelProfilePicks*>(this)->getIsLoaded();
    s["self"] = getSelfProfile();
    s["buttons_header"] = mButtonsHeaderVisible;
    LLSD no_items;
    no_items["text"] = mNoItemsLabel;
    no_items["visible"] = mNoItemsVisible;
    s["no_items"] = no_items;
    s["new"] = widget(mNewVisible, mNewEnabled);
    s["delete"] = widget(mDeleteVisible, mDeleteEnabled);
    LLSD list = LLSD::emptyArray();
    for (LLPanelProfilePick* pick : mTabContainer.tabs())
    {
        list.append(pick->getState());
    }
    s["list"] = list;
    return s;
}

//-----------------------------------------------------------------------------
// LLPanelProfilePick
//-----------------------------------------------------------------------------

LLPanelProfilePick::LLPanelProfilePick(LLFloaterProfile* owner)
 : LLPanelProfilePropertiesProcessorTab(owner)
 , LLRemoteParcelInfoObserver()
 , mKey(sNextKey++)
 , mPickId(LLUUID::null)
 , mParcelId(LLUUID::null)
 , mRequestedId(LLUUID::null)
 , mLocationChanged(false)
 , mNewPick(false)
 , mIsEditing(false)
 , mRegionCallbackConnection()
 , mParcelCallbackConnection()
 , mRlvBehaviorCallbackConnection() //<FS:Trish/> RLVa showloc
// <AS:Chanayane> Preview button
 , mPreview(false)
// </AS:Chanayane>
{
}

//static
LLPanelProfilePick* LLPanelProfilePick::create(LLFloaterProfile* owner)
{
    LLPanelProfilePick* panel = new LLPanelProfilePick(owner);
    // libcrystalfrost: buildFromFile("panel_profile_pick.xml") -> postBuild():
    //<FS:Trish> RLVa showloc
    panel->mRlvBehaviorCallbackConnection = gRlvHandler.setBehaviourCallback(boost::bind(&LLPanelProfilePick::updateRlvRestrictions, panel, _1));
    panel->mPickNameEnabled = false;    // mPickName->setEnabled(false);
    // mPickLocation->setEnabled(false); (read only)
    return panel;
}

LLPanelProfilePick::~LLPanelProfilePick()
{
    if (mParcelId.notNull())
    {
        LLRemoteParcelInfoProcessor::getInstance()->removeObserver(mParcelId, this);
    }
    // libcrystalfrost: also the parcel requested before the id changed (LLHandle-based: harmless either way)
    if (mRequestedId.notNull() && mRequestedId != mParcelId)
    {
        LLRemoteParcelInfoProcessor::getInstance()->removeObserver(mRequestedId, this);
    }

    if (mRegionCallbackConnection.connected())
    {
        mRegionCallbackConnection.disconnect();
    }
    if (mParcelCallbackConnection.connected())
    {
        mParcelCallbackConnection.disconnect();
    }
    //<FS:Trish> RLVa showloc
    if (mRlvBehaviorCallbackConnection.connected())
    {
        mRlvBehaviorCallbackConnection.disconnect();
    }
    //</FS:Trish>
}

void LLPanelProfilePick::setAvatarId(const LLUUID& avatar_id)
{
    if (avatar_id.isNull())
    {
        return;
    }
    LLPanelProfilePropertiesProcessorTab::setAvatarId(avatar_id);

    // creating new Pick
    if (getPickId().isNull() && getSelfProfile())
    {
        mNewPick = true;

        setPosGlobal(gAgent.getPositionGlobal());

        LLUUID parcel_id = LLUUID::null, snapshot_id = LLUUID::null;
        std::string pick_name, pick_desc, region_name;

        LLParcel* parcel = LLViewerParcelMgr::getInstance()->getAgentParcel();
        if (parcel)
        {
            parcel_id = parcel->getID();
            pick_name = parcel->getName();
            pick_desc = parcel->getDesc();
            snapshot_id = parcel->getSnapshotID();
            // CF-CUT(UI): mPickDescription->setParseHTML(false);
        }

        LLViewerRegion* region = gAgent.getRegion();
        if (region)
        {
            region_name = region->getName();
        }

        setParcelID(parcel_id);
        setPickName(pick_name.empty() ? region_name : pick_name);
        setPickDesc(pick_desc);
        setSnapshotId(snapshot_id);
        setPickLocation(createLocationText(getLocationNotice(), pick_name, region_name, getPosGlobal()));

        enableSaveButton(true);
    }
    else
    {
        LLAvatarPropertiesProcessor::getInstance()->sendPickInfoRequest(getAvatarId(), getPickId());

        enableSaveButton(false);
    }

    resetDirty();

// <AS:Chanayane> Preview button
    mPreviewVisible = getSelfProfile();
    mPreviewEnabled = getSelfProfile();
// </AS:Chanayane>

    if (getSelfProfile())
    {
        mPickNameEnabled = true;
        mPickDescriptionEnabled = true;
        //<FS:Trish> RLVa showloc
        updateButtons();
        //</FS:Trish>
    }
    else
    {
        mSnapshotEnabled = false;
        mSetCurrentLocationVisible = false;
    }
    touch();
}

void LLPanelProfilePick::processProperties(void* data, EAvatarProcessorType type)
{
    if (APT_PICK_INFO != type)
    {
        return;
    }

    LLPickData* pick_info = static_cast<LLPickData*>(data);
    if (!pick_info
        || pick_info->creator_id != getAvatarId()
        || pick_info->pick_id != getPickId())
    {
        return;
    }

    processProperties(pick_info);
}

void LLPanelProfilePick::processProperties(const LLPickData* pick_info)
{
    LL_DEBUGS("PickInfo") << "Processing properties for pick " << mPickId << LL_ENDL;
    mIsEditing = false;
    // CF-CUT(UI): mPickDescription->setParseHTML(!getSelfProfile());
    if (mParcelId != pick_info->parcel_id)
    {
        mParcelId = pick_info->parcel_id;
        mPickLocationStr.clear();
    }
    setSnapshotId(pick_info->snapshot_id);
    if (!getSelfProfile())
    {
        mSnapshotEnabled = false;
    }
    setPickName(pick_info->name);
    setPickDesc(pick_info->desc);
    setPosGlobal(pick_info->pos_global);

    if (mPickLocationStr.empty() || mLastRequestTimer.getElapsedTimeF32() > LOCATION_CACHE_TIMOUT)
    {
        // Send remote parcel info request to get parcel name and sim (region) name.
        sendParcelInfoRequest();
    }

    // *NOTE dzaporozhan
    // We want to keep listening to APT_PICK_INFO because user may
    // edit the Pick and we have to update Pick info panel.
    // revomeObserver is called from onClickBack

    setLoaded();
}

void LLPanelProfilePick::apply()
{
    if ((mNewPick || getIsLoaded()) && isDirty())
    {
        // <FS:Trish> Fix applying changes when exiting profile causing the preview text to apply if preview mode is active
        if (mPreview)
        {
            onClickPreview();
        }
        // </FS:Trish>
        sendUpdate();
    }
}

void LLPanelProfilePick::setSnapshotId(const LLUUID& id)
{
    mSnapshotId = id;   // mSnapshotCtrl->setImageAssetID(id); mSnapshotCtrl->setValid(true);
    touch();
}

void LLPanelProfilePick::setPickName(const std::string& name)
{
    mPickName.setValue(name);
    mPickNameStr = name;
    mLabel = name;      // the tab's label (addTabPanel label(pick_name))
    touch();
}

const std::string LLPanelProfilePick::getPickName()
{
    return mPickName.mText;
}

void LLPanelProfilePick::setPickDesc(const std::string& desc)
{
    mPickDescription.setValue(desc);
    touch();
}

void LLPanelProfilePick::setPickLocation(const LLUUID &parcel_id, const std::string& location)
{
    setParcelID(parcel_id); // resets mPickLocationStr
    setPickLocation(location);
}

void LLPanelProfilePick::setPickLocation(const std::string& location)
{
    mPickLocation = location;   // mPickLocation->setValue(location); setCursor(0)
    mPickLocationStr = location;
    mLastRequestTimer.reset();
    touch();
}

void LLPanelProfilePick::onClickMap()
{
    // libcrystalfrost: LLFloaterWorldMap::getInstance()->trackLocation(getPosGlobal());
    // LLFloaterReg::showInstance("world_map", "center"); -> the renderer's world map (channel "map")
    cf::chat::requestWindow("map", LLSD().with("kind", "show_location").with("pos", posSD(getPosGlobal())));
}

void LLPanelProfilePick::onClickTeleport()
{
    if (!getPosGlobal().isExactlyZero())
    {
        gAgent.teleportViaLocation(getPosGlobal());
        // libcrystalfrost: LLFloaterWorldMap::getInstance()->trackLocation(getPosGlobal()) -> the map's tracking
        cf::chat::requestWindow("map", LLSD().with("kind", "track_location").with("pos", posSD(getPosGlobal())));
    }
}

void LLPanelProfilePick::enableSaveButton(bool enable)
{
    //<FS:Trish> Fix Save Buttons being enabled in various cases while preview mode is on
    if (mPreview)
    {
        enable = false;
    }
    //</FS:Trish>

    mSaveLayoutVisible = enable;                    // childSetVisible("save_changes_lp", enable);

    mSaveButtonVisible = enable && !mNewPick;       // "save_btn_lp"
    mCreateButtonVisible = enable && mNewPick;      // "create_btn_lp"
    mCancelButtonVisible = enable && !mNewPick;     // "cancel_btn_lp"
    touch();
}

void LLPanelProfilePick::onSnapshotChanged()
{
    enableSaveButton(true);
}

void LLPanelProfilePick::onPickNameChanged(const std::string& text)
{
    // onPickChanged(mPickName)
    mPickName.mText = text;
    mPickName.mDirty = true;
    updateTabLabel(mPickName.mText);
    enableSaveButton(isDirty());
}

void LLPanelProfilePick::onPickDescChanged(const std::string& text)
{
    // onPickChanged(mPickDescription); onDescriptionFocusReceived: the first edit of the own pick turns link parsing off
    if (!mIsEditing && getSelfProfile())
    {
        mIsEditing = true;
    }
    mPickDescription.mText = text;
    mPickDescription.mDirty = true;
    enableSaveButton(isDirty());
}

void LLPanelProfilePick::resetDirty()
{
    // LLPanel::resetDirty();
    mPickName.resetDirty();
    mPickDescription.resetDirty();
    mSnapshotDirty = false;
    mLocationChanged = false;
}

bool LLPanelProfilePick::isDirty() const
{
    if (mNewPick
        || mLocationChanged
        || mSnapshotDirty
        || mPickName.mDirty
        || mPickDescription.mDirty)
    {
        return true;
    }
    return false;
}

void LLPanelProfilePick::onClickSetLocation()
{
    //<FS:Trish> RLVa showloc
    if (gRlvHandler.hasBehaviour(RLV_BHVR_SHOWLOC))
    {
        return;
    }
    //</FS:Trish>

    // Save location for later use.
    setPosGlobal(gAgent.getPositionGlobal());

    std::string parcel_name, region_name;

    LLParcel* parcel = LLViewerParcelMgr::getInstance()->getAgentParcel();
    if (parcel)
    {
        mParcelId = parcel->getID();
        parcel_name = parcel->getName();
    }

    LLViewerRegion* region = gAgent.getRegion();
    if (region)
    {
        region_name = region->getName();
    }

    setPickLocation(createLocationText(getLocationNotice(), parcel_name, region_name, getPosGlobal()));

    mLocationChanged = true;
    enableSaveButton(true);
}

// <AS:Chanayane> Preview button
void LLPanelProfilePick::onClickPreview()
{
    mPreview = !mPreview;

    if (mPreview) { // Then we switch to preview mode
        mOriginalPickText = mPickDescription.mText;
        mPickDescriptionEnabled = !mPreview;
        enableSaveButton(false);
    } else { // we switch to edit mode, restoring the dirty state if necessary
        mPickDescriptionEnabled = !mPreview;
        enableSaveButton(isDirty()); // re-check if whole pick is dirty
    }
    touch();
}
// </AS:Chanayane>

void LLPanelProfilePick::onClickSave()
{
    if (mRegionCallbackConnection.connected())
    {
        mRegionCallbackConnection.disconnect();
    }
    if (mParcelCallbackConnection.connected())
    {
        mParcelCallbackConnection.disconnect();
    }
    if (mLocationChanged)
    {
        onClickSetLocation();
    }
    sendUpdate();

    mLocationChanged = false;
    touch();
}

void LLPanelProfilePick::onClickCancel()
{
    updateTabLabel(mPickNameStr);
    LLAvatarPropertiesProcessor::getInstance()->sendPickInfoRequest(getAvatarId(), getPickId());
    mLocationChanged = false;
    enableSaveButton(false);
}

std::string LLPanelProfilePick::getLocationNotice()
{
    static const std::string notice = panelString("panel_profile_pick.xml", "location_notice");
    return notice;
}

void LLPanelProfilePick::sendParcelInfoRequest()
{
    if (mParcelId != mRequestedId || mLastRequestTimer.getElapsedTimeF32() > REQUEST_TIMEOUT)
    {
        if (mRequestedId.notNull())
        {
            LLRemoteParcelInfoProcessor::getInstance()->removeObserver(mRequestedId, this);
        }
        LL_DEBUGS("PickInfo") << "Sending parcel request " << mParcelId << " for pick " << mPickId << LL_ENDL;
        LLRemoteParcelInfoProcessor::getInstance()->addObserver(mParcelId, this);
        LLRemoteParcelInfoProcessor::getInstance()->sendParcelInfoRequest(mParcelId);

        mRequestedId = mParcelId;
        mLastRequestTimer.reset();
        mPickLocationStr.clear();
    }
}

void LLPanelProfilePick::processParcelInfo(const LLParcelData& parcel_data)
{
    // Region might have moved since the pick was saved; refresh the stored global position
    // using the parcel info so map/teleport use the current location.
    // <FS:TJ> Fix pick locations only in SL as OS VarRegions and HyperGridding complicate checking if a region has moved
    if (LLGridManager::getInstance()->isInSecondLife())
    {
    // </FS:TJ>
        LLVector3d parcel_pos(parcel_data.global_x, parcel_data.global_y, parcel_data.global_z);
        U64 old_region_handle = to_region_handle(getPosGlobal());
        U64 new_region_handle = to_region_handle(parcel_pos);
        if (old_region_handle != new_region_handle)
        {
            F32 old_origin_x, old_origin_y;
            from_region_handle(old_region_handle, &old_origin_x, &old_origin_y);
            LLVector3d local_offset = getPosGlobal() - LLVector3d(old_origin_x, old_origin_y, 0.0);

            F32 new_origin_x, new_origin_y;
            from_region_handle(new_region_handle, &new_origin_x, &new_origin_y);
            setPosGlobal(LLVector3d(new_origin_x, new_origin_y, 0.0) + local_offset);
        }
    } // <FS:TJ/>

    setPickLocation(createLocationText(LLStringUtil::null, parcel_data.name, parcel_data.sim_name, getPosGlobal()));

    // We have received parcel info for the requested ID so clear it now.
    mRequestedId.setNull();

    if (mParcelId.notNull())
    {
        LLRemoteParcelInfoProcessor::getInstance()->removeObserver(mParcelId, this);
    }
}

void LLPanelProfilePick::addLocationChangedCallbacks()
{
    mRegionCallbackConnection = gAgent.addRegionChangedCallback([this]() { onClickSetLocation(); });
    mParcelCallbackConnection = gAgent.addParcelChangedCallback([this]() { onClickSetLocation(); });
}

//<FS:Trish> RLVa showloc
void LLPanelProfilePick::updateButtons()
{
    mSetCurrentLocationVisible = getSelfProfile();
    mSetCurrentLocationEnabled = getSelfProfile() && !gRlvHandler.hasBehaviour(RLV_BHVR_SHOWLOC);
    touch();
}

void LLPanelProfilePick::updateRlvRestrictions(ERlvBehaviour behavior)
{
    if (behavior == RLV_BHVR_SHOWLOC)
    {
        updateButtons();
    }
}
//</FS:Trish> RLVa showloc

void LLPanelProfilePick::setParcelID(const LLUUID& parcel_id)
{
    if (mParcelId != parcel_id)
    {
        mParcelId = parcel_id;
        mPickLocationStr.clear();
    }
    if (mRequestedId.notNull() && mRequestedId != parcel_id)
    {
        LLRemoteParcelInfoProcessor::getInstance()->removeObserver(mRequestedId, this);
        mRequestedId.setNull();
    }
}

void LLPanelProfilePick::sendUpdate()
{
    LLPickData pick_data;

    // If we don't have a pick id yet, we'll need to generate one,
    // otherwise we'll keep overwriting pick_id 00000 in the database.
    if (getPickId().isNull())
    {
        getPickId().generate();
    }

    pick_data.agent_id = gAgentID;
    pick_data.session_id = gAgent.getSessionID();
    pick_data.pick_id = getPickId();
    pick_data.creator_id = gAgentID;;

    //legacy var  need to be deleted
    pick_data.top_pick = false;
    pick_data.parcel_id = mParcelId;
    pick_data.name = getPickName();
    pick_data.desc = mPickDescription.mText;
    pick_data.snapshot_id = mSnapshotId;
    pick_data.pos_global = getPosGlobal();
    pick_data.sort_order = 0;
    pick_data.enabled = true;

    LLAvatarPropertiesProcessor::getInstance()->sendPickInfoUpdate(&pick_data);

    if(mNewPick)
    {
        // Assume a successful create pick operation, make new number of picks
        // available immediately. Actual number of picks will be requested in
        // LLAvatarPropertiesProcessor::sendPickInfoUpdate and updated upon server respond.
        LLAgentPicksInfo::getInstance()->incrementNumberOfPicks();
    }
}

// static
std::string LLPanelProfilePick::createLocationText(const std::string& owner_name, const std::string& original_name, const std::string& sim_name, const LLVector3d& pos_global)
{
    std::string location_text(owner_name);
    if (!original_name.empty())
    {
        if (!location_text.empty())
        {
            location_text.append(", ");
        }
        location_text.append(original_name);

    }

    if (!sim_name.empty())
    {
        if (!location_text.empty())
        {
            location_text.append(", ");
        }
        location_text.append(sim_name);
    }

    if (!location_text.empty())
    {
        location_text.append(" ");
    }

    if (!pos_global.isNull())
    {
        S32 region_x = ll_round((F32)pos_global.mdV[VX]) % REGION_WIDTH_UNITS;
        S32 region_y = ll_round((F32)pos_global.mdV[VY]) % REGION_WIDTH_UNITS;
        S32 region_z = ll_round((F32)pos_global.mdV[VZ]);
        location_text.append(llformat(" (%d, %d, %d)", region_x, region_y, region_z));
    }
    return location_text;
}

void LLPanelProfilePick::updateTabLabel(const std::string& title)
{
    mLabel = title;     // setLabel(title); parent->setCurrentTabName(title);
    touch();
}

LLSD LLPanelProfilePick::getState() const
{
    LLSD s;
    s["key"] = mKey;
    s["pick_id"] = mPickId;
    s["label"] = mLabel;
    LLSD name = mPickName.sd();
    name["enabled"] = mPickNameEnabled;
    s["name"] = name;
    LLSD desc = mPickDescription.sd();
    desc["enabled"] = mPickDescriptionEnabled && !mPreview;
    s["desc"] = desc;
    s["snapshot_id"] = mSnapshotId;
    s["snapshot_enabled"] = mSnapshotEnabled;
    s["location"] = mPickLocation;
    s["pos"] = posSD(mPosGlobal);
    s["loaded"] = const_cast<LLPanelProfilePick*>(this)->getIsLoaded();
    s["new"] = mNewPick;
    s["dirty"] = isDirty();
    s["preview"] = mPreview;
    s["preview_visible"] = mPreviewVisible;
    s["save"] = widget(mSaveLayoutVisible && mSaveButtonVisible, true);
    s["create"] = widget(mSaveLayoutVisible && mCreateButtonVisible, true);
    s["cancel"] = widget(mSaveLayoutVisible && mCancelButtonVisible, true);
    s["set_location"] = widget(mSetCurrentLocationVisible, mSetCurrentLocationEnabled);
    return s;
}

//-----------------------------------------------------------------------------
// LLPanelProfileClassifieds
//-----------------------------------------------------------------------------

LLPanelProfileClassifieds::LLPanelProfileClassifieds(LLFloaterProfile* owner)
 : LLPanelProfilePropertiesProcessorTab(owner)
 , mClassifiedToSelectOnLoad(LLUUID::null)
 , mClassifiedEditOnLoad(false)
 , mSheduledClassifiedCreation(false)
 , mRlvBehaviorCallbackConnection() // <FS:Ansariel> RLVa support
{
    // postBuild():
    // <FS:Ansariel> RLVa support
    mRlvBehaviorCallbackConnection = gRlvHandler.setBehaviourCallback(boost::bind(&LLPanelProfileClassifieds::updateRlvRestrictions, this, _1));
    // </FS:Ansariel>
}

LLPanelProfileClassifieds::~LLPanelProfileClassifieds()
{
    // <FS:Ansariel> RLVa support
    if (mRlvBehaviorCallbackConnection.connected())
    {
        mRlvBehaviorCallbackConnection.disconnect();
    }
    // </FS:Ansariel>
    for (LLPanelProfileClassified* classified : mTabContainer.deleteAllTabs())
    {
        delete classified;  // libcrystalfrost: the tabs' panels go with the panel
    }
}

void LLPanelProfileClassifieds::onOpen(const LLSD& key)
{
    LL_INFOS("profiles") << "Inside onOpen classifieds panel" << LL_ENDL;

    LLPanelProfilePropertiesProcessorTab::onOpen(key);

    resetData();

    bool own_profile = getSelfProfile();
    if (own_profile)
    {
        mNewVisible = true;
        mNewEnabled = false;

        mDeleteVisible = true;
        mDeleteEnabled = false;
    }

    mButtonsHeaderVisible = own_profile;
    touch();
}

void LLPanelProfileClassifieds::selectClassified(const LLUUID& classified_id, bool edit)
{
    if (getIsLoaded())
    {
        for (S32 tab_idx = 0; tab_idx < mTabContainer.getTabCount(); ++tab_idx)
        {
            LLPanelProfileClassified* classified_panel = mTabContainer.getPanelByIndex(tab_idx);
            if (classified_panel)
            {
                if (classified_panel->getClassifiedId() == classified_id)
                {
                    mTabContainer.selectTabPanel(classified_panel);
                    if (edit)
                    {
                        classified_panel->setEditMode(true);
                    }
                    break;
                }
            }
        }
    }
    else
    {
        mClassifiedToSelectOnLoad = classified_id;
        mClassifiedEditOnLoad = edit;
    }
    touch();
}

void LLPanelProfileClassifieds::createClassified()
{
    if (getIsLoaded())
    {
        mNoItemsVisible = false;
        LLPanelProfileClassified* classified_panel = LLPanelProfileClassified::create(mOwner);
        classified_panel->onOpen(LLSD());
        mTabContainer.addTabPanel(classified_panel, true);
        updateButtons();
    }
    else
    {
        mSheduledClassifiedCreation = true;
    }
    touch();
}

void LLPanelProfileClassifieds::onClickNewBtn()
{
    mNoItemsVisible = false;
    LLPanelProfileClassified* classified_panel = LLPanelProfileClassified::create(mOwner);
    classified_panel->onOpen(LLSD());
    mTabContainer.addTabPanel(classified_panel, true);
    updateButtons();
}

// CF-DEVIATION: the classified to delete comes from the renderer (the one its window shows), not
// mTabContainer->getCurrentPanel(): the renderer owns which classified is shown
void LLPanelProfileClassifieds::onClickDelete(LLPanelProfileClassified* classified_panel)
{
    if (classified_panel)
    {
        LLUUID classified_id = classified_panel->getClassifiedId();
        LLSD args;
        args["CLASSIFIED"] = classified_panel->getClassifiedName();
        LLSD payload;
        payload["classified_id"] = classified_id;
        payload["tab_idx"] = mTabContainer.indexOf(classified_panel);
        // libcrystalfrost: bound to the avatar (was this)
        LLNotificationsUtil::add("ProfileDeleteClassified", args, payload,
            boost::bind(&LLPanelProfileClassifieds::callbackDeleteClassified, _1, _2, getAvatarId()));
    }
}

// static
void LLPanelProfileClassifieds::callbackDeleteClassified(const LLSD& notification, const LLSD& response, LLUUID avatar_id)
{
    LLFloaterProfile* floater = findProfile(avatar_id);
    if (!floater || !floater->mPanelProfile)
    {
        return;
    }
    S32 option = LLNotificationsUtil::getSelectedOption(notification, response);

    if (0 == option)
    {
        floater->mPanelProfile->mPanelClassifieds->deleteClassified(notification);
    }
}

void LLPanelProfileClassifieds::deleteClassified(const LLSD& notification)
{
    LLUUID classified_id = notification["payload"]["classified_id"].asUUID();
    S32 tab_idx = notification["payload"]["tab_idx"].asInteger();

    LLPanelProfileClassified* classified_panel = mTabContainer.getPanelByIndex(tab_idx);
    if (classified_panel && classified_panel->getClassifiedId() == classified_id)
    {
        mOwner->bury(mTabContainer.removeTabPanel(classified_panel));
    }

    if (classified_id.notNull())
    {
        LLAvatarPropertiesProcessor::getInstance()->sendClassifiedDelete(classified_id);
    }

    updateButtons();

    bool no_data = !mTabContainer.getTabCount();
    mNoItemsVisible = no_data;
    touch();
}

void LLPanelProfileClassifieds::processProperties(void* data, EAvatarProcessorType type)
{
    if ((APT_CLASSIFIEDS == type) || (APT_CLASSIFIED_INFO == type))
    {
        LLUUID avatar_id = getAvatarId();

        // libcrystalfrost: Firestorm casts both types' data to LLAvatarClassifieds; for APT_CLASSIFIED_INFO the
        // compared field is the classified id, which never equals the avatar id. Only the classifieds list is read
        // here (the same result without reading one struct as another).
        LLAvatarClassifieds* c_info = (APT_CLASSIFIEDS == type) ? static_cast<LLAvatarClassifieds*>(data) : nullptr;
        if (c_info && getAvatarId() == c_info->target_id)
        {
            // do not clear classified list in case we will receive two or more data packets.
            // list has been cleared in updateData(). (fix for EXT-6436)
            LLUUID selected_id = mClassifiedToSelectOnLoad;
            bool has_selection = false;

            LLAvatarClassifieds::classifieds_list_t::const_iterator it = c_info->classifieds_list.begin();
            for (; c_info->classifieds_list.end() != it; ++it)
            {
                LLAvatarClassifieds::classified_data c_data = *it;

                LLPanelProfileClassified* classified_panel = LLPanelProfileClassified::create(mOwner);

                LLSD params;
                params["classified_creator_id"] = avatar_id;
                params["classified_id"] = c_data.classified_id;
                params["classified_name"] = c_data.name;
                params["from_search"] = (selected_id == c_data.classified_id); //SLURL handling and stats tracking
                params["edit"] = (selected_id == c_data.classified_id) && mClassifiedEditOnLoad;
                classified_panel->onOpen(params);

                mTabContainer.addTabPanel(classified_panel, selected_id == c_data.classified_id);

                if (selected_id == c_data.classified_id)
                {
                    has_selection = true;
                }
            }

            if (mSheduledClassifiedCreation)
            {
                LLPanelProfileClassified* classified_panel = LLPanelProfileClassified::create(mOwner);
                classified_panel->onOpen(LLSD());
                mTabContainer.addTabPanel(classified_panel, !has_selection);
                has_selection = true;
            }

            // reset 'do on load' values
            mClassifiedToSelectOnLoad = LLUUID::null;
            mClassifiedEditOnLoad = false;
            mSheduledClassifiedCreation = false;

            // set even if not visible, user might delete own
            // calassified and this string will need to be shown
            if (getSelfProfile())
            {
                mNoItemsLabel = LLTrans::getString("NoClassifiedsText");
            }
            else
            {
                mNoItemsLabel = LLTrans::getString("NoAvatarClassifiedsText");
            }

            bool has_data = mTabContainer.getTabCount() > 0;
            mNoItemsVisible = !has_data;
            if (has_data && !has_selection)
            {
                mTabContainer.selectFirstTab();
            }

            setLoaded();
            updateButtons();
        }
    }
}

void LLPanelProfileClassifieds::resetData()
{
    resetLoading();
    for (LLPanelProfileClassified* old_classified : mTabContainer.deleteAllTabs())
    {
        mOwner->bury(old_classified);
    }
    touch();
}

void LLPanelProfileClassifieds::updateButtons()
{
    if (getSelfProfile())
    {
        // <FS:Ansariel> RLVa support
        mNewEnabled = canAddNewClassified() && !gRlvHandler.hasBehaviour(RLV_BHVR_SHOWLOC);
        // </FS:Ansariel>
        mDeleteEnabled = canDeleteClassified();
    }
    touch();
}

void LLPanelProfileClassifieds::updateData()
{
    // Send picks request only once
    LLUUID avatar_id = getAvatarId();
    if (!getStarted() && avatar_id.notNull())
    {
        setIsLoading();
        mNoItemsLabel = LLTrans::getString("PicksClassifiedsLoadingText");
        mNoItemsVisible = true;

        LLAvatarPropertiesProcessor::getInstance()->sendAvatarClassifiedsRequest(avatar_id);
        touch();
    }
}

bool LLPanelProfileClassifieds::hasNewClassifieds()
{
    for (S32 tab_idx = 0; tab_idx < mTabContainer.getTabCount(); ++tab_idx)
    {
        LLPanelProfileClassified* classified_panel = mTabContainer.getPanelByIndex(tab_idx);
        if (classified_panel && classified_panel->isNew())
        {
            return true;
        }
    }
    return false;
}

bool LLPanelProfileClassifieds::hasUnsavedChanges()
{
    for (S32 tab_idx = 0; tab_idx < mTabContainer.getTabCount(); ++tab_idx)
    {
        LLPanelProfileClassified* classified_panel = mTabContainer.getPanelByIndex(tab_idx);
        if (classified_panel && classified_panel->isDirty()) // includes 'new'
        {
            return true;
        }
    }
    return false;
}

bool LLPanelProfileClassifieds::canAddNewClassified()
{
    return (mTabContainer.getTabCount() < MAX_AVATAR_CLASSIFIEDS);
}

bool LLPanelProfileClassifieds::canDeleteClassified()
{
    return (mTabContainer.getTabCount() > 0);
}

void LLPanelProfileClassifieds::commitUnsavedChanges()
{
    if (getIsLoaded())
    {
        for (S32 tab_idx = 0; tab_idx < mTabContainer.getTabCount(); ++tab_idx)
        {
            LLPanelProfileClassified* classified_panel = mTabContainer.getPanelByIndex(tab_idx);
            if (classified_panel && classified_panel->isDirty() && !classified_panel->isNew())
            {
                classified_panel->doSave();
            }
        }
    }
}

// <FS:Ansariel> RLVa support
void LLPanelProfileClassifieds::updateRlvRestrictions(ERlvBehaviour behavior)
{
    if (behavior == RLV_BHVR_SHOWLOC)
    {
        updateButtons();
    }
}
// </FS:Ansariel> RLV support

LLPanelProfileClassified* LLPanelProfileClassifieds::findClassified(S32 key) const
{
    for (LLPanelProfileClassified* classified : mTabContainer.tabs())
    {
        if (classified->getKey() == key)
        {
            return classified;
        }
    }
    return nullptr;
}

LLSD LLPanelProfileClassifieds::getState() const
{
    LLSD s;
    s["loaded"] = const_cast<LLPanelProfileClassifieds*>(this)->getIsLoaded();
    s["self"] = getSelfProfile();
    s["buttons_header"] = mButtonsHeaderVisible;
    LLSD no_items;
    no_items["text"] = mNoItemsLabel;
    no_items["visible"] = mNoItemsVisible;
    s["no_items"] = no_items;
    s["new"] = widget(mNewVisible, mNewEnabled);
    s["delete"] = widget(mDeleteVisible, mDeleteEnabled);
    LLSD categories = LLSD::emptyArray();
    for (const auto& category : LLClassifiedInfo::sCategories)
    {
        categories.append(LLTrans::getString(category.second));  // mCategoryCombo->add(LLTrans::getString(...))
    }
    s["categories"] = categories;
    LLSD list = LLSD::emptyArray();
    for (LLPanelProfileClassified* classified : mTabContainer.tabs())
    {
        list.append(classified->getState());
    }
    s["list"] = list;
    return s;
}

//-----------------------------------------------------------------------------
// LLDispatchClassifiedClickThrough
//-----------------------------------------------------------------------------

// "classifiedclickthrough"
// strings[0] = classified_id
// strings[1] = teleport_clicks
// strings[2] = map_clicks
// strings[3] = profile_clicks
class LLDispatchClassifiedClickThrough : public LLDispatchHandler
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

        LLPanelProfileClassified::setClickThrough(
            classified_id, teleport_clicks, map_clicks, profile_clicks, false);

        return true;
    }
};
static LLDispatchClassifiedClickThrough sClassifiedClickThrough;

//-----------------------------------------------------------------------------
// LLPanelProfileClassified
//-----------------------------------------------------------------------------

LLPanelProfileClassified::LLPanelProfileClassified(LLFloaterProfile* owner)
 : LLPanelProfilePropertiesProcessorTab(owner)
 , mKey(sNextKey++)
 , mInfoLoaded(false)
 , mEditMode(false)
 , mTeleportClicksOld(0)
 , mMapClicksOld(0)
 , mProfileClicksOld(0)
 , mTeleportClicksNew(0)
 , mMapClicksNew(0)
 , mProfileClicksNew(0)
 , mPriceForListing(0)
 , mIsNew(false)
 , mIsNewWithErrors(false)
 , mCanClose(false)
 , mEditOnLoad(false)
{
    sAllPanels.push_back(this);
}

LLPanelProfileClassified::~LLPanelProfileClassified()
{
    sAllPanels.remove(this);
    gGenericDispatcher.addHandler("classifiedclickthrough", NULL); // deregister our handler

    // [SL:KB] - Patch : UI-ProfileGroupFloater | Checked: 2010-11-28 (Catznip-2.4.0g) | Added: Catznip-2.4.0g
    // libcrystalfrost: LLPanelProfilePropertiesProcessorTab's destructor removes the observer (as in Firestorm, twice)
// [/SL:KB]
}

//static
LLPanelProfileClassified* LLPanelProfileClassified::create(LLFloaterProfile* owner)
{
    LLPanelProfileClassified* panel = new LLPanelProfileClassified(owner);
    // libcrystalfrost: buildFromFile("panel_profile_classified.xml") -> postBuild(): the widgets are members; the
    // category combo lists LLClassifiedInfo::sCategories (the state's "categories"); mEditIcon hidden
    return panel;
}

void LLPanelProfileClassified::onOpen(const LLSD& key)
{
    mIsNew = key.isUndefined();

    resetData();
    resetControls();
    scrollToTop();

    // classified is not created yet
    bool is_new = isNew() || isNewWithErrors();

    if(is_new)
    {
        LLPanelProfilePropertiesProcessorTab::setAvatarId(gAgent.getID());

        setPosGlobal(gAgent.getPositionGlobal());

        LLUUID snapshot_id = LLUUID::null;
        std::string desc;
        LLParcel* parcel = LLViewerParcelMgr::getInstance()->getAgentParcel();
        if(parcel)
        {
            desc = parcel->getDesc();
            snapshot_id = parcel->getSnapshotID();
        }

        std::string region_name = LLTrans::getString("ClassifiedUpdateAfterPublish");
        LLViewerRegion* region = gAgent.getRegion();
        if (region)
        {
            region_name = region->getName();
        }

        setClassifiedName(makeClassifiedName());
        setDescription(desc);
        setSnapshotId(snapshot_id);
        setClassifiedLocation(createLocationText(getLocationNotice(), region_name, getPosGlobal()));
        // server will set valid parcel id
        setParcelId(LLUUID::null);

        mSaveLabelPublish = true;   // mSaveButton->setLabelArg("[LABEL]", getString("publish_label"));

        setEditMode(true);
        enableSave(true);
        enableEditing(true);
        resetDirty();
        setInfoLoaded(false);
    }
    else
    {
        LLUUID avatar_id = key["classified_creator_id"];
        if(avatar_id.isNull())
        {
            return;
        }
        LLPanelProfilePropertiesProcessorTab::setAvatarId(avatar_id);

        setClassifiedId(key["classified_id"]);
        setClassifiedName(key["classified_name"]);
        setFromSearch(key["from_search"]);
        mEditOnLoad = key["edit"];

        LL_INFOS() << "Opening classified [" << getClassifiedName() << "] (" << getClassifiedId() << ")" << LL_ENDL;

        LLAvatarPropertiesProcessor::getInstance()->sendClassifiedInfoRequest(getClassifiedId());

        gGenericDispatcher.addHandler("classifiedclickthrough", &sClassifiedClickThrough);

        if (gAgent.getRegion())
        {
            // While we're at it let's get the stats from the new table if that
            // capability exists.
            std::string url = gAgent.getRegion()->getCapability("SearchStatRequest");
            if (!url.empty())
            {
                LL_INFOS() << "Classified stat request via capability" << LL_ENDL;
                LLSD body;
                LLUUID classifiedId = getClassifiedId();
                body["classified_id"] = classifiedId;
                // libcrystalfrost: cf::http::callbackHttpPost (the User-Agent) for HttpCoroutineAdapter::callbackHttpPost
                cf::http::callbackHttpPost(url, body,
                    boost::bind(&LLPanelProfileClassified::handleSearchStatResponse, classifiedId, _1));
            }
        }
        // Update classified click stats.
        // *TODO: Should we do this when opening not from search?
        if (!fromSearch() )
        {
            sendClickMessage("profile");
        }

        setInfoLoaded(false);
    }


    bool is_self = getSelfProfile();
    mAutoRenewVisible = is_self;        // "auto_renew_layout_panel"
    mClickThroughVisible = is_self;     // "clickthrough_layout_panel"

    updateButtons();
}

void LLPanelProfileClassified::processProperties(void* data, EAvatarProcessorType type)
{
    if (APT_CLASSIFIED_INFO != type)
    {
        return;
    }

    LLAvatarClassifiedInfo* c_info = static_cast<LLAvatarClassifiedInfo*>(data);
    if(c_info && getClassifiedId() == c_info->classified_id)
    {
        // see LLPanelProfileClassified::sendUpdate() for notes
        if (mIsNewWithErrors)
        {
            // We just published it
            setEditMode(false);
        }
        mIsNewWithErrors = false;
        mIsNew = false;

        setClassifiedName(c_info->name);
        setDescription(c_info->description);
        setSnapshotId(c_info->snapshot_id);
        setParcelId(c_info->parcel_id);
        setPosGlobal(c_info->pos_global);
        setSimName(c_info->sim_name);

        setClassifiedLocation(createLocationText(c_info->parcel_name, c_info->sim_name, c_info->pos_global));

        mCategoryText = LLClassifiedInfo::sCategories[c_info->category];
        // *HACK see LLPanelProfileClassified::sendUpdate()
        setCategory(c_info->category - 1);

        bool mature = is_cf_mature(c_info->flags);
        setContentType(mature);

        bool auto_renew = is_cf_auto_renew(c_info->flags);
        std::string auto_renew_str = auto_renew ? getString("auto_renew_on") : getString("auto_renew_off");
        mAutoRenewText = auto_renew_str;
        mAutoRenewEdit = auto_renew;

        LLStringUtil::format_map_t price_args;
        price_args["[PRICE]"] = llformat("%d", c_info->price_for_listing);
        mPriceText = panelString("panel_profile_classified.xml", "l$_price", price_args);

        static std::string date_fmt = getString("date_fmt");
        std::string date_str = date_fmt;
        LLStringUtil::format(date_str, LLSD().with("datetime", (S32) c_info->creation_date));
        mCreationDate = date_str;   // getChild<LLUICtrl>("creation_date")->setValue(date_str);

        resetDirty();
        setInfoLoaded(true);
        enableSave(false);
        enableEditing(true);

        // for just created classified - in case user opened edit panel before processProperties() callback
        mSaveLabelPublish = false;  // mSaveButton->setLabelArg("[LABEL]", getString("save_label"));

        setLoaded();
        updateButtons();

        if (mEditOnLoad)
        {
            setEditMode(true);
        }
    }

}

void LLPanelProfileClassified::setEditMode(bool edit_mode)
{
    mEditMode = edit_mode;

    // mInfoPanel / mEditPanel visibility; the snapshot is editable only in edit mode

    scrollToTop();
    updateButtons();
    updateInfoRect();
    touch();
}

void LLPanelProfileClassified::updateButtons()
{
    bool edit_mode = getEditMode();
    mUtilityVisible = !edit_mode;

    // cancel button should either delete unpublished
    // classified or not be there at all
    mCancelVisible = edit_mode && !mIsNew;
    mPublishVisible = edit_mode;
    mSaveVisible = edit_mode;
    mEditVisible = !edit_mode && getSelfProfile();
    touch();
}

void LLPanelProfileClassified::enableEditing(bool enable)
{
    mEditingEnabled = enable;   // the edit button, the name / description / location / combos / auto renew
    touch();
}

void LLPanelProfileClassified::resetControls()
{
    updateButtons();

    mCategoryIndex = 0;         // mCategoryCombo->setCurrentByIndex(0);
    mContentTypeIndex = 0;      // mContentTypeCombo->setCurrentByIndex(0);
    mAutoRenewEdit = false;     // mAutoRenewEdit->setValue(false);
    // <FS:CR> FIRE-9814 - Don't hardcode a classified listing fee
    mPriceForListing = getClassifiedFee();
    // </FS:CR>
}

// <FS:CR> FIRE-9814 - Don't hardcode a classified listing fee
S32 LLPanelProfileClassified::getClassifiedFee()
{
    S32 fee = MINIMUM_PRICE_FOR_LISTING;
    return fee;
}
// </FS:CR>

void LLPanelProfileClassified::onEditClick()
{
    setEditMode(true);
}

void LLPanelProfileClassified::onCancelClick()
{
    if (isNew())
    {
        mClassifiedNameEdit.setValue(mClassifiedNameText);
        mClassifiedDescEdit.setValue(mClassifiedDescText);
        mLocationEdit = mLocationText;
        mCategoryIndex = 0;
        mContentTypeIndex = 0;
        mAutoRenewEdit = false;
        // <FS:CR> FIRE-9814 - Don't hardcode a classified listing fee
        mPriceForListing = getClassifiedFee();
        // </FS:CR>
    }
    else
    {
        updateTabLabel(mClassifiedNameText);

        // Reload data to undo changes to forms
        LLAvatarPropertiesProcessor::getInstance()->sendClassifiedInfoRequest(getClassifiedId());
    }

    setInfoLoaded(false);

    setEditMode(false);
}

void LLPanelProfileClassified::onSaveClick()
{
    mCanClose = false;

    if(!isValidName())
    {
        notifyInvalidName();
        return;
    }
    if(isNew() || isNewWithErrors())
    {
        // <FS:Ansariel> OpenSim compatibility
        if(!gStatusBar || gStatusBar->getBalance() < getClassifiedFee())     // libcrystalfrost: gStatusBar may be null
        {
            LLNotificationsUtil::add("ClassifiedInsufficientFunds");
            return;
        }

        // libcrystalfrost: LLFloaterReg "publish_classified" (LLPublishClassifiedFloater: the price spinner, Publish /
        // Cancel) -> the renderer asks the price ("publish_classified"); its Publish answers
        // {"what":"publish","price"} -> onPublishFloaterPublishClicked
        LLSD message;
        message["kind"] = "publish_classified";
        message["id"] = mOwner ? mOwner->getAvatarId() : getAvatarId();
        message["key"] = mKey;
        message["price"] = getPriceForListing();    // mPublishFloater->setPrice(getPriceForListing());
        message["min_price"] = getClassifiedFee();
        cf::uimodel::publish(CHANNEL, message);
    }
    else
    {
        doSave();
    }
}

/*static*/
void LLPanelProfileClassified::handleSearchStatResponse(LLUUID classifiedId, LLSD result)
{
    S32 teleport = result["teleport_clicks"].asInteger();
    S32 map = result["map_clicks"].asInteger();
    S32 profile = result["profile_clicks"].asInteger();
    S32 search_teleport = result["search_teleport_clicks"].asInteger();
    S32 search_map = result["search_map_clicks"].asInteger();
    S32 search_profile = result["search_profile_clicks"].asInteger();

    LLPanelProfileClassified::setClickThrough(classifiedId,
        teleport + search_teleport,
        map + search_map,
        profile + search_profile,
        true);
}

void LLPanelProfileClassified::resetData()
{
    setClassifiedName(LLStringUtil::null);
    setDescription(LLStringUtil::null);
    setClassifiedLocation(LLStringUtil::null);
    setClassifiedId(LLUUID::null);
    setSnapshotId(LLUUID::null);
    setPosGlobal(LLVector3d::zero);
    setParcelId(LLUUID::null);
    setSimName(LLStringUtil::null);
    setFromSearch(false);

    // reset click stats
    mTeleportClicksOld  = 0;
    mMapClicksOld       = 0;
    mProfileClicksOld   = 0;
    mTeleportClicksNew  = 0;
    mMapClicksNew       = 0;
    mProfileClicksNew   = 0;

    // <FS:CR> FIRE-9814 - Don't hardcode a classified listing fee
    mPriceForListing = getClassifiedFee();
    // </FS:CR>

    mCategoryText.clear();
    mContentTypeText.clear();
    mClickThroughText.clear();
    mCreationDate.clear();
    mContentTypeMVisible = false;
    mContentTypeGVisible = false;
    touch();
}

void LLPanelProfileClassified::setClassifiedName(const std::string& name)
{
    mClassifiedNameText = name;
    mClassifiedNameEdit.setValue(name);
    mLabel = name;
    touch();
}

std::string LLPanelProfileClassified::getClassifiedName()
{
    return mClassifiedNameEdit.mText;
}

void LLPanelProfileClassified::setDescription(const std::string& desc)
{
    mClassifiedDescText = desc;
    mClassifiedDescEdit.setValue(desc);

    updateInfoRect();
    touch();
}

std::string LLPanelProfileClassified::getDescription()
{
    return mClassifiedDescEdit.mText;
}

void LLPanelProfileClassified::setClassifiedLocation(const std::string& location)
{
    mLocationText = location;
    mLocationEdit = location;
    touch();
}

std::string LLPanelProfileClassified::getClassifiedLocation()
{
    return mLocationText;
}

void LLPanelProfileClassified::setSnapshotId(const LLUUID& id)
{
    mSnapshotValue = id;
    touch();
}

LLUUID LLPanelProfileClassified::getSnapshotId()
{
    return mSnapshotValue;
}

// static
void LLPanelProfileClassified::setClickThrough(
    const LLUUID& classified_id,
    S32 teleport,
    S32 map,
    S32 profile,
    bool from_new_table)
{
    LL_INFOS() << "Click-through data for classified " << classified_id << " arrived: ["
            << teleport << ", " << map << ", " << profile << "] ("
            << (from_new_table ? "new" : "old") << ")" << LL_ENDL;

    for (panel_list_t::iterator iter = sAllPanels.begin(); iter != sAllPanels.end(); ++iter)
    {
        LLPanelProfileClassified* self = *iter;
        if (self->getClassifiedId() != classified_id)
        {
            continue;
        }

        LL_INFOS() << "Updating classified info panel" << LL_ENDL;

        // We need to check to see if the data came from the new stat_table
        // or the old classified table. We also need to cache the data from
        // the two separate sources so as to display the aggregate totals.

        if (from_new_table)
        {
            self->mTeleportClicksNew = teleport;
            self->mMapClicksNew = map;
            self->mProfileClicksNew = profile;
        }
        else
        {
            self->mTeleportClicksOld = teleport;
            self->mMapClicksOld = map;
            self->mProfileClicksOld = profile;
        }

        LLStringUtil::format_map_t ct_args;
        ct_args["[TELEPORT]"] = llformat("%d", self->mTeleportClicksNew + self->mTeleportClicksOld);
        ct_args["[MAP]"] = llformat("%d", self->mMapClicksNew + self->mMapClicksOld);
        ct_args["[PROFILE]"] = llformat("%d", self->mProfileClicksNew + self->mProfileClicksOld);

        self->mClickThroughText = panelString("panel_profile_classified.xml", "click_through_text_fmt", ct_args);
        self->touch();

        LL_INFOS() << "teleport: " << llformat("%d", self->mTeleportClicksNew + self->mTeleportClicksOld)
                << ", map: "    << llformat("%d", self->mMapClicksNew + self->mMapClicksOld)
                << ", profile: " << llformat("%d", self->mProfileClicksNew + self->mProfileClicksOld)
                << LL_ENDL;
    }
}

// static
std::string LLPanelProfileClassified::createLocationText(
    const std::string& original_name,
    const std::string& sim_name,
    const LLVector3d& pos_global)
{
    std::string location_text;

    location_text.append(original_name);

    if (!sim_name.empty())
    {
        if (!location_text.empty())
            location_text.append(", ");
        location_text.append(sim_name);
    }

    if (!location_text.empty())
        location_text.append(" ");

    if (!pos_global.isNull())
    {
        S32 region_x = ll_round((F32)pos_global.mdV[VX]) % REGION_WIDTH_UNITS;
        S32 region_y = ll_round((F32)pos_global.mdV[VY]) % REGION_WIDTH_UNITS;
        S32 region_z = ll_round((F32)pos_global.mdV[VZ]);
        location_text.append(llformat(" (%d, %d, %d)", region_x, region_y, region_z));
    }

    return location_text;
}

//info
// static
// *TODO: move out of the panel
void LLPanelProfileClassified::sendClickMessage(
        const std::string& type,
        bool from_search,
        const LLUUID& classified_id,
        const LLUUID& parcel_id,
        const LLVector3d& global_pos,
        const std::string& sim_name)
{
    if (gAgent.getRegion())
    {
        // You're allowed to click on your own ads to reassure yourself
        // that the system is working.
        LLSD body;
        body["type"]            = type;
        body["from_search"]     = from_search;
        body["classified_id"]   = classified_id;
        body["parcel_id"]       = parcel_id;
        body["dest_pos_global"] = global_pos.getValue();
        body["region_name"]     = sim_name;

        std::string url = gAgent.getRegion()->getCapability("SearchStatTracking");
        LL_INFOS() << "Sending click msg via capability (url=" << url << ")" << LL_ENDL;
        LL_INFOS() << "body: [" << body << "]" << LL_ENDL;
        // libcrystalfrost: cf::http::messageHttpPost (the User-Agent) for HttpCoroutineAdapter::messageHttpPost
        if (!url.empty())   // libcrystalfrost: no request to an empty URL (the cap may be missing)
        {
            cf::http::messageHttpPost(url, body,
                "SearchStatTracking Click report sent.", "SearchStatTracking Click report NOT sent.");
        }
    }
}

void LLPanelProfileClassified::sendClickMessage(const std::string& type)
{
    sendClickMessage(
        type,
        fromSearch(),
        getClassifiedId(),
        getParcelId(),
        getPosGlobal(),
        getSimName());
}

void LLPanelProfileClassified::onMapClick()
{
    sendClickMessage("map");
    // libcrystalfrost: LLFloaterWorldMap::getInstance()->trackLocation(getPosGlobal());
    // LLFloaterReg::showInstance("world_map", "center"); -> the renderer's world map (channel "map")
    cf::chat::requestWindow("map", LLSD().with("kind", "show_location").with("pos", posSD(getPosGlobal())));
}

void LLPanelProfileClassified::onTeleportClick()
{
    if (!getPosGlobal().isExactlyZero())
    {
        sendClickMessage("teleport");
        gAgent.teleportViaLocation(getPosGlobal());
        // libcrystalfrost: LLFloaterWorldMap::getInstance()->trackLocation(getPosGlobal()) -> the map's tracking
        cf::chat::requestWindow("map", LLSD().with("kind", "track_location").with("pos", posSD(getPosGlobal())));
    }
}

bool LLPanelProfileClassified::isDirty() const
{
    if(mIsNew)
    {
        return true;
    }

    bool dirty = false;
    dirty |= mSnapshotDirty;
    dirty |= mClassifiedNameEdit.mDirty;
    dirty |= mClassifiedDescEdit.mDirty;
    dirty |= mCategoryDirty;
    dirty |= mContentTypeDirty;
    dirty |= mAutoRenewDirty;

    return dirty;
}

void LLPanelProfileClassified::resetDirty()
{
    mSnapshotDirty = false;
    mClassifiedNameEdit.resetDirty();

    // call blockUndo() to really reset dirty(and make isDirty work as intended)
    mClassifiedDescEdit.resetDirty();

    mCategoryDirty = false;
    mContentTypeDirty = false;
    mAutoRenewDirty = false;
}

bool LLPanelProfileClassified::canClose()
{
    return mCanClose;
}

U32 LLPanelProfileClassified::getContentType()
{
    return mContentTypeIndex;
}

void LLPanelProfileClassified::setContentType(bool mature)
{
    static std::string mature_str = getString("type_mature");
    static std::string pg_str = getString("type_pg");
    mContentTypeText = mature ? mature_str : pg_str;
    mContentTypeMVisible = mature;
    mContentTypeGVisible = !mature;
    mContentTypeIndex = mature ? CB_ITEM_MATURE : CB_ITEM_PG;
    mContentTypeDirty = false;
    touch();
}

bool LLPanelProfileClassified::getAutoRenew()
{
    return mAutoRenewEdit;
}

void LLPanelProfileClassified::sendUpdate()
{
    LLAvatarClassifiedInfo c_data;

    if(getClassifiedId().isNull())
    {
        setClassifiedId(LLUUID::generateNewID());
    }

    c_data.agent_id = gAgent.getID();
    c_data.classified_id = getClassifiedId();
    // *HACK
    // Categories on server start with 1 while combo-box index starts with 0
    c_data.category = getCategory() + 1;
    c_data.name = getClassifiedName();
    c_data.description = getDescription();
    c_data.parcel_id = getParcelId();
    c_data.snapshot_id = getSnapshotId();
    c_data.pos_global = getPosGlobal();
    c_data.flags = getFlags();
    c_data.price_for_listing = getPriceForListing();

    LLAvatarPropertiesProcessor::getInstance()->sendClassifiedInfoUpdate(&c_data);

    if(isNew())
    {
        // Lets assume there will be some error.
        // Successful sendClassifiedInfoUpdate will trigger processProperties and
        // let us know there was no error.
        mIsNewWithErrors = true;
    }
}

U32 LLPanelProfileClassified::getCategory()
{
    return mCategoryIndex;
}

void LLPanelProfileClassified::setCategory(U32 category)
{
    mCategoryIndex = category;
    mCategoryDirty = false;
    touch();
}

U8 LLPanelProfileClassified::getFlags()
{
    bool auto_renew = mAutoRenewEdit;

    bool mature = mContentTypeIndex == CB_ITEM_MATURE;

    return pack_classified_flags_request(auto_renew, false, mature, false);
}

void LLPanelProfileClassified::enableSave(bool enable)
{
    mSaveEnabled = enable;
    touch();
}

std::string LLPanelProfileClassified::makeClassifiedName()
{
    std::string name;

    LLParcel* parcel = LLViewerParcelMgr::getInstance()->getAgentParcel();
    if(parcel)
    {
        name = parcel->getName();
    }

    if(!name.empty())
    {
        return name;
    }

    LLViewerRegion* region = gAgent.getRegion();
    if(region)
    {
        name = region->getName();
    }

    return name;
}

void LLPanelProfileClassified::onSetLocationClick()
{
    setPosGlobal(gAgent.getPositionGlobal());
    setParcelId(LLUUID::null);

    std::string region_name = LLTrans::getString("ClassifiedUpdateAfterPublish");
    LLViewerRegion* region = gAgent.getRegion();
    if (region)
    {
        region_name = region->getName();
    }

    setClassifiedLocation(createLocationText(getLocationNotice(), region_name, getPosGlobal()));

    // mark classified as dirty
    // libcrystalfrost: setValue(LLSD()) marks the panel's view model dirty, which isDirty() does not read

    onChange();
}

void LLPanelProfileClassified::onChange()
{
    enableSave(isDirty());
}

void LLPanelProfileClassified::onTitleChange()
{
    updateTabLabel(getClassifiedName());
    onChange();
}

void LLPanelProfileClassified::doSave()
{
    //*TODO: Fix all of this

    mCanClose = true;
    sendUpdate();
    updateTabLabel(getClassifiedName());
    resetDirty();

    if (!canClose())
    {
        return;
    }

    if (!isNew() && !isNewWithErrors())
    {
        setEditMode(false);
        return;
    }

    updateButtons();
}

void LLPanelProfileClassified::onPublishFloaterPublishClicked(S32 price)
{
    // <FS:Ansariel> OpenSim compatibility
    if (price < getClassifiedFee())
    {
        LLSD args;
        // <FS:Ansariel> OpenSim compatibility
        args["MIN_PRICE"] = getClassifiedFee();
        LLNotificationsUtil::add("MinClassifiedPrice", args);
        return;
    }

    setPriceForListing(price);

    doSave();
}

std::string LLPanelProfileClassified::getLocationNotice()
{
    static std::string location_notice = getString("location_notice");
    return location_notice;
}

bool LLPanelProfileClassified::isValidName()
{
    std::string name = getClassifiedName();
    if (name.empty())
    {
        return false;
    }
    if (!isalnum(name[0]))
    {
        return false;
    }

    return true;
}

void LLPanelProfileClassified::notifyInvalidName()
{
    std::string name = getClassifiedName();
    if (name.empty())
    {
        LLNotificationsUtil::add("BlankClassifiedName");
    }
    else if (!isalnum(name[0]))
    {
        LLNotificationsUtil::add("ClassifiedMustBeAlphanumeric");
    }
}

void LLPanelProfileClassified::updateTabLabel(const std::string& title)
{
    mLabel = title;     // setLabel(title); parent->setCurrentTabName(title);
    touch();
}

LLSD LLPanelProfileClassified::getState() const
{
    LLSD s;
    s["key"] = mKey;
    s["classified_id"] = mClassifiedId;
    s["label"] = mLabel;
    s["loaded"] = const_cast<LLPanelProfileClassified*>(this)->getIsLoaded();
    s["is_new"] = mIsNew;
    s["edit_mode"] = mEditMode;
    s["name"] = mClassifiedNameEdit.sd();
    s["desc"] = mClassifiedDescEdit.sd();
    LLSD info;
    info["name"] = mClassifiedNameText;
    info["desc"] = mClassifiedDescText;
    info["location"] = mLocationText;
    s["info"] = info;
    s["location"] = mLocationEdit;
    s["pos"] = posSD(mPosGlobal);
    s["snapshot_id"] = mSnapshotValue;
    LLSD category;
    category["index"] = mCategoryIndex;
    category["name"] = mCategoryText;   // mCategoryText->setValue(LLClassifiedInfo::sCategories[...]) (as received)
    s["category"] = category;
    LLSD content_type;
    content_type["index"] = mContentTypeIndex;
    content_type["name"] = mContentTypeText;
    content_type["mature_icon"] = mContentTypeMVisible;
    content_type["general_icon"] = mContentTypeGVisible;
    s["content_type"] = content_type;
    s["type_mature"] = const_cast<LLPanelProfileClassified*>(this)->getString("type_mature");
    s["type_pg"] = const_cast<LLPanelProfileClassified*>(this)->getString("type_pg");
    s["mature"] = mContentTypeIndex == CB_ITEM_MATURE;
    s["auto_renew"] = mAutoRenewEdit;
    s["auto_renew_text"] = mAutoRenewText;
    s["price"] = mPriceText;
    s["creation_date"] = mCreationDate;
    s["click_through"] = mClickThroughText;
    LLSD save = widget(mSaveVisible && mPublishVisible, mSaveEnabled);
    save["label"] = const_cast<LLPanelProfileClassified*>(this)->getString(mSaveLabelPublish ? "publish_label" : "save_label");
    s["save"] = save;
    s["cancel"] = widget(mCancelVisible, true);
    s["edit"] = widget(mEditVisible, mEditingEnabled);
    s["utility"] = widget(mUtilityVisible, true);
    s["auto_renew_visible"] = mAutoRenewVisible;
    s["click_through_visible"] = mClickThroughVisible;
    s["editing_enabled"] = mEditingEnabled;
    s["dirty"] = isDirty();
    return s;
}

//////////////////////////////////////////////////////////////////////////
// LLPanelProfileFirstLife

LLPanelProfileFirstLife::LLPanelProfileFirstLife(LLFloaterProfile* owner)
 : LLPanelProfilePropertiesProcessorTab(owner)
 , mHasUnsavedChanges(false)
 , mPreview(false) // <AS:Chanayane> Preview button
{
}

void LLPanelProfileFirstLife::onOpen(const LLSD& key)
{
    LLPanelProfilePropertiesProcessorTab::onOpen(key); // <FS:Beq/> alter ancestry to re-enable UDP

    // CF-CUT(UI): mDescriptionEdit->setTabStop(false) for others' profiles
    mPreviewVisible = getSelfProfile(); // <AS:Chanayane> Preview button
    // <AS:Chanayane> Fix FIRE-35185: mDescriptionEdit->setParseHTML(!getSelfProfile());
    // <FS:Zi> Allow proper texture swatch handling: mPicture->setEnabled(getSelfProfile());

    resetData();
}

void LLPanelProfileFirstLife::setProfileImageUploading(bool loading)
{
    mUploadEnabled = !loading;
    mChangeEnabled = !loading;
    mRemoveEnabled = !loading && mImageId.notNull();

    mImageUploading = loading;  // "image_upload_indicator"
    touch();
}

void LLPanelProfileFirstLife::setProfileImageUploaded(const LLUUID &image_asset_id)
{
    mPictureValue = image_asset_id;
    mImageId = image_asset_id;

    setProfileImageUploading(false);
}

void LLPanelProfileFirstLife::commitUnsavedChanges()
{
    if (mHasUnsavedChanges)
    {
        onSaveDescriptionChanges();
    }
}

void LLPanelProfileFirstLife::onUploadPhoto()
{
    // CF-PORT-NEXT(UPLOAD): (new LLProfileImagePicker(PROFILE_IMAGE_FL, new LLHandle<LLPanel>(getHandle())))->getFile();
    LL_WARNS("AvatarProperties") << "Uploading a 1st life picture is not ported yet (the OS file picker)" << LL_ENDL;
}

void LLPanelProfileFirstLife::onChangePhoto()
{
    // CF-PORT-NEXT(TEXTURE-PICKER): LLFloaterTexturePicker, then onCommitPhoto(asset_id)
    LL_WARNS("AvatarProperties") << "Choosing a 1st life picture from inventory is not ported yet (the texture picker)" << LL_ENDL;
}

void LLPanelProfileFirstLife::onRemovePhoto()
{
    onCommitPhoto(LLUUID::null);
}

void LLPanelProfileFirstLife::onCommitPhoto(const LLUUID& id)
{
    if (mImageId == id)
        return;

    if (!gAgent.getRegionCapability(PROFILE_PROPERTIES_CAP).empty())
    {
        if (!saveAgentUserInfoCoro("fl_image_id", id))
            return;

        mImageId = id;
        mPictureValue = mImageId;   // null: "Generic_Person_Large"

        mRemoveEnabled = mImageId.notNull();
        touch();
    }
}

void LLPanelProfileFirstLife::setDescriptionText(const std::string &text)
{
    mSaveEnabled = false;
    mDiscardEnabled = false;
    mHasUnsavedChanges = false;

    mCurrentDescription = text;
    mDescriptionEdit.setValue(mCurrentDescription);
    mDescriptionEdit.resetDirty();
    touch();
}

void LLPanelProfileFirstLife::onSetDescriptionDirty()
{
    const bool was = mHasUnsavedChanges && mSaveEnabled;
    mSaveEnabled = true;
    mDiscardEnabled = true;
    mHasUnsavedChanges = true;
    if (!was)
    {
        touch();
    }
}

void LLPanelProfileFirstLife::onSaveDescriptionChanges()
{
    // <FS:Trish> Fix applying changes when exiting profile causing the preview text to apply if preview mode is active
    if (mPreview)
    {
        onClickPreview();
    }
    // </FS:Trish>

    mCurrentDescription = mDescriptionEdit.mText;
    if (!gAgent.getRegionCapability(PROFILE_PROPERTIES_CAP).empty())
    {
        saveAgentUserInfoCoro("fl_about_text", mCurrentDescription);
    }

    mSaveEnabled = false;
    mDiscardEnabled = false;
    mHasUnsavedChanges = false;
    mDescriptionEdit.resetDirty();
    touch();
}

void LLPanelProfileFirstLife::onDiscardDescriptionChanges()
{
    setDescriptionText(mCurrentDescription);
}

// <AS:Chanayane> Preview button
void LLPanelProfileFirstLife::onClickPreview()
{
    mPreview = !mPreview;

    mDescriptionEnabled = !mPreview;

    if (mPreview) {
        if (mHasUnsavedChanges) {
            mSaveEnabled = false;
            mDiscardEnabled = false;
        }
        mOriginalDescription = mDescriptionEdit.mText;
    } else {
        if (mHasUnsavedChanges) {
            mSaveEnabled = true;
            mDiscardEnabled = true;
        }
    }
    touch();
}
// </AS:Chanayane>

void LLPanelProfileFirstLife::processProperties(void * data, EAvatarProcessorType type)
{
    if (APT_PROPERTIES == type)
    {
        const LLAvatarData* avatar_data = static_cast<const LLAvatarData*>(data);
        if (avatar_data && getAvatarId() == avatar_data->avatar_id)
        {
            processProperties(avatar_data);
        }
    }
    // <FS:Beq> Restore UDP profiles
    else if (gAgent.getRegionCapability(PROFILE_PROPERTIES_CAP).empty() && APT_PROPERTIES_LEGACY == type)
    {
        // libcrystalfrost: Firestorm reads the LLAvatarLegacyData as an LLAvatarData here (the leading fields match);
        // converted with LLAvatarData's own constructor instead
        const LLAvatarLegacyData* legacy = static_cast<const LLAvatarLegacyData*>(data);
        if (legacy && getAvatarId() == legacy->avatar_id)
        {
            const LLAvatarData avatar_data(*legacy);
            processProperties(&avatar_data);
        }
    }
    // </FS:Beq>
}

void LLPanelProfileFirstLife::processProperties(const LLAvatarData* avatar_data)
{
    setDescriptionText(avatar_data->fl_about_text);

    mImageId = avatar_data->fl_image_id;

    mPictureValue = mImageId;   // null: "Generic_Person_Large"

    setLoaded();
}

void LLPanelProfileFirstLife::resetData()
{
    setDescriptionText(std::string());
    // <FS:Ansariel> Retain texture picker for profile images
    mPictureValue.setNull();
    mImageId = LLUUID::null;

    // <FS:Beq> remove the buttons and just have click image to update profile
    auto show_image_buttons = getSelfProfile();
    mUploadVisible = show_image_buttons;
    mChangeVisible = show_image_buttons;
    mRemoveVisible = show_image_buttons;
    // </FS:Beq>
    mSaveVisible = getSelfProfile();
    mPreviewVisible = getSelfProfile(); // <AS:Chanayane> Preview button
    touch();
}

void LLPanelProfileFirstLife::setLoaded()
{
    LLPanelProfileTab::setLoaded();

    if (getSelfProfile())
    {
        mDescriptionEnabled = true;
        mRemoveEnabled = mImageId.notNull();
        mPreviewEnabled = true;
    }
    touch();
}

LLSD LLPanelProfileFirstLife::getState() const
{
    LLSD s;
    s["loaded"] = const_cast<LLPanelProfileFirstLife*>(this)->getIsLoaded();
    s["image_id"] = mPictureValue;
    LLSD about = mDescriptionEdit.sd();
    about["enabled"] = mDescriptionEnabled;
    about["dirty"] = mHasUnsavedChanges;
    about["save_visible"] = mSaveVisible;
    about["save_enabled"] = mSaveEnabled;
    about["discard_enabled"] = mDiscardEnabled;
    about["preview"] = mPreview;
    about["preview_visible"] = mPreviewVisible;
    about["preview_enabled"] = mPreviewEnabled;
    s["about"] = about;
    s["upload"] = widget(mUploadVisible, mUploadEnabled);
    s["change"] = widget(mChangeVisible, mChangeEnabled);
    s["remove"] = widget(mRemoveVisible, mRemoveEnabled);
    s["image_uploading"] = mImageUploading;
    return s;
}

//////////////////////////////////////////////////////////////////////////
// LLPanelProfileNotes

LLPanelProfileNotes::LLPanelProfileNotes(LLFloaterProfile* owner)
: LLPanelProfilePropertiesProcessorTab(owner)
 , mHasUnsavedChanges(false)
{
}

// <FS:Beq> Restore UDP profiles
void LLPanelProfileNotes::updateData()
{
    LLPanelProfilePropertiesProcessorTab::updateData();
}
// </FS:Beq>

void LLPanelProfileNotes::commitUnsavedChanges()
{
    if (mHasUnsavedChanges)
    {
        onSaveNotesChanges();
    }
}

void LLPanelProfileNotes::onOpen(const LLSD& key)
{
    LLPanelProfileTab::onOpen(key);

    resetData();
}

void LLPanelProfileNotes::setNotesText(const std::string &text)
{
    // <FS:Zi> FIRE-32926 - Profile notes that are actively being edited get discarded when
    //                      the profile owner enters or leaves the region at the same time.
    if (mHasUnsavedChanges)
    {
        return;
    }
    // </FS:Zi>

    mSaveEnabled = false;
    mDiscardEnabled = false;
    mHasUnsavedChanges = false;

    mCurrentNotes = text;
    mNotesEditor.setValue(mCurrentNotes);
    mNotesEditor.resetDirty();
    touch();
}

void LLPanelProfileNotes::onSetNotesDirty()
{
    const bool was = mHasUnsavedChanges && mSaveEnabled;
    mSaveEnabled = true;
    mDiscardEnabled = true;
    mHasUnsavedChanges = true;
    if (!was)
    {
        touch();
    }
}

void LLPanelProfileNotes::onSaveNotesChanges()
{
    mCurrentNotes = mNotesEditor.mText;
    if (!gAgent.getRegionCapability(PROFILE_PROPERTIES_CAP).empty())
    {
        saveAgentUserInfoCoro("notes", mCurrentNotes);
    }

    FSRadar::getInstance()->updateNotes(getAvatarId(), mCurrentNotes);     // <FS:Zi> Update notes in radar when edited

    mSaveEnabled = false;
    mDiscardEnabled = false;
    mHasUnsavedChanges = false;
    mNotesEditor.resetDirty();
    touch();
}

void LLPanelProfileNotes::onDiscardNotesChanges()
{
    // libcrystalfrost: Firestorm calls setNotesText(mCurrentNotes) with mHasUnsavedChanges still set, which (FIRE-32926)
    // returns at once and leaves the edits; kept as upstream
    setNotesText(mCurrentNotes);
}

void LLPanelProfileNotes::processProperties(void * data, EAvatarProcessorType type)
{
    if (APT_PROPERTIES == type)
    {
        LLAvatarData* avatar_data = static_cast<LLAvatarData*>(data);
        if (avatar_data && getAvatarId() == avatar_data->avatar_id)
        {
            processProperties(avatar_data);
        }
    }

    // <FS:Beq> Restore UDP profiles
    else if (gAgent.getRegionCapability(PROFILE_PROPERTIES_CAP).empty() && APT_NOTES == type)
    {
        LLAvatarNotes* avatar_notes = static_cast<LLAvatarNotes*>(data);
        if (avatar_notes && getAvatarId() == avatar_notes->target_id)
        {
            LLAvatarData avatardata;
            avatardata.notes = avatar_notes->notes;
            processProperties(&avatardata);
    }
}
// </FS:Beq>
}

void LLPanelProfileNotes::processProperties(const LLAvatarData* avatar_data)
{
    setNotesText(avatar_data->notes);
    mNotesEnabled = true;   // mNotesEditor->setEnabled(true);
    setLoaded();
}

void LLPanelProfileNotes::resetData()
{
    resetLoading();
    setNotesText(std::string());
}

LLSD LLPanelProfileNotes::getState() const
{
    LLSD s = mNotesEditor.sd();
    s["loaded"] = const_cast<LLPanelProfileNotes*>(this)->getIsLoaded();
    s["enabled"] = mNotesEnabled;
    s["dirty"] = mHasUnsavedChanges;
    s["save_enabled"] = mSaveEnabled;
    s["discard_enabled"] = mDiscardEnabled;
    return s;
}

//////////////////////////////////////////////////////////////////////////
// LLPanelProfile

LLPanelProfile::LLPanelProfile(LLFloaterProfile* owner)
 : LLPanelProfileTab(owner)
{
}

void LLPanelProfile::onTabChange(const std::string& tab)
{
    LLPanelProfileTab* active_panel = nullptr;
    if (tab == "secondlife")       active_panel = mPanelSecondlife.get();
    else if (tab == "web")         active_panel = mPanelWeb.get();
    else if (tab == "picks")       active_panel = mPanelPicks.get();
    else if (tab == "classifieds") active_panel = mPanelClassifieds.get();
    else if (tab == "firstlife")   active_panel = mPanelFirstlife.get();
    else if (tab == "notes")       active_panel = mPanelNotes.get();
    if (active_panel)
    {
        active_panel->updateData();
    }
}

void LLPanelProfile::onOpen(const LLSD& key)
{
    LLUUID avatar_id = key["id"].asUUID();

    // Don't reload the same profile
    if (getAvatarId() == avatar_id)
    {
        return;
    }

    LLPanelProfileTab::onOpen(avatar_id);

    // the tabs (findChild<...>(PANEL_SECONDLIFE) ...): built with the floater
    mPanelSecondlife.reset(new LLPanelProfileSecondLife(mOwner));
    mPanelSecondlife->postBuild();
    mPanelWeb.reset(new LLPanelProfileWeb(mOwner));
    mPanelPicks.reset(new LLPanelProfilePicks(mOwner));
    mPanelClassifieds.reset(new LLPanelProfileClassifieds(mOwner));
    mPanelFirstlife.reset(new LLPanelProfileFirstLife(mOwner));
    mPanelNotes.reset(new LLPanelProfileNotes(mOwner));

    mPanelSecondlife->onOpen(avatar_id);
    mPanelWeb->onOpen(avatar_id);
    mPanelPicks->onOpen(avatar_id);
    mPanelClassifieds->onOpen(avatar_id);
    mPanelFirstlife->onOpen(avatar_id);
    mPanelNotes->onOpen(avatar_id);

    // Always request the base profile info
    resetLoading();
    updateData();

    // Some tabs only request data when opened
    // mTabContainer->setCommitCallback(boost::bind(&LLPanelProfile::onTabChange, this)) -> "load_tab_data"
}

void LLPanelProfile::updateData()
{
    LLUUID avatar_id = getAvatarId();
    // Todo: getIsloading functionality needs to be expanded to
    // include 'inited' or 'data_provided' state to not rerequest
    if (!getStarted() && avatar_id.notNull())
    {
        setIsLoading();
        mPanelSecondlife->setIsLoading();
        mPanelPicks->setIsLoading();
        mPanelFirstlife->setIsLoading();
        mPanelNotes->setIsLoading();

        // <FS:Beq> Restore UDP profiles
        if (!gAgent.getRegionCapability(PROFILE_PROPERTIES_CAP).empty())
        {
            LLAvatarPropertiesProcessor::getInstance()->sendAvatarPropertiesRequest(getAvatarId());
        }
        // </FS:Beq>
    }
}

void LLPanelProfile::refreshName()
{
    mPanelSecondlife->refreshName();
}

void LLPanelProfile::createPick(const LLPickData &data)
{
    // CF-DEVIATION: mTabContainer->selectTabPanel(mPanelPicks) (which commits: onTabChange): the picks' data is
    // loaded here and the renderer is told a pick was created; it decides what to show
    onTabChange("picks");
    mPanelPicks->createPick(data);
    if (mOwner)
    {
        mOwner->publishEvent(LLSD().with("event", "pick_created"));
    }
}

void LLPanelProfile::showPick(const LLUUID& pick_id)
{
    if (pick_id.notNull())
    {
        mPanelPicks->selectPick(pick_id);
    }
    // CF-DEVIATION: mTabContainer->selectTabPanel(mPanelPicks): the picks' data is loaded and the renderer is told
    // which pick was asked for (null: the list); it decides what to show
    onTabChange("picks");
    if (mOwner)
    {
        mOwner->publishEvent(LLSD().with("event", "pick_shown").with("pick_id", pick_id));
    }
}

// CF-DEVIATION: the renderer owns the selected tab; the library does not know it. Firestorm's only readers
// (LLAvatarActions::myPicksTabVisible: the Avatar.IsPicksTabOpen check and LLAvatarTogglePicks) are menu / toolbar
// behaviour the renderer handles itself, so these answer false.
bool LLPanelProfile::isPickTabSelected()
{
    return false;
}

bool LLPanelProfile::isNotesTabSelected()
{
    return false;
}

bool LLPanelProfile::hasUnsavedChanges()
{
    return mPanelSecondlife->hasUnsavedChanges()
        || mPanelPicks->hasUnsavedChanges()
        || mPanelClassifieds->hasUnsavedChanges()
        || mPanelFirstlife->hasUnsavedChanges()
        || mPanelNotes->hasUnsavedChanges();
}

bool LLPanelProfile::hasUnpublishedClassifieds()
{
    return mPanelClassifieds->hasNewClassifieds();
}

void LLPanelProfile::commitUnsavedChanges()
{
    mPanelSecondlife->commitUnsavedChanges();
    mPanelPicks->commitUnsavedChanges();
    mPanelClassifieds->commitUnsavedChanges();
    mPanelFirstlife->commitUnsavedChanges();
    mPanelNotes->commitUnsavedChanges();
}

void LLPanelProfile::showClassified(const LLUUID& classified_id, bool edit)
{
    if (classified_id.notNull())
    {
        mPanelClassifieds->selectClassified(classified_id, edit);
    }
    // CF-DEVIATION: mTabContainer->selectTabPanel(mPanelClassifieds): the classifieds' data is loaded and the
    // renderer is told which classified was asked for (null: the list); it decides what to show
    onTabChange("classifieds");
    if (mOwner)
    {
        mOwner->publishEvent(LLSD().with("event", "classified_shown").with("classified_id", classified_id));
    }
}

void LLPanelProfile::createClassified()
{
    mPanelClassifieds->createClassified();
    // CF-DEVIATION: mTabContainer->selectTabPanel(mPanelClassifieds): as showClassified
    onTabChange("classifieds");
    if (mOwner)
    {
        mOwner->publishEvent(LLSD().with("event", "classified_created"));
    }
}

//////////////////////////////////////////////////////////////////////////
// LLFloaterProfile (llfloaterprofile.cpp)

LLFloaterProfile::LLFloaterProfile(const LLSD& key)
 : mAvatarId(key["id"].asUUID()),
 mNameCallbackConnection()
{
    // mDefaultRectForGroup = false; (CF-CUT(UI))
}

LLFloaterProfile::~LLFloaterProfile()
{
    if (mNameCallbackConnection.connected())
    {
        mNameCallbackConnection.disconnect();
    }
    mPanel.reset();     // the tabs go before the dead list's panels' owner pointers matter
    mDead.clear();
}

void LLFloaterProfile::onOpen(const LLSD& key)
{
    mPanelProfile->onOpen(key);

    // Update the avatar name.
    if (mNameCallbackConnection.connected())
    {
        mNameCallbackConnection.disconnect();   // libcrystalfrost: one request at a time (a shown floater is opened again)
    }
    mNameCallbackConnection = LLAvatarNameCache::get(mAvatarId, boost::bind(&LLFloaterProfile::onAvatarNameCache, this, _1, _2));
}

bool LLFloaterProfile::postBuild()
{
    // libcrystalfrost: the floater's "panel_profile_view" (LLPanelProfile, floater_profile.xml)
    mPanel.reset(new LLPanelProfile(this));
    mPanelProfile = mPanel.get();

    return true;
}

void LLFloaterProfile::onClickCloseBtn(bool app_quitting)
{
    if (!app_quitting)
    {
        if (mPanelProfile->hasUnpublishedClassifieds())
        {
            LLNotificationsUtil::add("ProfileUnpublishedClassified", LLSD(), LLSD(),
                boost::bind(&LLFloaterProfile::onUnsavedChangesCallback, _1, _2, false, mAvatarId));
        }
        else if (mPanelProfile->hasUnsavedChanges())
        {
            LLNotificationsUtil::add("ProfileUnsavedChanges", LLSD(), LLSD(),
                boost::bind(&LLFloaterProfile::onUnsavedChangesCallback, _1, _2, true, mAvatarId));
        }
        else
        {
            closeFloater();
        }
    }
    else
    {
        closeFloater();
    }
}

// static, libcrystalfrost: bound to the avatar (was this)
void LLFloaterProfile::onUnsavedChangesCallback(const LLSD& notification, const LLSD& response, bool can_save, LLUUID avatar_id)
{
    LLFloaterProfile* self = findProfile(avatar_id);
    if (!self)
    {
        return;
    }
    S32 option = LLNotificationsUtil::getSelectedOption(notification, response);
    if (can_save)
    {
        // savable content

        if (option == 0) // Save
        {
            self->mPanelProfile->commitUnsavedChanges();
            self->closeFloater();
        }
        if (option == 1) // Discard
        {
            self->closeFloater();
        }
        // else cancel
    }
    else
    {
        // classifieds

        if (option == 0) // Ok
        {
            self->closeFloater();
        }
        // else cancel
    }
    // libcrystalfrost: Cancel keeps the floater: the renderer hid its window when its close button was pressed, so it
    // shows it again
    if (!self->mClosed)
    {
        self->setOpenPending(true);
    }
}

void LLFloaterProfile::createPick(const LLPickData &data)
{
    mPanelProfile->createPick(data);
}

void LLFloaterProfile::showPick(const LLUUID& pick_id)
{
    mPanelProfile->showPick(pick_id);
}

bool LLFloaterProfile::isPickTabSelected()
{
    return mPanelProfile->isPickTabSelected();
}

void LLFloaterProfile::refreshName()
{
    if (!mNameCallbackConnection.connected())
    {
        mNameCallbackConnection = LLAvatarNameCache::get(mAvatarId, boost::bind(&LLFloaterProfile::onAvatarNameCache, this, _1, _2));
    }

    if (mPanelProfile->mPanelSecondlife)
    {
        mPanelProfile->mPanelSecondlife->refreshName();
    }
}

void LLFloaterProfile::showClassified(const LLUUID& classified_id, bool edit)
{
    mPanelProfile->showClassified(classified_id, edit);
}

void LLFloaterProfile::createClassified()
{
    mPanelProfile->createClassified();
}

void LLFloaterProfile::onAvatarNameCache(const LLUUID& agent_id, const LLAvatarName& av_name)
{
    mNameCallbackConnection.disconnect();
    setTitle(av_name.getCompleteName());
}

void LLFloaterProfile::closeFloater()
{
    if (mClosed)
    {
        return;
    }
    mClosed = true;
    LLSD message;
    message["kind"] = "close";
    message["id"] = mAvatarId;
    cf::uimodel::publish(CHANNEL, message);
}

void LLFloaterProfile::publishEvent(const LLSD& event)
{
    mEvents.append(event);
    touch();
}

LLSD LLFloaterProfile::getState() const
{
    LLSD s;
    s["id"] = mAvatarId;
    s["self"] = (mAvatarId == gAgentID);
    s["title"] = mTitle;
    if (mPanelProfile->mPanelSecondlife)
    {
        s["secondlife"] = mPanelProfile->mPanelSecondlife->getState();
        s["web"] = mPanelProfile->mPanelWeb->getState();
        s["picks"] = mPanelProfile->mPanelPicks->getState();
        s["classifieds"] = mPanelProfile->mPanelClassifieds->getState();
        s["firstlife"] = mPanelProfile->mPanelFirstlife->getState();
        s["notes"] = mPanelProfile->mPanelNotes->getState();
        LLFloaterProfilePermissions* perms = mPanelProfile->mPanelSecondlife->getPermissions();
        s["permissions"] = perms ? perms->getState() : LLSD().with("open", false);
    }
    return s;
}

void LLFloaterProfile::publish()
{
    if (mClosed)
    {
        return;
    }
    if (mOpenPending)
    {
        LLSD message;
        message["kind"] = "open";
        message["id"] = mAvatarId;
        message["self"] = (mAvatarId == gAgentID);
        message["focus"] = mOpenFocus;
        cf::uimodel::publish(CHANNEL, message);
        mOpenPending = false;
        mOpenFocus = false;
        mChanged = true;
    }
    if (mChanged)
    {
        mChanged = false;
        LLSD message = getState();
        message["kind"] = "state";
        cf::uimodel::publish(CHANNEL, message);
    }
    if (mEvents.size() > 0)
    {
        LLSD events = mEvents;
        mEvents = LLSD::emptyArray();
        for (const LLSD& event : llsd::inArray(events))
        {
            LLSD message = event;
            message["kind"] = "event";
            message["id"] = mAvatarId;
            cf::uimodel::publish(CHANNEL, message);
        }
    }
}

void LLFloaterProfile::onAction(const LLSD& in)
{
    const std::string action = in["action"].asString();
    LLPanelProfile* panel = mPanelProfile;
    if (!panel || !panel->mPanelSecondlife)
    {
        return;
    }
    LLPanelProfileSecondLife* sl = panel->mPanelSecondlife.get();
    if (action == "close")
    {
        onClickCloseBtn(false);
    }
    else if (action == "load_tab_data")
    {
        panel->onTabChange(in["tab"].asString());   // the tab's updateData (each requests once)
    }
    else if (action == "edit")
    {
        const std::string field = in["field"].asString();
        const std::string text = in["text"].asString();
        if (field == "sl_about")            sl->editDescription(text);
        else if (field == "fl_about")       panel->mPanelFirstlife->editDescription(text);
        else if (field == "notes")          panel->mPanelNotes->editNotes(text);
        else if (field == "pick_name" || field == "pick_desc")
        {
            if (LLPanelProfilePick* pick = panel->mPanelPicks->findPick(in["key"].asInteger()))
            {
                if (field == "pick_name") pick->onPickNameChanged(text);
                else                      pick->onPickDescChanged(text);
            }
        }
        else if (field == "classified_name" || field == "classified_desc")
        {
            if (LLPanelProfileClassified* classified = panel->mPanelClassifieds->findClassified(in["key"].asInteger()))
            {
                if (field == "classified_name") classified->editName(text);
                else                            classified->editDesc(text);
            }
        }
    }
    else if (action == "save" || action == "discard")
    {
        const std::string field = in["field"].asString();
        const bool save = action == "save";
        if (field == "sl_about")        save ? sl->onSaveDescriptionChanges() : sl->onDiscardDescriptionChanges();
        else if (field == "fl_about")   save ? panel->mPanelFirstlife->onSaveDescriptionChanges() : panel->mPanelFirstlife->onDiscardDescriptionChanges();
        else if (field == "notes")      save ? panel->mPanelNotes->onSaveNotesChanges() : panel->mPanelNotes->onDiscardNotesChanges();
    }
    else if (action == "show_in_search")
    {
        sl->setShowInSearch(in["value"].asBoolean());
    }
    else if (action == "hide_age")
    {
        sl->setHideAgeChecked(in["value"].asBoolean());
    }
    else if (action == "command")
    {
        sl->onCommitMenu(in["item"]);
    }
    else if (action == "menu_query")
    {
        LLSD reply;
        reply["kind"] = "menu_state";
        reply["id"] = mAvatarId;
        reply["request"] = in["request"];
        LLSD items;
        for (const LLSD& item : llsd::inArray(in["items"]))
        {
            items[item.asString()] = LLSD().with("enabled", sl->onEnableMenu(item)).with("checked", sl->onCheckMenu(item));
        }
        reply["items"] = items;
        cf::uimodel::publish(CHANNEL, reply);
    }
    else if (action == "group")
    {
        sl->openGroupProfile(in["group_id"].asUUID(), in["name"].asString());
    }
    else if (action == "firstlife")
    {
        const std::string what = in["what"].asString();
        if (what == "upload_photo")         panel->mPanelFirstlife->onUploadPhoto();
        else if (what == "change_photo")    panel->mPanelFirstlife->onChangePhoto();
        else if (what == "remove_photo")    panel->mPanelFirstlife->onRemovePhoto();
        else if (what == "preview")         panel->mPanelFirstlife->onClickPreview();
    }
    else if (action == "permissions")
    {
        const std::string what = in["what"].asString();
        if (what == "open")
        {
            sl->onShowAgentPermissionsDialog();
        }
        else if (LLFloaterProfilePermissions* perms = sl->getPermissions())
        {
            perms->onAction(what, in["value"]);
        }
    }
    else if (action == "pick")
    {
        const std::string what = in["what"].asString();
        LLPanelProfilePicks* picks = panel->mPanelPicks.get();
        LLPanelProfilePick* pick = picks->findPick(in["key"].asInteger());
        if (what == "new")                          picks->onClickNewBtn();
        else if (what == "delete")                  picks->onClickDelete(pick);  // key: the pick the window shows
        else if (what == "save" && pick)            pick->onClickSave();
        else if (what == "cancel" && pick)          pick->onClickCancel();
        else if (what == "set_location" && pick)    pick->onClickSetLocation();
        else if (what == "teleport" && pick)        pick->onClickTeleport();
        else if (what == "map" && pick)             pick->onClickMap();
        else if (what == "preview" && pick)         pick->onClickPreview();
    }
    else if (action == "classified")
    {
        const std::string what = in["what"].asString();
        LLPanelProfileClassifieds* classifieds = panel->mPanelClassifieds.get();
        LLPanelProfileClassified* classified = classifieds->findClassified(in["key"].asInteger());
        if (what == "new")                              classifieds->onClickNewBtn();
        else if (what == "delete")                      classifieds->onClickDelete(classified);
        else if (what == "edit" && classified)          classified->onEditClick();
        else if (what == "save" && classified)          classified->onSaveClick();
        else if (what == "publish" && classified)       classified->onPublishFloaterPublishClicked(in["price"].asInteger());
        else if (what == "cancel" && classified)        classified->onCancelClick();
        else if (what == "set_location" && classified)  classified->onSetLocationClick();
        else if (what == "teleport" && classified)      classified->onTeleportClick();
        else if (what == "map" && classified)           classified->onMapClick();
        else if (what == "category" && classified)      classified->editCategory(in["value"].asInteger());
        else if (what == "content_type" && classified)  classified->editContentType(in["value"].asInteger());
        else if (what == "auto_renew" && classified)    classified->editAutoRenew(in["value"].asBoolean());
    }
    else if (action == "web")
    {
        if (in["what"].asString() == "open")
        {
            panel->mPanelWeb->openExternal();
        }
    }
}

// ---- the channel ------------------------------------------------------------------------------------------------

namespace
{
    void flush()
    {
        for (auto it = sFloaters.begin(); it != sFloaters.end(); )
        {
            LLFloaterProfile* floater = it->second.get();
            if (floater->isDead())
            {
                it = sFloaters.erase(it);   // closed during the frame: destroyed now
                continue;
            }
            floater->collectDead();
            floater->publish();
            ++it;
        }
    }

    void onAction(const LLSD& in)
    {
        const std::string action = in["action"].asString();
        if (action == "refresh")
        {
            for (auto& entry : sFloaters)
            {
                if (!entry.second->isDead())
                {
                    entry.second->setOpenPending(false);
                }
            }
            return;
        }
        if (LLFloaterProfile* floater = findProfile(in["id"].asUUID()))
        {
            floater->onAction(in);
        }
    }
}

void show(const LLUUID& avatar_id)
{
    showProfileInstance(avatar_id);
}

void showPicks(const LLUUID& avatar_id)
{
    if (LLFloaterProfile* floater = showProfileInstance(avatar_id))
    {
        floater->showPick();
    }
}

void showPick(const LLUUID& avatar_id, const LLUUID& pick_id)
{
    if (LLFloaterProfile* floater = showProfileInstance(avatar_id))
    {
        floater->showPick(pick_id);
    }
}

void createPick(const LLPickData& data)
{
    if (LLFloaterProfile* floater = showProfileInstance(gAgent.getID()))
    {
        floater->createPick(data);
    }
}

bool isPickTabSelected(const LLUUID& avatar_id)
{
    LLFloaterProfile* floater = findProfile(avatar_id);
    return floater && floater->isPickTabSelected();
}

void showClassifieds(const LLUUID& avatar_id)
{
    if (LLFloaterProfile* floater = showProfileInstance(avatar_id))
    {
        floater->showClassified();
    }
}

void showClassified(const LLUUID& avatar_id, const LLUUID& classified_id, bool edit)
{
    if (LLFloaterProfile* floater = showProfileInstance(avatar_id))
    {
        floater->showClassified(classified_id, edit);
    }
}

void createClassified()
{
    if (LLFloaterProfile* floater = showProfileInstance(gAgent.getID()))
    {
        floater->createClassified();
    }
}

bool profileVisible(const LLUUID& avatar_id)
{
    LLFloaterProfile* floater = findProfile(avatar_id);
    return floater && floater->isShown();
}

void hide(const LLUUID& avatar_id)
{
    if (LLFloaterProfile* floater = findProfile(avatar_id))
    {
        floater->closeFloater();
    }
}

void refreshName(const LLUUID& avatar_id)
{
    if (LLFloaterProfile* floater = findProfile(avatar_id))
    {
        floater->refreshName();
    }
}

bool isRendererWindow(const std::string& floater_name)
{
    return floater_name == "profile";
}

void showWindow(const std::string& floater_name, const LLSD& key)
{
    if (floater_name == "profile")
    {
        show(key.has("id") ? key["id"].asUUID() : key.asUUID());
    }
}

void hideWindow(const std::string& floater_name, const LLSD& key)
{
    if (floater_name == "profile")
    {
        hide(key.has("id") ? key["id"].asUUID() : key.asUUID());
    }
}

bool windowVisible(const std::string& floater_name, const LLSD& key)
{
    return floater_name == "profile" && profileVisible(key.has("id") ? key["id"].asUUID() : key.asUUID());
}

void init()
{
    static bool sDone = false;
    if (sDone)
    {
        return;
    }
    sDone = true;
    uimodel::registerHandler(CHANNEL, &onAction);
    uimodel::registerFlush(&flush);
}

void logout()
{
    // Firestorm's floaters end with its process (app_quitting: no unsaved-changes question); the library outlives
    // the session, so every profile closes at logout
    sFloaters.clear();
    LLSD message;
    message["kind"] = "reset";
    uimodel::publish(CHANNEL, message);
}

// libcrystalfrost: LLPanelProfileClassified's click-through counts for the search window (port/fsfloatersearch.cpp:
// FSDispatchClassifiedClickThrough and the SearchStatRequest reply)
void classifiedSetClickThrough(const LLUUID& classified_id, S32 teleport, S32 map, S32 profile, bool from_new_table)
{
    LLPanelProfileClassified::setClickThrough(classified_id, teleport, map, profile, from_new_table);
}

void classifiedSearchStatResponse(const LLUUID& classified_id, const LLSD& result)
{
    LLPanelProfileClassified::handleSearchStatResponse(classified_id, result);
}

void test(const LLSD& in)
{
    // {"op":"profile_test","what":"open","id":<uuid>}: LLAvatarActions::showProfile(id)
    // {"op":"profile_test","what":"properties","id":<uuid>, ...}: an AgentProfile reply for that avatar
    //     (LLAvatarPropertiesProcessor's notifyObservers with APT_PROPERTIES), fields as the capability's
    //     ("sl_about_text", "fl_about_text", "notes", "born_on" ...: see requestAvatarPropertiesCoro); a headless
    //     run has no region, so this stands in for the server
    const std::string what = in["what"].asString();
    const LLUUID id = in["id"].asUUID();
    if (what == "open")
    {
        LLAvatarActions::showProfile(id);
    }
    else if (what == "properties")
    {
        LLAvatarData avatar_data;
        avatar_data.agent_id = gAgentID;
        avatar_data.avatar_id = id;
        avatar_data.image_id = in["sl_image_id"].asUUID();
        avatar_data.fl_image_id = in["fl_image_id"].asUUID();
        avatar_data.partner_id = in["partner_id"].asUUID();
        avatar_data.about_text = in["sl_about_text"].asString();
        avatar_data.fl_about_text = in["fl_about_text"].asString();
        avatar_data.born_on = LLDate(in["member_since"].asString());
        avatar_data.profile_url = in["home_page"].asString();
        avatar_data.customer_type = in["customer_type"].asString();
        avatar_data.caption_index = 0;
        avatar_data.flags = in["online"].asBoolean() ? AVATAR_ONLINE : 0;
        avatar_data.hide_age = in["hide_age"].asBoolean();
        avatar_data.notes = in["notes"].asString();
        avatar_data.allow_publish = in["allow_publish"].asBoolean();
        for (const LLSD& group : llsd::inArray(in["groups"]))
        {
            LLAvatarData::LLGroupData group_data;
            group_data.group_powers = 0;
            group_data.accept_notices = false;
            group_data.group_id = group["id"].asUUID();
            group_data.group_name = group["name"].asString();
            avatar_data.group_list.push_back(group_data);
        }
        for (const LLSD& pick : llsd::inArray(in["picks"]))
        {
            avatar_data.picks_list.emplace_back(pick["id"].asUUID(), pick["name"].asString());
        }
        // LLAvatarPropertiesProcessor::notifyObservers is protected: the observers of the open profile get it as
        // the processor would hand it to them
        if (LLFloaterProfile* floater = findProfile(id))
        {
            LLPanelProfile* panel = floater->mPanelProfile;
            panel->mPanelSecondlife->processProperties(&avatar_data, APT_PROPERTIES);
            panel->mPanelPicks->processProperties(&avatar_data, APT_PROPERTIES);
            panel->mPanelFirstlife->processProperties(&avatar_data, APT_PROPERTIES);
            panel->mPanelNotes->processProperties(&avatar_data, APT_PROPERTIES);
        }
    }
}

} // namespace profile
} // namespace cf
