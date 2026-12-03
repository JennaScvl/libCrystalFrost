/*
 * libcrystalfrost - the world map's model: the channel "map", the floater's routing, the per-frame publishing of the map
 * view and the tracking beacon, the open-window requests and the world map's SLapps (port/cf_world_map_model.h).
 *
 * Everything here runs on the library's thread.
 *
 * This library is derived from the Firestorm viewer and is licensed under
 * the GNU Lesser General Public License, version 2.1.
 */
#include "llviewerprecompiledheaders.h"

#include "cf_world_map_model.h"

#include "cf_chat_model.h"
#include "cf_ui_model.h"

#include "llagent.h"
#include "llcallingcard.h"
#include "llfloaterreg.h"
#include "llfloaterworldmap.h"
#include "llinventorymodel.h"
#include "llsdserialize.h"
#include "llsdutil_math.h"
#include "llslurl.h"
#include "llstartup.h"
#include "lltracker.h"
#include "lluri.h"
#include "llviewercontrol.h"
#include "llworldmap.h"
#include "llworldmapmessage.h"
#include "llworldmapview.h"
#include "message.h"
#include "rlvhandler.h"

#include <memory>
#include <sstream>

namespace cf
{
namespace worldmap
{
const std::string CHANNEL = "map";

namespace
{
    std::unique_ptr<LLFloaterWorldMap> sFloater;
    std::string sLastView;
    std::string sLastSelf;
    std::string sLastBeacon;

    std::string notation(const LLSD& sd)
    {
        std::ostringstream out;
        LLSDSerialize::toNotation(sd, out);
        return out.str();
    }

    LLSD vec3(const LLVector3& v)
    {
        LLSD sd = LLSD::emptyArray();
        sd.append(ll_round(v.mV[VX] * 100.f) / 100.0);
        sd.append(ll_round(v.mV[VY] * 100.f) / 100.0);
        sd.append(ll_round(v.mV[VZ] * 100.f) / 100.0);
        return sd;
    }

    void publishKind(const char* kind, LLSD message)
    {
        message["kind"] = kind;
        cf::uimodel::publish(CHANNEL, message);
    }

    void publishMap()
    {
        LLFloaterWorldMap* floater = gFloaterWorldMap;
        if (!floater)
        {
            return;
        }
        if (!floater->isShown())
        {
            sLastView.clear();
            sLastSelf.clear();
            return;
        }
        floater->draw();
        floater->publish();
        LLWorldMapView* view = floater->getMapView();
        if (view->mPanRequest.isMap())
        {
            publishKind("pan", view->mPanRequest);
            view->mPanRequest = LLSD();
        }
        if (view->mZoomRequest.isMap())
        {
            publishKind("zoom", view->mZoomRequest);
            view->mZoomRequest = LLSD();
        }
        if (view->mView.size() > 0)
        {
            const std::string text = notation(view->mView);
            if (text != sLastView)
            {
                sLastView = text;
                publishKind("view", view->mView);
            }
        }
        LLSD self = view->mSelf;
        self["scale"] = view->getScale();
        const std::string text = notation(self);
        if (text != sLastSelf)
        {
            sLastSelf = text;
            publishKind("self", self);
        }
    }

    void publishBeacon()
    {
        if (!gFloaterWorldMap || LLStartUp::getStartupState() < STATE_STARTED || !gAgent.getRegion())
        {
            return;
        }
        LLTracker::beginFrame();
        LLTracker::render3D();
        LLTracker::drawHUDArrow();
        const LLTracker::Frame& frame = LLTracker::sFrame;

        LLSD beacon;
        beacon["visible"] = frame.beacon;
        if (frame.beacon)
        {
            beacon["pos"] = vec3(frame.beaconAgent);
            beacon["color"] = cf::chat::colorString(frame.color);
            beacon["color_under"] = cf::chat::colorString(frame.colorUnder);
            beacon["text_color"] = cf::chat::colorString(frame.textColor);
            beacon["label"] = frame.label;
            beacon["distance"] = frame.distance;
            beacon["cheesy"] = frame.cheesy;
        }
        if (frame.arrow)
        {
            LLSD arrow;
            arrow["pos"] = vec3(gAgent.getPosAgentFromGlobal(frame.arrowGlobal));
            arrow["color"] = cf::chat::colorString(frame.arrowColor);
            beacon["arrow"] = arrow;
        }
        const std::string text = notation(beacon);
        if (text != sLastBeacon)
        {
            sLastBeacon = text;
            publishKind("beacon", beacon);
        }
    }

    void flush()
    {
        publishMap();
        publishBeacon();
    }

    void mapAction(const LLSD& in)
    {
        const std::string action = in["action"].asString();
        if (action == "show_avatar" || action == "show_location" || action == "track_location")
        {
            LLSD message = in;
            message["kind"] = action;
            request(message);
            return;
        }
        if (action == "beacon_click")
        {
            if (LLTracker::getTrackingStatus())
            {
                LLTracker::stopTracking(false);
            }
            return;
        }
        if (gFloaterWorldMap)
        {
            gFloaterWorldMap->onAction(in);
        }
    }

    LLVector3d posFrom(const LLSD& pos)
    {
        return pos.isArray() ? ll_vector3d_from_sd(pos) : LLVector3d();
    }
}

bool isRendererWindow(const std::string& floater_name)
{
    return floater_name == "world_map";
}

void showWindow(const LLSD& key, bool toggle)
{
    LLFloaterWorldMap* floater = gFloaterWorldMap;
    if (!floater)
    {
        return;
    }
    if (toggle && floater->isShown())
    {
        floater->closeFloater();
        return;
    }
    if (!LLFloaterReg::canShowInstance("world_map", key))
    {
        return;
    }
    const bool was_shown = floater->isShown();
    floater->mOpenMessage = LLSD::emptyMap();
    floater->mOpenMessage["center"] = key.asString() == "center";
    floater->mOpenMessage["scale"] = floater->getMapView()->getScale();
    floater->mOpenMessage["focus"] = true;
    floater->openFloater();
    cf::chat::storeVisibility("world_map", true);
    if (!was_shown)
    {
        floater->mViewSized = false;
    }
    floater->onOpen(key);
}

void hideWindow()
{
    if (gFloaterWorldMap)
    {
        gFloaterWorldMap->closeFloater();
    }
}

bool windowVisible()
{
    return gFloaterWorldMap && gFloaterWorldMap->isShown();
}

void request(const LLSD& message)
{
    LLFloaterWorldMap* floater = gFloaterWorldMap;
    if (!floater)
    {
        return;
    }
    const std::string kind = message["kind"].asString();
    if (kind == "show_avatar")
    {
        floater->trackAvatar(message["id"].asUUID(), message["name"].asString());
        showWindow(LLSD("center"), false);
    }
    else if (kind == "show_location")
    {
        floater->trackLocation(posFrom(message["pos"]));
        showWindow(LLSD("center"), false);
    }
    else if (kind == "track_location")
    {
        floater->trackLocation(posFrom(message["pos"]));
    }
    else
    {
        LL_WARNS("WorldMap") << "Unknown world map request '" << kind << "'" << LL_ENDL;
    }
}

bool dispatchSlurl(const std::string& url, bool trusted)
{
    LLSLURL slurl(url);
    if (slurl.getType() != LLSLURL::APP)
    {
        return false;
    }
    const std::string cmd = slurl.getAppCmd();
    const LLSD params = slurl.getAppPath();
    if (cmd == "worldmap")
    {
        // <FS:Ansariel> FIRE-17927: Viewer crashes when opening worldmap SLURL command from login panel
        if (LLStartUp::getStartupState() < STATE_STARTED)
        {
            return true;
        }
        // </FS:Ansariel>

        if (params.size() == 0)
        {
            // support the secondlife:///app/worldmap SLapp
            showWindow(LLSD("center"), false);
            return true;
        }

        // support the secondlife:///app/worldmap/{LOCATION}/{COORDS} SLapp
        const std::string region_name = LLURI::unescape(params[0].asString());
        S32 x = (params.size() > 1) ? params[1].asInteger() : 128;
        S32 y = (params.size() > 2) ? params[2].asInteger() : 128;
        S32 z = (params.size() > 3) ? params[3].asInteger() : 0;

        LLFloaterWorldMap::getInstance()->trackURL(region_name, x, y, z);
        showWindow(LLSD("center"), false);

        return true;
    }
    if (cmd == "worldmap_global")
    {
        if (params.size() < 3)
        {
            LL_WARNS() << "Correct global coordinates are not provided." << LL_ENDL;
            return true;
        }

        LLVector3d parcel_global_pos = LLVector3d(params[0].asInteger(), params[1].asInteger(), params[2].asInteger());
        LLFloaterWorldMap* worldmap_instance = LLFloaterWorldMap::getInstance();
        if (!parcel_global_pos.isExactlyZero() && worldmap_instance)
        {
            worldmap_instance->trackLocation(parcel_global_pos);
            showWindow(LLSD("center"), false);
        }
        return true;
    }
    if (cmd == "maptrackavatar")
    {
        //Make sure we have some parameters
        if (params.size() == 0)
        {
            return false;
        }

        //Get the ID
        LLUUID id;
        if (!id.set( params[0], false ))
        {
            return false;
        }

        LLFloaterWorldMap::getInstance()->avatarTrackFromSlapp( id  );
        showWindow(LLSD("center"), false);

        return true;
    }
    return false;
}

void processScriptTeleportRequest(LLMessageSystem* msg, void**)
{
    if (!gSavedSettings.getBOOL("ScriptsCanShowUI")) return;

    std::string object_name;
    std::string sim_name;
    LLVector3 pos;
    LLVector3 look_at;

    msg->getString("Data", "ObjectName", object_name);
    msg->getString("Data", "SimName", sim_name);
    msg->getVector3("Data", "SimPosition", pos);
    msg->getVector3("Data", "LookAt", look_at);
    U32 flags = (BEACON_SHOW_MAP | BEACON_FOCUS_MAP);
    if (msg->has("Options"))
    {
        msg->getU32("Options", "Flags", flags);
    }

    LLFloaterWorldMap* instance = LLFloaterWorldMap::getInstance();
    if(instance)
    {
        LL_INFOS() << "Object named " << object_name
            << " is offering TP to region "
            << sim_name << " position " << pos
            << LL_ENDL;

        instance->trackURL(sim_name, (S32)pos.mV[VX], (S32)pos.mV[VY], (S32)pos.mV[VZ]);
        // <FS:PP> FIRE-35747 Do not ignore @showworldmap=n for llMapDestination() [RLVa v2.4.2, 2025-09-11]
        // if (flags & BEACON_SHOW_MAP)
        if (flags & BEACON_SHOW_MAP && !gRlvHandler.hasBehaviour(RLV_BHVR_SHOWWORLDMAP))
        // </FS:PP>
        {
            showWindow(LLSD("center"), false);
            instance->mOpenMessage["focus"] = (flags & BEACON_FOCUS_MAP) != 0;
        }
    }

    // remove above two lines and replace with below line
    // to re-enable parcel browser for llMapDestination()
    // LLURLDispatcher::dispatch(LLSLURL::buildSLURL(sim_name, (S32)pos.mV[VX], (S32)pos.mV[VY], (S32)pos.mV[VZ]), false);

}

void init()
{
    static bool sDone = false;
    if (sDone)
    {
        return;
    }
    sDone = true;
    cf::uimodel::registerHandler(CHANNEL, &mapAction);
    cf::uimodel::registerFlush(&flush);
}

void initWorldUi()
{
    LLWorldMapView::initClass();
    if (!sFloater)
    {
        LLWorldMapView::setScaleSetting(gSavedSettings.getF32("MapScale"));
        sFloater.reset(new LLFloaterWorldMap(LLSD()));
        sFloater->postBuild();
    }
}

void loginStarted()
{
}

void startupDone()
{
    LLFloaterWorldMap* floater_world_map = LLFloaterWorldMap::getInstance();
    if(floater_world_map)
    {
        floater_world_map->observeInventory(&gInventory);
        floater_world_map->observeFriends();
    }
}

void logout()
{
    gSavedSettings.setF32("MapScale", LLWorldMapView::getScaleSetting());
    if (gFloaterWorldMap)
    {
        LLTracker::stopTracking(true);
        gFloaterWorldMap->logout();
    }
    else if (LLWorldMap::instanceExists())
    {
        LLWorldMap::getInstance()->reset();
    }
    sLastView.clear();
    sLastSelf.clear();
    sLastBeacon.clear();
    LLSD message;
    message["kind"] = "reset";
    cf::uimodel::publish(CHANNEL, message);
}

void shutdown()
{
    sFloater.reset();
    LLTracker::cleanupInstance();
    LLWorldMapView::cleanupClass();
}

void test(const LLSD& in)
{
    const std::string what = in["what"].asString();
    if (what == "open")
    {
        showWindow(in["center"].asBoolean() ? LLSD("center") : LLSD(), false);
        return;
    }
    if (what == "toggle")
    {
        showWindow(LLSD(), true);
        return;
    }
    if (what == "block")
    {
        U32 x_world = (U32)in["x"].asInteger() * REGION_WIDTH_UNITS;
        U32 y_world = (U32)in["y"].asInteger() * REGION_WIDTH_UNITS;
        U16 x_size = in.has("size_x") ? (U16)in["size_x"].asInteger() : 256;
        U16 y_size = in.has("size_y") ? (U16)in["size_y"].asInteger() : 256;
        std::string name = in["name"].asString();
        LLUUID image_id = in["image"].asUUID();
        bool found_null_sim = false;
        if (!LLWorldMap::getInstance()->insertRegion(x_world, y_world, x_size, y_size, name, image_id,
                                                     (U32)in["access"].asInteger(), (U64)in["flags"].asInteger()))
        {
            found_null_sim = true;
        }
        if (LLWorldMap::getInstance()->isTrackingValidLocation())
        {
            LLVector3d pos_global = LLWorldMap::getInstance()->getTrackedPositionGlobal();
            if (LLWorldMap::getInstance()->isTrackingDoubleClick())
            {
                gAgent.teleportViaLocation(pos_global);
            }
            gFloaterWorldMap->trackLocation(pos_global);
        }
        gFloaterWorldMap->updateSims(found_null_sim);
        return;
    }
    if (what == "item")
    {
        std::string name = in["name"].asString();
        LLUUID id = in["id"].asUUID();
        LLWorldMap::getInstance()->insertItem((U32)in["x"].asInteger(), (U32)in["y"].asInteger(), name, id,
                                              (U32)in["type"].asInteger(), in["extra"].asInteger(), in["extra2"].asInteger());
        return;
    }
    if (what == "request")
    {
        request(in);
        return;
    }
    if (what == "slurl")
    {
        LL_INFOS("WorldMap") << "map_test slurl " << in["url"].asString() << ": "
                             << (dispatchSlurl(in["url"].asString(), true) ? "handled" : "not handled") << LL_ENDL;
        return;
    }
    LLSD action = in;
    action["action"] = what;
    mapAction(action);
}
}
}
