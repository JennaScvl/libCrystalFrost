/*
 * libcrystalfrost - the profile and pay models: Firestorm's avatar profile (LLFloaterProfile, LLPanelProfile and its
 * tabs) and pay (LLFloaterPay) logic, published for the renderer's own windows.
 *
 * Firestorm's floaters are not built by llui. Their classes are ported as models (port/cf_profile_model.cpp: the
 * profile's floater, tabs, picks, classifieds and permissions dialog; port/llfloaterpay.cpp: the pay floater): every
 * piece of Firestorm logic that is not drawing - what is requested from the server and when, what each widget
 * shows, which buttons are visible and enabled, what is saved and how, the confirmations - is kept, and the widgets'
 * values are sent to the renderer instead of drawn. The renderer builds its own windows (Frost Glass, clean-room)
 * and sends the user's input back; it does no profile or payment logic itself.
 *
 * Everything here runs on the library's thread.
 *
 * ================================================================================================================
 * TRANSPORT (port/cf_ui_model.h)
 *   library -> renderer: CF_EVENT_UI_MODEL, text = the channel name, json = the message (always has "kind").
 *   renderer -> library: cf_ui_input {"op":"model", "channel": <name>, "action": <action>, ...fields}.
 *   Ids are UUID strings; colours "#RRGGBBAA"; [x,y,z] global positions are metres (doubles).
 *   Images (profile pictures, pick and classified snapshots) are texture asset ids; the renderer asks the library
 *   for their pixels with {"op":"ui_texture","id":<uuid>,"use":true} and releases them with "use":false
 *   (client/cf_ui_bridge.cpp); the texture arrives as CF_EVENT_TEXTURE with the id as its key, like world textures.
 *
 * ================================================================================================================
 * CHANNEL "profile", library -> renderer. One window per avatar (Firestorm keys the floater by avatar id); several
 * can be open. "id" is always the avatar the window shows.
 *
 *   "open"     {id, self, focus}  LLFloaterReg::showInstance("profile", id) (LLAvatarActions::showProfile and
 *              friends): create the window if needed, show it in front. A "state" follows in the same frame.
 *   "close"    {id}               the floater closed (the close button after any unsaved-changes question,
 *              LLAvatarActions::hideProfile, ToggleAgentProfile); destroy the window.
 *   "event"    {id, event, ...}   something Firestorm would answer by switching tabs happened (sent after the
 *              frame's "state"); the renderer owns which tab and which pick / classified it shows and decides:
 *              "pick_shown" {pick_id}  LLAvatarActions::showPick / showPicks (pick_id null: the list)
 *              "pick_created" {}       LLAvatarActions::createPick (a new pick is in the list, now or once loaded)
 *              "classified_shown" {classified_id}  showClassified / showClassifieds (null: the list)
 *              "classified_created" {} LLAvatarActions::createClassified
 *   "publish_classified" {id, key, price, min_price}  LLPublishClassifiedFloater: ask the listing price for a new
 *              classified; answer {"action":"classified","what":"publish","key","price"} or nothing (cancel).
 *   "menu_state" {id, request, items:{<item>:{enabled, checked}}}  reply to "menu_query".
 *   "reset"    {}                 logout: close every profile window.
 *   "state"    {id, ...}          the whole window (sent after "open" and whenever anything changed, at most once
 *              per frame). Fields:
 *     self            bool    the agent's own profile (editable)
 *     title           string  the floater title: the complete name (LLFloaterProfile::onAvatarNameCache), "" until
 *                             the name is known
 *     secondlife      {       LLPanelProfileSecondLife
 *        loaded, progress     bool  data arrived / the loading indicator shows
 *        complete_name        string  "complete_name" (display name + username per the name settings)
 *        user_key             string  the avatar id ("user_key")
 *        image_id             uuid    the profile picture (null: Firestorm's "Generic_Person_Large" placeholder).
 *                                     Firestorm shows it square when the image is square, else 4:3 (onImageLoaded)
 *        image_menu           bool    the picture's action menu shows (own profile): items "upload_photo",
 *                                     "change_photo", "remove_photo" via "command" (enabled per "menu_query")
 *        image_uploading      bool    an upload is running ("image_upload_indicator")
 *        about                {text, rev, enabled, dirty, preview, preview_visible}  the description editor:
 *                             the renderer replaces its text with "text" only when "rev" changed (the library
 *                             set the editor's value); "dirty" = unsaved (Save / Discard enabled); "enabled" =
 *                             editable; "preview" = Firestorm's preview mode (read-only, links parsed)
 *        show_in_search       {value, visible, enabled}  own profile: "show_in_search" check box
 *        hide_age             {value, visible, enabled}  own profile: "hide_sl_age" check box (value: the box is
 *                             ticked = the age SHOWS, as Firestorm's box; Firestorm saves !value as hide_age)
 *        user_age             string  "user_age": birth date and age as Firestorm formats them
 *        account_info         string  "account_info": account type, payment info, Firestorm team flags
 *        partner_id           uuid    null: no partner
 *        partner_text         string  "None" (no_partner_text) when there is no partner, else the partner SLURL
 *        badges               [{icon, tooltip, location: "top"|"bottom"}]  Firestorm's badge icons (skin image
 *                             names: Profile_Badge_Linden, _Beta, _Beta_Lifetime, _Lifetime, _Premium_Lifetime,
 *                             _Pplus_Lifetime, _Team)
 *        status               {text, color}  "Online" / "Offline" / "Unknown" ("" before known), colour
 *                             StatusUserOnline / StatusUserOffline / StatusUserUnknown
 *        rights               {visible, see_online, see_on_map, edit_objects}  the friend rights icons (rights I
 *                             granted); a click opens the permissions dialog ({"action":"permissions","what":"open"})
 *        groups               [{id, name, bold, favorite, visible_in_profile}]  the group list in LLGroupList's
 *                             order. Own profile (enableForAgent): ALL the agent's groups, favorites first then by
 *                             name, bold = the active group. Others: their listed groups, the ones shared with the
 *                             agent first (bold) then by name
 *        contact_sets         [{name, color}]  FIRE-32401: the contact sets the avatar is in (colour "" unless
 *                             FSContactSetsColorizeFriends); a double click opens the contacts' sets tab
 *        buttons              {<name>: {visible, enabled}}  names: "im", "offer_teleport", "show_on_map", "pay",
 *                             "add_friend", "remove_friend", "block", "unblock", "group_invite", "set_name",
 *                             "overflow" (the "..." menu: menu_fs_profile_overflow items via "command"),
 *                             "copy" (the name's copy menu: "copy_display_name", "copy_username", "copy_user_id",
 *                             "copy_uri")
 *     }
 *     web             {url, loaded}   LLPanelProfileWeb: the profile feed page (getProfileURL(username, true)). The
 *                             embedded browser is CF-PORT-NEXT(MEDIA); the renderer offers "open" (external browser)
 *     picks           {       LLPanelProfilePicks
 *        loaded, self, no_items {text, visible},
 *        new {visible, enabled}, delete {visible, enabled},
 *        list [pick]     each LLPanelProfilePick (a tab):
 *          key           int     stable local key (actions name picks by it; new picks have no id yet)
 *          pick_id       uuid
 *          label         string  the tab label (the pick name as typed)
 *          name          {text, rev, enabled}   "pick_name" (rev: as "about")
 *          desc          {text, rev, enabled}   "pick_desc"
 *          snapshot_id   uuid    "pick_snapshot" (editable own profile: CF-PORT-NEXT texture picker)
 *          location      string  "pick_location": parcel, region and position text
 *          pos           [x,y,z] the pick's global position (teleport / map)
 *          loaded, new, dirty, preview, preview_visible
 *          save {visible}, create {visible}, cancel {visible}  the "save_btn_lp" / "create_btn_lp" / "cancel_btn_lp"
 *          set_location {visible, enabled}
 *     }
 *     classifieds     {       LLPanelProfileClassifieds
 *        loaded, self, no_items {text, visible}, new {visible, enabled},
 *        delete {visible, enabled}, categories [names]  (LLClassifiedInfo::sCategories in id order; combo index =
 *        position),
 *        list [classified]  each LLPanelProfileClassified:
 *          key, classified_id, label, loaded, is_new, edit_mode
 *          name {text, rev}, desc {text, rev}, location, pos [x,y,z], snapshot_id
 *          category {index, name}, content_type {index (0 moderate, 1 general), name ("type_mature"/"type_pg")},
 *          mature, auto_renew, auto_renew_text, price ("L$[PRICE]"), creation_date, click_through,
 *          save {visible, enabled, label}, cancel {visible}, edit {visible, enabled}, utility {visible} (map /
 *          teleport), auto_renew_visible, click_through_visible, editing_enabled, dirty
 *     }
 *     firstlife       {loaded, image_id, about {text, rev, enabled, dirty, preview, preview_visible},
 *                      upload {visible, enabled}, change {visible, enabled}, remove {visible, enabled},
 *                      image_uploading}   LLPanelProfileFirstLife
 *     notes           {loaded, text, rev, enabled, dirty}   LLPanelProfileNotes
 *     permissions     {open, description, online, map, map_enabled, objects}   LLFloaterProfilePermissions
 *
 * CHANNEL "profile", renderer -> library ({"op":"model","channel":"profile","action":...}, all with "id")
 *   "close"        {}            the window's close button: LLFloaterProfile::onClickCloseBtn (ProfileUnsavedChanges
 *                                / ProfileUnpublishedClassified questions in a notification window; Save commits).
 *                                The renderer hides the window; the library answers "close" (destroy) or "open"
 *                                (Cancel: show it again).
 *   "load_tab_data" {tab}        the window needs a tab's data (LLPanelProfile::onTabChange: that tab's
 *                                updateData; each requests once). tab: "secondlife" | "web" | "picks" |
 *                                "classifieds" | "firstlife" | "notes". A plain tab switch is otherwise not sent.
 *   "edit"         {field, text, key?}  an editor changed (the keystroke callbacks): field "sl_about",
 *                                "fl_about", "notes", "pick_name", "pick_desc" (key = the pick), "classified_name",
 *                                "classified_desc" (key = the classified)
 *   "save"         {field}       "sl_about" | "fl_about" | "notes": the Save button
 *   "discard"      {field}       the Discard button
 *   "show_in_search" {value}     "hide_age" {value}   the own-profile check boxes
 *   "command"      {item}        LLPanelProfileSecondLife::onCommitMenu: the buttons and menus ("im",
 *                                "offer_teleport", "request_teleport", "voice_call", "chat_history", "add_friend",
 *                                "remove_friend", "invite_to_group", "can_show_on_map", "share", "pay",
 *                                "toggle_block_agent", "copy_user_id", "agent_permissions", "copy_display_name",
 *                                "copy_username", "edit_display_name", "edit_partner", "upload_photo", "change_photo",
 *                                "remove_photo", "add_to_contact_set", "copy_uri", "kick", "freeze", "unfreeze",
 *                                "csr", "report", "ban_from_all_groups", "unban_from_all_groups", "preview")
 *   "menu_query"   {request, items:[names]}  onEnableMenu / onCheckMenu -> "menu_state"
 *   "group"        {group_id?, name}  a double click in the group list (openGroupProfile: a group's profile, or
 *                                the contacts window's sets tab for a contact set)
 *   "firstlife"    {what}        "upload_photo" | "change_photo" | "remove_photo" | "preview"
 *   "permissions"  {what, value?}  "open" | "online" | "map" | "objects" (value: the box) | "apply" | "cancel"
 *   "pick"         {what, key?}  "new" | "delete" (key: the pick shown; asks ProfileDeletePick) | "save" (create / save) |
 *                                "cancel" | "set_location" | "teleport" | "map" | "preview"
 *   "classified"   {what, key?, value?}  "new" | "delete" (key: the one shown; asks ProfileDeleteClassified) | "edit" (the
 *                                edit button) | "save" (publish asks the price: "publish_classified") | "publish"
 *                                {price} | "cancel" | "set_location" | "teleport" | "map" | "category" {value: index}
 *                                | "content_type" {value: 0 moderate / 1 general} | "auto_renew" {value: bool}
 *   "web"          {what}        "open": the feed page in the system browser (LLWeb::loadURLExternal)
 *   "refresh"      {}            republish every window
 *
 * ================================================================================================================
 * CHANNEL "pay", library -> renderer. LLFloaterPay: "pay_resident" (an avatar or group) and "pay_object" (an object's
 * pay prices, llSetPayPrice). One window per floater key; "key" names it ("pay_resident|<id>").
 *   "open"   {key, ...state}   LLFloaterReg::showTypedInstance: show the window in front (also for one already
 *            open). Compatible with the earlier request: has "id" (the target: the avatar / group / object),
 *            "name" (the payee's resolved name), "object" (bool) and "group".
 *   "state"  {key, ...}        the window changed (the PayPriceReply arrived, a name resolved, the Pay button's
 *            state). Fields:
 *     floater            "pay_resident" | "pay_object"
 *     id                 the target (avatar, group or object; LLFloaterPay::mTargetUUID)
 *     object, group      bool
 *     title              "Pay Resident" / "Pay Group" (payee_resident / payee_group)
 *     payee_slurl        "payee_name": the payee's SLURL (agent/group ".../inspect")
 *     payee_id           the payee (for objects: the owner)
 *     payee_name, name   the payee's resolved name ("" until known)
 *     object_name        "object_name_text" (pay_object)
 *     buttons            [{label, amount, visible}] x4  the quick pay buttons ("L$1" ... or the object's prices)
 *     amount             the amount field's text; amount_visible, amount_text_visible
 *     pay_visible, pay_enabled   the Pay button
 *     message_visible, message_enabled, message, message_max_bytes   the payment message (pay_resident only;
 *                        disabled when RLVa forbids IMs to the payee: FIRE-21803)
 *     waiting            the object's prices are not in yet (RequestPayPrice sent)
 *     focus_amount       give the amount field the keyboard and select it (once, on open)
 *   "close"  {key}         the floater closed (paid, cancelled, the object went away); destroy the window
 *   "reset"  {}            logout
 * CHANNEL "pay", renderer -> library ({"op":"model","channel":"pay","action":...,"key"})
 *   "amount"   {amount}             the amount field changed (onKeystroke: Pay button enabled for a positive amount)
 *   "message"  {message}            the payment message changed
 *   "give"     {button, amount?, message?}  button 0..3 (a quick pay button) or "pay" (the Pay button / Enter):
 *                                   LLFloaterPay::onGive (FSConfirmPayments + FSPaymentConfirmationThreshold ask
 *                                   PayConfirmation in a notification window; give_money sends
 *                                   MoneyTransferRequest; the window closes)
 *   "cancel"   {}                   the Cancel or close button
 *   "refresh"  {}                   republish
 *
 * ================================================================================================================
 * SETTINGS: the library reads Firestorm's own (FSConfirmPayments, FSPaymentConfirmationThreshold,
 * FSContactSetsColorizeFriends, NotifyMoneyChange, NotifyMoneySpend, NotifyMoneyReceived, FSPaymentInfoInChat);
 * the renderer claims none.
 *
 * This library is derived from the Firestorm viewer and is licensed under
 * the GNU Lesser General Public License, version 2.1.
 */
#ifndef CF_PROFILE_MODEL_H
#define CF_PROFILE_MODEL_H

#include <string>

#include "llsd.h"
#include "lluuid.h"

struct LLPickData;

namespace cf
{
    namespace profile
    {
        extern const std::string CHANNEL;   // "profile"

        // ---- LLFloaterReg::showInstance("profile", id) and the LLFloaterProfile calls of LLAvatarActions ----
        void show(const LLUUID& avatar_id);                     // showProfile
        void showPicks(const LLUUID& avatar_id);                // showPicks: LLFloaterProfile::showPick()
        void showPick(const LLUUID& avatar_id, const LLUUID& pick_id);
        void createPick(const LLPickData& data);                // the agent's own profile
        bool isPickTabSelected(const LLUUID& avatar_id);
        void showClassifieds(const LLUUID& avatar_id);
        void showClassified(const LLUUID& avatar_id, const LLUUID& classified_id, bool edit);
        void createClassified();
        bool profileVisible(const LLUUID& avatar_id);           // the floater exists and is shown
        void hide(const LLUUID& avatar_id);                     // hideProfile: closeFloater()
        void refreshName(const LLUUID& avatar_id);              // LLFloaterProfile::refreshName

        // ---- routing of the floater name "profile" to the renderer ----
        bool isRendererWindow(const std::string& floater_name);
        void showWindow(const std::string& floater_name, const LLSD& key);
        void hideWindow(const std::string& floater_name, const LLSD& key);
        bool windowVisible(const std::string& floater_name, const LLSD& key);

        // ---- life cycle ----
        void init();        // registers the channel handler (once)
        void logout();      // every profile closes; "reset" to the renderer

        // LLPanelProfileClassified::setClickThrough / handleSearchStatResponse, for the search window's classifieds
        // (port/fsfloatersearch.cpp: FSDispatchClassifiedClickThrough, the SearchStatRequest reply)
        void classifiedSetClickThrough(const LLUUID& classified_id, S32 teleport, S32 map, S32 profile, bool from_new_table);
        void classifiedSearchStatResponse(const LLUUID& classified_id, const LLSD& result);

        // test harnesses: {"op":"profile_test", ...} (client/cf_ui_bridge.cpp)
        void test(const LLSD& in);
    }
}

#endif // CF_PROFILE_MODEL_H
