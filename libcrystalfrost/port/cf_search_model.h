/*
 * libcrystalfrost - the search window's and the avatar picker's models: Firestorm's legacy search floater (FSFloaterSearch
 * and its panels, fsfloatersearch.cpp) and avatar picker (LLFloaterAvatarPicker, llfloateravatarpicker.cpp), published
 * for the renderer's own windows.
 *
 * Firestorm's floaters are not built by llui. Their classes are ported as models (port/fsfloatersearch.cpp,
 * port/llfloateravatarpicker.cpp): every piece of Firestorm logic that is not drawing is kept - the queries and their
 * flags (DirFindQuery / DirPlacesQuery / DirLandQuery / DirClassifiedQuery, EventInfoRequest, ParcelInfoRequest,
 * AvatarPickerRequest and the AvatarPickerSearch / GetDisplayNames capabilities), the maturity filters (the agent's
 * maturity preference and access through gAgent.wantsPGOnly / canAccessMature / canAccessAdult, and the tabs' own
 * check boxes), the paging, the reply handling and the details, which buttons are visible and enabled - and the
 * widgets' values are sent to the renderer instead of drawn (the widget models of port/cf_group_widgets.h and
 * port/cf_model_window.h). The renderer builds its own windows (Frost Glass, clean-room) and sends the user's input
 * back; it does no search logic itself.
 *
 * Everything here runs on the library's thread.
 *
 * ================================================================================================================
 * TRANSPORT (port/cf_ui_model.h)
 *   library -> renderer: CF_EVENT_UI_MODEL, text = the channel, json = the message (always has "kind").
 *   renderer -> library: cf_ui_input {"op":"model", "channel", "action", ...fields}.
 *   Ids are UUID strings. Snapshots and profile pictures are texture asset ids: {"op":"ui_texture","id","use":true|false}
 *   (port/cf_profile_model.h).
 *
 * ================================================================================================================
 * WIDGETS AND LISTS: as the group windows' (port/cf_group_model.h "WIDGETS AND LISTS"): "state" carries
 *   {widgets: {<name>: widget}, lists: {<name>: list header}}, "list" carries a list's rows ({id, cols{}, icon?,
 *   enabled?, bold?}) and its selection. The widget kinds this adds (port/cf_model_window.h):
 *     search combo box     text, rev, items [history strings] (LLSearchComboBox: a line editor with the search
 *                          history as its drop-down; picking an item puts it in the editor and searches)
 *     combo box / radio    items [{label, value}] (an item with an empty label and the value "separator" is a
 *                          separator line), index
 *     link text            text, rev, links [{t, u?}] (a read-only LLTextEditor with Firestorm's URL labels: names,
 *                          SLURLs; u = the URL to open: a click sends {"op":"model","channel":"chat","action":"link",
 *                          "url"} or opens the name menu for agent SLURLs)
 *     icon                 image (a skin image name: Parcel_PG_Dark / Parcel_M_Dark / Parcel_R_Dark)
 *     texture              image_id
 *   A list's row "icon" (its "icon" column) is a skin image name: icon_avatar_offline.tga (people), Icon_Group,
 *   Icon_Place / Icon_For_Sale / Icon_Auction (places, land), Icon_Legacy_Event_PG / _Mature / _Adult (events),
 *   icon_top_pick.tga (classifieds).
 *   Common input (with the window's key): "button" {name} (runs when the button is visible and enabled), "edit" {name,
 *   text} (a keystroke: the editor's text, its keystroke callback), "commit" {name, text | value | index} (Enter in an
 *   editor or a search combo box, a check box, a combo box or radio item, a spinner/slider), "select" {list, ids},
 *   "double_click" {list, row}, "sort" {list, column, ascending}, "close" {}, "refresh" {}.
 *   Widgets bound to a setting (Firestorm's XUI control_name) write the setting before their commit callback, and
 *   show the setting's value (also when it changes elsewhere).
 *
 * ================================================================================================================
 * CHANNEL "search": FSFloaterSearch ("search"; one window, no key)
 *   library -> renderer
 *   "open"     {has_query?, category?, legacy?}  LLFloaterReg::showInstance("search" | "legacy_search", key): create
 *              the window if needed and show it in front ("state" and the lists follow in the same frame). Data about
 *              the request, not a tab: has_query (the key had a query), category (LLGroupActions::search's {tab:
 *              "groups"} becomes category "groups"). The renderer owns the shown tab (its rule: the web tab for a
 *              query, the groups tab for category "groups", else the tab it shows / remembers: FSLastSearchTab, the
 *              tab's index, is the renderer's to read and write; the library neither reads nor writes it).
 *   "state"    {title, tabs [{name, label}], details_tabs [tab panel names], focus? [widget names], widgets, lists}
 *              tab panels: "panel_ls_web" | "panel_ls_people" | "panel_ls_groups" | "panel_ls_places" |
 *              "panel_ls_land" | "panel_ls_events" | "panel_ls_classifieds"; details_tabs: the tabs the shown details
 *              belong to (places and land share parcel details; the renderer shows the details pane on those tabs);
 *              focus: search editors that asked for the keyboard (focusDefaultElement, once; every tab's on open)
 *   "list"     the result lists (below)
 *   "close"    {}  the floater closed (the close button, FSLegacySearchActionOnTeleport = 1 after a teleport, a
 *              toggle): destroy the window
 *   "minimize" {}  FSLegacySearchActionOnTeleport = 2 after a teleport
 *   "toggle"   {}  the menu / toolbar / Ctrl+F (Avatar.ToggleSearch) while the window is shown: as LLAvatarToggleSearch,
 *              a minimized window is restored and focused, an unfocused one focused, a focused one closed (answer
 *              "close")
 *   "reset"    {}  logout: close the window
 *   The floater's widgets (the details pane, Firestorm's names):
 *     panel_ls_details {visible}           the details pane (shown once the selected result's details arrived,
 *                                          whatever tab the renderer shows: see details_tabs)
 *     title, desc, aux1, aux2, location    link texts (aux2: partner / founder / cover charge; location: the region
 *                                          and position, or a classified's parcel SLURL)
 *     snapshot {visible, image_id}         people and groups: the profile picture / insignia
 *     snapshot_parcel {visible, image_id}  places, land, events, classifieds: the parcel snapshot
 *     maturity_icon {visible, image}       the maturity rating's icon
 *     loading {visible}                    the loading indicator
 *     buttons people_profile_btn (LLAvatarActions::showProfile: channel "profile"), people_message_btn (startIM),
 *       people_friend_btn (requestFriendshipDialog), group_profile_btn (LLGroupActions::show: channel "group"),
 *       group_message_btn (startIM), group_join_btn (join), event_reminder_btn (gEventNotifier.add: "Notify me"),
 *       teleport_btn (teleportViaLocation + channel "map" {"kind":"track_location"}), map_btn (channel "map"
 *       {"kind":"show_location", pos})
 *   The tabs' widgets are named "<tab panel>/<widget>":
 *     panel_ls_web/       webbrowser {text: the search page's URL}, web_open (button: open it in the system browser;
 *                         CF-PORT-NEXT(MEDIA): no embedded browser)
 *     panel_ls_people/    search_text, people_edit, search_results_people (icon, username), people_back, people_next
 *     panel_ls_groups/    search_text, groups_edit, groups_maturity (FSSearchGroupMaturity: 13 / 21 / 42),
 *                         search_results_groups (icon, group_name, members, score), groups_back, groups_next
 *     panel_ls_places/    search_text, places_edit, places_category, pg_all / mature_all / adult_all (ShowPGSims /
 *                         ShowMatureSims / ShowAdultSims), search_results_places (icon, place_name, dwell),
 *                         places_back, places_next
 *     panel_ls_land/      search_text, pg_all / mature_all / adult_all (ShowPGLand / ShowMatureLand / ShowAdultLand),
 *                         land_category (FindLandType), price_check (FindLandPrice), edit_price (enabled while
 *                         FindLandPrice), area_check (FindLandArea), edit_area, sort_text, ascending_check,
 *                         land_sort_combo, land_find, search_results_land (icon, land_name, price, area, ppm,
 *                         land_type), land_back, land_next
 *     panel_ls_events/    search_text, events_search_mode (radio: "current" / "date"), events_date, events_edit,
 *                         events_category, pg_all / mature_all / adult_all (ShowPGEvents / ShowMatureEvents /
 *                         ShowAdultEvents), search_results_events (icon, name, date, time: the list sorts by "time"),
 *                         events_yesterday, events_today, events_tomorrow, events_back, events_next
 *     panel_ls_classifieds/ search_text, classifieds_edit, classifieds_category, pg_all / mature_all / adult_all
 *                         (ShowPGClassifieds / ShowMatureClassifieds / ShowAdultClassifieds),
 *                         search_results_classifieds (icon, classified_name, price), classifieds_back, classifieds_next
 *   renderer -> library ({"op":"model","channel":"search","action",...}): the common input. A tab click is not
 *   sent (the renderer owns the tab).
 *   A search runs on "commit" of the tab's search combo box (Enter, or a history item), or "button" land_find; the
 *   "CommitSearch" widgets (categories, maturity check boxes, the land filters) search again on "commit".
 *
 * ================================================================================================================
 * CHANNEL "avatar_picker": LLFloaterAvatarPicker ("avatar_picker", one window per Firestorm floater key - the caller's
 *   name - numbered by "request"; key {request})
 *   library -> renderer
 *   "open"     {request, allow_multiple, close_on_select, skip_agent, name}  LLFloaterAvatarPicker::show(): show the
 *              picker in front (again for a picker already open with the same name: its callback and options are the
 *              new caller's). "state" and the lists follow.
 *   "state"    {request, title, tabs [{name, label, enabled}], ok_enabled {tab: bool}, allow_multiple, widgets, lists}
 *              tabs (Firestorm's order): "SearchPanel", "FriendsPanel", "NearMePanel" (disabled while RLVa
 *              @shownames), "SearchPanelUUID", "ContactSetsPanel" (enabled for multiple selection only). The renderer
 *              owns the shown tab and moves off a disabled one by its own rule. ok_enabled: whether OK / Select may
 *              run for each tab's list or contact set (the renderer enables ok_btn for the tab it shows). Near Me is
 *              filled whatever tab shows.
 *              widgets: InstructSearchResidentName, Edit, Find, InstructSelectFriend, RefreshFriends,
 *              InstructSelectResident, near_me_range (spinner: NearMeRange, 5..130 m), meters, Refresh,
 *              SearchByUUIDLabel, EditUUID, FindUUID, SelectContactSetLabel, ContactSetSelector (combo box), ok_btn
 *              ("OK" or "Select"), cancel_btn ("Cancel" or "Close")
 *              lists: SearchResults (name, username), Friends (name, username), NearMe (name, username),
 *              SearchResultsUUID (nameUUID, usernameUUID); allow_multiple: the lists take several rows
 *   "list"     a list's rows
 *   "close"    {request}  the picker closed (selected with close_on_select, cancelled): destroy the window
 *   "reset"    {}  logout
 *   renderer -> library ({"op":"model","channel":"avatar_picker","action",...,"request","source"}): the common
 *   input, and every action carries source: the tab the renderer shows ("SearchPanel" | "FriendsPanel" |
 *   "NearMePanel" | "SearchPanelUUID" | "ContactSetsPanel"): the list / contact set OK, a double click and Enter
 *   select from (Firestorm's current tab; a disabled tab is ignored). A tab click is not sent.
 *   "close"    {}          the close button or Escape (onBtnClose)
 *   Enter (handleKeyHere): "button" Find in Edit, FindUUID in EditUUID, else ok_btn. A double click selects
 *   (onBtnSelect). ok_btn runs the caller's callback with the source tab's selection.
 *   Compatible with the earlier protocol: "picked" {ids} runs the callback with those residents (then closes when
 *   close_on_select); "cancel" closes.
 *
 * ================================================================================================================
 * MESSAGES (registered in client/cf_session.cpp as llstartup.cpp registers them): DirPeopleReply, DirGroupsReply,
 *   DirPlacesReply, DirLandReply, DirEventsReply, DirClassifiedReply (Firestorm's LLPanelDirBrowser::processDir*Reply
 *   hand them to FSPanelSearch*::processSearchReply first; LLFloaterDirectory is not ported), AvatarPickerReply,
 *   EventInfoReply (LLEventNotifier). Event reminders: gEventNotifier.load (login) / update (idle), port/lleventnotifier.
 *
 * SETTINGS the library reads (Firestorm's): FSLastSearchTab, FSLegacySearchActionOnTeleport, FSSearchGroupMaturity,
 *   ShowPG/Mature/AdultSims, ShowPG/Mature/AdultLand, FindLandType, FindLandPrice, FindLandArea, ShowPG/Mature/
 *   AdultEvents, ShowPG/Mature/AdultClassifieds, NearMeRange, SearchURL, SearchURLOpenSim, EventURL, and the maturity
 *   preference (PreferredMaturity, through gAgent). The renderer claims none (none is in the preferences floater).
 *
 * This library is derived from the Firestorm viewer and is licensed under
 * the GNU Lesser General Public License, version 2.1.
 */
#ifndef CF_SEARCH_MODEL_H
#define CF_SEARCH_MODEL_H

#include <string>

#include "llsd.h"

class LLMessageSystem;

namespace cf
{
    namespace search
    {
        extern const std::string CHANNEL;           // "search"
        extern const std::string PICKER_CHANNEL;    // "avatar_picker"

        // ---- routing of Firestorm's floater names: "search", "legacy_search", "avatar_picker" ----
        bool isRendererWindow(const std::string& floater_name);
        void showWindow(const std::string& floater_name, const LLSD& key, bool toggle);
        void hideWindow(const std::string& floater_name, const LLSD& key);
        bool windowVisible(const std::string& floater_name, const LLSD& key);
        // llviewermenu.cpp LLAvatarToggleSearch (Avatar.ToggleSearch: the menu, the toolbar's "search", Ctrl+F)
        void toggleSearch(const std::string& floater_name);

        // ---- the reply handlers (llstartup.cpp register_viewer_callbacks: LLPanelDirBrowser::processDir*Reply) ----
        void processDirPeopleReply(LLMessageSystem* msg, void** data);
        void processDirGroupsReply(LLMessageSystem* msg, void** data);
        void processDirPlacesReply(LLMessageSystem* msg, void** data);
        void processDirLandReply(LLMessageSystem* msg, void** data);
        void processDirEventsReply(LLMessageSystem* msg, void** data);
        void processDirClassifiedReply(LLMessageSystem* msg, void** data);

        // ---- life cycle ----
        void init();        // registers the channels' handlers (once)
        void logout();      // the windows close; "reset" to the renderer

        // test harnesses: {"op":"search_test", ...} (client/cf_ui_bridge.cpp)
        void test(const LLSD& in);

        // ---- the avatar pickers (port/llfloateravatarpicker.cpp) ----
        void pickerAction(const LLSD& in);
        void pickerFlush();
        void pickerLogout();
        void pickerHideAll();
        bool pickerVisible();
        void pickerTest(const LLSD& in);
    }
}

#endif // CF_SEARCH_MODEL_H
