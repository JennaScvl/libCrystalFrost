/**
 * @file lltracker.cpp
 * @brief Container for objects user is tracking.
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
 * libcrystalfrost: Firestorm's lltracker.cpp, verbatim but for the edits marked `// libcrystalfrost:` - what Firestorm draws
 * (the beacon, its text, the HUD arrow) is recorded in LLTracker::sFrame for the renderer (see lltracker.h); the UI
 * sounds are CF-PORT-NEXT(AUDIO) (no audio engine).
 */

#include "llviewerprecompiledheaders.h"

// library includes
#include "llcoord.h"
#include "llfontgl.h"
#include "llgl.h"
#include "llrender.h"
#include "llinventory.h"
#include "llinventorydefines.h"
#include "llpointer.h"
#include "llstring.h"
#include "lluuid.h"
#include "v3math.h"
#include "v3dmath.h"
#include "v4color.h"

// viewer includes
#include "llappviewer.h"
#include "lltracker.h"
#include "llagent.h"
#include "llagentcamera.h"
#include "llcallingcard.h"
#include "llfloaterworldmap.h"
// libcrystalfrost: CF-CUT(UI): llhudtext.h, llhudview.h (the beacon text and the HUD arrow are the renderer's)
#include "llinventorymodel.h"
#include "llinventoryobserver.h"
#include "lllandmarklist.h"
// libcrystalfrost: CF-CUT(UI): llprogressview.h (gProgressViewVisible, llviewerdisplay.h)
#include "llviewerdisplay.h"
#include "llsky.h"
#include "llui.h"
#include "llviewercamera.h"
#include "llviewerinventory.h"
#include "llviewerwindow.h"
#include "llworld.h"
#include "llworldmapview.h"
#include "llviewercontrol.h"


const F32 DESTINATION_REACHED_RADIUS    = 3.0f;
const F32 DESTINATION_VISITED_RADIUS    = 6.0f;

// this last one is useful for when the landmark is
// very close to agent when tracking is turned on
const F32 DESTINATION_UNVISITED_RADIUS = 12.0f;

const S32 ARROW_OFF_RADIUS_SQRD = 100;

const S32 HUD_ARROW_SIZE = 32;

// static
LLTracker *LLTracker::sTrackerp = NULL;
bool LLTracker::sCheesyBeacon = false;
LLTracker::Frame LLTracker::sFrame;   // libcrystalfrost

LLTracker::LLTracker()
:   mTrackingStatus(TRACKING_NOTHING),
    mTrackingLocationType(LOCATION_NOTHING),
    mHUDArrowCenterX(0),
    mHUDArrowCenterY(0),
    mToolTip( "" ),
    mTrackedLandmarkName(""),
    mHasReachedLandmark(false),
    mHasLandmarkPosition(false),
    mLandmarkHasBeenVisited(false),
    mTrackedLocationName( "" ),
    mIsTrackingLocation(false),
    mHasReachedLocation(false)
{ }


LLTracker::~LLTracker()
{
    purgeBeaconText();
}


// static
void LLTracker::stopTracking(bool clear_ui)
{
    instance()->stopTrackingAll(clear_ui);
}


// static virtual
void LLTracker::drawHUDArrow()
{
    if (!LLWorld::instanceExists())
    {
        return;
    }

    static LLCachedControl<bool> render_beacon(gSavedSettings, "RenderTrackerBeacon", true);
    if (!render_beacon)
    {
        return;
    }

    if (gProgressViewVisible) return;   // libcrystalfrost: gViewerWindow->getProgressView()->getVisible()

    static LLUIColor map_track_color = LLUIColorTable::instance().getColor("MapTrackColor", LLColor4::white);

    /* tracking autopilot destination has been disabled
       -- 2004.01.09, Leviathan
    // Draw dot for autopilot target
    if (gAgent.getAutoPilot())
    {
        instance()->drawMarker( gAgent.getAutoPilotTargetGlobal(), map_track_color );
        return;
    }
    */
    switch (getTrackingStatus())
    {
    case TRACKING_AVATAR:
        // Tracked avatar
        if(LLAvatarTracker::instance().haveTrackingInfo())
        {
            instance()->drawMarker( LLAvatarTracker::instance().getGlobalPos(), map_track_color );
        }
        break;

    case TRACKING_LANDMARK:
        instance()->drawMarker( getTrackedPositionGlobal(), map_track_color );
        break;

    case TRACKING_LOCATION:
        // HACK -- try to keep the location just above the terrain
#if 0
        // UNHACKED by CRO - keep location where the location is
        instance()->mTrackedPositionGlobal.mdV[VZ] =
                0.9f * instance()->mTrackedPositionGlobal.mdV[VZ]
                + 0.1f * (LLWorld::getInstance()->resolveLandHeightGlobal(getTrackedPositionGlobal()) + 1.5f);
#endif
        instance()->mTrackedPositionGlobal.mdV[VZ] = llclamp((F32)instance()->mTrackedPositionGlobal.mdV[VZ], LLWorld::getInstance()->resolveLandHeightGlobal(getTrackedPositionGlobal()) + 1.5f, (F32)instance()->getTrackedPositionGlobal().mdV[VZ]);
        instance()->drawMarker( getTrackedPositionGlobal(), map_track_color );
        break;

    default:
        break;
    }
}


// static
void LLTracker::render3D()
{
    // Ansariel: Don't go through all this if we don't track anything at all
    //           and also use LLCachedControl instead of the slow
    //           gSavedSettings.getBOOL() call.
    static LLCachedControl<bool> renderTrackerBeacon(gSavedSettings, "RenderTrackerBeacon");
    if (!instance()->isTracking(NULL) || !gFloaterWorldMap || !renderTrackerBeacon)
    {
        return;
    }

    static LLUIColor map_track_color = LLUIColorTable::instance().getColor("MapTrackColor", LLColor4::white);
    static LLUIColor map_track_color_under = LLUIColorTable::instance().getColor("MapTrackColorUnder", LLColor4::white);
    // <FS:Ansariel> Disable stop tracking when closing in
    static LLCachedControl<bool> fsDisableTrackerAtCloseIn(gSavedSettings, "FSDisableAvatarTrackerAtCloseIn");

    // Arbitary location beacon
    if( instance()->mIsTrackingLocation )
    {
        // libcrystalfrost: CF-CUT(UI): the beacon text (LLHUDText) is the renderer's (renderBeacon records it)

        LLVector3d pos_global = instance()->mTrackedPositionGlobal;
        // (z-attenuation < 1) means compute "shorter" distance in z-axis,
        // so cancel tracking even if avatar is a little above or below.
        F32 dist = gFloaterWorldMap->getDistanceToDestination(pos_global, 0.5f);
        if (dist < DESTINATION_REACHED_RADIUS)
        {
            // <FS:Ansariel> Disable stop tracking when closing in
            //instance()->stopTrackingLocation(false,true);
            // Always disable tracker if we're not using the avatar tracker of the radar
            if (fsDisableTrackerAtCloseIn || instance()->mTrackingLocationType != LLTracker::LOCATION_AVATAR)
            {
                instance()->stopTrackingLocation(false,true);
            }
            else
            {
                renderBeacon( instance()->mTrackedPositionGlobal, map_track_color, map_track_color_under,
                            instance()->mBeaconText, instance()->mTrackedLocationName );
            }
            // </FS:Ansariel> Disable stop tracking when closing in
        }
        else
        {
            renderBeacon( instance()->mTrackedPositionGlobal, map_track_color, map_track_color_under,
                        instance()->mBeaconText, instance()->mTrackedLocationName );
        }
    }

    // Landmark beacon
    else if( !instance()->mTrackedLandmarkAssetID.isNull() )
    {
        // libcrystalfrost: CF-CUT(UI): the beacon text (LLHUDText) is the renderer's (renderBeacon records it)

        if (instance()->mHasLandmarkPosition)
        {
            F32 dist = gFloaterWorldMap->getDistanceToDestination(instance()->mTrackedPositionGlobal, 1.0f);

            if (   !instance()->mLandmarkHasBeenVisited
                && dist < DESTINATION_VISITED_RADIUS )
            {
                // its close enough ==> flag as visited
                instance()->setLandmarkVisited();
            }

            if (   !instance()->mHasReachedLandmark
                && dist < DESTINATION_REACHED_RADIUS )
            {
                // its VERY CLOSE ==> automatically stop tracking
                instance()->stopTrackingLandmark();
            }
            else
            {
                if (    instance()->mHasReachedLandmark
                     && dist > DESTINATION_UNVISITED_RADIUS )
                {
                    // this is so that landmark beacons don't immediately
                    // disappear when they're created only a few meters
                    // away, yet disappear when the agent wanders away
                    // and back again
                    instance()->mHasReachedLandmark = false;
                }
                renderBeacon( instance()->mTrackedPositionGlobal, map_track_color, map_track_color_under,
                              instance()->mBeaconText, instance()->mTrackedLandmarkName );
            }
        }
        else
        {
            // probably just finished downloading the asset
            instance()->cacheLandmarkPosition();
        }
    }
    else
    {
        // Avatar beacon
        LLAvatarTracker& av_tracker = LLAvatarTracker::instance();
        if(av_tracker.haveTrackingInfo())
        {
            // libcrystalfrost: CF-CUT(UI): the beacon text (LLHUDText) is the renderer's (renderBeacon records it)

            F32 dist = gFloaterWorldMap->getDistanceToDestination(instance()->getTrackedPositionGlobal(), 0.0f);
            if (dist < DESTINATION_REACHED_RADIUS)
            {
                // <FS:Ansariel> Disable stop tracking when closing in
                //instance()->stopTrackingAvatar();
                if (fsDisableTrackerAtCloseIn)
                {
                    instance()->stopTrackingAvatar();
                }
                else
                {
                    renderBeacon( av_tracker.getGlobalPos(), map_track_color, map_track_color_under,
                                instance()->mBeaconText, av_tracker.getName() );
                }
                // </FS:Ansariel> Disable stop tracking when closing in
            }
            else
            {
                renderBeacon( av_tracker.getGlobalPos(), map_track_color, map_track_color_under,
                            instance()->mBeaconText, av_tracker.getName() );
            }
        }
        else
        {
            bool stop_tracking = false;
            const LLUUID& avatar_id = av_tracker.getAvatarID();
            if(avatar_id.isNull())
            {
                stop_tracking = true;
            }
            else
            {
                const LLRelationship* buddy = av_tracker.getBuddyInfo(avatar_id);
                if(buddy && !buddy->isOnline() && !gAgent.isGodlike())
                {
                    stop_tracking = true;
                }
                if(!buddy && !gAgent.isGodlike())
                {
                    stop_tracking = true;
                }
            }
            if(stop_tracking)
            {
                instance()->stopTrackingAvatar();
            }
        }
    }
}


// static
void LLTracker::trackAvatar( const LLUUID& avatar_id, const std::string& name )
{
    instance()->stopTrackingLandmark();
    instance()->stopTrackingLocation();

    LLAvatarTracker::instance().track( avatar_id, name );
    instance()->mTrackingStatus = TRACKING_AVATAR;
    instance()->mLabel = name;
    instance()->mToolTip = "";
}


// static
void LLTracker::trackLandmark( const LLUUID& asset_id, const LLUUID& item_id, const std::string& name)
{
    instance()->stopTrackingAvatar();
    instance()->stopTrackingLocation();

    instance()->mTrackedLandmarkAssetID = asset_id;
    instance()->mTrackedLandmarkItemID = item_id;
    instance()->mTrackedLandmarkName = name;
    instance()->cacheLandmarkPosition();
    instance()->mTrackingStatus = TRACKING_LANDMARK;
    instance()->mLabel = name;
    instance()->mToolTip = "";
}


// static
void LLTracker::trackLocation(const LLVector3d& pos_global, const std::string& full_name, const std::string& tooltip, ETrackingLocationType location_type)
{
    instance()->stopTrackingAvatar();
    instance()->stopTrackingLandmark();

    instance()->mTrackedPositionGlobal = pos_global;
    instance()->mTrackedLocationName = full_name;
    instance()->mIsTrackingLocation = true;
    instance()->mTrackingStatus = TRACKING_LOCATION;
    instance()->mTrackingLocationType = location_type;
    instance()->mLabel = full_name;
    instance()->mToolTip = tooltip;
}


// static
bool LLTracker::handleMouseDown(S32 x, S32 y)
{
    bool eat_mouse_click = false;
    // fortunately, we can always compute the tracking arrow center
    S32 dist_sqrd = (x - instance()->mHUDArrowCenterX) * (x - instance()->mHUDArrowCenterX) +
                    (y - instance()->mHUDArrowCenterY) * (y - instance()->mHUDArrowCenterY);
    if (dist_sqrd < ARROW_OFF_RADIUS_SQRD)
    {
        /* tracking autopilot destination has been disabled
           -- 2004.01.09, Leviathan
        // turn off tracking
        if (gAgent.getAutoPilot())
        {
            gAgent.stopAutoPilot(true); // true because cancelled by user
            eat_mouse_click = true;
        }
        */
        if (getTrackingStatus())
        {
            instance()->stopTrackingAll();
            eat_mouse_click = true;
        }
    }
    return eat_mouse_click;
}


// static
LLVector3d LLTracker::getTrackedPositionGlobal()
{
    LLVector3d pos_global;
    switch (getTrackingStatus())
    {
    case TRACKING_AVATAR:
    {
        LLAvatarTracker& av_tracker = LLAvatarTracker::instance();
        if (av_tracker.haveTrackingInfo())
        {
            pos_global = av_tracker.getGlobalPos(); }
        break;
    }
    case TRACKING_LANDMARK:
        if( instance()->mHasLandmarkPosition )
        {
            pos_global = instance()->mTrackedPositionGlobal;
        }
        break;
    case TRACKING_LOCATION:
        pos_global = instance()->mTrackedPositionGlobal;
        break;
    default:
        break;
    }
    return pos_global;
}


// static
bool LLTracker::hasLandmarkPosition()
{
    if (!instance()->mHasLandmarkPosition)
    {
        // maybe we just received the landmark position info
        instance()->cacheLandmarkPosition();
    }
    return instance()->mHasLandmarkPosition;
}


// static
const std::string& LLTracker::getTrackedLocationName()
{
    return instance()->mTrackedLocationName;
}

F32 pulse_func(F32 t, F32 z, bool tracking_avatar, std::string direction)
{
    if (!LLTracker::sCheesyBeacon)
    {
        return 0.f;
    }

    t *= F_PI;
    if ("DOWN" == direction)
    {
        z += t*64.f - 256.f;
    }
    else
    {
    z -= t*64.f - 256.f;
    }

    F32 a = cosf(z*F_PI/512.f)*10.0f;
    a = llmax(a, 9.9f);
    a -= 9.9f;
    a *= 10.f;
    return a;
}

// libcrystalfrost: CF-CUT(GL): draw_shockwave() (CheesyBeacon's expanding disc; the renderer draws the beacon)

void LLTracker::drawBeacon(LLVector3 pos_agent, std::string direction, LLColor4 fogged_color, F32 dist)
{
    // libcrystalfrost: CF-CUT(GL): the beam (a 256-row strip from the target up to MAX_HEIGHT 5020 m for "DOWN", from 0 m
    // up to the target for "UP", one metre either side along the camera's left axis, its centre fogged_color and its
    // edges transparent; with CheesyBeacon pulsing (pulse_func) and a shockwave) is drawn by the renderer from
    // LLTracker::sFrame
}

// static
void LLTracker::renderBeacon(LLVector3d pos_global,
                             const LLColor4& color,
                             const LLColor4& color_under,
                             LLHUDText* hud_textp,
                             const std::string& label )
{

    // <FS:PP> Performance improvement
    // sCheesyBeacon = gSavedSettings.getBOOL("CheesyBeacon");
    static LLCachedControl<bool> cheesyBeacon(gSavedSettings, "CheesyBeacon");
    sCheesyBeacon = cheesyBeacon;
    // </FS:PP>

    LLVector3d to_vec = pos_global - gAgentCamera.getCameraPositionGlobal();

    F32 dist = (F32)to_vec.magVec();
    F32 color_frac = 1.f;
    if (dist > 0.99f * LLViewerCamera::getInstance()->getFar())
    {
        color_frac = 0.4f;
    //  pos_global = gAgentCamera.getCameraPositionGlobal() + 0.99f*(LLViewerCamera::getInstance()->getFar()/dist)*to_vec;
        }
    else
    {
        color_frac = 1.f - 0.6f*(dist/LLViewerCamera::getInstance()->getFar());
    }

    LLColor4 fogged_color = color_frac * color + (1 - color_frac)*gSky.getSkyFogColor();
    LLColor4 fogged_color_under = color_frac * color_under + (1 - color_frac) * gSky.getSkyFogColor();

    F32 FADE_DIST = 3.f;
    fogged_color.mV[3] = llmax(0.2f, llmin(0.5f,(dist-FADE_DIST)/FADE_DIST));
    fogged_color_under.mV[3] = llmax(0.2f, llmin(0.5f,(dist-FADE_DIST)/FADE_DIST));

    LLVector3 pos_agent = gAgent.getPosAgentFromGlobal(pos_global);
    LLVector3d pos_agent_3d = gAgent.getPositionGlobal();   // <FS:CR> FIRE-8234

    // libcrystalfrost: CF-CUT(GL): LLGLSTracker, the texture unit, cull face and depth test state (the renderer's)

    LLTracker::drawBeacon(pos_agent, "DOWN", fogged_color, dist);
    LLTracker::drawBeacon(pos_agent, "UP", fogged_color_under, dist);

    std::string text;
    // <FS:CR> FIRE-8234 - Show distance from avatar rather than distance from camera.
    // (Distance from camera is somewhat useless)
    //text = llformat( "%.0f m", to_vec.magVec());
    F64 beaconDistance = dist_vec(pos_global, pos_agent_3d);
    text = llformat("%.0f m", beaconDistance);
    // </FS:CR>

    // <FS:PP> FIRE-16969: Avatar tracker sounds, beeps; closer -> more frequent, further -> less frequent
    static LLTimer beaconSoundTimer;
    static bool beaconSoundTimerIsRunning;
    static LLCachedControl<bool> playModeUISndTrackerBeacon(gSavedSettings, "PlayModeUISndTrackerBeacon");
    if (playModeUISndTrackerBeacon)
    {
        beaconSoundTimerIsRunning = true;
        if (beaconSoundTimer.getElapsedTimeF64() > beaconDistance / 30.0)
        {
            beaconSoundTimer.reset();
            // libcrystalfrost: CF-PORT-NEXT(AUDIO): make_ui_sound("UISndTrackerBeacon") (no audio engine)
        }
    }
    else if (beaconSoundTimerIsRunning)
    {
        beaconSoundTimerIsRunning = false;
        beaconSoundTimer.stop();
    }
    // </FS:PP>

    std::string str;
    str += label;
    str += '\n';
    str += text;

    // libcrystalfrost: the beacon and its text (LLHUDText: SansSerif, no z compare, vertically centred at pos_agent) are
    // the renderer's: recorded for it
    (void)hud_textp;
    sFrame.beacon = true;
    sFrame.beaconGlobal = pos_global;
    sFrame.beaconAgent = pos_agent;
    sFrame.color = fogged_color;
    sFrame.colorUnder = fogged_color_under;
    sFrame.textColor = LLColor4(1.f, 1.f, 1.f, llmax(0.2f, llmin(1.f,(dist-FADE_DIST)/FADE_DIST)));
    sFrame.label = label;
    sFrame.distance = text;
    sFrame.cheesy = sCheesyBeacon;
    (void)str;
}


void LLTracker::stopTrackingAll(bool clear_ui)
{
    switch (mTrackingStatus)
    {
    case TRACKING_AVATAR :
        stopTrackingAvatar(clear_ui);
        break;
    case TRACKING_LANDMARK :
        stopTrackingLandmark(clear_ui);
        break;
    case TRACKING_LOCATION :
        stopTrackingLocation(clear_ui);
        break;
    default:
        mTrackingStatus = TRACKING_NOTHING;
        break;
    }
}


void LLTracker::stopTrackingAvatar(bool clear_ui)
{
    LLAvatarTracker& av_tracker = LLAvatarTracker::instance();
    if( !av_tracker.getAvatarID().isNull() )
    {
        av_tracker.untrack( av_tracker.getAvatarID() );
    }

    purgeBeaconText();
    gFloaterWorldMap->clearAvatarSelection(clear_ui);
    mTrackingStatus = TRACKING_NOTHING;
}


void LLTracker::stopTrackingLandmark(bool clear_ui)
{
    purgeBeaconText();
    mTrackedLandmarkAssetID.setNull();
    mTrackedLandmarkItemID.setNull();
    mTrackedLandmarkName.assign("");
    mTrackedPositionGlobal.zeroVec();
    mHasLandmarkPosition = false;
    mHasReachedLandmark = false;
    mLandmarkHasBeenVisited = true;
    gFloaterWorldMap->clearLandmarkSelection(clear_ui);
    mTrackingStatus = TRACKING_NOTHING;
}


void LLTracker::stopTrackingLocation(bool clear_ui, bool dest_reached)
{
    purgeBeaconText();
    mTrackedLocationName.assign("");
    mIsTrackingLocation = false;
    mTrackedPositionGlobal.zeroVec();
    gFloaterWorldMap->clearLocationSelection(clear_ui, dest_reached);
    mTrackingStatus = TRACKING_NOTHING;
    mTrackingLocationType = LOCATION_NOTHING;
}

void LLTracker::clearFocus()
{
    instance()->mTrackingStatus = TRACKING_NOTHING;
}

// <FS:Ansariel> Exodus' mouselook combat feature
//void LLTracker::drawMarker(const LLVector3d& pos_global, const LLColor4& color)
void LLTracker::drawMarker(const LLVector3d& pos_global, const LLColor4& color, bool is_iff /*= false*/)
// </FS:Ansariel>
{
    // libcrystalfrost: CF-CUT(UI): the arrow (HUD_ARROW_SIZE, on an ellipse around the target's screen position, clamped
    // to the window, rotated towards it; LLWorldMapView::sTrackArrowImage) is drawn by the renderer, which owns the
    // camera and the screen. Its target is recorded here. handleMouseDown(): the renderer reports a click on it
    // (channel "map", "beacon_click"). Exodus' mouselook IFF markers (is_iff) are not ported.
    if (is_iff)
    {
        return;
    }
    sFrame.arrow = true;
    sFrame.arrowGlobal = pos_global;
    sFrame.arrowColor = color;
}


void LLTracker::setLandmarkVisited()
{
    // poke the inventory item
    if (!mTrackedLandmarkItemID.isNull())
    {
        LLInventoryItem* i = gInventory.getItem( mTrackedLandmarkItemID );
        LLViewerInventoryItem* item = (LLViewerInventoryItem*)i;
        if (   item
            && !(item->getFlags()&LLInventoryItemFlags::II_FLAGS_LANDMARK_VISITED))
        {
            U32 flags = item->getFlags();
            flags |= LLInventoryItemFlags::II_FLAGS_LANDMARK_VISITED;
            item->setFlags(flags);
            LLMessageSystem* msg = gMessageSystem;
            msg->newMessage("ChangeInventoryItemFlags");
            msg->nextBlock("AgentData");
            msg->addUUID("AgentID", gAgent.getID());
            msg->addUUID("SessionID", gAgent.getSessionID());
            msg->nextBlock("InventoryData");
            msg->addUUID("ItemID", mTrackedLandmarkItemID);
            msg->addU32("Flags", flags);
            gAgent.sendReliableMessage();

            LLInventoryModel::LLCategoryUpdate up(item->getParentUUID(), 0);
            gInventory.accountForUpdate(up);

            // need to communicate that the icon needs to change...
            gInventory.addChangedMask(LLInventoryObserver::INTERNAL, item->getUUID());
            gInventory.notifyObservers();
        }
    }
}


void LLTracker::cacheLandmarkPosition()
{
    // the landmark asset download may have finished, in which case
    // we'll now be able to figure out where we're trying to go
    bool found_landmark = false;
    if( mTrackedLandmarkAssetID == LLFloaterWorldMap::getHomeID())
    {
        LLVector3d pos_global;
        if ( gAgent.getHomePosGlobal( &mTrackedPositionGlobal ))
        {
            found_landmark = true;
        }
        else
        {
            LL_WARNS() << "LLTracker couldn't find home pos" << LL_ENDL;
            mTrackedLandmarkAssetID.setNull();
            mTrackedLandmarkItemID.setNull();
        }
    }
    else
    {
        LLLandmark* landmark = gLandmarkList.getAsset(mTrackedLandmarkAssetID);
        if(landmark && landmark->getGlobalPos(mTrackedPositionGlobal))
        {
            found_landmark = true;

            // cache the object's visitation status
            mLandmarkHasBeenVisited = false;
            LLInventoryItem* item = gInventory.getItem(mTrackedLandmarkItemID);
            if (   item
                && item->getFlags()&LLInventoryItemFlags::II_FLAGS_LANDMARK_VISITED)
            {
                mLandmarkHasBeenVisited = true;
            }
        }
    }
    if ( found_landmark && gFloaterWorldMap )
    {
        mHasReachedLandmark = false;
        F32 dist = gFloaterWorldMap->getDistanceToDestination(mTrackedPositionGlobal, 1.0f);
        if ( dist < DESTINATION_UNVISITED_RADIUS )
        {
            mHasReachedLandmark = true;
        }
        mHasLandmarkPosition = true;
    }
    mHasLandmarkPosition = found_landmark;
}


void LLTracker::purgeBeaconText()
{
    // libcrystalfrost: CF-CUT(UI): mBeaconText->markDead() (no LLHUDText: the renderer's beacon text goes with the beacon)
}

