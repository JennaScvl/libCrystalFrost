/**
 * libcrystalfrost - Firestorm's teleport and region crossing message handlers (llviewermessage.cpp), verbatim but for
 * the marked cuts, and the teleport part of llurldispatcher.cpp (port/cf_teleport.h).
 *
 * Registered by client/cf_session.cpp as llstartup.cpp register_viewer_callbacks() registers them: TeleportStart,
 * TeleportProgress, TeleportFailed, TeleportLocal, TeleportFinish, CrossedRegion and AgentMovementComplete (the last
 * through the session, which keeps its login bookkeeping around it). TeleportFinish and CrossedRegion usually come
 * over the event queue (port/lleventpoll.cpp dispatches them through LLMessageSystem::dispatch, as Firestorm does).
 *
 * Where Firestorm creates a region or gives it a seed capability the call goes through the session
 * (cf::teleport::addRegion / setSeedCapability), which keeps its own region record (client/cf_region.h); see
 * port/cf_teleport.h.
 *
 * This library is derived from the Firestorm viewer and is licensed under
 * the GNU Lesser General Public License, version 2.1.
 */
#include "llviewerprecompiledheaders.h"
#include "llviewermessage.h"

#include "cf_teleport.h"

#include "llagent.h"
#include "llagentcamera.h"
#include "llappviewer.h"
#include "llcachename.h"
#include "llfirstuse.h"
#include "llfloaterreg.h"
#include "llfloaterworldmap.h"
#include "llhudeffecttrail.h"
#include "llhudmanager.h"
#include "llinventorymodel.h"
#include "llinventoryobserver.h"
#include "llinventoryfunctions.h"
#include "llnotifications.h"
#include "llnotificationsutil.h"
#include "llregionhandle.h"
#include "llsdserialize.h"
#include "llslurl.h"
#include "llstartup.h"
#include "llteleportflags.h"
#include "lltracker.h"
#include "lltrans.h"
#include "llui.h"
#include "lluri.h"
#include "llviewercamera.h"
#include "llviewercontrol.h"
#include "llviewerdisplay.h"
#include "llviewerjoystick.h"
#include "llviewernetwork.h"    // LLGridManager
#include "llviewerobjectlist.h"
#include "llviewerparcelmgr.h"
#include "llviewerregion.h"
#include "llviewerthrottle.h"
#include "llviewerwindow.h"
#include "llvoavatarself.h"
#include "llworld.h"
#include "llworldmap.h"
#include "llworldmapmessage.h"
#include "fslslbridge.h"
#include "message.h"
#include "llassetstorage.h"
// [RLVa:KB]
#include "rlvhandler.h"
// [/RLVa:KB]

extern bool gShiftFrame;

boost::signals2::connection LLViewerMessage::setTeleportStartedCallback(teleport_started_callback_t cb)
{
    return mTeleportStartedSignal.connect(cb);
}

void send_complete_agent_movement(const LLHost& sim_host)
{
    LL_DEBUGS("Teleport", "Messaging") << "Sending CompleteAgentMovement to sim_host " << sim_host << LL_ENDL;
    LLMessageSystem* msg = gMessageSystem;
    msg->newMessageFast(_PREHASH_CompleteAgentMovement);
    msg->nextBlockFast(_PREHASH_AgentData);
    msg->addUUIDFast(_PREHASH_AgentID, gAgent.getID());
    msg->addUUIDFast(_PREHASH_SessionID, gAgent.getSessionID());
    msg->addU32Fast(_PREHASH_CircuitCode, msg->mOurCircuitCode);
    msg->sendReliable(sim_host);
}


class LLFetchInWelcomeArea : public LLInventoryFetchDescendentsObserver
{
public:
    LLFetchInWelcomeArea(const uuid_vec_t &ids) :
        LLInventoryFetchDescendentsObserver(ids)
    {}
    virtual void done()
    {
        LLIsType is_landmark(LLAssetType::AT_LANDMARK);
        LLIsType is_card(LLAssetType::AT_CALLINGCARD);

        LLInventoryModel::cat_array_t   card_cats;
        LLInventoryModel::item_array_t  card_items;
        LLInventoryModel::cat_array_t   land_cats;
        LLInventoryModel::item_array_t  land_items;

        uuid_vec_t::iterator it = mComplete.begin();
        uuid_vec_t::iterator end = mComplete.end();
        for(; it != end; ++it)
        {
            gInventory.collectDescendentsIf(
                (*it),
                land_cats,
                land_items,
                LLInventoryModel::EXCLUDE_TRASH,
                is_landmark);
            gInventory.collectDescendentsIf(
                (*it),
                card_cats,
                card_items,
                LLInventoryModel::EXCLUDE_TRASH,
                is_card);
        }

        gInventory.removeObserver(this);
        delete this;
    }
};



class LLPostTeleportNotifiers : public LLEventTimer
{
public:
    LLPostTeleportNotifiers();
    virtual ~LLPostTeleportNotifiers();

    //function to be called at the supplied frequency
    virtual bool tick();
};

LLPostTeleportNotifiers::LLPostTeleportNotifiers() : LLEventTimer( 2.0 )
{
};

LLPostTeleportNotifiers::~LLPostTeleportNotifiers()
{
}

bool LLPostTeleportNotifiers::tick()
{
    bool all_done = false;
    if ( gAgent.getTeleportState() == LLAgent::TELEPORT_NONE )
    {
        // get callingcards and landmarks available to the user arriving.
        uuid_vec_t folders;
        const LLUUID callingcard_id = gInventory.findCategoryUUIDForType(LLFolderType::FT_CALLINGCARD);
        if(callingcard_id.notNull())
            folders.push_back(callingcard_id);
        const LLUUID folder_id = gInventory.findCategoryUUIDForType(LLFolderType::FT_LANDMARK);
        if(folder_id.notNull())
            folders.push_back(folder_id);
        if(!folders.empty())
        {
            LLFetchInWelcomeArea* fetcher = new LLFetchInWelcomeArea(folders);
            fetcher->startFetch();
            if(fetcher->isFinished())
            {
                fetcher->done();
            }
            else
            {
                gInventory.addObserver(fetcher);
            }
        }
        all_done = true;
    }

    return all_done;
}




void process_agent_movement_complete(LLMessageSystem* msg, void**)
{
    LL_INFOS("Teleport","Messaging") << "Received ProcessAgentMovementComplete" << LL_ENDL;

    gShiftFrame = true;
    cf::teleport::agentMovementCompleted();

    LLUUID agent_id;
    msg->getUUIDFast(_PREHASH_AgentData, _PREHASH_AgentID, agent_id);
    LLUUID session_id;
    msg->getUUIDFast(_PREHASH_AgentData, _PREHASH_SessionID, session_id);
    if((gAgent.getID() != agent_id) || (gAgent.getSessionID() != session_id))
    {
        LL_WARNS("Teleport", "Messaging") << "Incorrect agent or session id in process_agent_movement_complete()"
                                          << " agent " << agent_id << " expected " << gAgent.getID()
                                          << " session " << session_id << " expected " << gAgent.getSessionID()
                                          << ", ignoring" << LL_ENDL;
        return;
    }

    // *TODO: check timestamp to make sure the movement compleation
    // makes sense.
    LLVector3 agent_pos;
    msg->getVector3Fast(_PREHASH_Data, _PREHASH_Position, agent_pos);
    LLVector3 look_at;
    msg->getVector3Fast(_PREHASH_Data, _PREHASH_LookAt, look_at);
    U64 region_handle;
    msg->getU64Fast(_PREHASH_Data, _PREHASH_RegionHandle, region_handle);

    std::string version_channel;
    msg->getString("SimData", "ChannelVersion", version_channel);

    if (!isAgentAvatarValid())
    {
        // Could happen if you were immediately god-teleported away on login,
        // maybe other cases.  Continue, but warn.
        LL_WARNS("Teleport", "Messaging") << "agent_movement_complete() with NULL avatarp." << LL_ENDL;
    }

    F32 x, y;
    from_region_handle(region_handle, &x, &y);
    LLViewerRegion* regionp = LLWorld::getInstance()->getRegionFromHandle(region_handle);
    if (!regionp)
    {
        if (gAgent.getRegion())
        {
            LL_WARNS("Teleport", "Messaging") << "current region origin "
                                              << gAgent.getRegion()->getOriginGlobal() << " id " << gAgent.getRegion()->getRegionID() << LL_ENDL;
        }

        LL_WARNS("Teleport", "Messaging") << "Agent being sent to invalid home region: "
                                          << x << ":" << y
                                          << " current pos " << gAgent.getPositionGlobal()
                                          << ", calling forceDisconnect()"
                                          << LL_ENDL;
        LLAppViewer::instance()->forceDisconnect(LLTrans::getString("SentToInvalidRegion"));
        return;

    }

    // <FS:Ansariel> Crash fix
    if (!gAgent.getRegion())
    {
        LL_WARNS("Teleport","Messaging") << "Agent was disconnected from the region" << LL_ENDL;
        LLAppViewer::instance()->forceDisconnect(LLTrans::getString("YouHaveBeenDisconnected"));
        return;
    }
    // </FS:Ansariel>

    LL_INFOS("Teleport","Messaging") << "Changing home region to region id " << regionp->getRegionID() << " handle " << region_handle << " == x,y " << x << "," << y << LL_ENDL;

    // set our upstream host the new simulator and shuffle things as
    // appropriate.
    LLVector3 shift_vector = regionp->getPosRegionFromGlobal(
        gAgent.getRegion()->getOriginGlobal());
    const bool region_changed = gAgent.getRegion() != regionp;
    gAgent.setRegion(regionp);
    gObjectList.shiftObjects(shift_vector);
    if (region_changed)
    {
        cf::teleport::agentRegionChanged(regionp, shift_vector, gAgent.getTeleportState() == LLAgent::TELEPORT_MOVING);
    }
// <FS:CR> FIRE-11593: Opensim "4096 Bug" Fix by Latif Khalifa
// </FS:CR>
    gAssetStorage->setUpstream(msg->getSender());
    gCacheName->setUpstream(msg->getSender());
    gViewerThrottle.sendToSim();
    cf::teleport::sendShapeToSim();

    bool is_teleport = gAgent.getTeleportState() == LLAgent::TELEPORT_MOVING;

    if( is_teleport )
    {
        // <FS:Beq> FIRE-20977: Render Only Friends changes for forgetful users
        if (!gSavedPerAccountSettings.getBOOL("FSRenderFriendsOnlyPersistsTP"))
        {
            // We need to turn off the RFO as we have TP'd away and have asked not to persist
            gSavedPerAccountSettings.setBOOL("FSRenderFriendsOnly", false);
        }
        // </FS:Beq>
        // <FS:Beq pp Becca> FIRE-30947: Auto-Unmute
        if (gSavedSettings.getBOOL("MuteSounds") && gSavedSettings.getBOOL("FSAutoUnmuteSounds"))
            gSavedSettings.setBOOL("MuteSounds", false);

        if (gSavedSettings.getBOOL("MuteAmbient") && gSavedSettings.getBOOL("FSAutoUnmuteAmbient"))
            gSavedSettings.setBOOL("MuteAmbient", false);
        // </FS:Beq pp Becca>
        if (gAgent.getTeleportKeepsLookAt())
        {
            // *NOTE: the LookAt data we get from the sim here doesn't
            // seem to be useful, so get it from the camera instead
            look_at = LLViewerCamera::getInstance()->getAtAxis();
        }
        // Force the camera back onto the agent, don't animate.
        gAgentCamera.setFocusOnAvatar(true, false);
        gAgentCamera.slamLookAt(look_at);
        gAgentCamera.updateCamera();

        LL_INFOS("Teleport") << "Agent movement complete, setting state to TELEPORT_START_ARRIVAL" << LL_ENDL;
        gAgent.setTeleportState( LLAgent::TELEPORT_START_ARRIVAL );

        // <FS:Ansariel> [Legacy Bake]
        // set the appearance on teleport since the new sim does not;
        // know what you look like.
        gAgent.sendAgentSetAppearance();
        // </FS:Ansariel> [Legacy Bake]

        if (isAgentAvatarValid())
        {
            // [FS:CR] Reimplement DEV-4907 (Maybe we like long distracting messages?)
            if (gSavedSettings.getBOOL("FSShowBackSLURL"))
            {
                LLSLURL slurl;
                gAgent.getTeleportSourceSLURL(slurl);
                LLSD substitution = LLSD().with("[T_SLURL]", slurl.getSLURLString());
                std::string completed_from = LLAgent::sTeleportProgressMessages["completed_from"];
                LLStringUtil::format(completed_from, substitution);

                LLSD args;
                args["MESSAGE"] = completed_from;
                LLNotificationsUtil::add("ChatSystemMessageTip", args);
            }
            // [/FS:CR]
            // Set the new position
            gAgentAvatarp->setPositionAgent(agent_pos);
            gAgentAvatarp->slamPosition();
        }
    }
    else
    {
        // This is initial log-in or a region crossing
        LL_INFOS("Teleport") << "State is not TELEPORT_MOVING, so this is initial log-in or region crossing. "
                             << "Setting state to TELEPORT_NONE" << LL_ENDL;
        gAgent.setTeleportState( LLAgent::TELEPORT_NONE );

        if(LLStartUp::getStartupState() < STATE_STARTED)
        {   // This is initial log-in, not a region crossing:
            // Set the camera looking ahead of the AV so send_agent_update() below
            // will report the correct location to the server.
            LLVector3 look_at_point = look_at;
            look_at_point = agent_pos + look_at_point.rotVec(gAgent.getQuat());

            static LLVector3 up_direction(0.0f, 0.0f, 1.0f);
            LLViewerCamera::getInstance()->lookAt(agent_pos, look_at_point, up_direction);
        }
    }


    if ( LLTracker::isTracking(NULL) )
    {
        // Check distance to beacon, if < 5m, remove beacon
        LLVector3d beacon_pos = LLTracker::getTrackedPositionGlobal();
        LLVector3 beacon_dir(agent_pos.mV[VX] - (F32)fmod(beacon_pos.mdV[VX], 256.0), agent_pos.mV[VY] - (F32)fmod(beacon_pos.mdV[VY], 256.0), 0);
        if (beacon_dir.magVecSquared() < 25.f)
        {
            LLTracker::stopTracking(false);
        }
        else if ( is_teleport && !gAgent.getTeleportKeepsLookAt() && look_at.isExactlyZero())
        {
            //look at the beacon
            LLVector3 global_agent_pos = agent_pos;
            global_agent_pos[0] += x;
            global_agent_pos[1] += y;
            look_at = (LLVector3)beacon_pos - global_agent_pos;
            look_at.normVec();
            gAgentCamera.slamLookAt(look_at);
        }
    }

    // TODO: Put back a check for flying status! DK 12/19/05
    // Sim tells us whether the new position is off the ground
    /*
    if (teleport_flags & TELEPORT_FLAGS_IS_FLYING)
    {
        gAgent.setFlying(true);
    }
    else
    {
        gAgent.setFlying(false);
    }
    */

    send_agent_update(true, true);

    if (gAgent.getRegion()->getBlockFly())
    {
        gAgent.setFlying(gAgent.canFly());
    }

    // force simulator to recognize do not disturb state
    if (gAgent.isDoNotDisturb())
    {
        gAgent.setDoNotDisturb(true);
    }
    else
    {
        gAgent.setDoNotDisturb(false);
    }

    if (isAgentAvatarValid())
    {
        gAgentAvatarp->mFootPlane.clearVec();
    }

    // send walk-vs-run status
//  gAgent.sendWalkRun(gAgent.getRunning() || gAgent.getAlwaysRun());
// [RLVa:KB] - Checked: 2011-05-11 (RLVa-1.3.0i) | Added: RLVa-1.3.0i
    gAgent.sendWalkRun();
// [/RLVa:KB]

    // If the server version has changed, display an info box and offer
    // to display the release notes, unless this is the initial log in.
    if (gLastVersionChannel == version_channel)
    {
        return;
    }

    // <FS:Ansariel> Bring back simulator version changed messages after TP
    if (!gLastVersionChannel.empty() && gSavedSettings.getBOOL("FSShowServerVersionChangeNotice"))
    {
        LLSD args;
        args["OLDVERSION"] = gLastVersionChannel;
        args["NEWVERSION"] = version_channel;
        LLNotificationsUtil::add("ServerVersionChanged", args);
    }
    // </FS:Ansariel>

    gLastVersionChannel = version_channel;
}

void process_crossed_region(LLMessageSystem* msg, void**)
{
    LLUUID agent_id;
    msg->getUUIDFast(_PREHASH_AgentData, _PREHASH_AgentID, agent_id);
    LLUUID session_id;
    msg->getUUIDFast(_PREHASH_AgentData, _PREHASH_SessionID, session_id);
    if((gAgent.getID() != agent_id) || (gAgent.getSessionID() != session_id))
    {
        LL_WARNS("Messaging") << "Incorrect id in process_crossed_region()"
                << LL_ENDL;
        return;
    }
    LL_INFOS("Messaging") << "process_crossed_region()" << LL_ENDL;
    if (isAgentAvatarValid())
    {
        gAgentAvatarp->resetRegionCrossingTimer();
        // <FS:Ansariel> FIRE-12004: Attachments getting lost on TP; this is apparently the place to
        //               hook in for region crossings - we get an info from the simulator that we
        //               crossed a region and then the viewer starts the handover process. We only
        //               receive this message if we can actually cross the region and aren't blocked
        //               for some reason (e.g. banned, group access...)
        gAgentAvatarp->setIsCrossingRegion(true);
    }

    U32 sim_ip;
    msg->getIPAddrFast(_PREHASH_RegionData, _PREHASH_SimIP, sim_ip);
    U16 sim_port;
    msg->getIPPortFast(_PREHASH_RegionData, _PREHASH_SimPort, sim_port);
    LLHost sim_host(sim_ip, sim_port);
    U64 region_handle;
    msg->getU64Fast(_PREHASH_RegionData, _PREHASH_RegionHandle, region_handle);

    std::string seedCap;
    msg->getStringFast(_PREHASH_RegionData, _PREHASH_SeedCapability, seedCap);

// <FS:CR> Aurora Sim
    U32 region_size_x = 256;
    U32 region_size_y = 256;

// </FS:CR> Aurora Sim
    send_complete_agent_movement(sim_host);

// <FS:CR> Aurora Sim
    //LLViewerRegion* regionp = LLWorld::getInstance()->addRegion(region_handle, sim_host);
    LLViewerRegion* regionp = cf::teleport::addRegion(region_handle, sim_host, region_size_x, region_size_y);
// </FS:CR> Aurora Sim
    LL_DEBUGS("CrossingCaps") << "Calling setSeedCapability from process_crossed_region(). Seed cap == "
            << seedCap << LL_ENDL;
    cf::teleport::setSeedCapability(regionp, seedCap);
}



namespace
{
    void regionHandleCallback(U64 region_handle, const std::string& url, const LLUUID& snapshot_id, bool teleport)
    {
        const LLSLURL slurl(url);
        // we can't teleport cross grid at this point
        if (LLGridManager::getInstance()->getGrid(slurl.getGrid()) != LLGridManager::getInstance()->getGrid())
        {
            LLSD args;
            args["SLURL"] = slurl.getLocationString();
            args["GRID"] = slurl.getGrid();
            LLNotificationsUtil::add("CantTeleportToGrid", args);
            return;
        }

        // <FS:Beq> make Var Regions work
        LLVector3d origin_pos = from_region_handle(region_handle);
        LLVector3d global_pos{origin_pos + LLVector3d(slurl.getPosition())};
        // </FS:Beq>
        if (teleport)
        {
            gAgent.teleportViaLocation(global_pos);
            LLFloaterWorldMap* instance = LLFloaterWorldMap::getInstance();
            if(instance)
            {
                instance->trackLocation(global_pos);
            }
        }
        else
        {
            LL_INFOS("Teleport") << "Location SLURL " << url << " at " << global_pos
                                 << ": the place details window is not ported (SLURLTeleportDirectly teleports instead)"
                                 << LL_ENDL;
        }
    }

    void regionNameCallback(U64 region_handle, const std::string& url, const LLUUID& snapshot_id, bool teleport)
    {
        if (LLSLURL(url).getType() == LLSLURL::LOCATION)
        {
            regionHandleCallback(region_handle, url, snapshot_id, teleport);
        }
    }

    void teleport_via_slapp(std::string region_name, std::string callback_url)
    {
        LLWorldMapMessage::getInstance()->sendNamedRegionRequest(region_name,
            regionHandleCallback,
            callback_url,
            true);  // teleport
    }

    bool teleport_via_slapp_callback(const LLSD& notification, const LLSD& response)
    {
        S32 option = LLNotificationsUtil::getSelectedOption(notification, response);

        std::string region_name = notification["payload"]["region_name"].asString();
        std::string callback_url = notification["payload"]["callback_url"].asString();

        if (option == 0)
        {
            teleport_via_slapp(region_name, callback_url);
            return true;
        }

        return false;
    }

    LLNotificationFunctorRegistration open_landmark_callback_reg("TeleportViaSLAPP", teleport_via_slapp_callback);
}

namespace cf
{
namespace teleport
{
void startPostTeleportNotifiers()
{
    new LLPostTeleportNotifiers();
}

bool dispatchSlurl(const std::string& url, bool trusted)
{
    LLSLURL slurl(url);
    if (slurl.getType() == LLSLURL::APP && slurl.getAppCmd() == "teleport")
    {
        const LLSD tokens = slurl.getAppPath();
        const std::string grid = slurl.getGrid();
        // construct a "normal" SLURL, resolve the region to
        // a global position, and teleport to it
        if (tokens.size() < 1) return false;

        LLVector3 coords(128, 128, 0);
        // <FS:Ansariel> FIRE-10730: SLURL parser error on teleport app links
        //if (tokens.size() <= 4)
        if (tokens.size() >= 4)
        // </FS:Ansariel>
        {
            coords = LLVector3((F32)tokens[1].asReal(),
                               (F32)tokens[2].asReal(),
                               (F32)tokens[3].asReal());
        }

        // Region names may be %20 escaped.

        std::string region_name = LLURI::unescape(tokens[0]);

        std::string callback_url = LLSLURL(grid, region_name, coords).getSLURLString();

        LLSD args;
        args["LOCATION"] = region_name;

        LLSD payload;
        payload["region_name"] = region_name;
        payload["callback_url"] = callback_url;

        LLNotificationsUtil::add("TeleportViaSLAPP", args, payload);

        return true;
    }
    if (slurl.getType() == LLSLURL::LOCATION)
    {
        // Before we're logged in, need to update the startup screen
        // to tell the user where they are going.
        if (LLStartUp::getStartupState() < STATE_LOGIN_CLEANUP)
        {
            return true;
        }
        // Request a region handle by name
        LLWorldMapMessage::getInstance()->sendNamedRegionRequest(slurl.getRegion(), regionNameCallback, slurl.getSLURLString(), LLUI::getInstance()->mSettingGroups["config"]->getBOOL("SLURLTeleportDirectly")); // don't teleport
        return true;
    }
    return false;
}
}
}
