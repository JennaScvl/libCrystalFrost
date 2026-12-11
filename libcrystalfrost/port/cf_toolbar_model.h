/*
 * libcrystalfrost - the toolbars, the bottom tray and the toybox as renderer-built Frost Glass UI.
 *
 * Firestorm's own LLToolBarView (port/lltoolbarview.cpp) stays the toolbars' logic: its LLToolBars hold the
 * commands, poll their enabled / running state, execute them, load and save toolbars.xml; the rest of the viewer
 * keeps talking to gToolBarView. Once the renderer says it owns the toolbars ({"action":"own"}), the toolbar view is
 * drawn silently (it still runs its draw-time logic, records nothing into the UI draw list: cf::ui::drawlist::Mute)
 * and takes no mouse input; the renderer lays the tray out from the generated XUI (panel_toolbar_view.xml, the C#
 * port of LLToolBar / LLLayoutStack in libcrystalfrost/unity) and draws it.
 *
 * The chiclet bar lives inside the toolbar view; it stays drawn by llui (and takes its mouse input) until the
 * renderer also owns "chiclets".
 *
 * CHANNEL "toolbars", library -> renderer:
 *   "state"  (whenever anything below changes; the whole state each time)
 *     holder               [l, b, w, h]  the toolbar view's rectangle in the window, UI pixels, origin bottom-left
 *                                        (toolbar_view_holder's screen rect)
 *     show_toolbars        bool   LLToolBarView::mShowToolbars (setToolBarsVisible: mouselook hides them)
 *     hide_bottom_on_empty bool   LLToolBarView::mHideBottomOnEmpty (FIRE-5141)
 *     locked               bool   LockToolbars (no drag and drop, no "Remove this button")
 *     toolbars             {"left"|"right"|"bottom": {commands: [name], button_type: "icons_with_text"|"icons_only"|
 *                          "text_only", alignment: "left"|"center"|"right", layout_style: "none"|"equalize"|"fill",
 *                          read_only: bool}}
 *     commands             {name: {label, tooltip, icon (skin image name), toybox (availableInToybox), location:
 *                          "left"|"right"|"bottom"|"" (LLToolBarView::hasCommand)}}  every command in a toolbar or
 *                          in the toybox
 *     buttons              {name: {enabled, running (the toggle state), flashing (a flash in progress),
 *                          flash (LLButton::getFlashing(): the button shows its flash colour; it stays on, solid,
 *                          after the flash ends, until the button is toggled on or pressed), flash_rate (seconds per
 *                          highlight toggle, the flash timer's period), flash_count (flashes: the timer toggles the
 *                          highlight 2 * flash_count times; the toolbar's button params' button_flash_count, else
 *                          FlashCount), checkbox: {setting, value}
 *                          (FS checkbox_control; only on buttons that have one), held (the command has a stop
 *                          function: "down" executes, "up" stops)}}  the commands in toolbars, as their
 *                          LLToolBarButtons are after LLToolBar::draw's polling ("enabled" is the button's look:
 *                          LLToolBarButton::setEnabled only swaps images, FIRE-5552)
 *     toybox               {commands: [name] (LLFloaterToybox::postBuild's order: by localized label),
 *                          suffix: {bottom, left, right} (Toolbar_*_Tooltip, added to a toybox button's tooltip when
 *                          the command is in that toolbar)}
 *     stand_fly            {visible: bool (LLPanelStandStopFlying shown), attached: bool (in
 *                          state_management_buttons_container, the tray's; false while LLPanelStandStopFlying::reparent
 *                          has it in the movement controls floater, which llui draws: its mAttached is the opposite),
 *                          buttons: {"stand_btn"|"stop_fly_btn"|"flycam_btn": {visible, enabled, label, tooltip}}}
 *     saved_sizes          {"layout_size_chat_bar_stack": [dim, ...]}  LLLayoutStack <FS:Zi> save_sizes (account
 *                          settings)
 *     ui_resize_bar_height int  UIResizeBarHeight
 *   "open_toybox"           the toybox should open (LLFloaterReg::showInstance("toybox"), the "Toolbar buttons..."
 *                          menu items; also for a toggle: the library does not track the renderer's toybox window)
 *
 * Renderer -> library ({"op":"model","channel":"toolbars","action":...}):
 *   "own"           {toolbars: bool, chiclets: bool}  the renderer draws these from now on (false: llui again)
 *   "button"        {location, command, what: "down"|"up"|"cancel"}  a press on a toolbar button, as llui's mouse
 *                   down / up on the LLToolBarButton (its click sound, toggle, commit, the stop function of held
 *                   commands); "cancel" releases outside the button (no commit)
 *   "checkbox"      {command, value}  the button's FS checkbox (sets its checkbox_control setting: a click on the
 *                   checkbox when its value differs)
 *   "menu"          {location, command ("" when the right click was not on a button), function, parameter}  an item
 *                   of menu_toolbars_horizontal.xml / _vertical.xml: Toolbars.RemoveSelectedCommand,
 *                   Toolbars.EnableSetting, Toolbars.SetAlignment, Toolbars.SetLayoutStyle (LLToolBar's handlers;
 *                   none on a read-only toolbar), and the menu's other items: Floater.Show "toybox" (publishes
 *                   "open_toybox"), ToggleControl "LockToolbars"
 *   "drag_start"    {command, location ("left"|"right"|"bottom"|"toybox", optional: the toolbar the dragged
 *                   button is in; default: the toolbar holding the command)}  a toolbar / toybox button started
 *                   dragging, past the drag threshold (LLToolBarView::handleDragTool: stopCommandInProgress). Ignored
 *                   while LockToolbars.
 *   "drop"          {command, location ("left"|"right"|"bottom"|"toybox"), rank}  dropped on a toolbar at rank
 *                   (LLToolBar::getRankFromPosition, computed by the renderer) or on the toybox
 *                   (LLToolBarView::handleDropTool, then saveToolbars). As in Firestorm, the command is removed from
 *                   its toolbar before the rank is taken: rank counts the target toolbar's buttons without the dragged
 *                   one (-1 or >= count: at the end). A drag from the toybox (drag_start location "toybox") dropped on
 *                   the toybox changes nothing; a toolbar button dropped on the toybox is removed.
 *   "drag_end"      {}  the drag ended without a drop
 *   "toybox"        {what: "restore_defaults"|"clear_all"}  LLFloaterToybox's buttons (their confirmations)
 *   "stand_fly"     {button: "stand_btn"|"stop_fly_btn"|"flycam_btn"}  LLPanelStandStopFlying's buttons (a click:
 *                   llui's mouse down / up on the button; ignored unless the panel and the button are visible)
 *   "saved_sizes"   {name, sizes: [dim, ...]}  a save_sizes stack's panel sizes changed (account setting; name is
 *                   the setting, "layout_size_chat_bar_stack"); llui's stack takes them too
 *                   (LLLayoutStack::refreshFromSettings), so its layout and its save at shutdown agree
 *
 * Between a "button" "down" and its "up", llui's button does not hold the mouse capture (the raw mouse moves the
 * renderer still sends would otherwise start llui's own toolbar drag); "up" / "cancel" give it back for the release.
 *
 * Logout (reset()): the toolbars are saved (Firestorm saves them at quit, ~LLToolBarView), a drag or press in
 * progress ends, and the state is published again with the next frame. "own" stays as the renderer set it.
 *
 * This library is derived from the Firestorm viewer and is licensed under
 * the GNU Lesser General Public License, version 2.1.
 */
#ifndef CF_TOOLBAR_MODEL_H
#define CF_TOOLBAR_MODEL_H

#include <string>

namespace cf
{
    namespace toolbars
    {
        // LLAppViewer::init (client/cf_ui.cpp): registers the channel.
        void init();

        // Whether the renderer draws the toolbars / the chiclet bar (LLToolBarView mutes its draw, blocks its mouse).
        bool rendererOwnsToolbars();
        bool rendererOwnsChiclets();

        // LLFloaterReg routing (port/cf_chat_model.cpp showWindow): "toybox" is the renderer's ("open_toybox").
        bool isRendererWindow(const std::string& floater_name);
        void showWindow(const std::string& floater_name);

        // Logout / session end.
        void reset();
    }
}

#endif // CF_TOOLBAR_MODEL_H
