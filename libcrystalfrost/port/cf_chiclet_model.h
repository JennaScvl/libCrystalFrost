/*
 * libcrystalfrost - the chiclet bar as a renderer-built Frost Glass UI.
 *
 * Firestorm's own LLChicletBar (port/llchicletbar.cpp) and its chiclets (port/llchiclet.cpp) stay the logic: the
 * IM / group / ad-hoc chiclets follow the IM sessions, the script and inventory offer chiclets follow
 * LLScriptFloaterManager, the IM and notification wells count and flash, the chiclets' and wells' handlers run what a
 * click or a menu item does. They keep running inside the library's toolbar view (chiclet_container, or
 * chiclet_container_bottom when ShowGroupNoticesTopRight is off). Once the renderer owns the chiclets (the toolbar
 * model's {"action":"own","chiclets":true}, port/cf_toolbar_model.h), the llui bar draws nothing and takes no mouse
 * input; the renderer lays the bar out from the generated XUI (panel_chiclet_bar.xml and the chiclet templates, with
 * the C# port of LLChicletBar / LLChicletPanel / the chiclets' layout in libcrystalfrost/unity) and draws it.
 *
 * The renderer's port of LLChicletPanel replays the panel's operations from the state: a chiclet that appears is
 * added at its index (LLChicletPanel::addChiclet, then scrollToChiclet when "scrolled_on_add"), one that goes is
 * removed, a moved one is re-indexed (setChicletIndex), a size change re-arranges; its scroll buttons and wheel scroll
 * it locally and send "scroll" so llui's panel stays the same.
 *
 * CHANNEL "chiclets", library -> renderer:
 *   "state"  (whenever anything below changes; the whole state each time)
 *     container     string  the LLView the bar is in: "chiclet_container" | "chiclet_container_bottom" (both are in
 *                           panel_toolbar_view.xml; LLViewerWindow::initWorldUI hides the other), "" before the bar is
 *                           placed (initWorldUI)
 *     bar_visible   bool    the bar and its container are shown (in the toolbar view)
 *     list_visible  bool    the chiclet list (chiclet_list): FSDisableIMChiclets hides it (LLChicletBar::updateVisibility)
 *     chiclets      [chiclet]  LLChicletPanel's chiclets, in its order:
 *       type          "fs_chiclet_im_p2p" | "fs_chiclet_im_group" | "fs_chiclet_im_adhoc" | "chiclet_script" |
 *                     "chiclet_offer"  (the widget template the chiclet is built from)
 *       session_id    the IM session (group chat: the group id; script / offer: the notification id)
 *       other_id      the other participant (avatar or group; IM chiclets)
 *       icon_id       the texture the chiclet's icon shows (an avatar's profile picture, a group's insignia), or ""
 *       icon_image    the skin image the icon shows instead (its default: Generic_Person, Generic_Group, ...), or ""
 *       icon_color    [r, g, b, a]  the icon's tint (LLAdHocChiclet's avatar_icon_color; white otherwise)
 *       tooltip       the chiclet's tool tip (the session / object name)
 *       counter       unread count (LLIMChiclet::getCounter; 0 for script / offer chiclets)
 *       counter_text  the counter control's text ("", "3", "99+")
 *       show_counter  the counter control shows (enable_counter; Firestorm's templates leave it off)
 *       new_messages  the new message overlay (new_message_icon) shows
 *       toggled       the chiclet button's toggle state (its IM window shows: LLChicletPanel::setChicletToggleState)
 *       show_speaker  the voice indicator shows (the session's voice channel is the current one)
 *       scrolled_on_add  LLChicletPanel::createChiclet scrolled to the chiclet when it added it (no IM floater docked)
 *       menu          the chiclet's context menu file (createPopupMenu), "" when it has none (no session id)
 *       items         {item name: enabled}  the items the chiclet's updateMenuItems enables / disables
 *                     (P2P: "Send IM", "Add Friend"; group: "Chat")
 *     wells         {"im_well" | "notification_well": well}  LLIMWellChiclet / LLNotificationChiclet:
 *       visible       the well's layout panel shows (LLChicletBar::showWellButton: its window is not empty)
 *       enabled       the well's button is enabled (LLSysWellChiclet::updateWidget)
 *       toggled       the button's toggle state (its window shows: Button.SetDockableFloaterToggle's control)
 *       lit           "Lit": new messages (LLSysWellChiclet::setNewMessagesState: the button is drawn pressed); the
 *                     well's flash timer turns it on and off, each change is a new state
 *       flashing      the flash timer runs
 *       counter       the count (LLSysWellChiclet::getCounter)
 *       label         the button's label (the count as the well shows it: "", "5", "99+")
 *       tooltip       the button's tool tip
 *       menu          the well's context menu file (createMenu)
 *       enable        {on_enable parameter: enabled}  the menu's EnableItem callbacks ("can close all")
 *
 * Renderer -> library ({"op":"model","channel":"chiclets","action":...}):
 *   "click"   {session_id | well, double: bool}  a left click on a chiclet / well: llui's mouse down (or, for the
 *             second click of a double click, its double click) on the chiclet at its button's centre and the release
 *             on the button (LLChiclet::handleMouseDown's commit, the button's commit / click callbacks:
 *             LLIMChiclet::onMouseDown, LLScriptChiclet::onMouseDown, the well's floater toggle). Ignored unless the
 *             chiclet is in the visible chain.
 *   "menu"    {session_id | well, item, function, parameter}  an item of the chiclet's / well's context menu: the
 *             chiclet's onMenuItemClicked (IMChicletMenu.Action, ScriptChiclet.Action, InvOfferChiclet.Action,
 *             IMWellChicletMenu.Action, NotificationWellChicletMenu.Action), if the function is the one the chiclet's
 *             menu registrar binds and the item is enabled
 *   "scroll"  {what: "left" | "right" | "left_held" | "right_held" | "wheel", clicks}  the chiclet panel's scroll
 *             buttons (mouse down, held-down repeat) and mouse wheel (LLChicletPanel::onLeftScrollClick ...,
 *             handleScrollWheel)
 *
 * Logout (reset()): the state is published again with the next frame.
 *
 * This library is derived from the Firestorm viewer and is licensed under
 * the GNU Lesser General Public License, version 2.1.
 */
#ifndef CF_CHICLET_MODEL_H
#define CF_CHICLET_MODEL_H

namespace cf
{
    namespace chiclets
    {
        // LLAppViewer::init (client/cf_ui.cpp): registers the channel.
        void init();

        // Logout / session end.
        void reset();
    }
}

#endif // CF_CHICLET_MODEL_H
