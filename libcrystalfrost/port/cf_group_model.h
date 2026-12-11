/*
 * libcrystalfrost - the group windows' models: Firestorm's group profile (FSFloaterGroup / LLPanelGroup and its tabs),
 * the group creation panel (LLPanelGroupCreate), the group invitation (LLFloaterGroupInvite / LLPanelGroupInvite), the
 * group ban window (LLFloaterGroupBulkBan / LLPanelGroupBulkBan), the group titles (FSFloaterGroupTitles) and the group
 * picker (LLFloaterGroupPicker), published for the renderer's own windows.
 *
 * Firestorm's panels are not built by llui. Their classes are ported as models (port/cf_group_model.cpp: the floater,
 * General, Notices, Land & L$, Experiences, Create; port/cf_group_roles.cpp: Members & Roles; port/cf_group_windows.cpp:
 * invite, ban, titles, picker): every piece of Firestorm logic that is not drawing is kept - what is requested from the
 * server and when, what each widget shows, which buttons are visible and enabled, what is applied and how, the
 * confirmations - and the widgets' values are sent to the renderer instead of drawn (port/cf_group_widgets.h). The
 * renderer builds its own windows (Frost Glass, clean-room) and sends the user's input back; it does no group logic.
 *
 * Everything here runs on the library's thread.
 *
 * ================================================================================================================
 * TRANSPORT (port/cf_ui_model.h)
 *   library -> renderer: CF_EVENT_UI_MODEL, text = the channel, json = the message (always has "kind").
 *   renderer -> library: cf_ui_input {"op":"model", "channel", "action", ...fields}.
 *   Ids are UUID strings. The group insignia is a texture asset id: {"op":"ui_texture","id","use":true|false} (as the
 *   profile pictures, port/cf_profile_model.h).
 *
 * ================================================================================================================
 * WIDGETS AND LISTS (every window)
 *   Each window's widgets are named as Firestorm's (its XUI's widget names). A window publishes:
 *   "state" {<window key>, title, widgets: {<name>: widget}, lists: {<name>: list header}, ...the window's extras}
 *        when anything in it changed (at most once a frame). widget:
 *          every widget        visible, enabled, tooltip?
 *          button              label
 *          text                text (a text box; SLURL texts like "founder_name" come with a resolved name elsewhere)
 *          line / text editor  text, rev, links? (the renderer replaces its text only when "rev" changed: the library
 *                              set it; the user's typing is not echoed back), links: the text shows parsed URLs
 *                              (read-only charter)
 *          check box           value, tentative?
 *          spinner             value, min, max
 *          combo box           items [{label, value}], index (-1: none)
 *          texture             image_id (null: the default image "default", Generic_Group_Large)
 *        list header: visible, enabled, comment (shown while the list is empty), sort (the sort column), ascending,
 *          filter (rows are already filtered)
 *   "list" {<window key>, list, rev, rows | append, selected}  a list's rows changed: "rows" replaces them, "append"
 *        adds rows at the end (the list is filling); "selected" [ids] is the selection (always sent). row:
 *          {id, cols {<column>: value}, enabled? (false), bold? (true), icon? (an image name: Inv_FolderClosed,
 *           Checkbox_On, Checkbox_Off, inventory icons), color? ("#RRGGBBAA"), check? {value, tentative, enabled}}
 *        The renderer sorts the rows for display by the header's sort column (dictionary order; the name columns of
 *        name lists hold resolved names).
 *   Input (all windows; with the window key):
 *     "button" {name}                 a button
 *     "edit"   {name, text}           an editor's text changed (a keystroke)
 *     "commit" {name, value|index|text}  a check box (value), a spinner (value), a combo box (index, or value: the
 *                                     item's value), an editor losing focus / Enter (text)
 *     "select" {list, ids:[...]}      a list's selection (then its commit callback)
 *     "double_click" {list, row}      (row: the row's id)
 *     "check"  {list, row, value}     a row's check box (the row is selected first, as llui does)
 *     "sort"   {list, column, ascending}
 *     "close"  {}                     the window's close button
 *     "refresh" {}                    republish everything
 *
 * ================================================================================================================
 * CHANNEL "group": the group profile (FSFloaterGroup "fs_group" / LLPanelGroup). One window per group; key {id}.
 *   library -> renderer
 *   "open"   {id}                     FSFloaterGroup::openGroupFloater (LLGroupActions::show, the SLURL "about"):
 *            create the window if needed and show it in front (sent again for an open window LLGroupActions::show
 *            brings to the front). The whole "state" and every "list" follow in the same frame.
 *   "notices_requested" {id}          LLGroupActions::show(id, true) / onOpen "show_notices" asked for the group's
 *            notices (after "open" when it opens the window). The renderer owns the shown tab and applies its own rule.
 *   "leave_answer" {id, proceed}      the answer to a "fetch_*" that PanelGroupApply held (the sub tab the renderer
 *            last asked for had unapplied changes): proceed true = applied or ignored, the requested sub tab is now
 *            active; false = cancelled or the apply failed (the old one stays active)
 *   "close"  {id}                     the floater closed (leave, the close button): destroy the window
 *   "state"  {id, title, widgets, lists, tabs, tabs_enabled, group_id, founder_id, founder_name, roles_needs_apply,
 *            notices {create_icon, view_icon, can_drop}, land {money_tabs, needs_apply}}
 *            The renderer owns which tab, sub tab and L$ tab show; no current tab is published.
 *            tabs {<tab>: visible} ("group_general_tab_panel" | "group_roles_tab_panel" | "group_notices_tab_panel" |
 *            "group_land_tab_panel" | "group_experiences_tab_panel"; non-members see General only); tabs_enabled false
 *            for 5 s after Refresh; roles_needs_apply: the Members & Roles sub tab the renderer last asked for
 *            ("fetch_*") has unapplied changes; money_tabs {<tab>: enabled} ("group_money_planning_tab" |
 *            "group_money_details_tab" | "group_money_sales_tab")
 *   "list"   lists: "visible_members" (General: name, title, status), "member_list" (name, donated, online, title),
 *            "member_assigned_roles" (check, role), "member_allowed_actions" (icon, action), "role_list" (name, title,
 *            members), "role_assigned_members" (name), "role_allowed_actions" (check, action), "action_list" (icon,
 *            action), "action_roles" (0: the role name), "action_members" (name), "ban_list" (name, ban_date),
 *            "notice_list" (icon, subject, from, date, sort), "group_parcel_list" (name, location, area, type, hidden),
 *            "experiences_list" (experience_name: the SLURL, name: the experience's name)
 *   "reset"  {}                       logout: close every group window
 *   "titles" {}                       open request (compatible): the group titles window opens (channel
 *                                     "group_titles" carries its state)
 *   "invite" {id, ids:[agents]}       open request (compatible): the group invite window of group id opens (channel
 *                                     "group_invite" carries its state)
 *   "inspect" {id}                    LLGroupActions::inspect (the SLURL ".../inspect"): Firestorm's group inspector
 *                                     ("inspect_group") is CF-PORT-NEXT(INSPECTORS); the renderer may show the group
 *                                     (e.g. the chat channel's "link" with ".../about")
 * SLURLs: secondlife:///app/group/<id>/about | inspect, /create, /list/show are handled by Firestorm's LLGroupHandler
 *   (seams/llgroupactions.cpp) through LLURLDispatcher.
 *   renderer -> library ({"op":"model","channel":"group","action",...,"id"}): the common input, and
 *   "fetch_members" | "fetch_roles" | "fetch_actions" | "fetch_ban_list" {}
 *                                     the renderer shows that Members & Roles sub tab: its data is asked for (the sub
 *                                     tab's activate() through LLPanelGroupRoles::handleSubTabSwitch; unapplied
 *                                     changes of the previous one ask PanelGroupApply first: "leave_answer")
 *   "fetch_money" {kind: "planning"|"details"|"sales"}
 *                                     the renderer shows that L$ tab: every L$ handler asks for its data, as
 *                                     Firestorm's tab commit; update(GC_ALL) asks for that one's again
 *   "filter"    {tab, text}           a sub tab's filter editor (members / roles / actions / ban list)
 *   "drop"      {item_id}             an inventory item dropped on the new notice (LLGroupDropTarget): attached when
 *                                     Firestorm accepts it (CF-PORT-NEXT(DRAGDROP): the renderer has no inventory drag)
 *   buttons: btn_apply, btn_refresh, btn_join (join / leave), btn_activate, btn_chat, btn_call (enabled while voice
 *     works; it starts LLGroupActions::startCall), copy_uri, copy_name, member_invite, member_eject, member_ban, export_list (CF-PORT-NEXT(FILEPICKER)),
 *     role_create, role_copy, role_delete, ban_create, ban_delete, ban_refresh, create_new_notice, refresh_notices,
 *     send_notice, remove_attachment, open_attachment, map_button, earlier_details_button, later_details_button,
 *     earlier_sales_button, later_sales_button
 *   edits / commits: charter, show_in_group_list, group_mature_check (index: 0 unset, 1 moderate, 2 general),
 *     open_enrollement, check_enrollment_fee, spin_enrollment_fee, receive_notices, receive_chat,
 *     list_groups_in_profile, active_title (value: the role id), role_name, role_title, role_description,
 *     role_visible_in_list, create_subject, create_message, your_contribution_line_editor; insignia:
 *     CF-PORT-NEXT(TEXTUREPICKER)
 *
 * CHANNEL "group_create": the group creation panel (LLPanelGroupCreate in FSFloaterGroup keyed by the null group).
 *   "open" {}, "close" {}, "state" {title, widgets, lists}, "list" ("membership_list": clmn_name, clmn_price; the
 *   current membership's row has a colour), "reset" {}
 *   input: the common input; buttons "btn_create" (its label: "Create group for L$ [COST]" filled), "back";
 *   edits / commits: group_name_editor (ASCII, no leading space, 35 bytes), charter, group_mature_check (index),
 *   open_enrollement, check_enrollment_fee, spin_enrollment_fee; insignia: CF-PORT-NEXT(TEXTUREPICKER)
 *
 * CHANNEL "group_invite": LLFloaterGroupInvite / LLPanelGroupInvite. One window per group; key {id}.
 *   "open" {id, ids} (also announced on "group" as "invite"), "close" {id}, "state" {id, title, widgets, lists},
 *   "list" ("invitee_list": name), "reset" {}
 *   input: buttons "add_button" (the avatar picker, channel "avatar_picker"), "remove_button", "invite_button",
 *   "cancel_button"; commit "role_name" (index); select "invitee_list"
 *
 * CHANNEL "group_ban": LLFloaterGroupBulkBan / LLPanelGroupBulkBan (the ban list's "Ban residents"). Key {id}.
 *   "open" {id}, "close" {id}, "state", "list" ("banned_agent_list": name), "reset"
 *   input: buttons "add_button", "remove_button", "ban_button", "cancel_button"; select "banned_agent_list"
 *
 * CHANNEL "group_titles": FSFloaterGroupTitles ("fs_group_titles"). One window.
 *   "open" {} (also announced on "group" as "titles"), "close" {}, "state" {title, widgets, lists}, "list"
 *   ("title_list": grouptitle, groupname, regionname, role_id, group_id, filter_text, default_marker (Check_Mark);
 *   bold: the active title), "reset"
 *   input: buttons "btnActivate", "btnRefresh", "btnInfo", "btnSetRegion", "btnSetRegionManual"
 *   (the region name is checked with the map server: MapNameRequest, port/cf_world_map_model.h), "btnClearRegion" (more than one region: "clear_menu" {regions}
 *   comes back; answer {"action":"clear_region","region"} or {"action":"clear_all"}), "btnSetDefault"; commit
 *   "use_default_title" (value); "filter" {text}; select / double_click "title_list"
 *
 * CHANNEL "group_picker": LLFloaterGroupPicker ("group_picker": LLAvatarActions::inviteToGroup). Key {request}.
 *   "open" {request}, "close" {request}, "state", "list" ("group list": name; bold: the active group), "reset"
 *   input: buttons "OK", "Cancel"; select / double_click "group list"
 *
 * SETTINGS: the library reads Firestorm's (FSUseStandaloneGroupFloater: the standalone floater path always runs,
 * Use24HourClock, FSNameTagShowLegacyUsernames, GroupMembersSortOrder (saved when a members list goes away),
 * UseGroupMemberPagination); the renderer claims none.
 *
 * This library is derived from the Firestorm viewer and is licensed under
 * the GNU Lesser General Public License, version 2.1.
 */
#ifndef CF_GROUP_MODEL_H
#define CF_GROUP_MODEL_H

#include <functional>
#include <string>

#include "llsd.h"
#include "lluuid.h"

class LLMessageSystem;
class LLOfferInfo;

namespace cf
{
    namespace group
    {
        extern const std::string CHANNEL;           // "group"
        extern const std::string CREATE_CHANNEL;    // "group_create"
        extern const std::string INVITE_CHANNEL;    // "group_invite"
        extern const std::string BAN_CHANNEL;       // "group_ban"
        extern const std::string TITLES_CHANNEL;    // "group_titles"
        extern const std::string PICKER_CHANNEL;    // "group_picker"

        // ---- FSFloaterGroup (LLGroupActions, LLPanelGroupCreate) ----
        void openGroupFloater(const LLSD& params);              // FSFloaterGroup::openGroupFloater({group_id, action?})
        void closeGroupFloater(const LLUUID& group_id);
        bool isGroupFloaterVisible(const LLUUID& group_id);
        void focusGroupFloater(const LLUUID& group_id);         // the floater's setMinimized(false) / setFocus(true)
        // LLPanelGroup::showNotice (a requested notice arrived, llimprocessing.cpp)
        void showNotice(const std::string& subject, const std::string& message, const LLUUID& group_id, bool has_inventory,
                        const std::string& inventory_name, LLOfferInfo* inventory_offer);
        // LLPanelGroupCreate::refreshCreatedGroup (CreateGroupReply)
        void refreshCreatedGroup(const LLUUID& group_id);

        // ---- the windows of port/cf_group_windows.cpp ----
        // LLFloaterGroupInvite::showForGroup
        void showInviteForGroup(const LLUUID& group_id, const uuid_vec_t* agent_ids, bool request_update);
        // LLFloaterGroupBulkBan::showForGroup
        void showBanForGroup(const LLUUID& group_id, const uuid_vec_t* agent_ids);
        // LLFloaterReg::showTypedInstance<LLFloaterGroupPicker>("group_picker", seed): setPowersMask, removeNoneOption,
        // setSelectGroupCallback
        void showGroupPicker(const LLUUID& seed, U64 powers_mask, bool remove_none, std::function<void(LLUUID)> callback);

        // ---- message handlers (llstartup.cpp register_viewer_callbacks) ----
        void processGroupNoticesListReply(LLMessageSystem* msg, void** data);
        void processPlacesReply(LLMessageSystem* msg, void** data);    // the group's (llviewermessage.cpp process_places_reply)
        void processGroupAccountSummaryReply(LLMessageSystem* msg, void** data);
        void processGroupAccountDetailsReply(LLMessageSystem* msg, void** data);
        void processGroupAccountTransactionsReply(LLMessageSystem* msg, void** data);

        // ---- routing of the floater names "fs_group", "fs_group_titles", "group_picker" to the renderer ----
        bool isRendererWindow(const std::string& floater_name);
        void showWindow(const std::string& floater_name, const LLSD& key, bool toggle);
        void hideWindow(const std::string& floater_name, const LLSD& key);
        bool windowVisible(const std::string& floater_name, const LLSD& key);

        // ---- life cycle ----
        void init();        // registers the channel handlers (once)
        void logout();      // every group window closes; "reset" to the renderer

        // test harness: {"op":"group_test", ...} (client/cf_ui_bridge.cpp)
        void test(const LLSD& in);
    }
}

#endif // CF_GROUP_MODEL_H
