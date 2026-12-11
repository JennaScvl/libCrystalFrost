/**
 * libcrystalfrost seam standing in for newview/llagent.cpp and llagentdata.cpp
 * (see seams/llagent.h).
 *
 * This library is derived from the Firestorm viewer and is licensed under
 * the GNU Lesser General Public License, version 2.1.
 */
#include "llviewerprecompiledheaders.h"
#include "llagent.h"
#include "llfloatertools.h"     // gFloaterTools
#include "llregionhandle.h"     // the home location (from_region_handle)
#include "llchannelmanager.h"
#include "llimview.h"
#include "llsky.h"
#include "llvosky.h"
#include "llcorehttputil.h"
#include "llappcorehttp.h"
#include "llfloaterpreference.h"
#include "llagentaccess.h"
#include "lltool.h"
#include "llselectmgr.h"
#include "llcallingcard.h"
#include "llviewerwindow.h"
#include "llviewermenu.h"
#include "lltoolbarview.h"
#include "llconsole.h"
#include "llfocusmgr.h"
#include "llfloater.h"
#include "llui.h"
#include "aoengine.h"
#include "llmorphview.h"
#include "llfloatercamera.h"
#include "llfloaterreg.h"
#include "llviewerjoystick.h"
#include "lltoolpie.h"
#include "lltoolmgr.h"
#include "llworld.h"
#include "llparcel.h"
#include "llviewerparcelmgr.h"
#include "llviewermessage.h"
#include "lluiusage.h"
#include "llnotificationsutil.h"
#include "llmoveview.h"
#include "llnavigationbar.h"     // libcrystalfrost: port/llnavigationbar.cpp (the navigation bar)
#include "lljoystickbutton.h"
#include "llfirstuse.h"
#include "rlvactions.h"
#include "rlvhandler.h"
#include "llstartup.h"
#include "roles_constants.h"
#include "llviewercontrol.h"
#include "llviewerobjectlist.h"
#include "llviewernetwork.h"
#include "llagentwearables.h"   // [Legacy Bake] sendAgentSetAppearance()
#include "llviewervisualparam.h"
#include "llavatarappearancedefines.h"
#include "llagentbenefits.h"
#include "fsnearbychathub.h"

#include "llagentcamera.h"
#include "llanimationstates.h"
#include "llappviewer.h"        // gDisconnected, getAppCoreHttp()
#include "lldrawable.h"
#include "llmotion.h"
#include "llviewerregion.h"
#include "llvoavatarself.h"
#include "message.h"
#include "llgroupactions.h"
#include "llgroupmgr.h"
#include "llhttpnode.h"
#include "llsdutil.h"
#include "cf_renderer_camera.h"   // libcrystalfrost: the renderer camera (cf_set_camera_control(2))
// the teleports and setRegion() (llagent.cpp)
#include "fsfloaternearbychat.h"
#include "fslslbridge.h"
#include "llagentui.h"
#include "llchat.h"
#include "llenvironment.h"
#include "lllandmark.h"
#include "lllandmarklist.h"
#include "llslurl.h"
#include "llteleportflags.h"
#include "lluictrlfactory.h"
#include "lluiusage.h"
#include "llurlentry.h"
#include "llviewercamera.h"
#include "llviewerdisplay.h"    // gTeleportDisplay, gTeleportDisplayTimer, gSavedDrawDistance, gLastDrawDistanceStep
#include "llviewermediafocus.h"
#include "llvoiceclient.h"
#include "llvoicechannel.h"
#include "llxmlnode.h"
#include "NACLantispam.h"
#include "rlvcommon.h"
#include "rlvhandler.h"
#include "rlvhelper.h"
#include "../../client/cf_teleport_bridge.h"   // libcrystalfrost: the C# teleport code
#include <iomanip>

// llagentdata.cpp
LLUUID gAgentID;
std::string gAgentUsername;     // llagentdata.cpp
LLUUID gAgentSessionID;

// llagent.cpp
LLAgent gAgent;

const U8 AGENT_STATE_TYPING =   0x04;
const U8 AGENT_STATE_EDITING =  0x10;
const F32 LLAgent::TYPING_TIMEOUT_SECS = 5.f;

// llagent.cpp, verbatim
const F32 AUTOPILOT_HEIGHT_ADJUST_DISTANCE = 8.f;           // meters
const F32 AUTOPILOT_MIN_TARGET_HEIGHT_OFF_GROUND = 1.f; // meters
const F32 AUTOPILOT_MAX_TIME_NO_PROGRESS_WALK = 1.5f;       // seconds
const F32 AUTOPILOT_MAX_TIME_NO_PROGRESS_FLY = 2.5f;        // seconds. Flying is less presize, needs a bit more time

const F32 MAX_VELOCITY_AUTO_LAND_SQUARED = 4.f * 4.f;
const F64 CHAT_AGE_FAST_RATE = 3.0;

// fidget constants
const F32 MIN_FIDGET_TIME = 8.f; // seconds
const F32 MAX_FIDGET_TIME = 20.f; // seconds

LLAgent::LLAgent()
:   mTeleportSourceSLURL(new LLSLURL),     // llagent.cpp, verbatim (never deleted: the agent lives as long as the library)
    mFirstLogin(false),
    mGroupID(),
    mRegionp(NULL),
    mAgentOriginGlobal(),
    mTeleportState(TELEPORT_NONE),
    mGodLevel(GOD_NOT),
    mAgentAccess(new LLAgentAccess(gSavedSettings)),   // llagent.cpp, verbatim
    mFrameAgent(),
    mControlFlags(0x00000000),
    mIsDoNotDisturb(false),
    mShowAvatar(true),
    mOutfitChosen(false),
    mFSAreaSearchActive(false),
    mNearChatRadius(CHAT_NORMAL_RADIUS / 2.f),
    mRenderState(0)
{
    // llagent.cpp LLAgent::LLAgent(), verbatim
    for (U32 i = 0; i < TOTAL_CONTROLS; i++)
    {
        mControlsTakenCount[i] = 0;
        mControlsTakenPassedOnCount[i] = 0;
    }

    mMoveTimer.stop();
}

// llagent.cpp, verbatim
class LLAgentFriendObserver : public LLFriendObserver
{
public:
    LLAgentFriendObserver() {}
    virtual ~LLAgentFriendObserver() {}
    virtual void changed(U32 mask);
};

void LLAgentFriendObserver::changed(U32 mask)
{
    // if there's a change we're interested in.
    if((mask & (LLFriendObserver::POWERS)) != 0)
    {
        gAgent.friendsChanged();
    }
}

// llagent.cpp LLAgent::init(), the movement part, the autorespond and reject modes and the teleport callbacks
// verbatim. CF-PORT-NEXT(agent): SlowMotionAnimation, PreferredMaturity (the maturity preference's server sync)
// and the HTTP policy (getAgentPolicy() asks for it).
void LLAgent::init()
{
    mMoveTimer.start();

    *mEffectColor = LLUIColorTable::instance().getColor("EffectColor");   // llagent.cpp init(), verbatim

    bool is_flying = gSavedSettings.getBOOL("FlyingAtExit");
    if(is_flying)
    {
        setFlying(is_flying);
    }

    mIgnorePrejump = gSavedSettings.getBOOL("FSIgnoreFinishAnimation");
    gSavedSettings.getControl("FSIgnoreFinishAnimation")->getSignal()->connect(boost::bind(&LLAgent::updateIgnorePrejump, this, _2));
    mAlwaysFly = gSavedSettings.getBOOL("FSAlwaysFly");
    gSavedSettings.getControl("FSAlwaysFly")->getSignal()->connect(boost::bind(&LLAgent::updateFSAlwaysFly, this, _2));
    selectAutorespond(gSavedPerAccountSettings.getBOOL("FSAutorespondMode"));
    selectAutorespondNonFriends(gSavedPerAccountSettings.getBOOL("FSAutorespondNonFriendsMode"));
    selectRejectTeleportOffers(gSavedPerAccountSettings.getBOOL("FSRejectTeleportOffersMode")); // <FS:PP> FIRE-1245: Option to block/reject teleport offers
    selectRejectFriendshipRequests(gSavedPerAccountSettings.getBOOL("FSRejectFriendshipRequestsMode")); // <FS:PP> FIRE-15233: Automatic friendship request refusal
    selectRejectAllGroupInvites(gSavedPerAccountSettings.getBOOL("FSRejectAllGroupInvitesMode")); // <FS:PP> Option to block/reject all group invites

    if (!mTeleportFinishedSlot.connected())
    {
        mTeleportFinishedSlot = LLViewerParcelMgr::getInstance()->setTeleportFinishedCallback(boost::bind(&LLAgent::handleTeleportFinished, this));
    }
    if (!mTeleportFailedSlot.connected())
    {
        mTeleportFailedSlot = LLViewerParcelMgr::getInstance()->setTeleportFailedCallback(boost::bind(&LLAgent::handleTeleportFailed, this));
    }

    mInitialized = true;    // llagent.cpp LLAgent::init(), verbatim
}

// llagent.cpp LLAgent::cleanup(), the teleport part: mTeleportRequest = NULL; mTeleportCanceled = NULL; (libcrystalfrost:
// the slots stay connected, as init() runs once per process here; the teleport state and message are the session's
// logout resets)
void LLAgent::cleanupTeleport()
{
    // CF-CUT(TELEPORT-CS): moved to C# (unity/Runtime/Teleport/LLAgentTeleport.cs): mTeleportRequest = NULL;
    // mTeleportCanceled = NULL; mIsMaturityRatingChangingDuringTeleport (the C# gets {"op":"cleanup"})
    cf::teleport_bridge::request("{\"op\":\"cleanup\"}", false);
    mTeleportState = TELEPORT_NONE;
    mTeleportMessage.clear();
    mbTeleportKeepsLookAt = false;
    mTPNeedsNeabyChatSeparator = false;
}

// llagent.cpp, verbatim but for the marked cuts
void LLAgent::setRegion(LLViewerRegion *regionp)
{
    // libcrystalfrost: LLAgent::cleanup()'s mRegionp = NULL (the session's logout; Firestorm's setRegion() never takes
    // NULL), and the region-changed signal the session's region removal relied on (LLControlAvatar listens).
    if (!regionp)
    {
        const bool changed = mRegionp != NULL;
        mRegionp = NULL;
        if (changed)
        {
            mRegionChangedSignal();
        }
        return;
    }

    llassert(regionp);
    if (mRegionp != regionp)
    {

        LL_INFOS("AgentLocation","Teleport") << "Moving agent into region: handle " << regionp->getHandle()
                                             << " id " << regionp->getRegionID()
                                             << " name " << regionp->getName()
                                             << " previous region "
                                             << (mRegionp ? mRegionp->getRegionID() : LLUUID::null)
                                             << LL_ENDL;
        if (mRegionp)
        {
            // NaCl - Antispam Registry clear anti-spam queues when changing regions
            NACLAntiSpamRegistry::instance().purgeAllQueues();
            // NaCl End

            // We've changed regions, we're now going to change our agent coordinate frame.
            mAgentOriginGlobal = regionp->getOriginGlobal();
            LLVector3d agent_offset_global = mRegionp->getOriginGlobal();

            LLVector3 delta;
            delta.setVec(regionp->getOriginGlobal() - mRegionp->getOriginGlobal());

            setPositionAgent(getPositionAgent() - delta);

            LLVector3 camera_position_agent = LLViewerCamera::getInstance()->getOrigin();
            LLViewerCamera::getInstance()->setOrigin(camera_position_agent - delta);

            // Update all of the regions.
            LLWorld::getInstance()->updateAgentOffset(agent_offset_global);

            // Hack to keep sky in the agent's region, otherwise it may get deleted - DJS 08/02/02
            // *TODO: possibly refactor into gSky->setAgentRegion(regionp)? -Brad
            if (gSky.mVOSkyp)
            {
                gSky.mVOSkyp->setRegion(regionp);
            }

            if (regionp->capabilitiesReceived())
            {
                // CF-CUT(MISC): regionp->requestSimulatorFeatures(); (the session requests a region's simulator
                //               features when its capabilities arrive, client/cf_session.cpp)
                // CF-PORT-NEXT(NAMES): LLAppViewer::instance()->updateNameLookupUrl(regionp);
                // <FS:Beq> move the interestlist update to a place where it is safe.
                // CF-PORT-NEXT(agent): the 360 interest list mode (getInterestListMode() / changeInterestListMode(),
                //                      capabilityReceivedCallback) is not ported
                // </FS:Beq>
            }
            else
            {
                // CF-PORT-NEXT(agent): regionp->setCapabilitiesReceivedCallback(LLAgent::capabilityReceivedCallback);
                //                      (the 360 interest list mode)
            }
        }
        else
        {
            // First time initialization.
            // We've changed regions, we're now going to change our agent coordinate frame.
            mAgentOriginGlobal = regionp->getOriginGlobal();

            LLVector3 delta;
            delta.setVec(regionp->getOriginGlobal());

            setPositionAgent(getPositionAgent() - delta);
            LLVector3 camera_position_agent = LLViewerCamera::getInstance()->getOrigin();
            LLViewerCamera::getInstance()->setOrigin(camera_position_agent - delta);

            // Update all of the regions.
            LLWorld::getInstance()->updateAgentOffset(mAgentOriginGlobal);

            // CF-PORT-NEXT(NAMES): LLAppViewer::instance()->updateNameLookupUrl(regionp), now or when the region's
            //                      capabilities arrive (see client/cf_session.cpp initNameCache)
        }

        // Pass new region along to metrics components that care about this level of detail.
        // CF-CUT(STATS): LLAppViewer::metricsUpdateRegion(regionp->getHandle());
    }

    mRegionp = regionp;

    // TODO - most of what follows probably should be moved into callbacks

    // Pass the region host to LLUrlEntryParcel to resolve parcel name
    // with a server request.
    LLUrlEntryParcel::setRegionHost(getRegionHost());

    // Must shift hole-covering water object locations because local
    // coordinate frame changed.
    // CF-CUT(GL): LLWorld::getInstance()->updateWaterObjects(); (water is the renderer's)

    // keep a list of regions we've been too
    // this is just an interesting stat, logged at the dataserver
    // we could trake this at the dataserver side, but that's harder
    // CF-CUT(STATS): mRegionsVisited.insert(regionp->getHandle());

    LLSelectMgr::getInstance()->updateSelectionCenter();

//  LLFloaterMove::sUpdateFlyingStatus();
// [RLVa:KB] - Checked: 2011-05-27 (RLVa-1.4.0a) | Added: RLVa-1.4.0a
    LLFloaterMove::sUpdateMovementStatus();
// [/RLVa:KB]

    // <FS:Ansariel> [Legacy Bake]
    // CF-PORT-NEXT(agent): handleServerBakeRegionTransition() (legacy bakes; server-bake grids never need it)
    // </FS:Ansariel> [Legacy Bake]

    // <FS:Zi> Run Prio 0 default bento pose in the background to fix splayed hands, open mouths, etc.
    if (gSavedSettings.getBOOL("FSPlayDefaultBentoAnimation"))
    {
        sendAnimationRequest(ANIM_AGENT_BENTO_IDLE, ANIM_REQUEST_START);
    }
    // </FS:Zi>

    LL_DEBUGS("AgentLocation") << "Calling RegionChanged callbacks" << LL_ENDL;
    mRegionChangedSignal();
}

// verbatim
LLViewerRegion *LLAgent::getRegion() const
{
    return mRegionp;
}

// verbatim
LLVector3 LLAgent::getPosAgentFromGlobal(const LLVector3d &pos_global) const
{
    LLVector3 pos_agent;
    pos_agent.setVec(pos_global - mAgentOriginGlobal);
    return pos_agent;
}

// verbatim
LLVector3d LLAgent::getPosGlobalFromAgent(const LLVector3 &pos_agent) const
{
    LLVector3d pos_agent_d;
    pos_agent_d.setVec(pos_agent);
    return pos_agent_d + mAgentOriginGlobal;
}

bool LLAgent::isGodlike() const
{
    // LLAgentAccess::isGodlike() without the admin-menu override (no UI)
    return mGodLevel > GOD_NOT;
}

bool LLAgent::isGodlikeWithoutAdminMenuFakery() const
{
    // LLAgentAccess::isGodlikeWithoutAdminMenuFakery(): mGodLevel > GOD_NOT
    return mGodLevel > GOD_NOT;
}

// verbatim
bool LLAgent::isInGroup(const LLUUID& group_id, bool ignore_god_mode /* false */) const
{
    if (!ignore_god_mode && isGodlike())
        return true;

    auto count = mGroups.size();
    for(size_t i = 0; i < count; ++i)
    {
        if(mGroups[i].mID == group_id)
        {
            return true;
        }
    }
    return false;
}

// verbatim
bool LLAgent::requestPostCapability(const std::string &capName, LLSD &postData, httpCallback_t cbSuccess, httpCallback_t cbFailure)
{
    if (getRegion())
    {
        return getRegion()->requestPostCapability(capName, postData, cbSuccess, cbFailure);
    }
    return false;
}

LLCore::HttpRequest::policy_t LLAgent::getAgentPolicy() const
{
    // Firestorm: mHttpPolicy = LLAppViewer::instance()->getAppCoreHttp().getPolicy(LLAppCoreHttp::AP_AGENT) (LLAgent::init)
    return LLAppViewer::instance()->getAppCoreHttp().getPolicy(LLAppCoreHttp::AP_AGENT);
}

// verbatim
void LLAgent::resetAxes()
{
    mFrameAgent.resetAxes();
}

// verbatim
boost::signals2::connection LLAgent::addRegionChangedCallback(const region_changed_signal_t::slot_type& cb)
{
    return mRegionChangedSignal.connect(cb);
}

// verbatim
void LLAgent::removeRegionChangedCallback(boost::signals2::connection callback)
{
    mRegionChangedSignal.disconnect(callback);
}

// verbatim
LLHost LLAgent::getRegionHost() const
{
    if (mRegionp)
    {
        return mRegionp->getHost();
    }
    else
    {
        return LLHost();
    }
}

// verbatim
std::string LLAgent::getRegionCapability(const std::string &name)
{
    if (!mRegionp)
        return std::string();

    return mRegionp->getCapability(name);
}

// verbatim
bool LLAgent::needsRenderAvatar()
{
//  if (gAgentCamera.cameraMouselook() && !LLVOAvatar::sVisibleInFirstPerson)
// [RLVa:KB] - Checked: RLVa-2.0.2
    if ( (gAgentCamera.cameraMouselook() && !LLVOAvatar::sVisibleInFirstPerson) || (gRlvHandler.hasBehaviour(RLV_BHVR_SHOWSELF)) )
// [/RLVa:KB]
    {
        return false;
    }

    return mShowAvatar && mOutfitChosen;
}

// verbatim
void LLAgent::sendReliableMessage()
{
    if (gDisconnected)
    {
        LL_DEBUGS() << "Trying to send message when disconnected!" << LL_ENDL;
        return;
    }
    if (!mRegionp)
    {
        LL_DEBUGS() << "LLAgent::sendReliableMessage No region for agent yet, not sending message!" << LL_ENDL;
        return;
    }
    gMessageSystem->sendReliable(mRegionp->getHost());
}

// verbatim
void LLAgent::setPositionAgent(const LLVector3 &pos_agent)
{
    if (!pos_agent.isFinite())
    {
        LL_ERRS() << "setPositionAgent is not a number" << LL_ENDL;
    }

    if (isAgentAvatarValid() && gAgentAvatarp->getParent())
    {
        LLVector3 pos_agent_sitting;
        LLVector3d pos_agent_d;
        LLViewerObject *parent = (LLViewerObject*)gAgentAvatarp->getParent();

        pos_agent_sitting = gAgentAvatarp->getPosition() * parent->getRotation() + parent->getPositionAgent();
        pos_agent_d.setVec(pos_agent_sitting);

        mFrameAgent.setOrigin(pos_agent_sitting);
        mPositionGlobal = pos_agent_d + mAgentOriginGlobal;
    }
    else
    {
        mFrameAgent.setOrigin(pos_agent);

        LLVector3d pos_agent_d;
        pos_agent_d.setVec(pos_agent);
        mPositionGlobal = pos_agent_d + mAgentOriginGlobal;
    }

    mOnPositionChanged(mFrameAgent.getOrigin(), mPositionGlobal);
}

// verbatim
const LLVector3d &LLAgent::getPositionGlobal() const
{
    if (isAgentAvatarValid() && !gAgentAvatarp->mDrawable.isNull())
    {
        mPositionGlobal = getPosGlobalFromAgent(gAgentAvatarp->getRenderPosition());
    }
    else
    {
        mPositionGlobal = getPosGlobalFromAgent(mFrameAgent.getOrigin());
    }

    return mPositionGlobal;
}

// verbatim
const LLVector3 &LLAgent::getPositionAgent()
{
    if (isAgentAvatarValid())
    {
        if(gAgentAvatarp->mDrawable.isNull())
        {
            mFrameAgent.setOrigin(gAgentAvatarp->getPositionAgent());
        }
        else
    {
        mFrameAgent.setOrigin(gAgentAvatarp->getRenderPosition());
    }
    }

    return mFrameAgent.getOrigin();
}

// verbatim
void LLAgent::resetAxes(const LLVector3 &look_at)
{
    LLVector3   skyward = getReferenceUpVector();

    // if look_at has zero length, fail
    // if look_at and skyward are parallel, fail
    //
    // Test both of these conditions with a cross product.
    LLVector3 cross(look_at % skyward);
    if (cross.isNull())
    {
        LL_INFOS() << "LLAgent::resetAxes cross-product is zero" << LL_ENDL;
        return;
    }

    // Make sure look_at and skyward are not parallel
    // and neither are zero length
    LLVector3 left(skyward % look_at);
    LLVector3 up(look_at % left);

    mFrameAgent.setAxes(look_at, left, up);
}

// verbatim
LLVector3 LLAgent::getReferenceUpVector()
{
    // this vector is in the coordinate frame of the avatar's parent object, or the world if none
    LLVector3 up_vector = LLVector3::z_axis;
    if (isAgentAvatarValid() &&
        gAgentAvatarp->getParent() &&
        gAgentAvatarp->mDrawable.notNull())
    {
        U32 camera_mode = gAgentCamera.getCameraAnimating() ? gAgentCamera.getLastCameraMode() : gAgentCamera.getCameraMode();
        // and in third person...
        if (camera_mode == CAMERA_MODE_THIRD_PERSON)
        {
            // make the up vector point to the absolute +z axis
            up_vector = up_vector * ~((LLViewerObject*)gAgentAvatarp->getParent())->getRenderRotation();
        }
        else if (camera_mode == CAMERA_MODE_MOUSELOOK)
        {
            // make the up vector point to the avatar's +z axis
            up_vector = up_vector * gAgentAvatarp->mDrawable->getRotation();
        }
    }

    return up_vector;
}

// verbatim
void LLAgent::setControlFlags(U32 mask)
{
    mControlFlags |= mask;
}

// verbatim
void LLAgent::clearControlFlags(U32 mask)
{
    mControlFlags &= ~mask;
}

// verbatim
bool LLAgent::getFlying() const
{
    return mControlFlags & AGENT_CONTROL_FLY;
}

// llagent.cpp, verbatim
const F32 LLAgent::MIN_AFK_TIME = 10.0f;

// llagent.cpp, verbatim apart from the marked cut
void LLAgent::setAFK()
{
    if (/* CF-CUT(MISC): gNonInteractive || */ !gAgent.getRegion())
    {
        // Don't set AFK if we're not talking to a region yet.
        return;
    }

    if (!(mControlFlags & AGENT_CONTROL_AWAY))
    {
        sendAnimationRequest(ANIM_AGENT_AWAY, ANIM_REQUEST_START);
        setControlFlags(AGENT_CONTROL_AWAY | AGENT_CONTROL_STOP);
        gAwayTimer.start();

        mAFKDurationTimer.start(); // <FS:Beq/> [FIRE-37058] Keep logout duration independent of activity confirmation.

        // <FS:AO> Gsit on away, antigrief protection
        if (gSavedSettings.getBOOL("AvatarSitOnAway"))
        {
            if (isAgentAvatarValid() && !gAgentAvatarp->isSitting() && !gRlvHandler.hasBehaviour(RLV_BHVR_SIT))
            {
                gAgent.sitDown();
                gAgent.setIsAfkSitting(true);
            }
        }
        // </FS:AO>
    }
}

// llagent.cpp, verbatim
void LLAgent::clearAFK()
{
    gAwayTriggerTimer.reset();

    // Gods can sometimes get into away state (via gestures)
    // without setting the appropriate control flag. JC
    if (mControlFlags & AGENT_CONTROL_AWAY
        || (isAgentAvatarValid()
            && (gAgentAvatarp->mSignaledAnimations.find(ANIM_AGENT_AWAY) != gAgentAvatarp->mSignaledAnimations.end())))
    {
        sendAnimationRequest(ANIM_AGENT_AWAY, ANIM_REQUEST_STOP);
        clearControlFlags(AGENT_CONTROL_AWAY);

        // <FS:AO> if we sat while away, stand back up on clear
        if (gSavedSettings.getBOOL("AvatarSitOnAway"))
        {
            if (gAgent.isAfkSitting() && !gRlvHandler.hasBehaviour(RLV_BHVR_UNSIT))
            {
                gAgent.standUp();
            }
        }
        // </FS:AO>
    }

    // <FS:Ansariel> FIRE-1568: Fix sit on AFK issues (standing up when sitting before)
    gAgent.setIsAfkSitting(false);
}

// llagent.cpp, verbatim apart from the marked cut
void LLAgent::setDoNotDisturb(bool pIsDoNotDisturb)
{
    bool isDoNotDisturbSwitchedOff = (mIsDoNotDisturb && !pIsDoNotDisturb);
    mIsDoNotDisturb = pIsDoNotDisturb;
    sendAnimationRequest(ANIM_AGENT_DO_NOT_DISTURB, (pIsDoNotDisturb ? ANIM_REQUEST_START : ANIM_REQUEST_STOP));
    LLNotificationsUI::LLChannelManager::getInstance()->muteAllChannels(pIsDoNotDisturb);
    if (isDoNotDisturbSwitchedOff)
    {
        // CF-PORT-NEXT(NOTIFICATIONS): LLDoNotDisturbNotificationStorage::getInstance()->updateNotifications(); (the
        // offers held back while in Do Not Disturb)
    }
    gIMMgr->updateDNDMessageStatus();
}

// llagent.cpp, verbatim
//-----------------------------------------------------------------------------
// setAutorespond()
//-----------------------------------------------------------------------------
void LLAgent::setAutorespond()
{
    selectAutorespond(true);
}

//-----------------------------------------------------------------------------
// clearAutorespond()
//-----------------------------------------------------------------------------
void LLAgent::clearAutorespond()
{
    selectAutorespond(false);
}

//-----------------------------------------------------------------------------
// selectAutorespond()
//-----------------------------------------------------------------------------
void LLAgent::selectAutorespond(bool selected)
{
    LL_INFOS() << "Setting autorespond mode to " << selected << LL_ENDL;
    mIsAutorespond = selected;
    gSavedPerAccountSettings.setBOOL("FSAutorespondMode",selected);
    // [SJ - FIRE-2177 - Making Autorespons a simple Check in the menu again for clarity]
    //if (gAutorespondMenu)
    //{
    //  if (selected)
    //  {
    //      gAutorespondMenu->setLabel(LLTrans::getString("AvatarSetNotAutorespond"));
    //  }
    //  else
    //  {
    //      gAutorespondMenu->setLabel(LLTrans::getString("AvatarSetAutorespond"));
    //  }
    //}
}

//-----------------------------------------------------------------------------
// getAutorespond()
//-----------------------------------------------------------------------------
bool LLAgent::getAutorespond() const
{
    return mIsAutorespond;
}

//-----------------------------------------------------------------------------
// setAutorespondNonFriends()
//-----------------------------------------------------------------------------
void LLAgent::setAutorespondNonFriends()
{
    selectAutorespondNonFriends(true);
}

//-----------------------------------------------------------------------------
// clearAutorespondNonFriends()
//-----------------------------------------------------------------------------
void LLAgent::clearAutorespondNonFriends()
{
    selectAutorespondNonFriends(false);
}

//-----------------------------------------------------------------------------
// selectAutorespondNonFriends()
//-----------------------------------------------------------------------------
void LLAgent::selectAutorespondNonFriends(bool selected)
{
    LL_INFOS() << "Setting autorespond non-friends mode to " << selected << LL_ENDL;
    mIsAutorespondNonFriends = selected;
    gSavedPerAccountSettings.setBOOL("FSAutorespondNonFriendsMode",selected);
    // [SJ - FIRE-2177 - Making Autorespons a simple Check in the menu again for clarity]
    //if (gAutorespondNonFriendsMenu)
    //{
    //  if (selected)
    //  {
    //      gAutorespondNonFriendsMenu->setLabel(LLTrans::getString("AvatarSetNotAutorespondNonFriends"));
    //  }
    //  else
    //  {
    //      gAutorespondNonFriendsMenu->setLabel(LLTrans::getString("AvatarSetAutorespondNonFriends"));
    //  }
    //}
}

//-----------------------------------------------------------------------------
// getAutorespondNonFriends()
//-----------------------------------------------------------------------------
bool LLAgent::getAutorespondNonFriends() const
{
    return mIsAutorespondNonFriends;
}

// <FS:PP> FIRE-1245: Option to block/reject teleport offers

//-----------------------------------------------------------------------------
// setRejectTeleportOffers()
//-----------------------------------------------------------------------------
void LLAgent::setRejectTeleportOffers()
{
    selectRejectTeleportOffers(true);
}

//-----------------------------------------------------------------------------
// clearRejectTeleportOffers()
//-----------------------------------------------------------------------------
void LLAgent::clearRejectTeleportOffers()
{
    selectRejectTeleportOffers(false);
}

//-----------------------------------------------------------------------------
// selectRejectTeleportOffers()
//-----------------------------------------------------------------------------
void LLAgent::selectRejectTeleportOffers(bool selected)
{
    LL_INFOS() << "Setting rejecting teleport offers mode to " << selected << LL_ENDL;
    mIsRejectTeleportOffers = selected;
    gSavedPerAccountSettings.setBOOL("FSRejectTeleportOffersMode", selected);
}

//-----------------------------------------------------------------------------
// getRejectTeleportOffers()
//-----------------------------------------------------------------------------
bool LLAgent::getRejectTeleportOffers() const
{
    return mIsRejectTeleportOffers;
}

// </FS:PP> FIRE-1245: Option to block/reject teleport offers

// <FS:PP> FIRE-15233: Automatic friendship request refusal

//-----------------------------------------------------------------------------
// setRejectFriendshipRequests()
//-----------------------------------------------------------------------------
void LLAgent::setRejectFriendshipRequests()
{
    selectRejectFriendshipRequests(true);
}

//-----------------------------------------------------------------------------
// clearRejectFriendshipRequests()
//-----------------------------------------------------------------------------
void LLAgent::clearRejectFriendshipRequests()
{
    selectRejectFriendshipRequests(false);
}

//-----------------------------------------------------------------------------
// selectRejectFriendshipRequests()
//-----------------------------------------------------------------------------
void LLAgent::selectRejectFriendshipRequests(bool selected)
{
    LL_INFOS() << "Setting rejecting friendship requests mode to " << selected << LL_ENDL;
    mIsRejectFriendshipRequests = selected;
    gSavedPerAccountSettings.setBOOL("FSRejectFriendshipRequestsMode", selected);
}

//-----------------------------------------------------------------------------
// getRejectFriendshipRequests()
//-----------------------------------------------------------------------------
bool LLAgent::getRejectFriendshipRequests() const
{
    return mIsRejectFriendshipRequests;
}

// </FS:PP> FIRE-15233: Automatic friendship request refusal

// <FS:PP> Option to block/reject all group invites

//-----------------------------------------------------------------------------
// setRejectAllGroupInvites()
//-----------------------------------------------------------------------------
void LLAgent::setRejectAllGroupInvites()
{
    selectRejectAllGroupInvites(true);
}

//-----------------------------------------------------------------------------
// clearRejectAllGroupInvites()
//-----------------------------------------------------------------------------
void LLAgent::clearRejectAllGroupInvites()
{
    selectRejectAllGroupInvites(false);
}

//-----------------------------------------------------------------------------
// selectRejectAllGroupInvites()
//-----------------------------------------------------------------------------
void LLAgent::selectRejectAllGroupInvites(bool selected)
{
    LL_INFOS() << "Setting rejecting group invites mode to " << selected << LL_ENDL;
    mIsRejectAllGroupInvites = selected;
    gSavedPerAccountSettings.setBOOL("FSRejectAllGroupInvitesMode", selected);
}

//-----------------------------------------------------------------------------
// getRejectAllGroupInvites()
//-----------------------------------------------------------------------------
bool LLAgent::getRejectAllGroupInvites() const
{
    return mIsRejectAllGroupInvites;
}

// </FS:PP> Option to block/reject all group invites

// llagent.cpp, verbatim
void LLAgent::buildFullname(std::string& name) const
{
    if (gAgentAvatarp)
    {
        name = gAgentAvatarp->getFullname();
    }
}

// llagent.cpp, verbatim
F32 LLAgent::getAFKDuration() const
{
    return getAFK() ? mAFKDurationTimer.getElapsedTimeF32() : 0.f;
}

void LLAgent::fidget()
{
    // CF-PORT-NEXT(agent): Firestorm's fidget() starts random stand fidget animations on a timer
    //             (sendAnimationRequest); the session owns the agent's idle behaviour.
}

void LLAgent::stopCurrentAnimations(bool force_keep_script_perms /*= false*/)
{
    // CF-PORT-NEXT(agent): "Stop Animating Me" (stops every signaled animation, sends the AgentAnimation stops
    //             and AnimationStateReset); the session owns the agent's animation requests.
    LL_INFOS("Avatar") << "stopCurrentAnimations requested (not ported)" << LL_ENDL;
}

// verbatim
void LLAgent::sendAnimationRequest(const LLUUID &anim_id, EAnimRequest request)
{
    if (gAgentID.isNull() || anim_id.isNull() || !mRegionp)
    {
        return;
    }

    LLMessageSystem* msg = gMessageSystem;
    msg->newMessageFast(_PREHASH_AgentAnimation);
    msg->nextBlockFast(_PREHASH_AgentData);
    msg->addUUIDFast(_PREHASH_AgentID, getID());
    msg->addUUIDFast(_PREHASH_SessionID, getSessionID());

    msg->nextBlockFast(_PREHASH_AnimationList);
    msg->addUUIDFast(_PREHASH_AnimID, anim_id);
    msg->addBOOLFast(_PREHASH_StartAnim, request == ANIM_REQUEST_START);

    msg->nextBlockFast(_PREHASH_PhysicalAvatarEventList);
    msg->addBinaryDataFast(_PREHASH_TypeData, NULL, 0);
    sendReliableMessage();
}

// verbatim
void LLAgent::requestStopMotion( LLMotion* motion )
{
    // Notify all avatars that a motion has stopped.
    // This is needed to clear the animation state bits
    LLUUID anim_state = motion->getID();
    onAnimStop(motion->getID());

    // if motion is not looping, it could have stopped by running out of time
    // so we need to tell the server this
//  LL_INFOS() << "Sending stop for motion " << motion->getName() << LL_ENDL;
    sendAnimationRequest( anim_state, ANIM_REQUEST_STOP );
}

// Firestorm's onAnimStop() minus the fidget timer.
void LLAgent::onAnimStop(const LLUUID& id)
{
    // handle automatic state transitions (based on completion of animation playback)
    if (id == ANIM_AGENT_STAND)
    {
        // CF-PORT-NEXT(agent): stopFidget();
    }
    else if (id == ANIM_AGENT_AWAY)
    {
// [RLVa:KB] - Checked: 2010-05-03 (RLVa-1.2.0g) | Added: RLVa-1.1.0g
        if (!gRlvHandler.hasBehaviour(RLV_BHVR_ALLOWIDLE))
            clearAFK();
// [/RLVa:KB]
//      clearAFK();
    }
    else if (id == ANIM_AGENT_STANDUP)
    {
        // send stand up command
        setControlFlags(AGENT_CONTROL_FINISH_ANIM);

        // now trigger dusting self off animation
        if (isAgentAvatarValid() && !gAgentAvatarp->mBelowWater && rand() % 3 == 0)
            sendAnimationRequest( ANIM_AGENT_BRUSH, ANIM_REQUEST_START );
    }
    else if (id == ANIM_AGENT_PRE_JUMP || id == ANIM_AGENT_LAND || id == ANIM_AGENT_MEDIUM_LAND)
    {
        // CF-PORT-NEXT(agent): FIRE-34049 suppresses the finish on landing right after a jump input
        //             (mLastJumpInputTime, AGENT_CONTROL_UP_POS); jump input is the session's.
        const bool up_pos = (mControlFlags & AGENT_CONTROL_UP_POS) != 0;
        if (!up_pos)
        {
            setControlFlags(AGENT_CONTROL_FINISH_ANIM);
        }
    }
}

// <FS:Ansariel> [Legacy Bake]
using namespace LLAvatarAppearanceDefines;  // as upstream llagent.cpp

// llagent.cpp, verbatim (stats/rez-timing lines cut)
//static
void LLAgent::processAgentCachedTextureResponse(LLMessageSystem *mesgsys, void **user_data)
{
    gAgentQueryManager.mNumPendingQueries--;
    // CF-CUT(STATS): if (gAgentQueryManager.mNumPendingQueries == 0) selfStopPhase("fetch_texture_cache_entries");

    if (!isAgentAvatarValid() || gAgentAvatarp->isDead())
    {
        LL_WARNS() << "No avatar for user in cached texture update!" << LL_ENDL;
        return;
    }

    if (isAgentAvatarValid() && gAgentAvatarp->isEditingAppearance())
    {
        // ignore baked textures when in customize mode
        return;
    }

    S32 query_id;
    mesgsys->getS32Fast(_PREHASH_AgentData, _PREHASH_SerialNum, query_id);

    S32 num_texture_blocks = mesgsys->getNumberOfBlocksFast(_PREHASH_WearableData);


    S32 num_results = 0;
    for (S32 texture_block = 0; texture_block < num_texture_blocks; texture_block++)
    {
        LLUUID texture_id;
        U8 texture_index;

        mesgsys->getUUIDFast(_PREHASH_WearableData, _PREHASH_TextureID, texture_id, texture_block);
        mesgsys->getU8Fast(_PREHASH_WearableData, _PREHASH_TextureIndex, texture_index, texture_block);


        if ((S32)texture_index < TEX_NUM_INDICES )
        {
            const LLAvatarAppearanceDictionary::TextureEntry *texture_entry = LLAvatarAppearance::getDictionary()->getTexture((ETextureIndex)texture_index);
            if (texture_entry)
            {
                EBakedTextureIndex baked_index = texture_entry->mBakedTextureIndex;

                if (gAgentQueryManager.mActiveCacheQueries[baked_index] == query_id)
                {
                    if (texture_id.notNull())
                    {
                        //LL_INFOS() << "Received cached texture " << (U32)texture_index << ": " << texture_id << LL_ENDL;
                        gAgentAvatarp->setCachedBakedTexture((ETextureIndex)texture_index, texture_id);
                        //gAgentAvatarp->setTETexture( LLVOAvatar::sBakedTextureIndices[texture_index], texture_id );
                        gAgentQueryManager.mActiveCacheQueries[baked_index] = 0;
                        num_results++;
                    }
                    else
                    {
                        // no cache of this bake. request upload.
                        gAgentAvatarp->invalidateComposite(gAgentAvatarp->getLayerSet(baked_index),true);
                    }
                }
            }
        }
    }
    LL_INFOS() << "Received cached texture response for " << num_results << " textures." << LL_ENDL;
    gAgentAvatarp->outputRezTiming("Fetched agent wearables textures from cache. Will now load them");

    gAgentAvatarp->updateMeshTextures();

    if (gAgentQueryManager.mNumPendingQueries == 0)
    {
        // RN: not sure why composites are disabled at this point
        gAgentAvatarp->setCompositeUpdatesEnabled(true);
        gAgent.sendAgentSetAppearance();
    }
}

//-----------------------------------------------------------------------------
// sendAgentSetAppearance()
// llagent.cpp, verbatim (CF-CUT(MISC): the DebugAvatarAppearanceMessage dump, dumpSentAppearance())
//-----------------------------------------------------------------------------
void LLAgent::sendAgentSetAppearance()
{
    if (gAgentQueryManager.mNumPendingQueries > 0)
    {
        return;
    }

    if (!isAgentAvatarValid() || (getRegion() && getRegion()->getCentralBakeVersion())) return;

    // At this point we have a complete appearance to send and are in a non-baking region.
    // DRANO FIXME
    //gAgentAvatarp->setIsUsingServerBakes(false);
    S32 sb_count, host_count, both_count, neither_count;
    gAgentAvatarp->bakedTextureOriginCounts(sb_count, host_count, both_count, neither_count);
    if (both_count != 0 || neither_count != 0)
    {
        LL_WARNS() << "bad bake texture state " << sb_count << "," << host_count << "," << both_count << "," << neither_count << LL_ENDL;
    }
    if (sb_count != 0 && host_count == 0)
    {
        gAgentAvatarp->setIsUsingServerBakes(true);
    }
    else if (sb_count == 0 && host_count != 0)
    {
        gAgentAvatarp->setIsUsingServerBakes(false);
    }
    else if (sb_count + host_count > 0)
    {
        LL_WARNS() << "unclear baked texture state, not sending appearance" << LL_ENDL;
        return;
    }


    LL_DEBUGS("Avatar") << gAgentAvatarp->avString() << "TAT: Sent AgentSetAppearance: " << gAgentAvatarp->getBakedStatusForPrintout() << LL_ENDL;
    //dumpAvatarTEs( "sendAgentSetAppearance()" );

    LLMessageSystem* msg = gMessageSystem;
    msg->newMessageFast(_PREHASH_AgentSetAppearance);
    msg->nextBlockFast(_PREHASH_AgentData);
    msg->addUUIDFast(_PREHASH_AgentID, getID());
    msg->addUUIDFast(_PREHASH_SessionID, getSessionID());

    // correct for the collision tolerance (to make it look like the
    // agent is actually walking on the ground/object)
    // NOTE -- when we start correcting all of the other Havok geometry
    // to compensate for the COLLISION_TOLERANCE ugliness we will have
    // to tweak this number again

    // <FS:BEQ> Havok hover adjustment is not present on OS
    if(!LLGridManager::getInstance()->isInSecondLife())
    {
        msg->addVector3Fast(_PREHASH_Size, gAgentAvatarp->mBodySize);
    }
    else
    {
        const LLVector3 body_size = gAgentAvatarp->mBodySize + gAgentAvatarp->mAvatarOffset;
        msg->addVector3Fast(_PREHASH_Size, body_size);
    }//</FS:BEQ>

    // To guard against out of order packets
    // Note: always start by sending 1.  This resets the server's count. 0 on the server means "uninitialized"
    mAppearanceSerialNum++;
    msg->addU32Fast(_PREHASH_SerialNum, mAppearanceSerialNum );

    // is texture data current relative to wearables?
    // KLW - TAT this will probably need to check the local queue.
    bool textures_current = gAgentAvatarp->areTexturesCurrent();
    //<FS:Beq> BOM fallback legacy opensim (extended for FIRE-29903 contrib from Ubit Umarov)
    if(textures_current)
    {
        for(U8 baked_index = 0; baked_index < gAgentAvatarp->getNumBakes(); baked_index++ )
        {
            const ETextureIndex texture_index = LLAvatarAppearance::getDictionary()->bakedToLocalTextureIndex((EBakedTextureIndex)baked_index);

            // if we're not wearing a skirt, we don't need the texture to be baked
            if (texture_index == TEX_SKIRT_BAKED && !gAgentAvatarp->isWearingWearableType(LLWearableType::WT_SKIRT))
            {
                continue;
            }
            // if we're not wearing a universal
            if ( (texture_index >= TEX_LEFT_ARM_BAKED && texture_index <= TEX_AUX3_BAKED) && !gAgentAvatarp->isWearingWearableType(LLWearableType::WT_UNIVERSAL))
            {
                continue; // ignore universal that is also optional
            }
            // IMG_DEFAULT_AVATAR means not baked. 0 index should be ignored for baked textures
            if (!gAgentAvatarp->isTextureDefined(texture_index, 0))
            {
                LL_DEBUGS("Avatar") << "texture not current for baked " << (S32)baked_index << " local " << (S32)texture_index << LL_ENDL;
                textures_current = false;
                break;
            }
        }
    }
    //</FS:Beq>

    // only update cache entries if we have all our baked textures

    // FIXME DRANO need additional check for not in appearance editing
    // mode, if still using local composites need to set using local
    // composites to false, and update mesh textures.
    if (textures_current)
    {
        LL_DEBUGS("Avatar") << gAgentAvatarp->avString() << "TAT: Sending cached texture data" << LL_ENDL;
        //<FS:Beq> BOM fallback for legacy opensim
        for (U8 baked_index = 0; baked_index < gAgentAvatarp->getNumBakes(); baked_index++)
        //</FS:Beq>
        {
            bool generate_valid_hash{ true };
            if (isAgentAvatarValid() && !gAgentAvatarp->isBakedTextureFinal((LLAvatarAppearanceDefines::EBakedTextureIndex)baked_index))
            {
                generate_valid_hash = false;
                LL_DEBUGS("Avatar") << gAgentAvatarp->avString() << "Not caching baked texture upload for " << (U32)baked_index << " due to being uploaded at low resolution." << LL_ENDL;
            }
            // <FS:Beq> Exclude BAKED_SKIRT from being sent if no skirt is worn (should only reach here if it were already baked)
            if (baked_index == BAKED_SKIRT && !gAgentAvatarp->isWearingWearableType(LLWearableType::WT_SKIRT))
            {
                LL_DEBUGS("Avatar") << "Not caching baked texture for unworn skirt." << LL_ENDL;
                generate_valid_hash = false;
            }
            // </FS:Beq>

            const LLUUID hash = gAgentWearables.computeBakedTextureHash((EBakedTextureIndex) baked_index, generate_valid_hash);
            if (hash.notNull())
            {
                ETextureIndex texture_index = LLAvatarAppearance::getDictionary()->bakedToLocalTextureIndex((EBakedTextureIndex) baked_index);
                msg->nextBlockFast(_PREHASH_WearableData);
                msg->addUUIDFast(_PREHASH_CacheID, hash);
                msg->addU8Fast(_PREHASH_TextureIndex, (U8)texture_index);
            }
        }
        msg->nextBlockFast(_PREHASH_ObjectData);
        gAgentAvatarp->sendAppearanceMessage( gMessageSystem );
    }
    else
    {
        // If the textures aren't baked, send NULL for texture IDs
        // This means the baked texture IDs on the server will be untouched.
        // Once all textures are baked, another AvatarAppearance message will be sent to update the TEs
        msg->nextBlockFast(_PREHASH_ObjectData);
        gMessageSystem->addBinaryDataFast(_PREHASH_TextureEntry, NULL, 0);
    }


    for (LLViewerVisualParam* param = (LLViewerVisualParam*)gAgentAvatarp->getFirstVisualParam();
         param;
         param = (LLViewerVisualParam*)gAgentAvatarp->getNextVisualParam())
    {
        if (param->getGroup() == VISUAL_PARAM_GROUP_TWEAKABLE ||
                param->getGroup() == VISUAL_PARAM_GROUP_TRANSMIT_NOT_TWEAKABLE) // do not transmit params of group VISUAL_PARAM_GROUP_TWEAKABLE_NO_TRANSMIT
        {
            msg->nextBlockFast(_PREHASH_VisualParam );

            // We don't send the param ids.  Instead, we assume that the receiver has the same params in the same sequence.
            const F32 param_value = param->getWeight();
            const U8 new_weight = F32_to_U8(param_value, param->getMinWeight(), param->getMaxWeight());
            msg->addU8Fast(_PREHASH_ParamValue, new_weight );
        }
    }

    //LL_INFOS() << "Avatar XML num VisualParams transmitted = " << transmitted_params << LL_ENDL;
    sendReliableMessage();
}
// </FS:Ansariel> [Legacy Bake]

// llagent.cpp, verbatim
const bool ANIMATE = true;

// llagent.cpp, verbatim
bool LLAgent::getAFK() const
{
    return (mControlFlags & AGENT_CONTROL_AWAY) != 0;
}

// llagent.cpp, verbatim
void LLAgent::setHomePosRegion( const U64& region_handle, const LLVector3& pos_region)
{
    mHaveHomePosition = true;
    mHomeRegionHandle = region_handle;
    mHomePosRegion = pos_region;
    // <FS:PP> Show home location in the "teleport home" navbar button tooltip
    if (LLNavigationBar::instanceExists())
    {
        LLNavigationBar::getInstance()->setHomeBtnTooltip();
    }
    // </FS:PP>
}

// llagent.cpp, verbatim
bool LLAgent::getHomePosGlobal( LLVector3d* pos_global )
{
    if(!mHaveHomePosition)
    {
        return false;
    }
    F32 x = 0;
    F32 y = 0;
    from_region_handle( mHomeRegionHandle, &x, &y);
    pos_global->setVec( x + mHomePosRegion.mV[VX], y + mHomePosRegion.mV[VY], mHomePosRegion.mV[VZ] );
    return true;
}

// llagent.cpp, verbatim
bool LLAgent::isInHomeRegion()
{
    if(!mHaveHomePosition)
    {
        return false;
    }
    if (!getRegion())
    {
        return false;
    }
    if (getRegion()->getHandle() != mHomeRegionHandle)
    {
        return false;
    }
    return true;
}

//---------------------------------------------------------------------------
// Teleport (llagent.cpp, verbatim but for the marked cuts)
//---------------------------------------------------------------------------

// CF-CUT(TELEPORT-CS): moved to C# (unity/Runtime/Teleport/LLAgentTeleport.cs): class LLTeleportRequest and its
// subclasses LLTeleportRequestViaLandmark, LLTeleportRequestViaLure, LLTeleportRequestViaLocation,
// LLTeleportRequestViaLocationLookAt

// llagent.cpp, verbatim (statics)
std::map<std::string, std::string> LLAgent::sTeleportErrorMessages;
std::map<std::string, std::string> LLAgent::sTeleportProgressMessages;

// <FS:TT> Client LSL Bridge
// llagent.cpp, verbatim but for the bridge call. CF-PORT-NEXT(LSL-BRIDGE): FSLSLBridge::viewerToLSL() (the bridge
// is not ported: canUseBridge() is false, so neither function is reached)
bool LLAgent::teleportBridgeLocal(LLVector3& pos_local)
{
    std::stringstream msgstream;
    msgstream << std::setiosflags(std::ios::fixed) << std::setprecision(6);
    msgstream << pos_local.mV[VX] << ", " << pos_local.mV[VY] << ", "  << pos_local.mV[VZ];

    // CF-PORT-NEXT(LSL-BRIDGE): return FSLSLBridge::instance().viewerToLSL("llMoveToTarget|" + msgstream.str() + "|" + isLindenLabHost);
    return false;
}

bool LLAgent::teleportBridgeGlobal(const LLVector3d& pos_global)
{
    // <FS:Beq> FIRE-30534 VarRegion fixes
    // U64 region_handle = to_region_handle(pos_global);
    U64 region_handle{};
    auto regionp = getRegion();
    if(regionp)
    {
        region_handle = to_region_handle(pos_global, regionp->getOriginGlobal(), regionp->getWidth());
    }
    else
    {
        region_handle = to_region_handle(pos_global);
    }
    // </FS:Beq>
    LLVector3 pos_local = (LLVector3)(pos_global - from_region_handle(region_handle));

    return teleportBridgeLocal(pos_local);
}
// </FS:TT> Client LSL Bridge

// CF-CUT(TELEPORT-CS): moved to C# (unity/Runtime/Teleport/LLAgentTeleport.cs): teleportCore(),
// setMaturityRatingChangeDuringTeleport(), startTeleportRequest(), handleTeleportFinished/Failed's decisions,
// teleportRequest(), doTeleportViaLandmark/Lure/Location/LocationLookAt(), restoreCanceledTeleportRequest()
// The entry points below are seams: they hand the request to the C# (cf_teleport_poll_request) with what only the
// call itself knows (the RLVa command running, a loaded landmark's position, the camera's at axis).

namespace
{
    std::string json_vec3d(const LLVector3d& v)
    {
        return llformat("[%.17g,%.17g,%.17g]", v.mdV[VX], v.mdV[VY], v.mdV[VZ]);
    }

    std::string json_vec3(const LLVector3& v)
    {
        return llformat("[%.9g,%.9g,%.9g]", v.mV[VX], v.mV[VY], v.mV[VZ]);
    }

    // The RLVa state that only holds during the call (RlvUtil::isForceTp, the @tpto command running, its object).
    // ("rlv_object", "rlv_command":"tpto", "force_tp": the C#'s TeleportService request fields)
    std::string rlv_call_state()
    {
        const bool tpto = (gRlvHandler.getCurrentCommand()) &&
                          (RLV_BHVR_TPTO == gRlvHandler.getCurrentCommand()->getBehaviourType());
        std::string out;
        if (gRlvHandler.getCurrentObject().notNull())
            out += ",\"rlv_object\":\"" + gRlvHandler.getCurrentObject().asString() + "\"";
        if (tpto)
            out += ",\"rlv_command\":\"tpto\"";
        if (RlvUtil::isForceTp())
            out += ",\"force_tp\":true";
        return out;
    }
}

// llagent.cpp hasRestartableFailedTeleportRequest(): the C#'s request status
bool LLAgent::hasRestartableFailedTeleportRequest()
{
    return cf::teleport_bridge::hasRestartableFailedRequest();
}

// llagent.cpp restartFailedTeleportRequest(): enqueued to the C#
void LLAgent::restartFailedTeleportRequest()
{
    cf::teleport_bridge::request("{\"op\":\"restart_failed\"}");
}

// llagent.cpp clearTeleportRequest(): enqueued to the C# (which asks for voice_hidden and nearby_chat_separator)
void LLAgent::clearTeleportRequest()
{
    cf::teleport_bridge::request("{\"op\":\"clear\"}");
}

// llagent.cpp, verbatim
void LLAgent::sheduleTeleportIM()
{
    // is supposed to be called during teleport so we are still waiting for parcel
    mTPNeedsNeabyChatSeparator = true;
    // libcrystalfrost: the C#'s handleTeleportFinished reads its own copy of the flag
    cf::teleport_bridge::request("{\"op\":\"schedule_tp_im\"}");
}

// llagent.cpp hasPendingTeleportRequest(): the C#'s request status
bool LLAgent::hasPendingTeleportRequest()
{
    return cf::teleport_bridge::hasPendingRequest();
}

// llagent.h canRestoreCanceledTeleport(): the C#'s request status
bool LLAgent::canRestoreCanceledTeleport()
{
    return cf::teleport_bridge::canRestoreCanceled();
}

// llagent.h/.cpp isMaturityPreferenceSyncedWithServer(): mMaturityPreferenceRequestId == mMaturityPreferenceResponseId.
// CF-PORT-NEXT(agent): the maturity preference's server sync (sendMaturityPreferenceToServer and its ids) is not ported:
// no request is ever outstanding, so the ids are equal, as in Firestorm between requests.
bool LLAgent::isMaturityPreferenceSyncedWithServer() const
{
    return true;
}

// LLViewerParcelMgr's teleport finished signal: the C# runs handleTeleportFinished()
void LLAgent::handleTeleportFinished()
{
    LL_INFOS("Teleport") << "Agent handling teleport finished." << LL_ENDL;
    cf::teleport_bridge::request("{\"op\":\"teleport_finished\"}");
}

// LLViewerParcelMgr's teleport failed signal: the C# runs handleTeleportFailed()
void LLAgent::handleTeleportFailed()
{
    LL_WARNS("Teleport") << "Agent handling teleport failure!" << LL_ENDL;
    cf::teleport_bridge::request("{\"op\":\"teleport_failed\"}");
}

/*static*/
void LLAgent::addTPNearbyChatSeparator()
{
    LLViewerRegion* agent_region = gAgent.getRegion();
    LLParcel* agent_parcel = LLViewerParcelMgr::getInstance()->getAgentParcel();
    if (!agent_region || !agent_parcel)
    {
        return;
    }

    // <FS:Ansariel> [FS communication UI]
    //LLFloaterIMNearbyChat* nearby_chat = LLFloaterReg::getTypedInstance<LLFloaterIMNearbyChat>("nearby_chat");
    FSFloaterNearbyChat* nearby_chat = LLFloaterReg::findTypedInstance<FSFloaterNearbyChat>("fs_nearby_chat");
    // </FS:Ansariel> [FS communication UI]
    if (nearby_chat)
    {
        std::string location_name;
        LLAgentUI::ELocationFormat format = LLAgentUI::LOCATION_FORMAT_NO_MATURITY;

        // Might be better to provide slurl to chat
        if (!LLAgentUI::buildLocationString(location_name, format))
        {
            location_name = "Teleport to new region"; // Shouldn't happen
        }

        LLChat chat;
        chat.mFromName = location_name;
        chat.mMuted = false;
        chat.mFromID = LLUUID::null;
        chat.mSourceType = CHAT_SOURCE_TELEPORT;
        chat.mChatStyle = CHAT_STYLE_TELEPORT_SEP;
        chat.mText = "";

        LLSD args;
        args["do_not_log"] = true;
        nearby_chat->addMessage(chat, true, args);
    }
}

/*static*/
void LLAgent::onCapabilitiesReceivedAfterTeleport()
{
    if (gAgent.getRegion())
    {
        LL_DEBUGS("Teleport") << "running after capabilities received callback has been triggered, agent region "
                              << gAgent.getRegion()->getHandle()
                              << " id " << gAgent.getRegion()->getRegionID()
                              << " name " << gAgent.getRegion()->getName()
                              << LL_ENDL;
    }
    else
    {
        LL_WARNS("Teleport") << "called when agent region is null!" << LL_ENDL;
    }

    // CF-PORT-NEXT(MENUS): check_merchant_status(); (the marketplace merchant check, not ported)
}

// Landmark ID = LLUUID::null means teleport home
// llagent.cpp teleportViaLandmark(): enqueued to the C# (unity/Runtime/Teleport/LLAgentTeleport.cs)
void LLAgent::teleportViaLandmark(const LLUUID& landmark_asset_id)
{
    if (landmark_asset_id.isNull())
    {
        cf::teleport_bridge::request("{\"op\":\"home\"" + rlv_call_state() + "}");
        return;
    }
    // doTeleportViaLandmark()'s gLandmarkList.getAsset (the position, when the landmark is loaded)
    std::string landmark_pos;
    if (LLLandmark* landmark = gLandmarkList.getAsset(landmark_asset_id, NULL))
    {
        LLVector3d pos_global;
        landmark->getGlobalPos(pos_global);
        landmark_pos = ",\"pos_global\":" + json_vec3d(pos_global);
    }
    cf::teleport_bridge::request("{\"op\":\"landmark\",\"asset\":\"" + landmark_asset_id.asString() + "\"" +
                                 landmark_pos + rlv_call_state() + "}");
}

// llagent.cpp teleportViaLure(): enqueued to the C#
void LLAgent::teleportViaLure(const LLUUID& lure_id, bool godlike)
{
    cf::teleport_bridge::request(std::string("{\"op\":\"lure\",\"lure_id\":\"") + lure_id.asString() +
                                 "\",\"godlike\":" + (godlike ? "true" : "false") + "}");
}

// llagent.cpp teleportCancel(): enqueued to the C# (the progress screen's Cancel)
void LLAgent::teleportCancel()
{
    cf::teleport_bridge::request("{\"op\":\"cancel\"}");
}

// llagent.cpp teleportViaLocation(): enqueued to the C# (its RLVa checks included)
void LLAgent::teleportViaLocation(const LLVector3d& pos_global)
{
    cf::teleport_bridge::request("{\"op\":\"location\",\"pos_global\":" + json_vec3d(pos_global) +
                                 rlv_call_state() + "}");
}

// llagent.cpp teleportViaLocationLookAt(): enqueued to the C# (camera_at: LLViewerCamera's at axis, which Firestorm
// uses for a zero look_at)
void LLAgent::teleportViaLocationLookAt(const LLVector3d& pos_global, const LLVector3& look_at)
{
    cf::teleport_bridge::request("{\"op\":\"location_look_at\",\"pos_global\":" + json_vec3d(pos_global) +
                                 ",\"look_at\":" + json_vec3(look_at) +
                                 ",\"camera_at\":" + json_vec3(LLViewerCamera::getInstance()->getAtAxis()) +
                                 rlv_call_state() + "}");
}

// libcrystalfrost: the request's kFailed status is the C#'s published status (client/cf_teleport_bridge.h)
LLAgent::ETeleportState LLAgent::getTeleportState() const
{
    return (cf::teleport_bridge::requestFailed()) ?
        TELEPORT_NONE : mTeleportState;
}
// [/RLVa:KB]

void LLAgent::setTeleportState(ETeleportState state)
{
    // libcrystalfrost: mTeleportRequest's kFailed status is the C#'s published status
    if ((state != TELEPORT_NONE) && (cf::teleport_bridge::requestFailed()))
    {   // A late message has come in regarding a failed teleport.
        // We have already decided that it failed so should not reinitiate the teleport sequence in the viewer.
        LL_WARNS("Teleport") << "Attempt to set teleport state to " << state <<
            " for previously failed teleport.  Ignore!" << LL_ENDL;
        return;
    }
    LL_DEBUGS("Teleport") << "Setting teleport state to "
                          << LLAgent::teleportStateName(state) << "(" << state << ")"
                          << " Previous state: "
                          << teleportStateName(mTeleportState) << "(" << mTeleportState << ")"
                          << LL_ENDL;
    mTeleportState = state;
    // <FS:PP> Speed optimisation
    // if (mTeleportState > TELEPORT_NONE && gSavedSettings.getBOOL("FreezeTime"))
    static LLCachedControl<bool> freeze_time(gSavedSettings, "FreezeTime");
    if (mTeleportState > TELEPORT_NONE && freeze_time())
    // </FS:PP>
    {
        LLFloaterReg::hideInstance("snapshot");
    }

    switch (mTeleportState)
    {
        case TELEPORT_NONE:
            mbTeleportKeepsLookAt = false;
            // <FS:Ansariel> FIRE-12004: Attachments getting lost on TP; always reset region crossing state after a finished TP
            if (isAgentAvatarValid())
            {
                gAgentAvatarp->setIsCrossingRegion(false);
            }
            // </FS:Ansariel>
            break;

        case TELEPORT_MOVING:
        // We're outa here. Save "back" slurl.
        LLAgentUI::buildSLURL(*mTeleportSourceSLURL);
            break;

        case TELEPORT_ARRIVING:
        // First two position updates after a teleport tend to be weird
        //LLViewerStats::getInstance()->mAgentPositionSnaps.mCountOfNextUpdatesToIgnore = 2;

        // Let the interested parties know we've teleported.
        LLViewerParcelMgr::getInstance()->onTeleportFinished(false, getPositionGlobal());
            break;

        default:
            break;
    }
}

std::map<S32, std::string> LLAgent::sTeleportStateName = { { TELEPORT_NONE, "TELEPORT_NONE" },
                                                           { TELEPORT_START, "TELEPORT_START" },
                                                           { TELEPORT_REQUESTED, "TELEPORT_REQUESTED" },
                                                           { TELEPORT_MOVING, "TELEPORT_MOVING" },
                                                           { TELEPORT_START_ARRIVAL, "TELEPORT_START_ARRIVAL" },
                                                           { TELEPORT_ARRIVING, "TELEPORT_ARRIVING" },
                                                           { TELEPORT_LOCAL, "TELEPORT_LOCAL" },
                                                           { TELEPORT_PENDING, "TELEPORT_PENDING" } };

const std::string& LLAgent::teleportStateName(S32 state)
{
    static std::string invalid_state_str("INVALID");
    auto iter = LLAgent::sTeleportStateName.find(state);
    if (iter != LLAgent::sTeleportStateName.end())
    {
        return iter->second;
    }
    else
    {
        return invalid_state_str;
    }
}

const std::string& LLAgent::getTeleportStateName() const
{
    return teleportStateName(getTeleportState());
}

void LLAgent::parseTeleportMessages(const std::string& xml_filename)
{
    LL_PROFILE_ZONE_SCOPED;

    LLXMLNodePtr root;
    bool success = LLUICtrlFactory::getLayeredXMLNode(xml_filename, root);

    if (!success)
    {
        LLError::LLUserWarningMsg::showMissingFiles();
        LL_ERRS() << "Problem reading teleport string XML file: "
            << xml_filename << LL_ENDL;
        return;
    }

    if (!root || !root->hasName("teleport_messages"))
    {
        LLError::LLUserWarningMsg::showMissingFiles();
        LL_ERRS() << "Invalid teleport string XML file: "
            << xml_filename << LL_ENDL;
        return;
    }

    for (LLXMLNode* message_set = root->getFirstChild();
         message_set != NULL;
         message_set = message_set->getNextSibling())
    {
        if ( !message_set->hasName("message_set") ) continue;

        std::map<std::string, std::string> *teleport_msg_map = NULL;
        std::string message_set_name;

        if ( message_set->getAttributeString("name", message_set_name) )
        {
            //now we loop over all the string in the set and add them
            //to the appropriate set
            if ( message_set_name == "errors" )
            {
                teleport_msg_map = &sTeleportErrorMessages;
            }
            else if ( message_set_name == "progress" )
            {
                teleport_msg_map = &sTeleportProgressMessages;
            }
        }

        if ( !teleport_msg_map ) continue;

        std::string message_name;
        for (LLXMLNode* message_node = message_set->getFirstChild();
             message_node != NULL;
             message_node = message_node->getNextSibling())
        {
            if ( message_node->hasName("message") &&
                 message_node->getAttributeString("name", message_name) )
            {
                (*teleport_msg_map)[message_name] =
                    message_node->getTextContents();
            } //end if ( message exists and has a name)
        } //end for (all message in set)
    }//end for (all message sets in xml file)
}

const void LLAgent::getTeleportSourceSLURL(LLSLURL& slurl) const
{
    slurl = *mTeleportSourceSLURL;
}

// CF-CUT(TELEPORT-CS): moved to C# (unity/Runtime/Teleport/LLAgentTeleport.cs): LLTeleportRequest,
// LLTeleportRequestViaLandmark, LLTeleportRequestViaLure, LLTeleportRequestViaLocation,
// LLTeleportRequestViaLocationLookAt (their status, canRestartTeleport, startTeleport and restartTeleport)

// <FS:Ansariel> [Legacy Bake]
// llagent.cpp, verbatim
LLAgentQueryManager gAgentQueryManager;

LLAgentQueryManager::LLAgentQueryManager() :
    mWearablesCacheQueryID(0),
    mNumPendingQueries(0),
    mUpdateSerialNum(0)
{
    for (U32 i = 0; i < LLAvatarAppearanceDefines::BAKED_NUM_INDICES; i++)   // libcrystalfrost: upstream has "using namespace LLAvatarAppearanceDefines"
    {
        mActiveCacheQueries[i] = 0;
    }
}

LLAgentQueryManager::~LLAgentQueryManager()
{
}
// </FS:Ansariel> [Legacy Bake]

// llagent.cpp, verbatim but for the cuts marked
void LLAgent::heardChat(const LLUUID& id)
{
    // log text and voice chat to speaker mgr
    // for keeping track of active speakers, etc.
    // CF-PORT-NEXT(SPEAKERS): LLLocalSpeakerMgr::getInstance()->speakerChatted(id);

    // don't respond to your own voice
    if (id == getID()) return;

    if (ll_rand(2) == 0)
    {
        LLViewerObject *chatter = gObjectList.findObject(mLastChatterID);
        // CF-PORT-NEXT(CAMERA): gAgentCamera.setLookAt(LOOKAT_TARGET_AUTO_LISTEN, chatter, LLVector3::zero);
        (void)chatter;
    }

    mLastChatterID = id;
    mChatTimer.reset();
}

void LLAgent::startTyping()
{
// [RLVa:KB] - @redirchat
    if (!RlvActions::canSendTypingStart())
    {
        return;
    }
// [/RLVa:KB]

    mTypingTimer.reset();

    if (getRenderState() & AGENT_STATE_TYPING)
    {
        // already typing, don't trigger a different animation
        return;
    }
    setRenderState(AGENT_STATE_TYPING);

    if (mChatTimer.getElapsedTimeF32() < 2.f)
    {
        LLViewerObject* chatter = gObjectList.findObject(mLastChatterID);
        if (chatter && chatter->isAvatar())
        {
            // CF-PORT-NEXT(CAMERA): gAgentCamera.setLookAt(LOOKAT_TARGET_RESPOND, chatter, LLVector3::zero);
        }
    }

    if (gSavedSettings.getBOOL("PlayTypingAnim"))
    {
        sendAnimationRequest(ANIM_AGENT_TYPE, ANIM_REQUEST_START);
    }
    // <FS:Ansariel> [FS Communication UI]
    //(LLFloaterReg::getTypedInstance<LLFloaterIMNearbyChat>("nearby_chat"))->
    //      sendChatFromViewer("", CHAT_TYPE_START, false);
    FSNearbyChat::instance().sendChatFromViewer("", CHAT_TYPE_START, false);
    // </FS:Ansariel> [FS Communication UI]
}

void LLAgent::stopTyping()
{
    if (mRenderState & AGENT_STATE_TYPING)
    {
        clearRenderState(AGENT_STATE_TYPING);
        sendAnimationRequest(ANIM_AGENT_TYPE, ANIM_REQUEST_STOP);
        // <FS:Ansariel> [FS Communication UI]
        //(LLFloaterReg::getTypedInstance<LLFloaterIMNearbyChat>("nearby_chat"))->
        //      sendChatFromViewer("", CHAT_TYPE_STOP, false);
        FSNearbyChat::instance().sendChatFromViewer("", CHAT_TYPE_STOP, false);
        // </FS:Ansariel> [FS Communication UI]
    }
}

U8 LLAgent::getRenderState()
{
    // *FIX: don't do stuff in a getter!  This is infinite loop city!
    if ((mTypingTimer.getElapsedTimeF32() > TYPING_TIMEOUT_SECS)
        && (mRenderState & AGENT_STATE_TYPING))
    {
        stopTyping();
    }

    if ((!LLSelectMgr::getInstance()->getSelection()->isEmpty() && LLSelectMgr::getInstance()->shouldShowSelection())
        || LLToolMgr::getInstance()->getCurrentTool()->isEditing() )
    {
        setRenderState(AGENT_STATE_EDITING);
    }
    else
    {
        clearRenderState(AGENT_STATE_EDITING);
    }

    return mRenderState;
}

void LLAgent::setRenderState(U8 newstate)
{
    mRenderState |= newstate;
}

void LLAgent::clearRenderState(U8 clearstate)
{
    mRenderState &= ~clearstate;
}

bool LLAgent::canJoinGroups() const
{
    // <FS:CR> FIRE-12229
    //return (S32)mGroups.size() < LLAgentBenefitsMgr::current().getGroupMembershipLimit();
    if (LLGridManager::instance().isInSecondLife())
    {
        return (S32)mGroups.size() < LLAgentBenefitsMgr::current().getGroupMembershipLimit();
    }
    else
    {
        return ((!gMaxAgentGroups) || ((S32)mGroups.size() < gMaxAgentGroups));
    }
    // </FS:CR>
}

bool LLAgent::hasPowerInGroup(const LLUUID& group_id, U64 power) const
{
    if (isGodlikeWithoutAdminMenuFakery())
        return true;

    // GP_NO_POWERS can also mean no power is enough to grant an ability.
    if (GP_NO_POWERS == power) return false;

    auto count = mGroups.size();
    for(size_t i = 0; i < count; ++i)
    {
        if(mGroups[i].mID == group_id)
        {
            return (bool)((mGroups[i].mPowers & power) > 0);
        }
    }
    return false;
}

// llagent.cpp, verbatim
bool LLAgent::getGroupData(const LLUUID& group_id, LLGroupData& data) const
{
    auto count = mGroups.size();
    for(size_t i = 0; i < count; ++i)
    {
        if(mGroups[i].mID == group_id)
        {
            data = mGroups[i];
            return true;
        }
    }
    return false;
}

// llagent.cpp, verbatim
// llagent.cpp, verbatim
bool LLAgent::setGroupContribution(const LLUUID& group_id, S32 contribution)
{
    auto count = mGroups.size();
    for(size_t i = 0; i < count; ++i)
    {
        if(mGroups[i].mID == group_id)
        {
            mGroups[i].mContribution = contribution;
            LLMessageSystem* msg = gMessageSystem;
            msg->newMessage("SetGroupContribution");
            msg->nextBlock("AgentData");
            msg->addUUID("AgentID", gAgentID);
            msg->addUUID("SessionID", gAgentSessionID);
            msg->nextBlock("Data");
            msg->addUUID("GroupID", group_id);
            msg->addS32("Contribution", contribution);
            sendReliableMessage();
            return true;
        }
    }
    return false;
}

bool LLAgent::setUserGroupFlags(const LLUUID& group_id, bool accept_notices, bool list_in_profile)
{
    auto count = mGroups.size();
    for(size_t i = 0; i < count; ++i)
    {
        if(mGroups[i].mID == group_id)
        {
            mGroups[i].mAcceptNotices = accept_notices;
            mGroups[i].mListInProfile = list_in_profile;
            LLMessageSystem* msg = gMessageSystem;
            msg->newMessage("SetGroupAcceptNotices");
            msg->nextBlock("AgentData");
            msg->addUUID("AgentID", gAgentID);
            msg->addUUID("SessionID", gAgentSessionID);
            msg->nextBlock("Data");
            msg->addUUID("GroupID", group_id);
            msg->addBOOL("AcceptNotices", accept_notices);
            msg->nextBlock("NewData");
            msg->addBOOL("ListInProfile", list_in_profile);
            sendReliableMessage();

            // <FS:Ansariel> Mark groups hidden in profile
            gAgent.fireEvent(new LLOldEvents::LLValueChangedEvent(&gAgent, LLSD().with("group_id", group_id).with("visible", list_in_profile)), "");

            return true;
        }
    }
    return false;
}

// llagent.cpp, verbatim
void LLAgent::sendAgentDataUpdateRequest()
{
    gMessageSystem->newMessageFast(_PREHASH_AgentDataUpdateRequest);
    gMessageSystem->nextBlockFast(_PREHASH_AgentData);
    gMessageSystem->addUUIDFast(_PREHASH_AgentID, gAgent.getID() );
    gMessageSystem->addUUIDFast(_PREHASH_SessionID, gAgent.getSessionID());
    sendReliableMessage();
}

// llagent.cpp, verbatim
void update_group_floaters(const LLUUID& group_id)
{

    LLGroupActions::refresh(group_id);
    //*TODO Implement group update for Profile View
    // still actual as of July 31, 2009 (DZ)

    gAgent.fireEvent(new LLOldEvents::LLEvent(&gAgent, "new group"), "");
}

// llagent.cpp, verbatim
// static
void LLAgent::processAgentDropGroup(LLMessageSystem *msg, void **)
{
    LLUUID  agent_id;
    msg->getUUIDFast(_PREHASH_AgentData, _PREHASH_AgentID, agent_id );

    if (agent_id != gAgentID)
    {
        LL_WARNS() << "processAgentDropGroup for agent other than me" << LL_ENDL;
        return;
    }

    LLUUID  group_id;
    msg->getUUIDFast(_PREHASH_AgentData, _PREHASH_GroupID, group_id );

    // Remove the group if it already exists remove it and add the new data to pick up changes.
    LLGroupData gd;
    gd.mID = group_id;
    std::vector<LLGroupData>::iterator found_it = std::find(gAgent.mGroups.begin(), gAgent.mGroups.end(), gd);
    if (found_it != gAgent.mGroups.end())
    {
        gAgent.mGroups.erase(found_it);
        if (gAgent.getGroupID() == group_id)
        {
            gAgent.mGroupID.setNull();
            gAgent.mGroupPowers = 0;
            gAgent.mGroupName.clear();
            gAgent.mGroupTitle.clear();
        }

        // refresh all group information
        gAgent.sendAgentDataUpdateRequest();

        LLGroupMgr::getInstance()->clearGroupData(group_id);
        // close the floater for this group, if any.

        // <FS:AO> Don't assume that because we drop a group, we want floaters to change.
        //LLGroupActions::closeGroup(group_id);
    }
    else
    {
        LL_WARNS() << "processAgentDropGroup, agent is not part of group " << group_id << LL_ENDL;
    }
}

// llagent.cpp, verbatim
class LLAgentDropGroupViewerNode : public LLHTTPNode
{
    virtual void post(
        LLHTTPNode::ResponsePtr response,
        const LLSD& context,
        const LLSD& input) const
    {

        if (
            !input.isMap() ||
            !input.has("body") )
        {
            //what to do with badly formed message?
            response->extendedResult(HTTP_BAD_REQUEST, LLSD("Invalid message parameters"));
        }

        LLSD body = input["body"];
        if ( body.has("body") )
        {
            //stupid message system doubles up the "body"s
            body = body["body"];
        }

        if (
            body.has("AgentData") &&
            body["AgentData"].isArray() &&
            body["AgentData"][0].isMap() )
        {
            LL_INFOS() << "VALID DROP GROUP" << LL_ENDL;

            //there is only one set of data in the AgentData block
            LLSD agent_data = body["AgentData"][0];
            LLUUID agent_id;
            LLUUID group_id;

            agent_id = agent_data["AgentID"].asUUID();
            group_id = agent_data["GroupID"].asUUID();

            if (agent_id != gAgentID)
            {
                LL_WARNS()
                    << "AgentDropGroup for agent other than me" << LL_ENDL;

                response->notFound();
                return;
            }

            // Remove the group if it already exists remove it
            // and add the new data to pick up changes.
            LLGroupData gd;
            gd.mID = group_id;
            std::vector<LLGroupData>::iterator found_it = std::find(gAgent.mGroups.begin(), gAgent.mGroups.end(), gd);
            if (found_it != gAgent.mGroups.end())
            {
                gAgent.mGroups.erase(found_it);
                if (gAgent.getGroupID() == group_id)
                {
                    gAgent.mGroupID.setNull();
                    gAgent.mGroupPowers = 0;
                    gAgent.mGroupName.clear();
                    gAgent.mGroupTitle.clear();
                }

                // refresh all group information
                gAgent.sendAgentDataUpdateRequest();

                LLGroupMgr::getInstance()->clearGroupData(group_id);
                // close the floater for this group, if any.
                LLGroupActions::closeGroup(group_id);
            }
            else
            {
                LL_WARNS()
                    << "AgentDropGroup, agent is not part of group "
                    << group_id << LL_ENDL;
            }

            response->result(LLSD());
        }
        else
        {
            //what to do with badly formed message?
            response->extendedResult(HTTP_BAD_REQUEST, LLSD("Invalid message parameters"));
        }
    }
};

LLHTTPRegistration<LLAgentDropGroupViewerNode>
    gHTTPRegistrationAgentDropGroupViewerNode(
        "/message/AgentDropGroup");

// llagent.cpp, verbatim
// static
void LLAgent::processAgentGroupDataUpdate(LLMessageSystem *msg, void **)
{
    LLUUID  agent_id;

    msg->getUUIDFast(_PREHASH_AgentData, _PREHASH_AgentID, agent_id );

    if (agent_id != gAgentID)
    {
        LL_WARNS() << "processAgentGroupDataUpdate for agent other than me" << LL_ENDL;
        return;
    }
    // <FS:Ansariel> Groupdata debug
    else
    {
        LL_INFOS("Agent_GroupData") << "GROUPDEBUG: Executing deprecated processAgentGroupDataUpdate" << LL_ENDL;
    }
    // </FS:Ansariel>

    S32 count = msg->getNumberOfBlocksFast(_PREHASH_GroupData);
    LLGroupData group;
    bool need_floater_update = false;
    for(S32 i = 0; i < count; ++i)
    {
        msg->getUUIDFast(_PREHASH_GroupData, _PREHASH_GroupID, group.mID, i);
        msg->getUUIDFast(_PREHASH_GroupData, _PREHASH_GroupInsigniaID, group.mInsigniaID, i);
        msg->getU64(_PREHASH_GroupData, "GroupPowers", group.mPowers, i);
        msg->getBOOL(_PREHASH_GroupData, "AcceptNotices", group.mAcceptNotices, i);
        msg->getS32(_PREHASH_GroupData, "Contribution", group.mContribution, i);
        msg->getStringFast(_PREHASH_GroupData, _PREHASH_GroupName, group.mName, i);

        if(group.mID.notNull())
        {
            need_floater_update = true;
            // Remove the group if it already exists remove it and add the new data to pick up changes.
            std::vector<LLGroupData>::iterator found_it = std::find(gAgent.mGroups.begin(), gAgent.mGroups.end(), group);
            if (found_it != gAgent.mGroups.end())
            {
                gAgent.mGroups.erase(found_it);
            }
            gAgent.mGroups.push_back(group);
        }
        if (need_floater_update)
        {
            update_group_floaters(group.mID);
        }
    }

    // <FS:Ansariel> Fire event for group title overview
    gAgent.fireEvent(new LLOldEvents::LLEvent(&gAgent, "update grouptitle list"), "");
}

// llagent.cpp, verbatim
class LLAgentGroupDataUpdateViewerNode : public LLHTTPNode
{
    virtual void post(
        LLHTTPNode::ResponsePtr response,
        const LLSD& context,
        const LLSD& input) const
    {
        LLSD body = input["body"];
        if(body.has("body"))
            body = body["body"];
        LLUUID agent_id = body["AgentData"][0]["AgentID"].asUUID();

        if (agent_id != gAgentID)
        {
            LL_WARNS() << "processAgentGroupDataUpdate for agent other than me" << LL_ENDL;
            return;
        }
        // <FS:Ansariel> Groupdata debug
        else
        {
            LL_INFOS("Agent_GroupData") << "GROUPDEBUG: Executing processAgentGroupDataUpdate" << LL_ENDL;
        }
        // </FS:Ansariel>

        LLSD group_data = body["GroupData"];

        LLSD::array_iterator iter_group =
            group_data.beginArray();
        LLSD::array_iterator end_group =
            group_data.endArray();
        int group_index = 0;
        for(; iter_group != end_group; ++iter_group)
        {

            LLGroupData group;
            bool need_floater_update = false;

            group.mID = (*iter_group)["GroupID"].asUUID();
            group.mPowers = ll_U64_from_sd((*iter_group)["GroupPowers"]);
            group.mAcceptNotices = (*iter_group)["AcceptNotices"].asBoolean();
            group.mListInProfile = body["NewGroupData"][group_index]["ListInProfile"].asBoolean();
            group.mInsigniaID = (*iter_group)["GroupInsigniaID"].asUUID();
            group.mName = (*iter_group)["GroupName"].asString();
            group.mContribution = (*iter_group)["Contribution"].asInteger();

            group_index++;

            if(group.mID.notNull())
            {
                need_floater_update = true;
                // Remove the group if it already exists remove it and add the new data to pick up changes.
                std::vector<LLGroupData>::iterator found_it = std::find(gAgent.mGroups.begin(), gAgent.mGroups.end(), group);
                if (found_it != gAgent.mGroups.end())
                {
                    gAgent.mGroups.erase(found_it);
                }
                gAgent.mGroups.push_back(group);
            }
            if (need_floater_update)
            {
                update_group_floaters(group.mID);
            }
        }
        gAgent.fireEvent(new LLOldEvents::LLEvent(&gAgent, "update grouptitle list"), ""); // <FS:PP> FIRE-36532 Fire event for group title overview
    }
};

LLHTTPRegistration<LLAgentGroupDataUpdateViewerNode >
    gHTTPRegistrationAgentGroupDataUpdateViewerNode ("/message/AgentGroupDataUpdate");

// llagent.cpp, verbatim apart from the marked cut
// static
void LLAgent::processAgentDataUpdate(LLMessageSystem *msg, void **)
{
    LLUUID  agent_id;

    msg->getUUIDFast(_PREHASH_AgentData, _PREHASH_AgentID, agent_id );

    if (agent_id != gAgentID)
    {
        LL_WARNS() << "processAgentDataUpdate for agent other than me" << LL_ENDL;
        return;
    }

    msg->getStringFast(_PREHASH_AgentData, _PREHASH_GroupTitle, gAgent.mGroupTitle);
    LLUUID active_id;
    msg->getUUIDFast(_PREHASH_AgentData, _PREHASH_ActiveGroupID, active_id);


    if(active_id.notNull())
    {
        gAgent.mGroupID = active_id;
        msg->getU64(_PREHASH_AgentData, "GroupPowers", gAgent.mGroupPowers);
        msg->getString(_PREHASH_AgentData, _PREHASH_GroupName, gAgent.mGroupName);
    }
    else
    {
        gAgent.mGroupID.setNull();
        gAgent.mGroupPowers = 0;
        gAgent.mGroupName.clear();
    }
    // CF-PORT-NEXT(RESTORE-TO-WORLD): <FS> Restore to world (rezzing an inventory item back to its last position
    //             under the land group: restoreToWorld, restoreToWorldItem and restoreToWorldGroup aren't ported)

    update_group_floaters(active_id);

    // <FS:Ansariel> Fire event for group title overview
    gAgent.fireEvent(new LLOldEvents::LLEvent(&gAgent, "update grouptitle list"), "");
}

// [RLVa:KB] - Checked: 2011-05-11 (RLVa-1.3.0i) | Added: RLVa-1.3.0i
// llagent.cpp, verbatim
void LLAgent::setAlwaysRun()
{
    mbAlwaysRun = (!rlv_handler_t::isEnabled()) || (!gRlvHandler.hasBehaviour(RLV_BHVR_ALWAYSRUN));
    sendWalkRun();
}

void LLAgent::setTempRun()
{
    mbTempRun = (!rlv_handler_t::isEnabled()) || (!gRlvHandler.hasBehaviour(RLV_BHVR_TEMPRUN));
    sendWalkRun();
}

void LLAgent::clearAlwaysRun()
{
    mbAlwaysRun = false;
    sendWalkRun();
}

void LLAgent::clearTempRun()
{
    mbTempRun = false;
    sendWalkRun();
}
// [/RLVa:KB]

//void LLAgent::sendWalkRun(bool running)
// [RLVa:KB] - Checked: 2011-05-11 (RLVa-1.3.0i) | Added: RLVa-1.3.0i
void LLAgent::sendWalkRun()
// [/RLVa:KB]
{
    LLMessageSystem* msgsys = gMessageSystem;
    if (msgsys)
    {
        msgsys->newMessageFast(_PREHASH_SetAlwaysRun);
        msgsys->nextBlockFast(_PREHASH_AgentData);
        msgsys->addUUIDFast(_PREHASH_AgentID, getID());
        msgsys->addUUIDFast(_PREHASH_SessionID, getSessionID());
//      msgsys->addBOOLFast(_PREHASH_AlwaysRun, bool(running) );
// [RLVa:KB] - Checked: 2011-05-11 (RLVa-1.3.0i) | Added: RLVa-1.3.0i
        msgsys->addBOOLFast(_PREHASH_AlwaysRun, bool(getRunning()) );
// [/RLVa:KB]
        sendReliableMessage();
    }
}

//-----------------------------------------------------------------------------
// Movement, controls and autopilot (llagent.cpp, verbatim; cuts are marked)
//-----------------------------------------------------------------------------
// llagent.cpp, verbatim
void LLAgent::updateIgnorePrejump(const LLSD &data)
{
    mIgnorePrejump = data.asBoolean();
}

// llagent.cpp, verbatim
void LLAgent::updateFSAlwaysFly(const LLSD &data)
{
    mAlwaysFly = data.asBoolean();
    if (mAlwaysFly)
    {
        LL_INFOS() << "Enabling Fly Override" << LL_ENDL;
        if (gSavedSettings.getBOOL("FirstUseFlyOverride"))
        {
            LLNotificationsUtil::add("FirstUseFlyOverride");
            gSavedSettings.setBOOL("FirstUseFlyOverride", false);
        }
    }
}

// llagent.cpp, verbatim
void LLAgent::moveAt(S32 direction, bool reset)
{
    LLUIUsage::instance().logCommand("Agent.MoveAt");

    mMoveTimer.reset();
    LLFirstUse::notMoving(false);

    // age chat timer so it fades more quickly when you are intentionally moving
    ageChat();

    gAgentCamera.setAtKey(LLAgentCamera::directionToKey(direction));

    if (direction > 0)
    {
        setControlFlags(AGENT_CONTROL_AT_POS | AGENT_CONTROL_FAST_AT);
    }
    else if (direction < 0)
    {
        setControlFlags(AGENT_CONTROL_AT_NEG | AGENT_CONTROL_FAST_AT);
    }

    if (reset)
    {
// <FS:CR> FIRE-8798: Option to prevent camera reset on movement
        //gAgentCamera.resetView();
        gAgentCamera.resetView(true, false, true);
// </FS:CR>
    }
}

// llagent.cpp, verbatim
void LLAgent::moveAtNudge(S32 direction)
{
    mMoveTimer.reset();
    LLFirstUse::notMoving(false);

    // age chat timer so it fades more quickly when you are intentionally moving
    ageChat();

    gAgentCamera.setWalkKey(LLAgentCamera::directionToKey(direction));

    if (direction > 0)
    {
        setControlFlags(AGENT_CONTROL_NUDGE_AT_POS);
    }
    else if (direction < 0)
    {
        setControlFlags(AGENT_CONTROL_NUDGE_AT_NEG);
    }

// <FS:CR> FIRE-8798: Option to prevent camera reset on movement
    //gAgentCamera.resetView();
    gAgentCamera.resetView(true, false, true);
// </FS:CR>
}

// llagent.cpp, verbatim
void LLAgent::moveLeft(S32 direction)
{
    mMoveTimer.reset();
    LLFirstUse::notMoving(false);

    // age chat timer so it fades more quickly when you are intentionally moving
    ageChat();

    gAgentCamera.setLeftKey(LLAgentCamera::directionToKey(direction));

    if (direction > 0)
    {
        setControlFlags(AGENT_CONTROL_LEFT_POS | AGENT_CONTROL_FAST_LEFT);
    }
    else if (direction < 0)
    {
        setControlFlags(AGENT_CONTROL_LEFT_NEG | AGENT_CONTROL_FAST_LEFT);
    }

// <FS:CR> FIRE-8798: Option to prevent camera reset on movement
    //gAgentCamera.resetView();
    gAgentCamera.resetView(true, false, true);
// </FS:CR>
}

// llagent.cpp, verbatim
void LLAgent::moveLeftNudge(S32 direction)
{
    mMoveTimer.reset();
    LLFirstUse::notMoving(false);

    // age chat timer so it fades more quickly when you are intentionally moving
    ageChat();

    gAgentCamera.setLeftKey(LLAgentCamera::directionToKey(direction));

    if (direction > 0)
    {
        setControlFlags(AGENT_CONTROL_NUDGE_LEFT_POS);
    }
    else if (direction < 0)
    {
        setControlFlags(AGENT_CONTROL_NUDGE_LEFT_NEG);
    }

// <FS:CR> FIRE-8798: Option to prevent camera reset on movement
    //gAgentCamera.resetView();
    gAgentCamera.resetView(true, false, true);
// </FS:CR>
}

// llagent.cpp, verbatim
void LLAgent::moveUp(S32 direction)
{
// [RLVa:KB] - Checked: RLVa-2.2 (@jump)
    if ( (!RlvActions::canJump()) && (direction > 0) && (!getFlying()) )
    {
        return;
    }
// [/Sl:KB]

    mMoveTimer.reset();
    LLFirstUse::notMoving(false);

    // age chat timer so it fades more quickly when you are intentionally moving
    ageChat();

    gAgentCamera.setUpKey(LLAgentCamera::directionToKey(direction));

    if (direction > 0)
    {
        if (!getFlying())
        {
            mLastJumpInputTime = LLTimer::getTotalSeconds();
        }
        setControlFlags(AGENT_CONTROL_UP_POS | AGENT_CONTROL_FAST_UP);
        // <FS:Ansariel> Chalice Yao's crouch toggle
        gAgentCamera.resetView(true, false, true);
        // </FS:Ansariel>
    }
    else if (direction < 0)
    {
        setControlFlags(AGENT_CONTROL_UP_NEG | AGENT_CONTROL_FAST_UP);
        // <FS:Ansariel> Chalice Yao's crouch toggle
        if (!gSavedPerAccountSettings.getBOOL("FSCrouchToggleStatus") || !gSavedPerAccountSettings.getBOOL("FSCrouchToggle"))
        {
            gAgentCamera.resetView(true, false, true);
        }
        // </FS:Ansariel>
    }

    // <FS:Ansariel> Chalice Yao's crouch toggle
    //gAgentCamera.resetView();
    // </FS:Ansariel>
}

// llagent.cpp, verbatim
void LLAgent::moveYaw(F32 mag, bool reset_view)
{
    gAgentCamera.setYawKey(mag);

    if (mag > 0)
    {
        setControlFlags(AGENT_CONTROL_YAW_POS);
    }
    else if (mag < 0)
    {
        setControlFlags(AGENT_CONTROL_YAW_NEG);
    }

    U32 mask = AGENT_CONTROL_YAW_POS | AGENT_CONTROL_YAW_NEG;
    if ((getControlFlags() & mask) == mask)
    {
        // Rotation into both directions should cancel out
        // But keep sending controls to simulator,
        // it's needed for script based controls
        gAgentCamera.setYawKey(0);
    }

    if (reset_view)
    {
// <FS:CR> FIRE-8798: Option to prevent camera reset on movement
        //gAgentCamera.resetView();
        gAgentCamera.resetView(true, false, true);
// </FS:CR>
    }
}

// llagent.cpp, verbatim
void LLAgent::movePitch(F32 mag)
{
    gAgentCamera.setPitchKey(mag);

    if (mag > 0)
    {
        setControlFlags(AGENT_CONTROL_PITCH_POS);
    }
    else if (mag < 0)
    {
        setControlFlags(AGENT_CONTROL_PITCH_NEG);
    }
}

// llagent.cpp, verbatim
bool LLAgent::canFly()
{
// [RLVa:KB] - Checked: RLVa-1.0
    if (!RlvActions::canFly())
    {
        return false;
    }
// [/RLVa:KB]
    if (isGodlike()) return true;
    // <FS> Always fly
    if (mAlwaysFly)
    {
        return true;
    }
    // </FS>

    LLViewerRegion* regionp = getRegion();
    if (regionp && regionp->getBlockFly()) return false;

    LLParcel* parcel = LLViewerParcelMgr::getInstance()->getAgentParcel();
    if (!parcel) return false;

    // Allow owners to fly on their own land.
    if (LLViewerParcelMgr::isParcelOwnedByAgent(parcel, GP_LAND_ALLOW_FLY))
    {
        return true;
    }

    return parcel->getAllowFly();
}

// llagent.cpp, verbatim
void LLAgent::setFlying(bool fly, bool fail_sound)
{
    if (isAgentAvatarValid())
    {
        // *HACK: Don't allow to start the flying mode if we got ANIM_AGENT_STANDUP signal
        // because in this case we won't get a signal to start avatar flying animation and
        // it will be walking with flying mode "ON" indication. However we allow to switch
        // the flying mode off if we get ANIM_AGENT_STANDUP signal. See process_avatar_animation().
        // See EXT-2781.
        if(fly && gAgentAvatarp->mSignaledAnimations.find(ANIM_AGENT_STANDUP) != gAgentAvatarp->mSignaledAnimations.end())
        {
            return;
        }

        // don't allow taking off while sitting
        if (fly && gAgentAvatarp->isSitting())
        {
            return;
        }
    }

    if (fly)
    {
// [RLVa:KB] - Checked: RLVa-1.0
        if (!RlvActions::canFly())
        {
            return;
        }
// [/RLVa:KB]

        bool was_flying = getFlying();
        if (!canFly() && !was_flying)
        {
            // parcel doesn't let you start fly
            // gods can always fly
            // and it's OK if you're already flying
            if (fail_sound)
            {
                make_ui_sound("UISndBadKeystroke");
            }
            return;
        }
        if( !was_flying )
        {
            // CF-CUT(STATS): add(LLStatViewer::FLY, 1);
        }
        setControlFlags(AGENT_CONTROL_FLY);
    }
    else
    {
        clearControlFlags(AGENT_CONTROL_FLY);
    }


    // Update Movement Controls according to Fly mode
    LLFloaterMove::setFlyingMode(fly);
}

// llagent.cpp, verbatim
//static
void LLAgent::toggleFlying()
{
    if ( gAgent.mAutoPilot )
    {
        LLToolPie::instance().stopClickToWalk();
    }

    // <FS:Ansariel> Chalice Yao's crouch toggle
    if (gSavedPerAccountSettings.getBOOL("FSCrouchToggleStatus"))
    {
        gSavedPerAccountSettings.setBOOL("FSCrouchToggleStatus", false);
    }
    // </FS:Ansariel>

    bool fly = !gAgent.getFlying();

    gAgent.mMoveTimer.reset();
    LLFirstUse::notMoving(false);

    gAgent.setFlying( fly );
// <FS:CR> FIRE-8798: Option to prevent camera reset on movement
    //gAgentCamera.resetView();
    gAgentCamera.resetView(true, false, true);
// </FS:CR>
}

// llagent.cpp, verbatim
//static
bool LLAgent::enableFlying()
{
    // <FS:Zi> Fix "Agent.enableFlying" function for menu entry and toolbar button
    // bool sitting = false;
    // if (isAgentAvatarValid())
    // {
    //  sitting = gAgentAvatarp->isSitting();
    // }
    // return !sitting;
    if(isAgentAvatarValid())
    {
        return gAgent.canFly() && (!gAgentAvatarp->isSitting());
    }
    return false;
    // </FS:Zi>
}

// llagent.cpp, verbatim
//static
bool LLAgent::isSitting()
{
    bool sitting = false;
    if (isAgentAvatarValid())
    {
        sitting = gAgentAvatarp->isSitting();
    }
    return sitting;
}

// llagent.cpp, verbatim
void LLAgent::standUp()
{
//  setControlFlags(AGENT_CONTROL_STAND_UP);
// [RLVa:KB] - Checked: 2010-03-07 (RLVa-1.2.0c) | Added: RLVa-1.2.0a
    // RELEASE-RLVa: [SL-2.0.0] Check this function's callers since usually they require explicit blocking
    if ( (!rlv_handler_t::isEnabled()) || (RlvActions::canStand()) )
    {
        setControlFlags(AGENT_CONTROL_STAND_UP);
    }
// [/RLVa:KB]
}

// llagent.cpp, verbatim
LLVector3 LLAgent::getVelocity() const
{
    if (isAgentAvatarValid())
    {
        return gAgentAvatarp->getVelocity();
    }
    else
    {
        return LLVector3::zero;
    }
}

// llagent.cpp, verbatim
void LLAgent::sitDown()
{
// [RLVa:KB] - Checked: RLVa-1.2.1
    if (!RlvActions::canGroundSit())
        return;
// [/RLVa:KB]

    setControlFlags(AGENT_CONTROL_SIT_ON_GROUND);
}

// llagent.cpp, verbatim
void LLAgent::rotate(F32 angle, const LLVector3 &axis)
{
    mFrameAgent.rotate(angle, axis);
}

// llagent.cpp, verbatim
void LLAgent::rotate(F32 angle, F32 x, F32 y, F32 z)
{
    mFrameAgent.rotate(angle, x, y, z);
}

// llagent.cpp, verbatim
void LLAgent::rotate(const LLMatrix3 &matrix)
{
    mFrameAgent.rotate(matrix);
}

// llagent.cpp, verbatim
void LLAgent::rotate(const LLQuaternion &quaternion)
{
    mFrameAgent.rotate(quaternion);
}

// llagent.cpp, verbatim
void LLAgent::pitch(F32 angle)
{
    // don't let user pitch if pointed almost all the way down or up

    // A dot B = mag(A) * mag(B) * cos(angle between A and B)
    // so... cos(angle between A and B) = A dot B / mag(A) / mag(B)
    //                                  = A dot B for unit vectors

    LLVector3 skyward = getReferenceUpVector();

    // clamp pitch to limits
    if (angle >= 0.f)
    {
        const F32 look_down_limit = 179.f * DEG_TO_RAD;
        F32 angle_from_skyward = acos(mFrameAgent.getAtAxis() * skyward);
        if (angle_from_skyward + angle > look_down_limit)
        {
            angle = look_down_limit - angle_from_skyward;
        }
    }
    else if (angle < 0.f)
    {
        const F32 look_up_limit = 5.f * DEG_TO_RAD;
        const LLVector3& viewer_camera_pos = LLViewerCamera::getInstance()->getOrigin();
        LLVector3 agent_focus_pos = getPosAgentFromGlobal(gAgentCamera.calcFocusPositionTargetGlobal());
        LLVector3 look_dir = agent_focus_pos - viewer_camera_pos;
        F32 angle_from_skyward = angle_between(look_dir, skyward);
        if (angle_from_skyward + angle < look_up_limit)
        {
            angle = look_up_limit - angle_from_skyward;
        }
    }

    if (fabs(angle) > 1e-4)
    {
        mFrameAgent.pitch(angle);
    }
}

// llagent.cpp, verbatim
void LLAgent::roll(F32 angle)
{
    mFrameAgent.roll(angle);
}

// llagent.cpp, verbatim
void LLAgent::yaw(F32 angle)
{
    if (!rotateGrabbed())
    {
        mFrameAgent.rotate(angle, getReferenceUpVector());
    }
}

// llagent.cpp, verbatim
LLQuaternion LLAgent::getQuat() const
{
    return mFrameAgent.getQuaternion();
}

// llagent.cpp, verbatim
U32 LLAgent::getControlFlags()
{
    // <FS> Ignore prejump and always fly
    //return mControlFlags;
    if (LLAgent::mIgnorePrejump)
    {
        return mControlFlags | AGENT_CONTROL_FINISH_ANIM;
    }
    else
    {
        return mControlFlags;
    }
    // </FS>
}

// llagent.cpp, verbatim
void LLAgent::resetControlFlags()
{
    // reset all of the ephemeral flags
    // some flags are managed elsewhere
    mControlFlags &= AGENT_CONTROL_AWAY | AGENT_CONTROL_FLY | AGENT_CONTROL_MOUSELOOK;
}

// llagent.cpp, verbatim
void LLAgent::startAutoPilotGlobal(
    const LLVector3d &target_global,
    const std::string& behavior_name,
    const LLQuaternion *target_rotation,
    void (*finish_callback)(bool, void *),
    void *callback_data,
    F32 stop_distance,
    F32 rot_threshold,
    bool allow_flying)
{
    if (!isAgentAvatarValid())
    {
        return;
    }

    if (target_global.isExactlyZero())
    {
        LL_WARNS() << "Canceling attempt to start autopilot towards invalid position" << LL_ENDL;
        return;
    }

    // Are there any pending callbacks from previous auto pilot requests?
    if (mAutoPilotFinishedCallback)
    {
        mAutoPilotFinishedCallback(dist_vec(gAgent.getPositionGlobal(), mAutoPilotTargetGlobal) < mAutoPilotStopDistance, mAutoPilotCallbackData);
    }

    mAutoPilotFinishedCallback = finish_callback;
    mAutoPilotCallbackData = callback_data;
    mAutoPilotRotationThreshold = rot_threshold;
    mAutoPilotBehaviorName = behavior_name;
    mAutoPilotAllowFlying = allow_flying;

    LLVector3d delta_pos( target_global );
    delta_pos -= getPositionGlobal();
    F64 distance = delta_pos.magVec();
    LLVector3d trace_target = target_global;

    trace_target.mdV[VZ] -= 10.f;

    LLVector3d intersection;
    LLVector3 normal;
    LLViewerObject *hit_obj;
    F32 heightDelta = LLWorld::getInstance()->resolveStepHeightGlobal(NULL, target_global, trace_target, intersection, normal, &hit_obj);

    if (stop_distance > 0.f)
    {
        mAutoPilotStopDistance = stop_distance;
    }
    else
    {
        // Guess at a reasonable stop distance.
        mAutoPilotStopDistance = (F32) sqrt( distance );
        if (mAutoPilotStopDistance < 0.5f)
        {
            mAutoPilotStopDistance = 0.5f;
        }
    }

    if (mAutoPilotAllowFlying)
    {
        mAutoPilotFlyOnStop = getFlying();
    }
    else
    {
        mAutoPilotFlyOnStop = false;
    }

    if (distance > 30.0 && mAutoPilotAllowFlying)
    {
        setFlying(true);
    }

    if ( distance > 1.f &&
        mAutoPilotAllowFlying &&
        heightDelta > (sqrtf(mAutoPilotStopDistance) + 1.f))
    {
        setFlying(true);
        // Do not force flying for "Sit" behavior to prevent flying after pressing "Stand"
        // from an object. See EXT-1655.
        if ("Sit" != mAutoPilotBehaviorName)
            mAutoPilotFlyOnStop = true;
    }

    mAutoPilot = true;
    setAutoPilotTargetGlobal(target_global);

    if (target_rotation)
    {
        mAutoPilotUseRotation = true;
        mAutoPilotTargetFacing = LLVector3::x_axis * *target_rotation;
        mAutoPilotTargetFacing.mV[VZ] = 0.f;
        mAutoPilotTargetFacing.normalize();
    }
    else
    {
        mAutoPilotUseRotation = false;
    }

    mAutoPilotNoProgressFrameCount = 0;
}

// llagent.cpp, verbatim
void LLAgent::setAutoPilotTargetGlobal(const LLVector3d &target_global)
{
    if (mAutoPilot)
    {
        mAutoPilotTargetGlobal = target_global;

        // trace ray down to find height of destination from ground
        LLVector3d traceEndPt = target_global;
        traceEndPt.mdV[VZ] -= 20.f;

        LLVector3d targetOnGround;
        LLVector3 groundNorm;
        LLViewerObject *obj;

        LLWorld::getInstance()->resolveStepHeightGlobal(NULL, target_global, traceEndPt, targetOnGround, groundNorm, &obj);
        // Note: this might malfunction for sitting agent, since pelvis stays same, but agent's position becomes lower
        // But for autopilot to work we assume that agent is standing and ready to go.
        F64 target_height = llmax((F64)gAgentAvatarp->getPelvisToFoot(), target_global.mdV[VZ] - targetOnGround.mdV[VZ]);

        // clamp z value of target to minimum height above ground
        mAutoPilotTargetGlobal.mdV[VZ] = targetOnGround.mdV[VZ] + target_height;
        mAutoPilotTargetDist = (F32)dist_vec(gAgent.getPositionGlobal(), mAutoPilotTargetGlobal);
    }
}

// llagent.cpp, verbatim
void LLAgent::startFollowPilot(const LLUUID &leader_id, bool allow_flying, F32 stop_distance)
{
    mLeaderID = leader_id;
    if ( mLeaderID.isNull() ) return;

    LLViewerObject* object = gObjectList.findObject(mLeaderID);
    if (!object)
    {
        mLeaderID = LLUUID::null;
        return;
    }

    startAutoPilotGlobal(object->getPositionGlobal(),
                         std::string(), // behavior_name
                         NULL,          // target_rotation
                         NULL,          // finish_callback
                         NULL,          // callback_data
                         stop_distance,
                         0.03f,         // rotation_threshold
                         allow_flying);
}

// llagent.cpp, verbatim
void LLAgent::stopAutoPilot(bool user_cancel)
{
    if (mAutoPilot)
    {
        mAutoPilot = false;
        if (mAutoPilotUseRotation && !user_cancel)
        {
            resetAxes(mAutoPilotTargetFacing);
        }
        // Restore previous flying state before invoking mAutoPilotFinishedCallback to allow
        // callback function to change the flying state (like in near_sit_down_point()).
        // If the user cancelled, don't change the fly state
        if (!user_cancel)
        {
            setFlying(mAutoPilotFlyOnStop);
        }
        //NB: auto pilot can terminate for a reason other than reaching the destination
        if (mAutoPilotFinishedCallback)
        {
            mAutoPilotFinishedCallback(!user_cancel && dist_vec(gAgent.getPositionGlobal(), mAutoPilotTargetGlobal) < mAutoPilotStopDistance, mAutoPilotCallbackData);
            mAutoPilotFinishedCallback = NULL;
        }
        mLeaderID = LLUUID::null;

        setControlFlags(AGENT_CONTROL_STOP);

        if (user_cancel && !mAutoPilotBehaviorName.empty())
        {
            if (mAutoPilotBehaviorName == "Sit")
                LL_INFOS("Agent") << "Autopilot-Sit was canceled by user action" << LL_ENDL;
            else if (mAutoPilotBehaviorName == "Attach")
                LLNotificationsUtil::add("CancelledAttach");
            else
                LLNotificationsUtil::add("Cancelled");
        }
    }
}

// llagent.cpp, verbatim
void LLAgent::autoPilot(F32 *delta_yaw)
{
    if (mAutoPilot)
    {
        if (!mLeaderID.isNull())
        {
            LLViewerObject* object = gObjectList.findObject(mLeaderID);
            if (!object)
            {
                stopAutoPilot();
                return;
            }
            mAutoPilotTargetGlobal = object->getPositionGlobal();
        }

        if (!isAgentAvatarValid()) return;

        if (gAgentAvatarp->mInAir && mAutoPilotAllowFlying)
        {
            setFlying(true);
        }

        LLVector3 at;
        at.setVec(mFrameAgent.getAtAxis());
        LLVector3 target_agent = getPosAgentFromGlobal(mAutoPilotTargetGlobal);
        LLVector3 direction = target_agent - getPositionAgent();

        F32 target_dist = direction.magVec();

        if (target_dist >= mAutoPilotTargetDist)
        {
            mAutoPilotNoProgressFrameCount++;
            bool out_of_time = false;
            if (getFlying())
            {
                out_of_time = mAutoPilotNoProgressFrameCount > AUTOPILOT_MAX_TIME_NO_PROGRESS_FLY * gFPSClamped;
            }
            else
            {
                out_of_time = mAutoPilotNoProgressFrameCount > AUTOPILOT_MAX_TIME_NO_PROGRESS_WALK * gFPSClamped;
            }
            if (out_of_time)
            {
                stopAutoPilot();
                return;
            }
        }

        mAutoPilotTargetDist = target_dist;

        // Make this a two-dimensional solution
        at.mV[VZ] = 0.f;
        direction.mV[VZ] = 0.f;

        at.normalize();
        F32 xy_distance = direction.normalize();

        F32 yaw = 0.f;
        if (mAutoPilotTargetDist > mAutoPilotStopDistance)
        {
            yaw = angle_between(mFrameAgent.getAtAxis(), direction);
        }
        else if (mAutoPilotUseRotation)
        {
            // we're close now just aim at target facing
            yaw = angle_between(at, mAutoPilotTargetFacing);
            direction = mAutoPilotTargetFacing;
        }

        yaw = 4.f * yaw / gFPSClamped;

        // figure out which direction to turn
        LLVector3 scratch(at % direction);

        if (scratch.mV[VZ] > 0.f)
        {
            setControlFlags(AGENT_CONTROL_YAW_POS);
        }
        else
        {
            yaw = -yaw;
            setControlFlags(AGENT_CONTROL_YAW_NEG);
        }

        *delta_yaw = yaw;

        // Compute when to start slowing down
        F32 slow_distance;
        if (getFlying())
        {
            slow_distance = llmax(8.f, mAutoPilotStopDistance + 5.f);
        }
        else
        {
            slow_distance = llmax(3.f, mAutoPilotStopDistance + 2.f);
        }

        // If we're flying, handle autopilot points above or below you.
        if (getFlying() && xy_distance < AUTOPILOT_HEIGHT_ADJUST_DISTANCE)
        {
            if (isAgentAvatarValid())
            {
                F64 current_height = gAgentAvatarp->getPositionGlobal().mdV[VZ];
                F32 delta_z = (F32)(mAutoPilotTargetGlobal.mdV[VZ] - current_height);
                F32 slope = delta_z / xy_distance;
                if (slope > 0.45f && delta_z > 6.f)
                {
                    setControlFlags(AGENT_CONTROL_FAST_UP | AGENT_CONTROL_UP_POS);
                }
                else if (slope > 0.002f && delta_z > 0.5f)
                {
                    setControlFlags(AGENT_CONTROL_UP_POS);
                }
                else if (slope < -0.45f && delta_z < -6.f && current_height > AUTOPILOT_MIN_TARGET_HEIGHT_OFF_GROUND)
                {
                    setControlFlags(AGENT_CONTROL_FAST_UP | AGENT_CONTROL_UP_NEG);
                }
                else if (slope < -0.002f && delta_z < -0.5f && current_height > AUTOPILOT_MIN_TARGET_HEIGHT_OFF_GROUND)
                {
                    setControlFlags(AGENT_CONTROL_UP_NEG);
                }
            }
        }

        //  calculate delta rotation to target heading
        F32 delta_target_heading = angle_between(mFrameAgent.getAtAxis(), mAutoPilotTargetFacing);

        if (xy_distance > slow_distance && yaw < (F_PI / 10.f))
        {
            // walking/flying fast
            setControlFlags(AGENT_CONTROL_FAST_AT | AGENT_CONTROL_AT_POS);
        }
        else if (mAutoPilotTargetDist > mAutoPilotStopDistance)
        {
            // walking/flying slow
            U32 movement_flag = 0;

            if (at * direction > 0.9f)
            {
                movement_flag = AGENT_CONTROL_AT_POS;
            }
            else if (at * direction < -0.9f)
            {
                movement_flag = AGENT_CONTROL_AT_NEG;
            }

            if (getFlying())
            {
                // flying is too fast and has high inertia, artificially slow it down
                // Don't update flags too often, server might not react
                static U64 last_time_microsec = 0;
                U64 time_microsec = LLTimer::getTotalTime();
                U64 delta = time_microsec - last_time_microsec;
                // fly during ~0-40 ms, stop during ~40-250 ms
                if (delta > 250000) // 250ms
                {
                    // reset even if !movement_flag
                    last_time_microsec = time_microsec;
                }
                else if (delta > 40000) // 40 ms
                {
                    clearControlFlags(AGENT_CONTROL_AT_POS | AGENT_CONTROL_AT_POS);
                    movement_flag = 0;
                }
            }

            if (movement_flag)
            {
                setControlFlags(movement_flag);
            }
        }

        // check to see if we need to keep rotating to target orientation
        if (mAutoPilotTargetDist < mAutoPilotStopDistance)
        {
            setControlFlags(AGENT_CONTROL_STOP);
            if(!mAutoPilotUseRotation || (delta_target_heading < mAutoPilotRotationThreshold))
            {
                stopAutoPilot();
            }
        }
    }
}

// llagent.cpp, verbatim
void LLAgent::propagate(const F32 dt)
{
    // Update UI based on agent motion
    LLFloaterMove *floater_move = LLFloaterReg::findTypedInstance<LLFloaterMove>("moveview");
    if (floater_move)
    {
        floater_move->mForwardButton   ->setToggleState( gAgentCamera.getAtKey() > 0 || gAgentCamera.getWalkKey() > 0 );
        floater_move->mBackwardButton  ->setToggleState( gAgentCamera.getAtKey() < 0 || gAgentCamera.getWalkKey() < 0 );
        floater_move->mTurnLeftButton  ->setToggleState( gAgentCamera.getYawKey() > 0.f );
        floater_move->mTurnRightButton ->setToggleState( gAgentCamera.getYawKey() < 0.f );
        floater_move->mSlideLeftButton  ->setToggleState( gAgentCamera.getLeftKey() > 0.f );
        floater_move->mSlideRightButton ->setToggleState( gAgentCamera.getLeftKey() < 0.f );
        floater_move->mMoveUpButton    ->setToggleState( gAgentCamera.getUpKey() > 0 );
        floater_move->mMoveDownButton  ->setToggleState( gAgentCamera.getUpKey() < 0 );
    }

    // handle rotation based on keyboard levels
    // libcrystalfrost: in renderer camera mode (cf_set_camera_control(2)) the renderer turns the agent from its own
    // keys (its control flags arrive in cf_camera_state.control_flags)
    if (fabs(dt) > 1e-6 && !cf::renderer_camera::active())
    {
        if (fabs(gAgentCamera.getYawKey()) > 1e-6)
        {
            static const F32 YAW_RATE = 90.f * DEG_TO_RAD;   // radians per second
            yaw(YAW_RATE * gAgentCamera.getYawKey() * dt);
        }

        if (fabs(gAgentCamera.getPitchKey()) > 1e-6)
        {
            static const F32 PITCH_RATE = 90.f * DEG_TO_RAD; // radians per second
            pitch(PITCH_RATE * gAgentCamera.getPitchKey() * dt);
        }
    }

    // handle auto-land behavior
    if (isAgentAvatarValid())
    {
        bool in_air = gAgentAvatarp->mInAir;
        LLVector3 land_vel = getVelocity();
        land_vel.mV[VZ] = 0.f;

        static LLCachedControl<bool> automatic_fly(gSavedSettings, "AutomaticFly"); // <FS:PP> Speed optimisation
        if (!in_air
            && gAgentCamera.getUpKey() < 0
            && land_vel.magVecSquared() < MAX_VELOCITY_AUTO_LAND_SQUARED
            // <FS:PP> Speed optimisation
            // && gSavedSettings.getBOOL("AutomaticFly"))
            && automatic_fly())
            // </FS:PP>
        {
            // land automatically
            setFlying(false);
        }
    }

    gAgentCamera.clearGeneralKeys();
}

// llagent.cpp, verbatim
void LLAgent::updateAgentPosition(const F32 dt, const F32 yaw_radians, const S32 mouse_x, const S32 mouse_y)
{
    static LLCachedControl<F32> hint_timeout(gSavedSettings, "NotMovingHintTimeout");
    if (mMoveTimer.getStarted() && mMoveTimer.getElapsedTimeF32() > hint_timeout)
    {
        LLFirstUse::notMoving();
    }

    propagate(dt);

    // static S32 cameraUpdateCount = 0;

    rotate(yaw_radians, 0, 0, 1);

    //
    // Check for water and land collision, set underwater flag
    //

    gAgentCamera.updateLookAt(mouse_x, mouse_y);

    // When agent has no parents, position updates come from setPositionAgent()
    // But when agent has a parent (ex: is seated), position remains unchanged
    // relative to parent and no parent's position update trigger
    // setPositionAgent().
    // But EEP's sky track selection still needs an update if agent has a parent
    // and parent moves (ex: vehicles).
    if (isAgentAvatarValid()
        && gAgentAvatarp->getParent()
        && !mOnPositionChanged.empty()
        )
    {
        LLVector3d new_position = getPositionGlobal();
        if ((mLastTestGlobal - new_position).lengthSquared() > 1.0)
        {
            // If the position has changed by more than 1 meter since the last time we triggered.
            // filters out some noise.
            mLastTestGlobal = new_position;
            mOnPositionChanged(mFrameAgent.getOrigin(), new_position);
        }
    }
}

// llagent.cpp, verbatim
LLQuaternion LLAgent::getHeadRotation()
{
    if (!isAgentAvatarValid() || !gAgentAvatarp->mPelvisp || !gAgentAvatarp->mHeadp)
    {
        return LLQuaternion::DEFAULT;
    }

    if (!gAgentCamera.cameraMouselook())
    {
        return gAgentAvatarp->getRotation();
    }

    // We must be in mouselook
    LLVector3 look_dir( LLViewerCamera::getInstance()->getAtAxis() );
    LLVector3 up = look_dir % mFrameAgent.getLeftAxis();
    LLVector3 left = up % look_dir;

    LLQuaternion rot(look_dir, left, up);
    if (gAgentAvatarp->getParent())
    {
        rot = rot * ~gAgentAvatarp->getParent()->getRotation();
    }

    return rot;
}

// llagent.cpp, verbatim
bool LLAgent::leftButtonGrabbed() const
{
    const bool camera_mouse_look = gAgentCamera.cameraMouselook();
    return (!camera_mouse_look && mControlsTakenCount[CONTROL_LBUTTON_DOWN_INDEX] > 0)
        || (camera_mouse_look && mControlsTakenCount[CONTROL_ML_LBUTTON_DOWN_INDEX] > 0)
        || (!camera_mouse_look && mControlsTakenPassedOnCount[CONTROL_LBUTTON_DOWN_INDEX] > 0)
        || (camera_mouse_look && mControlsTakenPassedOnCount[CONTROL_ML_LBUTTON_DOWN_INDEX] > 0);
}

// llagent.cpp, verbatim
bool LLAgent::rotateGrabbed() const
{
    return (mControlsTakenCount[CONTROL_YAW_POS_INDEX] > 0)
        || (mControlsTakenCount[CONTROL_YAW_NEG_INDEX] > 0);
}

// llagent.cpp, verbatim
bool LLAgent::forwardGrabbed() const
{
    return (mControlsTakenCount[CONTROL_AT_POS_INDEX] > 0);
}

// llagent.cpp, verbatim
bool LLAgent::backwardGrabbed() const
{
    return (mControlsTakenCount[CONTROL_AT_NEG_INDEX] > 0);
}

// llagent.cpp, verbatim
bool LLAgent::upGrabbed() const
{
    return (mControlsTakenCount[CONTROL_UP_POS_INDEX] > 0);
}

// llagent.cpp, verbatim
bool LLAgent::downGrabbed() const
{
    return (mControlsTakenCount[CONTROL_UP_NEG_INDEX] > 0);
}

// llagent.cpp, verbatim
//static
void LLAgent::processScriptControlChange(LLMessageSystem *msg, void **)
{
    S32 block_count = msg->getNumberOfBlocks("Data");
    for (S32 block_index = 0; block_index < block_count; block_index++)
    {
        bool take_controls;
        U32 controls;
        bool passon;
        U32 i;
        msg->getBOOL("Data", "TakeControls", take_controls, block_index);
        if (take_controls)
        {
            // take controls
            msg->getU32("Data", "Controls", controls, block_index );
            msg->getBOOL("Data", "PassToAgent", passon, block_index );
            for (i = 0; i < TOTAL_CONTROLS; i++)
            {
                if (controls & ( 1 << i))
                {
                    if (passon)
                    {
                        gAgent.mControlsTakenPassedOnCount[i]++;
                    }
                    else
                    {
                        gAgent.mControlsTakenCount[i]++;
                    }
                }
            }
        }
        else
        {
            // release controls
            msg->getU32("Data", "Controls", controls, block_index );
            msg->getBOOL("Data", "PassToAgent", passon, block_index );
            for (i = 0; i < TOTAL_CONTROLS; i++)
            {
                if (controls & ( 1 << i))
                {
                    if (passon)
                    {
                        gAgent.mControlsTakenPassedOnCount[i]--;
                        if (gAgent.mControlsTakenPassedOnCount[i] < 0)
                        {
                            gAgent.mControlsTakenPassedOnCount[i] = 0;
                        }
                    }
                    else
                    {
                        gAgent.mControlsTakenCount[i]--;
                        if (gAgent.mControlsTakenCount[i] < 0)
                        {
                            gAgent.mControlsTakenCount[i] = 0;
                        }
                    }
                }
            }
        }
    }
}

// llagent.cpp, verbatim
bool LLAgent::anyControlGrabbed() const
{
    for (U32 i = 0; i < TOTAL_CONTROLS; i++)
    {
        if (gAgent.mControlsTakenCount[i] > 0)
            return true;
        if (gAgent.mControlsTakenPassedOnCount[i] > 0)
            return true;
    }
    return false;
}

// llagent.cpp, verbatim
bool LLAgent::isControlGrabbed(S32 control_index) const
{
    return mControlsTakenCount[control_index] > 0;
}

// llagent.cpp, verbatim
void LLAgent::forceReleaseControls()
{
    gMessageSystem->newMessage("ForceScriptControlRelease");
    gMessageSystem->nextBlock("AgentData");
    gMessageSystem->addUUID("AgentID", getID());
    gMessageSystem->addUUID("SessionID", getSessionID());
    sendReliableMessage();
}

// llagent.cpp, verbatim
void LLAgent::togglePhantom()
{
    make_ui_sound("UISndMovelockToggle");
    mPhantom = !mPhantom;
    if (mPhantom)
    {
        LLNotificationsUtil::add("PhantomOn", LLSD());
    }
    else
    {
        LLNotificationsUtil::add("PhantomOff", LLSD());
    }
}

// llagent.cpp, verbatim
bool LLAgent::getPhantom() const
{
    return mPhantom;
}

// llagent.cpp, verbatim
void LLAgent::ageChat()
{
    if (isAgentAvatarValid())
    {
        // get amount of time since I last chatted
        F64 elapsed_time = (F64)gAgentAvatarp->mChatTimer.getElapsedTimeF32();
        // add in frame time * 3 (so it ages 4x)
        gAgentAvatarp->mChatTimer.setAge(elapsed_time + (F64)gFrameDTClamped * (CHAT_AGE_FAST_RATE - 1.0));
    }
}

// llagent.cpp, verbatim
boost::signals2::connection LLAgent::whenPositionChanged(position_signal_t::slot_type fn)
{
    return mOnPositionChanged.connect(fn);
}

// llagent.cpp, verbatim
F64 LLAgent::getDistanceTraveled() const
{
    return mDistanceTraveled;
}

// llagent.cpp, verbatim
void LLAgent::endAnimationUpdateUI()
{
    if (LLApp::isExiting()
        || !gViewerWindow
        || !gMenuBarView
        || !gToolBarView
        /* CF-PORT-NEXT(UI): || !gStatusBar */)
    {
        return;
    }

    if (gAgentCamera.getCameraMode() == gAgentCamera.getLastCameraMode())
    {
        // We're already done endAnimationUpdateUI for this transition.
        return;
    }

    // clean up UI from mode we're leaving
    if (gAgentCamera.getLastCameraMode() == CAMERA_MODE_MOUSELOOK )
    {
        // <FS:Zi> Unhide chat bar, unless autohide is enabled
        gSavedSettings.setBOOL("MouseLookEnabled", false);
        if(!gSavedSettings.getBOOL("AutohideChatBar"))
            FSNearbyChat::instance().showDefaultChatBar(true);
        // </FS:Zi>

        gToolBarView->setToolBarsVisible(true);
        // show mouse cursor
        gViewerWindow->showCursor();
        // show menus
        gMenuBarView->setVisible(true);
        // <FS:Ansariel> Separate navigation and favorites panel
        LLNavigationBar::instance().getView()->setVisible(true);
        // CF-PORT-NEXT(UI): the status bar: gStatusBar->setVisibleForMouselook(true);

        // <FS:Zi> We don't use the mini location panel in Firestorm
        // static LLCachedControl<bool> show_mini_location_panel(gSavedSettings, "ShowMiniLocationPanel");
        // if (show_mini_location_panel)
        // {
        //  LLPanelTopInfoBar::getInstance()->setVisible(true);
        // }
        // </FS:Zi>

        // CF-PORT-NEXT(CHICLETS): the chiclet bar: LLChicletBar::getInstance()->setVisible(true);

        LLPanelStandStopFlying::getInstance()->setVisible(true);

        // CF-CUT(TOOLS) the camera mode's toolset is the renderer's (unity/Runtime/Tools/LLToolMgr.cs, ToolManager): LLToolMgr::getInstance()->setCurrentToolset(gBasicToolset);
        LLFloaterCamera::onLeavingMouseLook();

        if (mMouselookModeOutSignal)
        {
            (*mMouselookModeOutSignal)();
        }

        // Only pop if we have pushed...
        if (true == mViewsPushed)
        {
#if 0 // Use this once all floaters are registered
            LLFloaterReg::restoreVisibleInstances();
#else // Use this for now
            LLFloaterView::skip_list_t skip_list;
            if (LLFloaterReg::findInstance("mini_map"))
            {
                skip_list.insert(LLFloaterReg::findInstance("mini_map"));
            }
            // <FS:Ansariel> Beacons floater doesn't need to be open for us to show beacons
            //if (LLFloaterReg::findInstance("beacons"))
            //{
            //  skip_list.insert(LLFloaterReg::findInstance("beacons"));
            //}
            // </FS:Ansariel>
            if(gSavedSettings.getBOOL("FSShowStatsBarInMouselook"))
            {
                skip_list.insert(LLFloaterReg::findInstance("stats"));
            }
            // <FS:LO> //FIRE-6385: Show all script dialogs still after leaving mouselook
            for (LLFloater *tmp : LLFloaterReg::getFloaterList("script_floater"))
            {
                skip_list.insert(tmp);
            }
            // </FS:LO>
            // <FS:Ansariel> Skip restoring conversations and radar floater
            if (gSavedSettings.getBOOL("FSShowConvoAndRadarInML"))
            {
                skip_list.insert(LLFloaterReg::findInstance("fs_radar"));
                skip_list.insert(LLFloaterReg::findInstance("fs_im_container"));
            }
            // </FS:Ansariel>

            // <FS:Ansariel> [FS communication UI] Commented out so far.
            //               Maybe check if need it to close standalone IM floater
            //               when going into mouselook
            //LLFloaterIMContainer* im_box = LLFloaterReg::getTypedInstance<LLFloaterIMContainer>("im_container");
            //LLFloaterIMContainer::floater_list_t conversations;
            //im_box->getDetachedConversationFloaters(conversations);
            //for (LLFloater* conversation : conversations)
            //{
            //  LL_INFOS() << "skip_list.insert(session_floater): " << conversation->getTitle() << LL_ENDL;
            //  skip_list.insert(conversation);
            //}
            // </FS:Ansariel> [FS communication UI]

            gFloaterView->popVisibleAll(skip_list);
#endif
            mViewsPushed = false;
            gFocusMgr.setKeyboardFocus(NULL);   // <FS:Zi> make sure no floater has focus  after restoring them
        }
        // <FS:PP> FIRE-11312: Exiting Mouselook puts keyboard focus on Nearby Chat bar
        else if(gSavedSettings.getBOOL("FSShowInterfaceInMouselook"))
        {
            gFocusMgr.setKeyboardFocus(NULL);
        }
        // </FS:PP>

        gAgentCamera.setLookAt(LOOKAT_TARGET_CLEAR);
        if( gMorphView )
        {
            gMorphView->setVisible( false );
        }

        // Disable mouselook-specific animations
        if (isAgentAvatarValid())
        {
            if( gAgentAvatarp->isAnyAnimationSignaled(AGENT_GUN_AIM_ANIMS, NUM_AGENT_GUN_AIM_ANIMS) )
            {
                if (gAgentAvatarp->mSignaledAnimations.find(ANIM_AGENT_AIM_RIFLE_R) != gAgentAvatarp->mSignaledAnimations.end())
                {
                    sendAnimationRequest(ANIM_AGENT_AIM_RIFLE_R, ANIM_REQUEST_STOP);
                    sendAnimationRequest(ANIM_AGENT_HOLD_RIFLE_R, ANIM_REQUEST_START);
                }
                if (gAgentAvatarp->mSignaledAnimations.find(ANIM_AGENT_AIM_HANDGUN_R) != gAgentAvatarp->mSignaledAnimations.end())
                {
                    sendAnimationRequest(ANIM_AGENT_AIM_HANDGUN_R, ANIM_REQUEST_STOP);
                    sendAnimationRequest(ANIM_AGENT_HOLD_HANDGUN_R, ANIM_REQUEST_START);
                }
                if (gAgentAvatarp->mSignaledAnimations.find(ANIM_AGENT_AIM_BAZOOKA_R) != gAgentAvatarp->mSignaledAnimations.end())
                {
                    sendAnimationRequest(ANIM_AGENT_AIM_BAZOOKA_R, ANIM_REQUEST_STOP);
                    sendAnimationRequest(ANIM_AGENT_HOLD_BAZOOKA_R, ANIM_REQUEST_START);
                }
                if (gAgentAvatarp->mSignaledAnimations.find(ANIM_AGENT_AIM_BOW_L) != gAgentAvatarp->mSignaledAnimations.end())
                {
                    sendAnimationRequest(ANIM_AGENT_AIM_BOW_L, ANIM_REQUEST_STOP);
                    sendAnimationRequest(ANIM_AGENT_HOLD_BOW_L, ANIM_REQUEST_START);
                }
            }
        }
    }
    else if (gAgentCamera.getLastCameraMode() == CAMERA_MODE_CUSTOMIZE_AVATAR)
    {
        // make sure we ask to save changes

        // CF-CUT(TOOLS) the camera mode's toolset is the renderer's (unity/Runtime/Tools/LLToolMgr.cs, ToolManager): LLToolMgr::getInstance()->setCurrentToolset(gBasicToolset);
        if( gMorphView )
        {
            gMorphView->setVisible( false );
        }

        if (isAgentAvatarValid())
        {
            if(mCustomAnim)
            {
                sendAnimationRequest(ANIM_AGENT_CUSTOMIZE, ANIM_REQUEST_STOP);
                sendAnimationRequest(ANIM_AGENT_CUSTOMIZE_DONE, ANIM_REQUEST_START);

                mCustomAnim = false ;
            }

        }
        gAgentCamera.setLookAt(LOOKAT_TARGET_CLEAR);

        LLFloaterCamera::onAvatarEditingAppearance(false);
    }

    //---------------------------------------------------------------------
    // Set up UI for mode we're entering
    //---------------------------------------------------------------------
    if (gAgentCamera.getCameraMode() == CAMERA_MODE_MOUSELOOK)
    {
        // <FS:PP> FIRE-8868: Show UI in mouselook
        if(!gSavedSettings.getBOOL("FSShowInterfaceInMouselook"))
        {
        // </FS:PP>

        // clean up UI
        // first show anything hidden by UI toggle
        gViewerWindow->setUIVisibility(true);

        // then hide stuff we want hidden for mouselook
        gToolBarView->setToolBarsVisible(false);
        gMenuBarView->setVisible(false);
        // <FS:Ansariel> Separate navigation and favorites panel
        LLNavigationBar::instance().getView()->setVisible(false);
        // CF-PORT-NEXT(UI): the status bar: gStatusBar->setVisibleForMouselook(false);

        // <FS:Zi> We don't use the mini location panel in Firestorm
        // LLPanelTopInfoBar::getInstance()->setVisible(false);

        // CF-PORT-NEXT(CHICLETS): the chiclet bar: LLChicletBar::getInstance()->setVisible(false);

        LLPanelStandStopFlying::getInstance()->setVisible(false);

        // <FS:Zi> Hide chat bar in mouselook mode, unless there is text in it
        gSavedSettings.setBOOL("MouseLookEnabled",true);
        if(FSNearbyChat::instance().defaultChatBarIsIdle())
            FSNearbyChat::instance().showDefaultChatBar(false);
        // </FS:Zi>

        // clear out camera lag effect
        // <FS:PP> Commented out and moved lower for FIRE-8868: Show UI in mouselook
        // gAgentCamera.clearCameraLag();
        // </FS:PP>

        // JC - Added for always chat in third person option
        gFocusMgr.setKeyboardFocus(NULL);

        // CF-CUT(TOOLS) the camera mode's toolset is the renderer's (unity/Runtime/Tools/LLToolMgr.cs, ToolManager): LLToolMgr::getInstance()->setCurrentToolset(gMouselookToolset);
        mViewsPushed = true;

        // <FS:PP> Commented out and moved lower for FIRE-8868: Show UI in mouselook
        // if (mMouselookModeInSignal)
        // {
        //  (*mMouselookModeInSignal)();
        // }
        // </FS:PP>

        // hide all floaters except the mini map

#if 0 // Use this once all floaters are registered
        std::set<std::string> exceptions;
        exceptions.insert("mini_map");
        if(gSavedSettings.getBOOL("FSShowStatsBarInMouselook"))
        {
            exceptions.insert("stats");
        }
        exceptions.insert("script_floater"); // <FS:LO> //FIRE-6385: Show all script dialogs still after leaving mouselook
        LLFloaterReg::hideVisibleInstances(exceptions);
#else // Use this for now
        LLFloaterView::skip_list_t skip_list;
        skip_list.insert(LLFloaterReg::findInstance("mini_map"));
        // <FS:Ansariel> Beacons floater doesn't need to be open for us to show beacon
        //skip_list.insert(LLFloaterReg::findInstance("beacons"));
        if(gSavedSettings.getBOOL("FSShowStatsBarInMouselook"))
        {
            skip_list.insert(LLFloaterReg::findInstance("stats"));
        }
        // <FS:LO> //FIRE-6385: Show all script dialogs still when entering mouselook
        for (LLFloater* tmp : LLFloaterReg::getFloaterList("script_floater"))
        {
            skip_list.insert(tmp);
        }
        // </FS:LO>
        // <FS:Ansariel> Skip hiding conversations and radar floater
        if (gSavedSettings.getBOOL("FSShowConvoAndRadarInML"))
        {
            skip_list.insert(LLFloaterReg::findInstance("fs_radar"));
            skip_list.insert(LLFloaterReg::findInstance("fs_im_container"));
        }
        // </FS:Ansariel>
        gFloaterView->pushVisibleAll(false, skip_list);
#endif

        // <FS:PP> FIRE-8868: Show UI in mouselook
        gConsole->setVisible( true );

        } // Check ends here, anything below will be executed regardless of its state

        gAgentCamera.clearCameraLag();

        if (mMouselookModeInSignal)
        {
            (*mMouselookModeInSignal)();
        }
        // </FS:PP>

        if( gMorphView )
        {
            gMorphView->setVisible(false);
        }

        // <FS:PP> Commented out and moved few lines higher for FIRE-8868: Show UI in mouselook
        // gConsole->setVisible( true );

        if (isAgentAvatarValid())
        {
            // Trigger mouselook-specific animations
            if( gAgentAvatarp->isAnyAnimationSignaled(AGENT_GUN_HOLD_ANIMS, NUM_AGENT_GUN_HOLD_ANIMS) )
            {
                if (gAgentAvatarp->mSignaledAnimations.find(ANIM_AGENT_HOLD_RIFLE_R) != gAgentAvatarp->mSignaledAnimations.end())
                {
                    sendAnimationRequest(ANIM_AGENT_HOLD_RIFLE_R, ANIM_REQUEST_STOP);
                    sendAnimationRequest(ANIM_AGENT_AIM_RIFLE_R, ANIM_REQUEST_START);
                }
                if (gAgentAvatarp->mSignaledAnimations.find(ANIM_AGENT_HOLD_HANDGUN_R) != gAgentAvatarp->mSignaledAnimations.end())
                {
                    sendAnimationRequest(ANIM_AGENT_HOLD_HANDGUN_R, ANIM_REQUEST_STOP);
                    sendAnimationRequest(ANIM_AGENT_AIM_HANDGUN_R, ANIM_REQUEST_START);
                }
                if (gAgentAvatarp->mSignaledAnimations.find(ANIM_AGENT_HOLD_BAZOOKA_R) != gAgentAvatarp->mSignaledAnimations.end())
                {
                    sendAnimationRequest(ANIM_AGENT_HOLD_BAZOOKA_R, ANIM_REQUEST_STOP);
                    sendAnimationRequest(ANIM_AGENT_AIM_BAZOOKA_R, ANIM_REQUEST_START);
                }
                if (gAgentAvatarp->mSignaledAnimations.find(ANIM_AGENT_HOLD_BOW_L) != gAgentAvatarp->mSignaledAnimations.end())
                {
                    sendAnimationRequest(ANIM_AGENT_HOLD_BOW_L, ANIM_REQUEST_STOP);
                    sendAnimationRequest(ANIM_AGENT_AIM_BOW_L, ANIM_REQUEST_START);
                }
            }
            if (gAgentAvatarp->getParent())
            {
                LLVector3 at_axis = LLViewerCamera::getInstance()->getAtAxis();
                LLViewerObject* root_object = (LLViewerObject*)gAgentAvatarp->getRoot();
                if (root_object->flagCameraDecoupled())
                {
                    resetAxes(at_axis);
                }
                else
                {
                    resetAxes(at_axis * ~((LLViewerObject*)gAgentAvatarp->getParent())->getRenderRotation());
                }
            }
        }
    }
    else if (gAgentCamera.getCameraMode() == CAMERA_MODE_CUSTOMIZE_AVATAR)
    {
        // CF-CUT(TOOLS) the camera mode's toolset is the renderer's (unity/Runtime/Tools/LLToolMgr.cs, ToolManager): LLToolMgr::getInstance()->setCurrentToolset(gFaceEditToolset);
        if( gMorphView )
        {
            gMorphView->setVisible( true );
        }

        // freeze avatar
        if (isAgentAvatarValid())
        {
            mPauseRequest = gAgentAvatarp->requestPause();
        }

        LLFloaterCamera::onAvatarEditingAppearance(true);
    }

    if (isAgentAvatarValid())
    {
        gAgentAvatarp->updateAttachmentVisibility(gAgentCamera.getCameraMode());
    }

    if (gFloaterTools)
    {
        gFloaterTools->dirty();
    }

    // Don't let this be called more than once if the camera
    // mode hasn't changed.  --JC
    gAgentCamera.updateLastCamera();
}

// llagent.cpp, verbatim
void LLAgent::changeParcels()
{
    LL_DEBUGS("AgentLocation") << "Calling ParcelChanged callbacks" << LL_ENDL;
    // Notify anything that wants to know about parcel changes
    mParcelChangedSignal();
}

// llagent.cpp, verbatim
boost::signals2::connection LLAgent::addParcelChangedCallback(parcel_changed_callback_t cb)
{
    return mParcelChangedSignal.connect(cb);
}

// llmorphview.cpp
LLMorphView *gMorphView = NULL;

// llagent.cpp, verbatim
void LLAgent::sendMessage()
{
    if (gDisconnected)
    {
        LL_WARNS() << "Trying to send message when disconnected!" << LL_ENDL;
        return;
    }
    if (!mRegionp)
    {
        LL_ERRS() << "No region for agent yet!" << LL_ENDL;
        return;
    }
    gMessageSystem->sendMessage(mRegionp->getHost());
}

// llagent.cpp, verbatim (restored with LLSelectMgr)
bool LLAgent::canManageEstate() const
{
    return mRegionp && mRegionp->canManageEstate();
}

void LLAgent::friendsChanged()
{
    LLCollectProxyBuddies collector;
    LLAvatarTracker::instance().applyFunctor(collector);
    mProxyForAgents = collector.mProxy;
}

bool LLAgent::isGrantedProxy(const LLPermissions& perm)
{
    return (mProxyForAgents.count(perm.getOwner()) > 0);
}

void LLAgent::observeFriends()
{
    if(!mFriendObserver)
    {
        mFriendObserver = new LLAgentFriendObserver;
        LLAvatarTracker::instance().addObserver(mFriendObserver);
        friendsChanged();
    }
}

// llagent.cpp, verbatim (restored with the right-click menus)
bool LLAgent::inPrelude()
{
    return mRegionp && mRegionp->isPrelude();
}

// llagent.cpp, verbatim but for the voice check (restored with the menu bar)
//static
// llagent.cpp, verbatim
// static
void LLAgent::pressMicrophone(const LLSD& name)
{
    LLFirstUse::speak(false);

     LLVoiceClient::getInstance()->inputUserControlState(true);
}

// static
void LLAgent::releaseMicrophone(const LLSD& name)
{
    LLVoiceClient::getInstance()->inputUserControlState(false);
}

// static
void LLAgent::toggleMicrophone(const LLSD& name)
{
    LLVoiceClient::getInstance()->toggleUserPTTState();
}

// static
bool LLAgent::isMicrophoneOn(const LLSD& sdname)
{
    return LLVoiceClient::getInstance()->getUserPTTState();
}

bool LLAgent::isActionAllowed(const LLSD& sdname)
{
    bool retval = false;

    const std::string& param = sdname.asString();

    if (param == "speak")
    {
        // llagent.cpp, verbatim
        bool allow_agent_voice = false;
        LLVoiceChannel* channel = LLVoiceChannel::getCurrentVoiceChannel();
        if (channel != NULL)
        {
            if (channel->getSessionName().empty() && channel->getSessionID().isNull())
            {
                // default channel
                allow_agent_voice = LLViewerParcelMgr::getInstance()->allowAgentVoice();
            }
            else
            {
                allow_agent_voice = channel->isActive();
            }
        }

        if (gAgent.isVoiceConnected() &&
            allow_agent_voice &&
            !LLVoiceClient::getInstance()->inTuningMode())
        {
            retval = true;
        }
        else
        {
            retval = false;
        }
    }
    else if (param == "fs_when_not_sitting")
    {
        if (!gAgentAvatarp)
        {
            return false;
        }
        return !gAgentAvatarp->isSitting();
    }

    return retval;
}

// llagent.cpp, verbatim (restored with the status bar)
bool LLAgent::hasPowerInActiveGroup(U64 power) const
{
    return (mGroupID.notNull() && (hasPowerInGroup(mGroupID, power)));
}

// llagent.cpp, verbatim (restored with the preferences: maturity / access and the user info)
bool LLAgent::wantsPGOnly() const
{
    return mAgentAccess->wantsPGOnly();
}

bool LLAgent::canAccessMature() const
{
    return mAgentAccess->canAccessMature();
}

bool LLAgent::canAccessAdult() const
{
    return mAgentAccess->canAccessAdult();
}

// llagent.cpp, verbatim (restored with audio: attached sounds and sound triggers play if region maturity permits)
bool LLAgent::canAccessMaturityInRegion( U64 region_handle ) const
{
    LLViewerRegion *regionp = LLWorld::getInstance()->getRegionFromHandle( region_handle );
    if( regionp )
    {
        switch( regionp->getSimAccess() )
        {
            case SIM_ACCESS_MATURE:
                if( !canAccessMature() )
                    return false;
                break;
            case SIM_ACCESS_ADULT:
                if( !canAccessAdult() )
                    return false;
                break;
            default:
                // Oh, go on and hear the silly noises.
                break;
        }
    }

    return true;
}

bool LLAgent::canAccessMaturityAtGlobal( LLVector3d pos_global ) const
{
    U64 region_handle = to_region_handle_global((F32)pos_global.mdV[0], (F32)pos_global.mdV[1]);
    return canAccessMaturityInRegion( region_handle );
}

bool LLAgent::prefersPG() const
{
    return mAgentAccess->prefersPG();
}

bool LLAgent::prefersMature() const
{
    return mAgentAccess->prefersMature();
}

bool LLAgent::prefersAdult() const
{
    return mAgentAccess->prefersAdult();
}

bool LLAgent::isTeen() const
{
    return mAgentAccess->isTeen();
}

bool LLAgent::isMature() const
{
    return mAgentAccess->isMature();
}

bool LLAgent::isAdult() const
{
    return mAgentAccess->isAdult();
}

bool LLAgent::getAdminOverride() const
{
    return mAgentAccess->getAdminOverride();
}

void LLAgent::setMaturity(char text)
{
    mAgentAccess->setMaturity(text);
}

void LLAgent::setAdminOverride(bool b)
{
    mAgentAccess->setAdminOverride(b);
}

const LLAgentAccess& LLAgent::getAgentAccess()
{
    return *mAgentAccess;
}

bool LLAgent::validateMaturity(const LLSD& newvalue)
{
    return mAgentAccess->canSetMaturity(newvalue.asInteger());
}

void LLAgent::sendAgentUserInfoRequest()
{
    std::string cap;

    if (getID().isNull())
        return; // not logged in

    if (mRegionp)
        cap = mRegionp->getCapability("UserInfo");

    if (!cap.empty())
    {
        LLCoros::instance().launch("requestAgentUserInfoCoro",
            boost::bind(&LLAgent::requestAgentUserInfoCoro, this, cap));
    }
    else
    {
        sendAgentUserInfoRequestMessage();
    }
}

void LLAgent::requestAgentUserInfoCoro(std::string capurl)
{
    LLCore::HttpRequest::policy_t httpPolicy(LLCore::HttpRequest::DEFAULT_POLICY_ID);
    LLCoreHttpUtil::HttpCoroutineAdapter::ptr_t
        httpAdapter = std::make_shared<LLCoreHttpUtil::HttpCoroutineAdapter>("requestAgentUserInfoCoro", httpPolicy);
    LLCore::HttpRequest::ptr_t httpRequest = std::make_shared<LLCore::HttpRequest>();
    LLCore::HttpOptions::ptr_t httpOpts = std::make_shared<LLCore::HttpOptions>();
    LLCore::HttpHeaders::ptr_t httpHeaders = cf::http::newHeaders();   // libcrystalfrost: our User-Agent

    httpOpts->setFollowRedirects(true);

    LLSD result = httpAdapter->getAndSuspend(httpRequest, capurl, httpOpts, httpHeaders);

    LLSD httpResults = result[LLCoreHttpUtil::HttpCoroutineAdapter::HTTP_RESULTS];
    LLCore::HttpStatus status = LLCoreHttpUtil::HttpCoroutineAdapter::getStatusFromLLSD(httpResults);

    if (!status)
    {
        LL_WARNS("UserInfo") << "Failed to get user information." << LL_ENDL;
        return;
    }
    else if (!result["success"].asBoolean())
    {
        LL_WARNS("UserInfo") << "Failed to get user information: " << result["message"] << LL_ENDL;
        return;
    }

    std::string email;
    std::string dir_visibility;

    // <FS:Ansariel> Keep this for OpenSim
    bool im_via_email = false;
    if (!LLGridManager::instance().isInSecondLife())
    {
        im_via_email = result["im_via_email"].asBoolean();
    }
    // </FS:Ansariel>
    email = result["email"].asString();
    dir_visibility = result["directory_visibility"].asString();

    // TODO: This should probably be changed.  I'm not entirely comfortable
    // having LLAgent interact directly with the UI in this way.
    // <FS:Ansariel> Show email address in preferences (FIRE-1071) and keep IM to email setting for OpenSim
    //LLFloaterPreference::updateUserInfo(dir_visibility);
    LLFloaterPreference::updateUserInfo(dir_visibility, im_via_email, email);
    // </FS:Ansariel>
    // CF-PORT-NEXT(UI): LLFloaterSnapshot::setAgentEmail(email); (the snapshot floater)
}

void LLAgent::sendAgentUpdateUserInfo(bool im_via_email, const std::string& directory_visibility){
    std::string cap;

    if (getID().isNull())
        return; // not logged in

    if (mRegionp)
        cap = mRegionp->getCapability("UserInfo");

    if (!cap.empty())
    {
        LLCoros::instance().launch("updateAgentUserInfoCoro",
            // <FS:Ansariel> Keep this for OpenSim
            //boost::bind(&LLAgent::updateAgentUserInfoCoro, this, cap, directory_visibility));
            boost::bind(&LLAgent::updateAgentUserInfoCoro, this, cap, im_via_email, directory_visibility));
    }
    else
    {
        // <FS:Ansariel> Keep this for OpenSim
        //sendAgentUpdateUserInfoMessage(directory_visibility);
        sendAgentUpdateUserInfoMessage(im_via_email, directory_visibility);
    }
}

void LLAgent::updateAgentUserInfoCoro(std::string capurl, bool im_via_email, std::string directory_visibility)
{
    LLCore::HttpRequest::policy_t httpPolicy(LLCore::HttpRequest::DEFAULT_POLICY_ID);
    LLCoreHttpUtil::HttpCoroutineAdapter::ptr_t
        httpAdapter = std::make_shared<LLCoreHttpUtil::HttpCoroutineAdapter>("requestAgentUserInfoCoro", httpPolicy);
    LLCore::HttpRequest::ptr_t httpRequest = std::make_shared<LLCore::HttpRequest>();
    LLCore::HttpOptions::ptr_t httpOpts = std::make_shared<LLCore::HttpOptions>();
    LLCore::HttpHeaders::ptr_t httpHeaders = cf::http::newHeaders();   // libcrystalfrost: our User-Agent

    httpOpts->setFollowRedirects(true);
    LLSD body(LLSDMap
        ("dir_visibility",  LLSD::String(directory_visibility)));

    // <FS:Ansariel> Keep this for OpenSim
    if (!LLGridManager::instance().isInSecondLife())
        body.insert("im_via_email", LLSD::Boolean(im_via_email));

    LLSD result = httpAdapter->postAndSuspend(httpRequest, capurl, body, httpOpts, httpHeaders);

    LLSD httpResults = result[LLCoreHttpUtil::HttpCoroutineAdapter::HTTP_RESULTS];
    LLCore::HttpStatus status = LLCoreHttpUtil::HttpCoroutineAdapter::getStatusFromLLSD(httpResults);

    if (!status)
    {
        LL_WARNS("UserInfo") << "Failed to set user information." << LL_ENDL;
    }
    else if (!result["success"].asBoolean())
    {
        LL_WARNS("UserInfo") << "Failed to set user information: " << result["message"] << LL_ENDL;
    }
}

void LLAgent::sendAgentUserInfoRequestMessage()
{
    gMessageSystem->newMessageFast(_PREHASH_UserInfoRequest);
    gMessageSystem->nextBlockFast(_PREHASH_AgentData);
    gMessageSystem->addUUIDFast(_PREHASH_AgentID, getID());
    gMessageSystem->addUUIDFast(_PREHASH_SessionID, getSessionID());
    sendReliableMessage();
}

void LLAgent::sendAgentUpdateUserInfoMessage(bool im_via_email, const std::string& directory_visibility)
{
    gMessageSystem->newMessageFast(_PREHASH_UpdateUserInfo);
    gMessageSystem->nextBlockFast(_PREHASH_AgentData);
    gMessageSystem->addUUIDFast(_PREHASH_AgentID, getID());
    gMessageSystem->addUUIDFast(_PREHASH_SessionID, getSessionID());
    gMessageSystem->nextBlockFast(_PREHASH_UserData);
    // <FS:Ansariel> Keep this for OpenSim
    if (!LLGridManager::instance().isInSecondLife())
        gMessageSystem->addBOOLFast(_PREHASH_IMViaEMail, im_via_email);
    // </FS:Ansariel>
    gMessageSystem->addString("DirectoryVisibility", directory_visibility);
    gAgent.sendReliableMessage();

}

//static
int LLAgent::convertTextToMaturity(char text)
{
    return LLAgentAccess::convertTextToMaturity(text);
}

// llagent.cpp setGodLevel(): the access object keeps the god level (libcrystalfrost: mGodLevel too, for the seam's readers)
void LLAgent::setGodLevel(U8 god_level)
{
    mGodLevel = god_level;
    mAgentAccess->setGodLevel(god_level);
}

// llagent.cpp, verbatim
const LLColor4 &LLAgent::getEffectColor()
{
    return *mEffectColor;
}

void LLAgent::setEffectColor(const LLColor4 &color)
{
    *mEffectColor = color;
}

// llagent.cpp, verbatim (the material permission checks, seams/llmaterialeditor.cpp)
bool LLAgent::allowOperation(PermissionBit op,
                             const LLPermissions& perm,
                             U64 group_proxy_power,
                             U8 god_minimum)
{
    // Check god level.
    if (getGodLevel() >= god_minimum) return true;

    if (!perm.isOwned()) return false;

    // A group member with group_proxy_power can act as owner.
    bool is_group_owned;
    LLUUID owner_id;
    perm.getOwnership(owner_id, is_group_owned);
    LLUUID group_id(perm.getGroup());
    LLUUID agent_proxy(getID());

    if (is_group_owned)
    {
        if (hasPowerInGroup(group_id, group_proxy_power))
        {
            // Let the member assume the group's id for permission requests.
            agent_proxy = owner_id;
        }
    }
    else
    {
        // Check for granted mod permissions.
        if ((PERM_OWNER != op) && isGrantedProxy(perm))
        {
            agent_proxy = owner_id;
        }
    }

    // This is the group id to use for permission requests.
    // Only group members may use this field.
    LLUUID group_proxy = LLUUID::null;
    if (group_id.notNull() && isInGroup(group_id))
    {
        group_proxy = group_id;
    }

    // We now have max ownership information.
    if (PERM_OWNER == op)
    {
        // This this was just a check for ownership, we can now return the answer.
        return (agent_proxy == owner_id);
    }

    return perm.allowOperationBy(op, agent_proxy, group_proxy);
}
