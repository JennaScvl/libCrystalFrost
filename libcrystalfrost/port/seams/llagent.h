/**
 * libcrystalfrost seam standing in for newview/llagent.h.
 *
 * LLAgent in Firestorm is the agent controller (movement, camera, teleport,
 * AgentUpdate, appearance). libcrystalfrost's session (client/cf_session.cpp)
 * drives it; this seam holds the agent state and the parts of llagent.cpp
 * that are ported: agent/session IDs, the agent region and its origin shift
 * (setRegion), the agent-space origin (for agent<->global conversions), the
 * teleports (requests, state, messages), the god level, the agent frame,
 * movement, autopilot, groups, chat and the away / reject modes.
 *
 * Member function bodies that are copied verbatim from llagent.cpp are
 * marked "verbatim". Setters marked "libcrystalfrost" do not exist in
 * Firestorm; the session uses them to feed this state.
 *
 * This library is derived from the Firestorm viewer and is licensed under
 * the GNU Lesser General Public License, version 2.1.
 */
#ifndef LL_LLAGENT_H
#define LL_LLAGENT_H

#include "indra_constants.h"
#include "llagentdata.h"            // gAgentID, gAgentSessionID
#include "llcoordframe.h"           // for mFrameAgent
#include "llmotioncontroller.h"     // LLPauseRequestHandle
#include "llavatarappearancedefines.h"  // BAKED_NUM_INDICES (LLAgentQueryManager)
#include "lluuid.h"
#include "llpermissionsflags.h"     // PermissionBit (allowOperation)
#include "v3dmath.h"
#include "v3math.h"
#include "llquaternion.h"
#include "llhost.h"
#include "llcorehttputil.h"
#include "llevent.h"
#include "lluicolor.h"                // mEffectColor                 // LLOldEvents::LLObservable
#include <map>
#include <memory>
#include <string>
#include <vector>
#include <boost/signals2.hpp>

class LLViewerRegion;
class LLPermissions;
class LLMotion;
class LLSLURL;

// llagent.h, verbatim
class LLTeleportRequest;
typedef std::shared_ptr<LLTeleportRequest> LLTeleportRequestPtr;

// llagent.h, verbatim
enum EAnimRequest
{
    ANIM_REQUEST_START,
    ANIM_REQUEST_STOP
};

// llagent.h, verbatim
struct LLGroupData
{
    LLUUID mID;
    LLUUID mInsigniaID;
    U64 mPowers;
    bool mAcceptNotices;
    bool mListInProfile;
    S32 mContribution;
    std::string mName;
};

// llagent.h, verbatim
inline bool operator==(const LLGroupData &a, const LLGroupData &b)
{
    return (a.mID == b.mID);
}

class LLMessageSystem;

// llagent.h, verbatim
extern const bool   ANIMATE;

class LLViewerInventoryItem;
namespace cf { struct CameraMirrorAccess; }   // libcrystalfrost: see the friend below
class LLAgent : public LLOldEvents::LLObservable
{
    friend class LLAgentDropGroupViewerNode;   // llagent.h, verbatim
    // libcrystalfrost: the renderer camera (client/cf_camera_mirror.cpp) sets and reads mFrameAgent's axes
    friend struct cf::CameraMirrorAccess;
public:
    // llagent.h, verbatim: the colour of the agent's HUD effects (selection beams, points; EffectColor)
    const LLColor4  &getEffectColor();
    void            setEffectColor(const LLColor4 &color);
    LLUIColor * mEffectColor = new LLUIColor(LLColor4(0.f, 1.f, 1.f, 1.f));   // llagent.cpp LLAgent() (never deleted: the agent lives as long as the library)
    LLAgent();
    // llagent.cpp LLAgent::init(), the movement settings (see seams/llagent.cpp); llstartup.cpp STATE_WORLD_INIT
    void            init();

    //--------------------------------------------------------------------
    // Login (inventory step: LLInventoryModel::buildParentChildMap() reads isFirstLogin())
    //--------------------------------------------------------------------
    bool            isFirstLogin() const    { return mFirstLogin; }    // verbatim
    // llagent.h, verbatim. The session sets it from the login response's login-flags "ever_logged_in" == "N"
    // (llstartup.cpp process_login_success_response) and clears it at logout.
    void            setFirstLogin(bool b)   { mFirstLogin = b; }

    const LLUUID&   getID() const               { return gAgentID; }
    const LLUUID&   getSessionID() const        { return gAgentSessionID; }
    // llagent.h, verbatim. The session sets it from the login response's secure_session_id, as
    // llstartup.cpp process_login_success_response does (LLViewerAssetStorage::storeAssetData reads it).
    const LLUUID&   getSecureSessionID() const  { return mSecureSessionID; }
    LLUUID          mSecureSessionID;           // Secure token for this login session

    // llagent.cpp, verbatim (seams/llagent.cpp): a region change re-bases mAgentOriginGlobal, shifts the agent's
    // and the camera's agent-space positions and fires the region-changed signal (process_agent_movement_complete
    // then shifts the objects, gObjectList.shiftObjects()). libcrystalfrost: NULL is LLAgent::cleanup()'s
    // mRegionp = NULL (the session's logout).
    void            setRegion(LLViewerRegion *regionp);
    LLViewerRegion  *getRegion() const;

    // libcrystalfrost: the session sets the agent-space origin (Firestorm keeps
    // mAgentOriginGlobal = agent region origin, see LLAgent::setRegion).
    void            setAgentOriginGlobal(const LLVector3d& origin) { mAgentOriginGlobal = origin; }

    LLVector3       getPosAgentFromGlobal(const LLVector3d &pos_global) const;  // verbatim
    LLVector3d      getPosGlobalFromAgent(const LLVector3 &pos_agent)const;     // verbatim

    //--------------------------------------------------------------------
    // Teleport state (llagent.h enum ETeleportState, verbatim)
    //--------------------------------------------------------------------
    enum ETeleportState
    {
        TELEPORT_NONE = 0,          // No teleport in progress
        TELEPORT_START = 1,         // Transition to REQUESTED.  Viewer has sent a TeleportRequest to the source simulator
        TELEPORT_REQUESTED = 2,     // Waiting for source simulator to respond
        TELEPORT_MOVING = 3,        // Viewer has received destination location from source simulator
        TELEPORT_START_ARRIVAL = 4, // Transition to ARRIVING.  Viewer has received avatar update, etc., from destination simulator
        TELEPORT_ARRIVING = 5,      // Make the user wait while content "pre-caches"
        TELEPORT_LOCAL = 6,         // Teleporting in-sim without showing the progress screen
        TELEPORT_PENDING = 7
    };
    bool            isInitialized() const   { return mInitialized; }   // llagent.h, verbatim
    bool            mInitialized = false;                              // llagent.cpp: mInitialized(false)

    // llagent.h, verbatim from here to "Teleport Message" (TELEPORT; bodies in seams/llagent.cpp)
    static std::map<S32, std::string> sTeleportStateName;
    static const std::string& teleportStateName(S32);
    const std::string& getTeleportStateName() const;

public:
    static void     parseTeleportMessages(const std::string& xml_filename);
    const void getTeleportSourceSLURL(LLSLURL& slurl) const;
public:
    // ! TODO ! Define ERROR and PROGRESS enums here instead of exposing the mappings.
    static std::map<std::string, std::string> sTeleportErrorMessages;
    static std::map<std::string, std::string> sTeleportProgressMessages;
private:
    LLSLURL * mTeleportSourceSLURL;             // SLURL where last TP began

    //--------------------------------------------------------------------
    // Teleport Actions
    //--------------------------------------------------------------------
public:
    void            teleportViaLandmark(const LLUUID& landmark_id);         // Teleport to a landmark
    void            teleportHome()  { teleportViaLandmark(LLUUID::null); }  // Go home
    void            teleportViaLure(const LLUUID& lure_id, bool godlike);   // To an invited location
    void            teleportViaLocation(const LLVector3d& pos_global);      // To a global location - this will probably need to be deprecated
// [RLVa:KB] - Checked: RLVa-2.0.0
    void            teleportViaLocationLookAt(const LLVector3d& pos_global, const LLVector3& look_at = LLVector3::zero);// To a global location, preserving camera rotation
// [/RLVa:KB]
//  void            teleportViaLocationLookAt(const LLVector3d& pos_global);// To a global location, preserving camera rotation
    void            teleportCancel();                                       // May or may not be allowed by server
    // CF-CUT(TELEPORT-CS): moved to C# (unity/Runtime/Teleport/LLAgentTeleport.cs): restoreCanceledTeleportRequest()
    // libcrystalfrost: reads the C#'s published request status (client/cf_teleport_bridge.h)
    bool            canRestoreCanceledTeleport();
    bool            getTeleportKeepsLookAt() { return mbTeleportKeepsLookAt; } // Whether look-at reset after teleport
    // libcrystalfrost: the C# teleport code sets it (doTeleportViaLocationLookAt; op set_keeps_look_at)
    void            setTeleportKeepsLookAt(bool keeps) { mbTeleportKeepsLookAt = keeps; }
// <FS:TT> Client LSL Bridge
    bool            teleportBridgeLocal(LLVector3& pos_local);                  // Teleport using LSL Bridge
    bool            teleportBridgeGlobal(const LLVector3d& pos_global);         // Teleport using LSL Bridge
// </FS:TT>
    // CF-CUT(TELEPORT-CS): moved to C# (unity/Runtime/Teleport/LLAgentTeleport.cs): teleportCore()

    //--------------------------------------------------------------------
    // Teleport State
    //--------------------------------------------------------------------

public:
    // libcrystalfrost: seams onto the C# teleport code (client/cf_teleport_bridge.h): restartFailedTeleportRequest and
    // clearTeleportRequest enqueue a request; hasRestartableFailedTeleportRequest reads the published status.
    bool            hasRestartableFailedTeleportRequest();
    void            restartFailedTeleportRequest();
    void            clearTeleportRequest();
    // CF-CUT(TELEPORT-CS): moved to C# (unity/Runtime/Teleport/LLAgentTeleport.cs): setMaturityRatingChangeDuringTeleport()
    void            sheduleTeleportIM();
    // libcrystalfrost: the flag sheduleTeleportIM() sets, for the C#'s handleTeleportFinished (snapshot
    // tp_needs_nearby_chat_separator; op nearby_chat_separator clears it)
    bool            getTPNeedsNearbyChatSeparator() const { return mTPNeedsNeabyChatSeparator; }
    void            setTPNeedsNearbyChatSeparator(bool needs) { mTPNeedsNeabyChatSeparator = needs; }
    bool            hasPendingTeleportRequest();

    // libcrystalfrost: run by the C# through ops (nearby_chat_separator, caps_after_teleport)
    static void     addTPNearbyChatSeparator();
    static void     onCapabilitiesReceivedAfterTeleport();

private:
    // CF-CUT(TELEPORT-CS): moved to C# (unity/Runtime/Teleport/LLAgentTeleport.cs): LLTeleportRequest and its
    // subclasses (the friends), mTeleportRequest, mTeleportCanceled, mIsMaturityRatingChangingDuringTeleport,
    // mMaturityRatingChange, startTeleportRequest(), teleportRequest(), doTeleportViaLandmark/Lure/Location/LocationLookAt()
    boost::signals2::connection mTeleportFinishedSlot;
    boost::signals2::connection mTeleportFailedSlot;

    bool            mTPNeedsNeabyChatSeparator = false;

    // libcrystalfrost: LLViewerParcelMgr's teleport finished / failed signals, forwarded to the C#
    void            handleTeleportFinished();
    void            handleTeleportFailed();

    bool            mbTeleportKeepsLookAt = false;  // Try to keep look-at after teleport is complete (llagent.h, Movement)

    //--------------------------------------------------------------------
    // Teleport State
    //--------------------------------------------------------------------
public:
    ETeleportState  getTeleportState() const;
    void            setTeleportState(ETeleportState state);
    // libcrystalfrost: mTeleportState without getTeleportState()'s failed-request override (the C#'s snapshot)
    ETeleportState  getTeleportStateRaw() const { return mTeleportState; }

    //--------------------------------------------------------------------
    // Teleport Message
    //--------------------------------------------------------------------
public:
    const std::string& getTeleportMessage() const                   { return mTeleportMessage; }
    void            setTeleportMessage(const std::string& message)  { mTeleportMessage = message; }
private:
    std::string     mTeleportMessage;
public:
    // llagent.h, verbatim (the progress screen's message of the day, FSData::selectNextMOTD())
    std::string     mMOTD;
    // llagent.cpp LLAgent::cleanup(), the teleport part (libcrystalfrost: the session's logout; the rest of cleanup()
    // is the session's resets, see client/cf_session.cpp teardown())
    void            cleanupTeleport();
    // llagent.h, verbatim (LLAgent::startTeleportRequest() reads it; see seams/llagent.cpp)
    bool            isMaturityPreferenceSyncedWithServer() const;

    // God level (session sets it from the login/GrantGodlikePowers).
    bool            isGodlike() const;          // verbatim semantics: mAgentAccess->isGodlike()
    // llagent.h, verbatim (restored with LLSelectMgr)
    bool            canManageEstate() const;
    bool            inPrelude();
    static bool     isActionAllowed(const LLSD& sdname);   // llagent.h, verbatim
    // llagent.h, verbatim (the toolbar's Speak button: Agent.PressMicrophone and the rest, llviewermenu.cpp)
    static void     pressMicrophone(const LLSD& name);
    static void     releaseMicrophone(const LLSD& name);
    static void     toggleMicrophone(const LLSD& name);
    static bool     isMicrophoneOn(const LLSD& sdname);
    bool            hasPowerInActiveGroup(U64 power) const;   // llagent.h, verbatim
    // llagent.h, verbatim (restored with the preferences)
    bool            wantsPGOnly() const;
    bool            canAccessMature() const;
    bool            canAccessAdult() const;
    bool            canAccessMaturityInRegion( U64 region_handle ) const;   // llagent.h, verbatim (restored with audio)
    bool            canAccessMaturityAtGlobal( LLVector3d pos_global ) const;
    bool            prefersPG() const;
    bool            prefersMature() const;
    bool            prefersAdult() const;
    bool            isTeen() const;
    bool            isMature() const;
    bool            isAdult() const;
    bool            getAdminOverride() const;
    void            setMaturity(char text);
    void            setAdminOverride(bool b);
    const class LLAgentAccess& getAgentAccess();
    bool            validateMaturity(const LLSD& newvalue);
    static int      convertTextToMaturity(char text);
    void            sendAgentUserInfoRequest();
    void            sendAgentUpdateUserInfo(bool im_via_email, const std::string& directory_visibility);
    void            requestAgentUserInfoCoro(std::string capurl);
    void            updateAgentUserInfoCoro(std::string capurl, bool im_via_email, std::string directory_visibility);
    void            sendAgentUserInfoRequestMessage();
    void            sendAgentUpdateUserInfoMessage(bool im_via_email, const std::string& directory_visibility);
    class LLAgentAccess* mAgentAccess;
    void            friendsChanged();
    bool            isGrantedProxy(const LLPermissions& perm);
    // llagent.h, verbatim (the material permission checks, seams/llmaterialeditor.cpp)
    bool            allowOperation(PermissionBit op,
                                   const LLPermissions& perm,
                                   U64 group_proxy_power = 0,
                                   U8 god_minimum = GOD_MAINTENANCE);
    void            observeFriends();
    std::set<LLUUID> mProxyForAgents;
    class LLFriendObserver* mFriendObserver = nullptr;
    bool            isGodlikeWithoutAdminMenuFakery() const;    // verbatim semantics (LLAgentAccess)

    //--------------------------------------------------------------------
    // Groups (llagent.h, verbatim). AgentDataUpdate, AgentGroupDataUpdate and AgentDropGroup fill them
    // (the handlers below, registered as llstartup.cpp register_viewer_callbacks() does).
    //--------------------------------------------------------------------
    const LLUUID    &getGroupID() const         { return mGroupID; }
    // Get group information by group_id, or false if not in group.
    bool            getGroupData(const LLUUID& group_id, LLGroupData& data) const;     // verbatim
    bool            setUserGroupFlags(const LLUUID& group_id, bool accept_notices, bool list_in_profile);  // verbatim
    bool            setGroupContribution(const LLUUID& group_id, S32 contribution);     // verbatim
    const std::string &getGroupName() const     { return mGroupName; }
    bool            isInGroup(const LLUUID& group_id, bool ingnore_God_mod = false) const;     // verbatim
    std::vector<LLGroupData> mGroups;
    void            sendAgentDataUpdateRequest();                   // verbatim

    static void     processAgentDataUpdate(LLMessageSystem *msg, void **);        // verbatim minus restore-to-world
    static void     processAgentGroupDataUpdate(LLMessageSystem *msg, void **);   // verbatim
    static void     processAgentDropGroup(LLMessageSystem *msg, void **);         // verbatim

    //--------------------------------------------------------------------
    // Capabilities (llagent.h, verbatim)
    //--------------------------------------------------------------------
    typedef LLCoreHttpUtil::HttpCoroutineAdapter::completionCallback_t httpCallback_t;
    bool requestPostCapability(const std::string &capName, LLSD &postData, httpCallback_t cbSuccess = nullptr, httpCallback_t cbFailure = nullptr);
    // Firestorm: mHttpPolicy, the AP_AGENT policy class LLAgent::init() looks up; asked for here (see seams/llappcorehttp.h).
    LLCore::HttpRequest::policy_t getAgentPolicy() const;
    void            setGodLevel(U8 god_level);
    U8              getGodLevel() const { return mGodLevel; }   // verbatim semantics: mAgentAccess->getGodLevel()

    //--------------------------------------------------------------------
    // Agent frame (server autopilot rotation in LLViewerObject::processUpdateMessage)
    //--------------------------------------------------------------------
    // CF-PORT-NEXT(agent): the session's AgentUpdate must read this frame, as
    // LLAgent::sendAgentUpdate reads mFrameAgent.
    void            resetAxes();                // verbatim
    const LLCoordFrame& getFrameAgent() const   { return mFrameAgent; }

    // <FS:Beq> FIRE-32688 Area Search (llagent.h, verbatim). The area search floater sets it; there is no UI here,
    // so it stays false. LLViewerRegion::killInvisibleObjects() and the VO-cache cull (LLPipeline::updateCull) read it.
    // CF-CUT(UI): the area search floater (FSAreaSearch) that calls setFSAreaSearchActive().
    void            setFSAreaSearchActive(bool enabled) { mFSAreaSearchActive = enabled; }
    bool            getFSAreaSearchActive() const { return mFSAreaSearchActive; }

    //--------------------------------------------------------------------
    // Avatar step: what LLVOAvatar / LLVOAvatarSelf / LLControlAvatar call on
    // the agent. Agent motion, AFK and animation requests are the session's
    // job; see CF-PORT-NEXT(agent) below.
    //--------------------------------------------------------------------
    // Fires when the agent region changes (setRegion). LLControlAvatar uses it.
    typedef boost::signals2::signal<void()> region_changed_signal_t;
    boost::signals2::connection addRegionChangedCallback(const region_changed_signal_t::slot_type& cb);    // verbatim
    void            removeRegionChangedCallback(boost::signals2::connection callback);                   // verbatim

    LLHost          getRegionHost() const;                          // verbatim
    std::string     getRegionCapability(const std::string &name);  // verbatim
    void            sendMessage();                                  // verbatim
    void            sendReliableMessage();                          // verbatim

    // Whether the agent's own avatar (and its rigged attachments) is drawn: not in mouselook unless
    // LLVOAvatar::sVisibleInFirstPerson, and only once the outfit is known (llagent.cpp, minus RLVa @showself).
    // llagent.h, verbatim: STATE_PRECACHE / LLStartUp::loadInitialOutfit() (the session, llstartup.cpp) call
    // setOutfitChosen(true); the session clears it at logout.
    bool            needsRenderAvatar();
    void            setOutfitChosen(bool b) { mOutfitChosen = b; }
    bool            isOutfitChosen() const  { return mOutfitChosen; }

    void            setPositionAgent(const LLVector3 &center);      // verbatim minus mOnPositionChanged
    const LLVector3 &getPositionAgent();                            // verbatim
    const LLVector3d &getPositionGlobal() const;                    // verbatim
    const LLVector3& getAtAxis() const      { return mFrameAgent.getAtAxis(); }    // verbatim
    LLVector3       getReferenceUpVector();                         // verbatim
    void            resetAxes(const LLVector3 &look_at);            // verbatim

    // Control flags (AGENT_CONTROL_*), llagent.h, verbatim
    U32             getControlFlags();
    void            setControlFlags(U32 mask);      // Performs bitwise mControlFlags |= mask
    void            clearControlFlags(U32 mask);    // Performs bitwise mControlFlags &= ~mask
    bool            getAFK() const;                 // llagent.h, verbatim
    void            resetControlFlags();
    bool            anyControlGrabbed() const;      // True iff a script has taken over a control
    bool            isControlGrabbed(S32 control_index) const;
    // Send message to simulator to force grabbed controls to be
    // released, in case of a poorly written script.
    void            forceReleaseControls();
    static void     processScriptControlChange(LLMessageSystem *msg, void **);

    // Grab (llagent.h, verbatim)
    bool            leftButtonGrabbed() const;
    bool            rotateGrabbed() const;
    bool            forwardGrabbed() const;
    bool            backwardGrabbed() const;
    bool            upGrabbed() const;
    bool            downGrabbed() const;

    // Fly (llagent.h, verbatim)
    bool            getFlying() const;
    void            setFlying(bool fly, bool fail_sound = false);
    static void     toggleFlying();
    static bool     enableFlying();
    bool            canFly();           // Does this parcel allow you to fly?
    static bool     isSitting();

    // Sit and stand (llagent.h, verbatim)
    void            standUp();
    /// @brief ground-sit at agent's current position
    void            sitDown();

    // Position and velocity (llagent.h, verbatim)
    // Call once per frame to update position, angles (radians).
    void            updateAgentPosition(const F32 dt, const F32 yaw, const S32 mouse_x, const S32 mouse_y);
    LLVector3       getVelocity() const;
    F32             getVelocityZ() const    { return getVelocity().mV[VZ]; } // ! HACK !
    const LLVector3& getUpAxis() const      { return mFrameAgent.getUpAxis(); }
    const LLVector3& getLeftAxis() const    { return mFrameAgent.getLeftAxis(); }
    LLQuaternion    getQuat() const;        // Returns the quat that represents the rotation of the agent in the absolute frame
    LLQuaternion    getHeadRotation();
protected:
    void            propagate(const F32 dt); // ! BUG ! Should roll into updateAgentPosition
public:

    // Movement from user input (llagent.h, verbatim)
    // All set the appropriate animation flags.
    // All turn off autopilot and make sure the camera is behind the avatar.
    // Direction is either positive, zero, or negative
    void            moveAt(S32 direction, bool reset_view = true);
    void            moveAtNudge(S32 direction);
    void            moveLeft(S32 direction);
    void            moveLeftNudge(S32 direction);
    void            moveUp(S32 direction);
    void            moveYaw(F32 mag, bool reset_view = true);
    void            movePitch(F32 mag);

    bool            isMovementLocked() const                { return mMovementKeysLocked; }
    void            setMovementLocked(bool set_locked)  { mMovementKeysLocked = set_locked; }

    // Move the avatar's frame (llagent.h, verbatim)
    void            rotate(F32 angle, const LLVector3 &axis);
    void            rotate(F32 angle, F32 x, F32 y, F32 z);
    void            rotate(const LLMatrix3 &matrix);
    void            rotate(const LLQuaternion &quaternion);
    void            pitch(F32 angle);
    void            roll(F32 angle);
    void            yaw(F32 angle);

    // Autopilot (llagent.h, verbatim)
    bool            getAutoPilot() const                { return mAutoPilot; }
    LLVector3d      getAutoPilotTargetGlobal() const    { return mAutoPilotTargetGlobal; }
    LLUUID          getAutoPilotLeaderID() const        { return mLeaderID; }
    F32             getAutoPilotStopDistance() const    { return mAutoPilotStopDistance; }
    F32             getAutoPilotTargetDist() const      { return mAutoPilotTargetDist; }
    bool            getAutoPilotUseRotation() const     { return mAutoPilotUseRotation; }
    LLVector3       getAutoPilotTargetFacing() const    { return mAutoPilotTargetFacing; }
    F32             getAutoPilotRotationThreshold() const   { return mAutoPilotRotationThreshold; }
    std::string     getAutoPilotBehaviorName() const    { return mAutoPilotBehaviorName; }

    void            startAutoPilotGlobal(const LLVector3d &pos_global,
                                         const std::string& behavior_name = std::string(),
                                         const LLQuaternion *target_rotation = NULL,
                                         void (*finish_callback)(bool, void *) = NULL, void *callback_data = NULL,
                                         F32 stop_distance = 0.f, F32 rotation_threshold = 0.03f,
                                         bool allow_flying = true);
    void            startFollowPilot(const LLUUID &leader_id, bool allow_flying = true, F32 stop_distance = 0.5f);
    void            stopAutoPilot(bool user_cancel = false);
    void            setAutoPilotTargetGlobal(const LLVector3d &target_global);
    void            autoPilot(F32 *delta_yaw);          // Autopilot walking action, angles in radians

    // Camera and animation state (llagent.h, verbatim)
    void            setShowAvatar(bool show) { mShowAvatar = show; }
    bool            getShowAvatar() const { return mShowAvatar; }
    LLUUID          getLastChatter() const  { return mLastChatterID; }
    F64             getDistanceTraveled() const;
    void            setDistanceTraveled(F64 dist) { mDistanceTraveled = dist; }
    const LLVector3d &getLastPositionGlobal() const { return mLastPositionGlobal; }
    void            setLastPositionGlobal(const LLVector3d &pos) { mLastPositionGlobal = pos; }
    void            unpauseAnimation() { mPauseRequest = NULL; }
    bool            getCustomAnim() const { return mCustomAnim; }
    void            setCustomAnim(bool anim) { mCustomAnim = anim; }
    void            endAnimationUpdateUI();
    // llagent.h, verbatim: the mouselook mode signals
    typedef boost::signals2::signal<void ()> mouselook_mode_signal_t;
    mouselook_mode_signal_t*    mMouselookModeInSignal = nullptr;
    mouselook_mode_signal_t*    mMouselookModeOutSignal = nullptr;
    void            ageChat();                              // Helper function to prematurely age chat when agent is moving

    typedef boost::signals2::signal<void(const LLVector3 &position_local, const LLVector3d &position_global)> position_signal_t;
    boost::signals2::connection whenPositionChanged(position_signal_t::slot_type fn);

    // Parcel (llagent.h, verbatim)
    void changeParcels(); // called by LLViewerParcelMgr when we cross a parcel boundary
    typedef boost::function<void()> parcel_changed_callback_t;
    boost::signals2::connection     addParcelChangedCallback(parcel_changed_callback_t);
private:
    typedef boost::signals2::signal<void()> parcel_changed_signal_t;
    parcel_changed_signal_t     mParcelChangedSignal;
public:

    //------------------------------------------------------------------------
    // Inventory
    //------------------------------------------------------------------------
    // llagent.h, verbatim (the inventory's "Restore to Last Position"). CF-PORT-NEXT(INVENTORY): the rez in
    // LLAgent's object update (llagent.cpp) is not ported, so restoring rezzes nothing.
    public:
        bool restoreToWorld = false;        // llagent.cpp: restoreToWorld(false)
        LLUUID restoreToWorldGroup;
        LLViewerInventoryItem* restoreToWorldItem = nullptr;

    // Group title (llagent.h, verbatim). CF-PORT-NEXT(UI): the title toggle sets it.
    bool            isGroupTitleHidden() const      { return mHideGroupTitle; }
    void            setHideGroupTitle(bool hide)    { mHideGroupTitle = hide; }
private:
    bool            mHideGroupTitle = false;
public:

    // Phantom (llagent.h, verbatim)
    void        togglePhantom();
    bool        getPhantom() const;

    // Run (llagent.h, verbatim)
    enum EDoubleTapRunMode
    {
        DOUBLETAP_NONE,
        DOUBLETAP_FORWARD,
        DOUBLETAP_BACKWARD,
        DOUBLETAP_SLIDELEFT,
        DOUBLETAP_SLIDERIGHT
    };
    LLFrameTimer    mDoubleTapRunTimer;
    EDoubleTapRunMode mDoubleTapRunMode = DOUBLETAP_NONE;

    // llagent.h, verbatim (seams/llagent.cpp)
    void            setDoNotDisturb(bool pIsDoNotDisturb);
    bool            isDoNotDisturb() const  { return mIsDoNotDisturb; }    // verbatim

    // Autorespond (llagent.h, verbatim; seams/llagent.cpp)
    void            setAutorespond();
    void            clearAutorespond();
    void            selectAutorespond(bool);
    bool            getAutorespond() const;
    void            setAutorespondNonFriends();
    void            clearAutorespondNonFriends();
    void            selectAutorespondNonFriends(bool);
    bool            getAutorespondNonFriends() const;
    void            setRejectTeleportOffers();
    void            clearRejectTeleportOffers();
    void            selectRejectTeleportOffers(bool);
    bool            getRejectTeleportOffers() const;
    void            setRejectFriendshipRequests();
    void            clearRejectFriendshipRequests();
    void            selectRejectFriendshipRequests(bool);
    bool            getRejectFriendshipRequests() const;
    void            setRejectAllGroupInvites();
    void            clearRejectAllGroupInvites();
    void            selectRejectAllGroupInvites(bool);
    bool            getRejectAllGroupInvites() const;
    void            buildFullname(std::string& name) const;     // llagent.h, verbatim
private:
    bool            mIsAutorespond = false;
    bool            mIsAutorespondNonFriends = false;
    bool            mIsRejectTeleportOffers = false;
    bool            mIsRejectFriendshipRequests = false;
    bool            mIsRejectAllGroupInvites = false;
public:
    // llagent.h, verbatim (llvoicechannel.cpp sets it)
    bool            isVoiceConnected() const { return mVoiceConnected; }
    void            setVoiceConnected(const bool b) { mVoiceConnected = b; }
private:
    bool            mVoiceConnected = false;
public:
    void            setAFK();                                       // llagent.cpp, verbatim
    void            clearAFK();                                     // llagent.cpp, verbatim
    // llagent.h, verbatim
    static const F32 MIN_AFK_TIME;
    F32             getAFKDuration() const;
    LLFrameTimer    mAFKDurationTimer;
    bool            isAfkSitting() const { return mAfkSitting; }
    void            setIsAfkSitting(bool sitting) { mAfkSitting = sitting; }
private:
    bool            mAfkSitting = false;
public:
    void            fidget();                                       // CF-PORT-NEXT(agent): stand fidgets
    void            stopCurrentAnimations(bool force_keep_script_perms = false);   // CF-PORT-NEXT(agent): "Stop Animating Me"

    void            sendAnimationRequest(const LLUUID &anim_id, EAnimRequest request);  // verbatim

    //--------------------------------------------------------------------
    // Chat (llagent.h, verbatim; the nearby chat port uses them)
    //--------------------------------------------------------------------
    void            heardChat(const LLUUID& id);                    // verbatim minus the speaker manager and look-at
    F32             getTypingTime()         { return mTypingTimer.getElapsedTimeF32(); }
    void            setNearChatRadius(F32 radius) { mNearChatRadius = radius; }
    F32             getNearChatRadius()     { return mNearChatRadius; }
    static const F32 TYPING_TIMEOUT_SECS;
    void            startTyping();                                  // verbatim minus the look-at
    void            stopTyping();                                   // verbatim
    U8              getRenderState();                               // verbatim minus the selection/tool editing state
    void            setRenderState(U8 newstate);                    // verbatim
    void            clearRenderState(U8 clearstate);                // verbatim
    bool            canJoinGroups() const;                          // verbatim
    bool            hasPowerInGroup(const LLUUID& group_id, U64 power) const;   // verbatim
    void            requestStopMotion(LLMotion* motion);            // verbatim
    void            onAnimStop(const LLUUID& id);                   // see seams/llagent.cpp
    // <FS:Ansariel> [Legacy Bake] llagent.h, verbatim: legacy (non server-bake) AgentSetAppearance (OpenSim)
    static void     processAgentCachedTextureResponse(LLMessageSystem *mesgsys, void **user_data);
    U32             mAppearanceSerialNum = 0;
    void            sendAgentSetAppearance();
// [RLVa:KB] - Checked: 2011-05-11 (RLVa-1.3.0i) | Added: RLVa-1.3.0i
    void            setAlwaysRun();
    void            setTempRun();
    void            clearAlwaysRun();
    void            clearTempRun();
    void            sendWalkRun();
    bool            getTempRun()            { return mbTempRun; }
    bool            getRunning() const      { return (mbAlwaysRun) || (mbTempRun); }
// [/RLVa:KB]
    bool            getAlwaysRun() const    { return mbAlwaysRun; }
    bool            mbAlwaysRun = false;            // Should the avatar run by default rather than walk?
// [RLVa:KB] - Checked: 2011-05-11 (RLVa-1.3.0i) | Added: RLVa-1.3.0i
    bool            mbTempRun = false;
// [/RLVa:KB]

    // llagent.h, verbatim: the home location (the login response's "home"; the world map, the tracker)
    void            setHomePosRegion(const U64& region_handle, const LLVector3& pos_region);
    bool            getHomePosGlobal(LLVector3d* pos_global);
    bool            isInHomeRegion();
private:
    bool            mHaveHomePosition = false;
    U64             mHomeRegionHandle = 0;
    LLVector3       mHomePosRegion;
private:
    // llagent.h, verbatim: controls, autopilot, movement
    S32             mControlsTakenCount[TOTAL_CONTROLS];
    S32             mControlsTakenPassedOnCount[TOTAL_CONTROLS];
    F64             mLastJumpInputTime = 0.0;       // Time of last jump input (key-down) in seconds from LLTimer::getTotalSeconds()

    // <FS> Ignore prejump and always fly
    bool            mIgnorePrejump = false;
    bool            mAlwaysFly = false;
    void            updateIgnorePrejump(const LLSD &data);
    void            updateFSAlwaysFly(const LLSD &data);
    // </FS> Ignore prejump and always fly

    bool            mAutoPilot = false;
    bool            mAutoPilotFlyOnStop = false;
    bool            mAutoPilotAllowFlying = true;
    LLVector3d      mAutoPilotTargetGlobal;
    F32             mAutoPilotStopDistance = 1.f;
    bool            mAutoPilotUseRotation = false;
    LLVector3       mAutoPilotTargetFacing = LLVector3::zero;
    F32             mAutoPilotTargetDist = 0.f;
    S32             mAutoPilotNoProgressFrameCount = 0;
    F32             mAutoPilotRotationThreshold = 0.f;
    std::string     mAutoPilotBehaviorName;
    void            (*mAutoPilotFinishedCallback)(bool, void *) = nullptr;
    void*           mAutoPilotCallbackData = nullptr;
    LLUUID          mLeaderID;
    bool            mMovementKeysLocked = false;
    bool            mPhantom = false;
    position_signal_t   mOnPositionChanged;
    F64             mDistanceTraveled = 0.0;      // Stat - how far has the avatar moved?
    LLVector3d      mLastPositionGlobal = LLVector3d::zero;
    LLPointer<LLPauseRequestHandle> mPauseRequest;
    bool            mCustomAnim = false;    // Current animation is ANIM_AGENT_CUSTOMIZE ?
    bool            mViewsPushed = false;   // Keep track of whether or not we have pushed views
    LLVector3d      mLastTestGlobal;
    LLFrameTimer    mMoveTimer;

    bool            mFirstLogin;
    std::string     mGroupName;
    LLUUID          mGroupID;
    U64             mGroupPowers = 0;
    std::string     mGroupTitle;
    region_changed_signal_t mRegionChangedSignal;
    mutable LLVector3d mPositionGlobal;
    U32             mControlFlags;
    bool            mIsDoNotDisturb;
    bool            mShowAvatar;            // Should we render the avatar?
    bool            mOutfitChosen;

private:
    bool mFSAreaSearchActive;
    LLViewerRegion* mRegionp;
    LLVector3d      mAgentOriginGlobal;     // Origin of agent coords from global coords
    ETeleportState  mTeleportState;
    U8              mGodLevel;
    LLCoordFrame    mFrameAgent;            // Agent position and view, agent-region-relative

    // Chat (llagent.h, verbatim)
    LLFrameTimer    mChatTimer;
    LLUUID          mLastChatterID;
    F32             mNearChatRadius;
    LLFrameTimer    mTypingTimer;
    U8              mRenderState; // Current behavior state of agent
};

extern const U8     AGENT_STATE_TYPING;  // Typing indication
extern const U8     AGENT_STATE_EDITING; // Set when agent has objects selected

extern LLAgent gAgent;

// <FS:Ansariel> [Legacy Bake]
// llagent.h, verbatim. LLAgentWearables keeps the legacy AgentCachedTexture query state here
// (queryWearableCache(), processAgentInitialWearablesUpdate(), LLAgent::processAgentCachedTextureResponse()).
class LLAgentQueryManager
{
    friend class LLAgent;
    friend class LLAgentWearables;

public:
    LLAgentQueryManager();
    virtual ~LLAgentQueryManager();

    bool            hasNoPendingQueries() const     { return getNumPendingQueries() == 0; }
    S32             getNumPendingQueries() const    { return mNumPendingQueries; }
private:
    S32             mNumPendingQueries;
    S32             mWearablesCacheQueryID;
    U32             mUpdateSerialNum;
    S32             mActiveCacheQueries[LLAvatarAppearanceDefines::BAKED_NUM_INDICES];
};

extern LLAgentQueryManager gAgentQueryManager;
// </FS:Ansariel> [Legacy Bake]

#endif // LL_LLAGENT_H
