/*
 * libcrystalfrost - the world map's model: Firestorm's world map (LLFloaterWorldMap, LLWorldMapView, LLWorldMap,
 * LLWorldMapMessage, LLWorldMipmap) and tracker (LLTracker), published for the renderer's own world map window and
 * in-world beacon.
 *
 * Firestorm's classes are ported (port/llfloaterworldmap.cpp, llworldmapview.cpp, llworldmap.cpp,
 * llworldmapmessage.cpp, llworldmipmap.cpp, lltracker.cpp, lllandmarklist.cpp): the region and item requests
 * (MapBlockRequest / MapNameRequest / MapItemRequest and their replies), the map tiles (the map server's URL from the
 * login / simulator features, fetched by the library as Firestorm fetches them), what is drawn where and when (the
 * mipmap levels, the region names and overlays, the layers' items, the agents, home, you, the frustum, the tracking),
 * the clicks and double clicks, the search, the friend and landmark lists, the coordinates, tracking and its arrival
 * handling. The renderer draws (Frost Glass, clean-room): the map canvas, its pan and zoom animation, the side panel,
 * the beacon in the world and the arrow; it sends the user's input back.
 *
 * Everything here runs on the library's thread.
 *
 * ================================================================================================================
 * TRANSPORT (port/cf_ui_model.h)
 *   library -> renderer: CF_EVENT_UI_MODEL, text = the channel, json = the message (always has "kind").
 *   renderer -> library: cf_ui_input {"op":"model", "channel":"map", "action", ...fields}.
 *   Ids are UUID strings. Positions are global meters (x east, y north, z up) unless said otherwise. Colours are
 *   "#RRGGBBAA".
 *
 * MAP TILES: a tile's "id" is a texture id: the renderer asks for its pixels with {"op":"ui_texture","id","use":true}
 *   (and gives it back with "use":false) like any UI image; it arrives as CF_EVENT_TEXTURE keyed by the id. The
 *   library made the id (LLViewerTextureManager::getFetchedTextureFromUrl: generated from the tile's URL,
 *   <map server>map-<level>-<x>-<y>-objects.jpg) and fetches the JPEG from the map server with Firestorm's priorities
 *   (BOOST_MAP / BOOST_MAP_VISIBLE, never cached on disk: lltexturefetch's NOT_WRITE); "ui_texture" for such an id
 *   fetches from that URL (client/cf_port_services.cpp useUiTexture). A tile image's rows are bottom first (south at
 *   the bottom, as Unity's textures). The land-for-sale overlay ("overlay") is an ordinary texture asset id.
 *
 * ================================================================================================================
 * CHANNEL "map": LLFloaterWorldMap ("world_map"; one window, no key)
 *   library -> renderer
 *   "open"     {center, scale, focus}  LLFloaterReg::showInstance("world_map", key) (the toolbar, Ctrl+M, the menus,
 *              "Show on map" everywhere, llMapDestination): show the window in front. center: the key was "center" (a
 *              "pan" follows). scale: the map's scale (pixels per region; the MapScale setting at login) for a canvas
 *              that has none yet. focus: take the keyboard focus (false for llMapDestination without
 *              BEACON_FOCUS_MAP). "state", "view", "self" follow.
 *   "close"    {}  the floater closed (Go Home, the double click on an event / land for sale, a toggle): hide it
 *   "reset"    {}  logout: hide it, forget the view
 *   "state"    {title, widgets, lists}  the side panel's widgets by Firestorm's names (floater_world_map.xml); kinds as
 *              port/cf_search_model.h "WIDGETS AND LISTS" describes:
 *     buttons      "Show My Location" (centre on me), "Go Home" (teleport home), "DoSearch" (find the region name),
 *                  "Teleport", "copy_slurl", "Clear" (stop tracking), "Show Destination" (centre on the target),
 *                  "track_region" (CF-PORT-NEXT(REGIONTRACKER): draw it unported)
 *     check boxes  people_chk (MapShowPeople), infohub_chk (MapShowInfohubs; telehubs follow MapShowTelehubs, which has no box), land_for_sale_chk
 *                  (MapShowLandForSale), event_chk (MapShowEvents: PG), events_mature_chk (ShowMatureEvents),
 *                  events_adult_chk (ShowAdultEvents), "Show Map details" (StarLightShowMapDetails: the side panel is
 *                  shown). The layer boxes are disabled while zoomed out past region info.
 *     visibility   events_mature_icon / _label / _chk (the agent may see mature), events_adult_icon / _label / _chk
 *                  (adult), events_label (the coordinates' label: hidden with the coordinates under RLVa @showloc)
 *     icons        friends_icon, landmark_icon, location_icon {color, throb?}: MapTrackColor while that kind is
 *                  tracked, else MapTrackDisabledColor; throb: the location icon throbs blue while a region name is
 *                  being looked up (colour (0, v/2, v), v = 0.5 + 0.5 cos(pi t), period 2 s)
 *     combo boxes  "friend combo" (online friends who let me map them; value = agent id, first item "None"),
 *                  "landmark combo" (my landmarks, "Home" first; value = inventory item id, first item "None")
 *     editor       location (the region name; Enter / "DoSearch" searches)
 *     spinners     teleport_coordinate_x / _y / _z {value, min, max, enabled, visible} (the tracked position in its
 *                  region; a commit tracks that position in the region named in "location")
 *     slider       "zoom slider" {value, min, max}: the zoom, log2(scale / 256) (pixels per region = 256 * 2^value);
 *                  min follows the canvas size (adjustZoomSliderBounds), max 4
 *     list         search_results (columns scroll_list_icon: the region's maturity icon name, sim_name)
 *   "list"     search_results's rows ({id = the region name, cols{scroll_list_icon, sim_name}}) and selection
 *   "view"     what the map shows (only while shown; when it changed):
 *              {background "#..." (the ocean), level (the mipmap level, 1..8: region info shows at <= 3),
 *               tiles [{id, x, y, size, level}]  draw in order (coarser levels first, the current level last): the
 *                        tile's south west corner and its width in meters (256 * 2^(level-1))
 *               regions [{x, y, w, h (the region's south west corner and size), down? (draw a dark red veil
 *                        rgba(0.2, 0, 0, 0.4)), overlay? (a land-for-sale image id over the region's square),
 *                        lines? [{text, x, y, ellipses}] (texts at x, y pixels above the region's south west corner,
 *                        baseline; ellipses: clipped to the region's width; drawn when 96+ pixels per region),
 *                        tooltip (shown while the pointer is over the region)}]
 *               items [{kind, pos, name, tooltip, id}]  kinds: "infohub", "telehub", "land_for_sale",
 *                        "land_for_sale_adult", "event_pg", "event_mature", "event_adult" (the layers that are on and
 *                        the agent may see; an icon centred on pos)
 *               agents [{pos, count, offset, color}]  people: a stack of count small dots offset pixels apart}
 *   "self"     the agent and the tracking (while shown; when it changed): {camera [x,y,z] (the map's pan is in pixels
 *              from here), scale, you {pos, color, label, vert_offset} (draw yourself at pos; when outside the
 *              canvas draw it as a tracking arrow with the label one line lower), home? [x,y,z],
 *              frustum {a [x,y], b [x,y]} (the view triangle from the camera to these offsets in meters: alpha 0.25
 *              at the camera, 0.02 at the far corners), tracking [{pos, color, arrow (outside the canvas: an arrow at
 *              its edge), ring (inside: a ring, else a small circle), label?, tooltip? (one line lower), vert_offset,
 *              loading? (throb the colour (0, v/2, v), v = 0.5 + 0.5 cos(pi t), period 2 s)}]}
 *   "pan"      {x, y, snap, time}  pan the canvas to x, y pixels from the camera's position (snap: at once, else
 *              smoothly over about `time` seconds)
 *   "beacon"   the in-world tracking beacon, whether the window is shown or not (when it changed):
 *              {visible, pos [x,y,z] (the agent frame: meters from the agent's region's south west corner, z the
 *               absolute height), color "#..." (the beam above the target, up to 5020 m), color_under (below it, from
 *               0 m), text_color, label, distance ("123 m"), cheesy (CheesyBeacon), arrow? {pos (agent frame),
 *               color} (the HUD arrow pointing at the target; a click on it sends "beacon_click")}
 *              The beam is 2 m wide facing the camera, opaque in the middle, transparent at its edges; the text is
 *              centred at pos (label, then the distance). Firestorm draws them while RenderTrackerBeacon is on.
 *   renderer -> library ({"op":"model","channel":"map","action",...}): the common input (port/cf_search_model.h:
 *              "button", "edit", "commit", "select", "double_click"), and
 *   "view"     {pan_x, pan_y, scale, width, height}  the canvas: its pan (pixels from the camera's position, east and
 *              north positive), its scale (pixels per region) and its size in pixels; send it when it changes (the
 *              library loads the regions and tiles it covers)
 *   "map_click"        {x, y}  a click on the canvas that was not a drag (pixels, origin bottom left): track the item
 *                      or the location there (handleClick)
 *   "map_double_click" {x, y}  a double click: open the event / land / classified, or teleport there
 *                      (FSWorldMapDoubleclickTeleport) (handleDoubleClick)
 *   "prearrange"       {name}  a combo box's list is about to open ("friend combo" / "landmark combo"): its items
 *                      are rebuilt (onAvatarComboPrearrange / onLandmarkComboPrearrange)
 *   "close"            {}  the user closed the window
 *   "beacon_click"     {}  the HUD arrow was clicked: stop tracking (LLTracker::handleMouseDown)
 *   The wheel zooms by a third of a slider step per notch about the pointer (Firestorm's handleScrollWheel): the
 *   renderer does that itself and commits the slider's value ("commit" {name: "zoom slider", value}).
 *   Compatible with the open-window requests other models send (port/cf_chat_model.h OPEN-WINDOW REQUESTS): the
 *   library now answers them itself - "show_avatar" {id, name} (trackAvatar, show centred), "show_location"
 *   {pos} (trackLocation, show centred), "track_location" {pos} (trackLocation) - and also takes them as actions.
 *
 * ================================================================================================================
 * MESSAGES (registered in client/cf_session.cpp as llstartup.cpp registers them): MapBlockReply, MapItemReply
 *   (LLWorldMapMessage), RegionIDAndHandleReply (LLLandmark::registerCallbacks: the landmarks' region handles),
 *   ScriptTeleportRequest (llMapDestination: processScriptTeleportRequest).
 * SLAPPS: secondlife:///app/worldmap/<region>/<x>/<y>/<z>, worldmap_global/<x>/<y>/<z>, maptrackavatar/<id>
 *   (LLWorldMapHandler / LLWorldMapGlobalHandler / LLMapTrackAvatarHandler, through LLUrlAction's SLURL callback).
 *
 * SETTINGS the library reads (Firestorm's): MapScale, MapShowPeople, MapShowInfohubs, MapShowTelehubs,
 *   MapShowLandForSale, MapShowEvents, ShowMatureEvents, ShowAdultEvents, MapShowGridCoords,
 *   FSAdvancedWorldmapRegionInfo, FSWorldMapDoubleclickTeleport, WorldmapFilterDuplicateLandmarks, RenderTrackerBeacon,
 *   CheesyBeacon, FSDisableAvatarTrackerAtCloseIn, PlayModeUISndTrackerBeacon (CF-PORT-NEXT(AUDIO)), Use24HourClock,
 *   PreferredMaturity (through gAgent). The renderer claims the map's preferences (the Move & View tab's world map
 *   options) so the preferences floater shows them wired.
 *
 * Teleports: the map asks gAgent.teleportViaLocation / teleportViaLandmark / teleportHome as Firestorm does (ported,
 *   seams/llagent.cpp). CF-PORT-NEXT: the region tracker (track_region), the
 *   parcel SLapp a double click opens (CF-PORT-NEXT(PLACES)). The world map SLapps ("worldmap",
 *   "worldmap_global", "maptrackavatar") are Firestorm's command handlers in llfloaterworldmap.cpp. Also CF-PORT-NEXT: the UI sounds (CF-PORT-NEXT(AUDIO)),
 *   FSDisableBeaconAfterTeleport and onTeleportFinished's re-centring (they run when a teleport finishes).
 *
 * This library is derived from the Firestorm viewer and is licensed under
 * the GNU Lesser General Public License, version 2.1.
 */
#ifndef CF_WORLD_MAP_MODEL_H
#define CF_WORLD_MAP_MODEL_H

#include <string>

#include "llsd.h"

class LLMessageSystem;

namespace cf
{
    namespace worldmap
    {
        extern const std::string CHANNEL;   // "map"

        // ---- routing of Firestorm's floater name "world_map" ----
        bool isRendererWindow(const std::string& floater_name);
        void showWindow(const LLSD& key, bool toggle);
        void hideWindow();
        bool windowVisible();

        // The open-window requests other models send on channel "map" (cf::chat::requestWindow): answered here.
        void request(const LLSD& message);

        // llviewermessage.cpp process_script_teleport_request (ScriptTeleportRequest: llMapDestination)
        void processScriptTeleportRequest(LLMessageSystem* msg, void**);

        // ---- life cycle ----
        void init();            // registers the channel's handler and the per-frame publisher (once)
        void initWorldUi();     // LLViewerWindow::initWorldUI: LLWorldMapView::initClass(), the floater (once)
        void loginStarted();    // MapScale (LLAppViewer::init: LLWorldMapView::setScaleSetting)
        void startupDone();     // llstartup.cpp STATE_STARTED: observeInventory / observeFriends
        void logout();          // the window closes, tracking stops, the region data goes; "reset"
        void shutdown();        // library teardown: the floater, LLTracker, LLWorldMapView's images

        // test harnesses: {"op":"map_test", ...} (client/cf_ui_bridge.cpp)
        void test(const LLSD& in);
    }
}

#endif // CF_WORLD_MAP_MODEL_H
