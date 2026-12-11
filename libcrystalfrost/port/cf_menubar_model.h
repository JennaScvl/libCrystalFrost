/*
 * libcrystalfrost - the top menu bar (menu_viewer.xml) as renderer-built Frost Glass UI.
 *
 * Firestorm's own LLMenuBarGL (gMenuBarView, built by init_menus in port/llviewermenu.cpp) stays the menus' logic:
 * its items keep their on_click / on_check / on_enable / on_visible callbacks, their labels and label args, their
 * accelerators (gMenuBarView->handleAcceleratorKey in the llviewerwindow seam: Ctrl+I etc. work with or without the
 * renderer), and the rest of the viewer keeps changing them (RLVa, LLVOAvatarSelf::buildMenus' attach / detach
 * submenus, the Advanced / Develop menus' visibility...). Once the renderer says it owns the menu bar
 * ({"action":"own"}), the bar and every menu opened from it are drawn silently (cf::ui::drawlist::Mute; they still
 * run their draw-time logic) and take no mouse input; the renderer lays the bar and its drop-downs out with the C#
 * port of LLMenuBarGL / LLMenuGL::arrange (libcrystalfrost/unity Runtime/UI/Layout/LLMenuGL.cs) from the published
 * items, draws them on its top layer, and handles the mouse and the keyboard while a menu is open (LLMenuGL's key
 * handling, ported in the same file).
 *
 * PATHS: an item is named by the XUI names from the bar down: ["Avatar", "Take Off >", "Clothes", "Shirt"]. llui's
 * names are unique among a menu's children in menu_viewer.xml; where code appends items without names (attach
 * points), the model names them "#<index>" (index among the menu's children).
 *
 * CHANNEL "menubar", library -> renderer:
 *   "tree"   (once the bar is built, and again whenever items are added or removed: LLVOAvatarSelf::buildMenus,
 *            LLMenuGL::empty...)
 *     items         [item]  the bar's menus, in order
 *     item          {name, kind: "branch"|"call"|"check"|"separator"|"tearoff", label (with its args), accel
 *                   (mDrawAccelLabel: LLKeyboard::stringFromAccelerator, "" for none), jump (the jump key, "" none),
 *                   font ("SansSerifSmall"...), brief (isBriefItem), visible, enabled, checked (check items),
 *                   unported (the item's callback is not ported: drawn red), found (the status bar's menu search
 *                   matched it: llui draws it in the search highlight colours), items: [item] (branches only),
 *                   menu: {scrollable, max_scrollable_items, preferred_width (-1: none), shortcut_pad,
 *                   keep_fixed_size, can_tear_off} (branches only: their LLMenuGL)}
 *            jump is the item's key after the menu's createJumpKeys (init_menus calls it on the bar; each menu with
 *            create_jump_keys runs it before it is published). A menu that can tear off has its tear-off item
 *            (LLMenuItemTearOffGL, kind "tearoff", name "tearoff") first, as in llui's mItems.
 *   "items"  (whenever a published item's state changes; only the changed items)
 *     changes       [{path: [name], label?, accel?, visible?, enabled?, checked?, unported?, found?}]
 *            The bar's own items are evaluated every frame (LLMenuBarGL::draw arranges the bar). An open menu's items
 *            are evaluated as llui evaluates them: LLMenuGL::arrange's buildDrawLabels when the renderer opens it,
 *            then every frame while it stays open (LLMenuItemCallGL / CheckGL::buildDrawLabel in draw).
 *   "keyboard_mode" {on: bool}  LLMenuGL::setKeyboardMode changed by the library (LLMenuBarGL::checkMenuTrigger:
 *            a quick Alt press and release highlights the first menu and turns keyboard mode on; the renderer then
 *            takes the keys, see "highlight")
 *   "highlight" {path}  the library highlighted a bar menu: the Alt trigger above (llui gets the raw Alt key
 *            while the renderer has no keyboard focus, and LLMenuBarGL::draw runs checkMenuTrigger, muted); [] clears it
 *   "menu"   {path, menu, items}  a menu's items were added or removed since it was published
 *            (LLVOAvatarSelf::buildMenus' attach / detach submenus, LLMenuGL::empty...): the renderer replaces the
 *            branch's menu (menu and items as in "tree"); found when the menu opens or while it is open
 *   "close_all"  llui hid every menu (LLMenuHolderGL::hideMenus: an accelerator ran, the viewer lost focus, logout)
 *
 * Renderer -> library ({"op":"model","channel":"menubar","action":...}):
 *   "own"     {menubar: bool}  the renderer draws the bar from now on (false: llui again); sent once the session is
 *             connected, and the library answers with "tree"
 *   "open"    {path}  a menu opened (its branch item's openMenu: arrange, so its items are evaluated and published,
 *             then evaluated every frame while open); the bar's menus and submenus alike
 *   "close"   {path}  that menu closed (and with it its open submenus)
 *   "click"   {path}  an item was chosen, by mouse up or Enter: the item's onCommit (LLMenuItemCallGL /
 *             LLMenuItemCheckGL), as llui does it, including LLMenuHolderGL::setActivatedItem and hideMenus.
 *             Ignored when the item is disabled or invisible (llui would not commit it); unported items commit their
 *             stub, which logs and does nothing, as in the right-click menus
 *   "torn_off" {path, open: bool}  the renderer tore that menu off into a Frost Glass window (a click on its
 *             tear-off item: LLMenuItemTearOffGL::onCommit) or closed that window. While torn off, the menu's
 *             items are evaluated every frame as an open menu's are (LLTearOffMenu draws its menu)
 *   "copy"    {path}  <FS:ND> Ctrl+C over an item: its label and accelerator to the clipboard (LLMenuItemGL::handleKey)
 *   "keyboard_mode" {on: bool}  the renderer's LLMenuGL::setKeyboardMode (arrow keys used, or the mouse moved)
 *
 * Logout (reset()): menus close ("close_all"); the tree is published again when the bar is rebuilt.
 *
 * This library is derived from the Firestorm viewer and is licensed under
 * the GNU Lesser General Public License, version 2.1.
 */
#ifndef CF_MENUBAR_MODEL_H
#define CF_MENUBAR_MODEL_H

class LLView;

namespace cf
{
    namespace menubar
    {
        // LLAppViewer::init (client/cf_ui.cpp): registers the channel.
        void init();

        // Whether the renderer draws the menu bar (gMenuBarView and its menus mute their draw, block the mouse).
        bool rendererOwnsMenuBar();

        // init_menus (port/llviewermenu.cpp): the view gMenuBarView goes into instead of the menu bar holder. It is
        // the holder's size and draws its children muted (cf::ui::drawlist::Mute: they still run their draw-time
        // logic, LLMenuBarGL::checkMenuTrigger among it) and gives them no mouse while the renderer owns the bar.
        ::LLView* makeBarParent(::LLView* menu_bar_holder);

        // LLViewerMenuHolderGL::hideMenus (port/llviewermenu.cpp): llui hid its menus, the renderer closes its own
        // ("close_all").
        void hideMenus();

        // Logout / session end.
        void reset();
    }
}

#endif // CF_MENUBAR_MODEL_H
