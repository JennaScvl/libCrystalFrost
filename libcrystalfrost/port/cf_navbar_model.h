/*
 * libcrystalfrost - the navigation bar (LLNavigationBar, panel_navigation_bar.xml) as renderer-built Frost Glass UI.
 *
 * Firestorm's navigation bar stays the logic: main_view.xml's "navigation_bar" panel is built by llui with Firestorm's
 * own widget classes (port/llnavigationbar.cpp: LLPullButton; port/lllocationinputctrl.cpp; port/llsearchcombobox.cpp;
 * port/llfavoritesbar.cpp), LLNavigationBar (the singleton made in initWorldUI) runs it, and the teleport history
 * (port/llteleporthistory.cpp, llteleporthistorystorage.cpp), the typed location history (port/lllocationhistory.cpp)
 * and the landmark lookups (port/lllandmarkactions.cpp) are Firestorm's. Once the renderer owns the bar, the panel
 * draws muted and takes no mouse (cf::mirror::makeMutedParent), its combo boxes' drop-down lists (llui popups) draw
 * muted too, and the menus it opens (the back / forward buttons' teleport history, the location field's and the
 * favorites' context menus, the favorites overflow menu, the bar's own context menu) stay llui menus that the
 * renderer draws in their place: llui keeps them open and closes them (a click elsewhere, an accelerator) as it
 * would; they are only left out of llui's draw.
 *
 * The renderer builds panel_navigation_bar.xml with the compartment's llui layout (including the widgets' code-made
 * children and LLNavigationBar's / LLLocationInputCtrl's / LLFavoritesBarCtrl's run-time placement, ported in
 * Runtime/UI/Layout/LLNavigationBar.cs) with its own text widths.
 *
 * CHANNEL "navbar", library -> renderer:
 *   "state"  (only what changed since the last one)
 *     widgets   {<xui name>: {...}}  port/cf_view_mirror.h: the bar's widgets by their panel_navigation_bar.xml names,
 *               plus the parts the location field and the search field make in code, by their names
 *               (widgets/location_input.xml and search_combo_box.xml): "Combo Text Entry" (the location's editor),
 *               "Location History" (its drop-down button), "Place Information", "Add Landmark", "maturity_icon",
 *               "for_sale_btn", "voice_icon", "fly_icon", "push_icon", "build_icon", "scripts_icon", "damage_icon",
 *               "pathfinding_dirty_icon", "pathfinding_disabled_icon", "see_avatars_icon", "damage_text";
 *               "search_combo_editor", "search_btn". The combo boxes ("location_combo", "search_combo_box") carry
 *               their drop-down rows as "items" [{label, value}] and "index". The favorites bar's own children
 *               (its landmark buttons, "more_btn", "favorites_bar_label") are not published: the renderer lays them
 *               out (LLFavoritesBarCtrl::updateButtons) from "favorites".
 *     favorites          [{id, name}]  the favorites bar's landmarks in Firestorm's order (LLFavoritesBarCtrl mItems)
 *     location_tooltips  [string]  the location drop-down rows' tooltips (their SLURLs; "" for none), row by row
 *     lists              {location_combo: bool, search_combo_box: bool}  whether llui shows the combo box's list
 *                        (the renderer shows its own then, with the combo's "items")
 *     selection          {<editor name>: [start, end]}  an editor's selection (the combo boxes' auto-completion
 *                        selects the completed part; start == end: just the cursor)
 *     show_parcel_properties  NavBarShowParcelProperties (LLLocationInputCtrl::refreshParcelIcons lays the icons out
 *                        only then)
 *     visible            the bar itself (shown by initWorldUI, hidden in mouselook)
 *   "popup"  {id, items: [{index, name, kind: "call"|"check"|"separator", label, font, enabled, visible, checked,
 *            unported ("" or what is not ported: drawn red)}], left, top, scrollable, max_scrollable_items,
 *            preferred_width (-1: none)}
 *            a menu the bar opened (LLMenuGL::showPopup); left / top: llui's placement of its top left corner in
 *            the window (UI pixels, origin bottom left); the renderer arranges it with its own text widths
 *            (LLMenuGL::arrange) at that corner, kept in the window
 *   "popup_items" {id, items}  an open popup's items changed (llui's buildDrawLabels; every frame while open)
 *   "popup_close" {id}  llui closed it (an item ran, a click elsewhere, an accelerator, Escape...)
 *
 * Renderer -> library ({"op":"model","channel":"navbar","action":...}):
 *   "own"     {navbar: bool}  the renderer draws the bar from now on; the library answers with the full state
 *   "button" / "mouse" / "commit" / "edit"  port/cf_view_mirror.h, by any published name ("back_btn", "home_btn",
 *             "Place Information", "Location History", "voice_icon"...). Right clicks: "mouse" with "right_down"
 *             and the point (below)
 *   "mouse"   {name, event, x?, y?}  as cf_view_mirror's, at the point (x, y) in the view when given (the location
 *             field's editor: where the user clicked; the context panel and the bar: the context menu's point)
 *   "pull"    {name: "back_btn"|"forward_btn"}  the button was held down or pulled down (LLPullButton's held-down /
 *             click-dragging callbacks: LLNavigationBar::showTeleportHistoryMenu)
 *   "combo_edit"  {name: "location_combo"|"search_combo_box", text, cursor, key}  the user typed in the combo box's
 *             editor: the text as typed (the editor stays dirty, as typing leaves it), the cursor, and the key
 *             ("char", "backspace", "delete", "left", "right", "home", "end", "paste"): LLLineEditor's keystroke
 *             callback (LLLocationInputCtrl / LLSearchComboBox::onTextEntry, LLComboBox's auto-completion)
 *   "combo_enter" {name, text, cursor}  Enter in the editor: the text as typed, then the editor's commit
 *             (LLComboBox::onTextCommit -> LLNavigationBar::onLocationSelection / onSearchCommit)
 *   "combo_open" {name}  a click on the combo box's drop-down button (LLComboBox::onButtonMouseDown: the list
 *             shows, or hides when it shows)
 *   "combo_select" {name, index}  a row of the combo box's list was chosen (LLComboBox::onItemSelected)
 *   "combo_hide" {name}  the renderer closed the combo box's list (Escape, a click elsewhere): LLComboBox::hideList
 *   "combo_blur" {name}  the editor lost the keyboard (LLLocationInputCtrl::onFocusLost shows the location again)
 *   "favorite" {id}           a landmark button was clicked (LLFavoritesBarCtrl::onButtonClick)
 *   "favorite_menu" {id, x, y}  a landmark button was right-clicked; x, y in the favorites bar
 *                             (LLFavoritesBarCtrl::onButtonRightClick)
 *   "favorites_more" {first}  the chevron was clicked; first: the first landmark the renderer's layout left out
 *             (LLFavoritesBarCtrl::onMoreTextBoxClicked)
 *   "popup_click"  {id, index}      a popup's item was chosen (LLMenuItemGL::onCommit: the menus close, it runs)
 *   "popup_mouse"  {id, index, event, x, y}  "right_down" on a popup's item, x, y in the item (the favorites
 *             overflow menu's landmarks have their context menu)
 *   "popup_close"  {id}             the renderer closed it (Escape, a click elsewhere): LLMenuGL::setVisible(false)
 *
 * Everything here runs on the library's thread.
 *
 * This library is derived from the Firestorm viewer and is licensed under
 * the GNU Lesser General Public License, version 2.1.
 */
#ifndef CF_NAVBAR_MODEL_H
#define CF_NAVBAR_MODEL_H

class LLView;

namespace cf
{
    namespace navbar
    {
        // client/cf_ui.cpp: registers the channel.
        void init();

        // Whether the renderer draws the navigation bar.
        bool rendererOwnsNavBar();

        // client/cf_ui.cpp (LLAppViewer::init, after main_view.xml is built): main_view's "navigation_bar" panel
        // moves into a parent that mutes it while the renderer owns it.
        void adoptPanel(::LLView* navigation_bar);

        // client/cf_ui.cpp draw(): the menus the renderer draws are left out of llui's draw (and back after it).
        void beforeDraw();
        void afterDraw();

        // Logout / session end.
        void reset();
    }
}

#endif // CF_NAVBAR_MODEL_H
