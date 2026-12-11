/*
 * libcrystalfrost - the right-click menus (context menus and pie menus) as renderer-built Frost Glass UI, opened by the
 * renderer the moment the mouse button goes down, without waiting for the library.
 *
 * Firestorm's own menus stay the logic: gMenuObject, gPieMenuObject and the rest (init_menus, port/llviewermenu.cpp)
 * keep their callbacks, and LLToolPie::handleRightClickPick still decides which menu a pick opens and selects what was
 * clicked (LLSelectMgr), verbatim. Once the renderer owns them ({"action":"own"}) they draw muted and take no mouse
 * (LLViewerMenuHolderGL); the renderer picks what is under the mouse itself, opens its own menu at once with the
 * structure published here, and tells the library ("open"), which runs the pick through handleRightClickPick. The
 * library then publishes the items' states as Firestorm evaluates them, and the renderer's menu takes them as they come.
 *
 * MENUS (by XUI file name): menu_land, menu_avatar_self, menu_avatar_other, menu_attachment_self,
 * menu_attachment_other, menu_object, menu_mute_particle (LLContextMenu), and menu_pie_* of each (PieMenu).
 *
 * PATHS: XUI names from the menu down ("#<index>" for an unnamed or repeated name), as port/cf_menubar_model.h.
 *
 * CHANNEL "contextmenu", library -> renderer:
 *   "menus"  {use_pie (UsePieMenu), menus: {<menu>: {pie: bool, items: [item]}}}  every right-click menu's structure,
 *            sent when the renderer takes them and again when a menu's items were added or removed (attach points).
 *            List menus' items as cf_menubar_model.h's "tree" items. Pie items: {name, kind: "slice" | "pie" |
 *            "separator", label, items (kind "pie")}
 *   "use_pie" {on}  UsePieMenu changed
 *   "opened" {menu, pie, x, y}  a right-click menu became visible (the renderer's "open" ran LLToolPie's
 *            handleRightClickPick, or the library opened one itself: a HUD attachment's). x, y: where llui put it,
 *            scaled UI units, GL (a list menu's top left, a pie's centre). A "state" follows in the same frame
 *   "state"  {menu, items | levels}  the open menu's items as Firestorm evaluated them, whole, when anything changed:
 *            list menus: items [{path, label, accel, visible, enabled, checked?, unported}] for every item, submenus
 *            included; pie menus: levels [{path (the sub-pie's, [] the root), slots: [8 x slot]}], slot = null (empty)
 *            or {path, kind: "slice" | "pie" | "separator", label, enabled, unported}: PieMenu::draw's own choice of
 *            what each of the eight slots shows (visibility, autohide chains such as Sit / Stand)
 *   "closed" {}  no right-click menu is visible any more (an item ran, LLMenuHolderGL::hideMenus, logout)
 *
 * Renderer -> library ({"op":"model","channel":"contextmenu","action":...}):
 *   "own"    {owns: bool}  the renderer draws the right-click menus from now on
 *   "open"   {object_key (decimal string), face, pos: [x, y, z] global, land: bool, x, y (scaled UI units, GL), mask}
 *            the renderer's
 *            own pick of a right click: LLToolPie's mPick is set from it (the object found by its key, PICK_OBJECT, or
 *            PICK_LAND) and handleRightClickPick runs, as LLToolPie::handleRightMouseDown would
 *   "click"  {menu, path}  an item or slice was chosen: its onCommit, as llui commits it (enabled and visible only)
 *   "close"  {}  the renderer closed its menu: LLMenuHolderGL::hideMenus
 *
 * This library is derived from the Firestorm viewer and is licensed under
 * the GNU Lesser General Public License, version 2.1.
 */
#ifndef CF_CONTEXT_MENU_MODEL_H
#define CF_CONTEXT_MENU_MODEL_H

class LLView;

namespace cf
{
    namespace contextmenu
    {
        // LLAppViewer::init (client/cf_ui.cpp): registers the channel.
        void init();

        // Whether the renderer draws the right-click menus.
        bool rendererOwns();

        // Whether this view is one of the right-click menus (or a submenu of one) the renderer draws now: drawn muted,
        // no mouse (LLViewerMenuHolderGL), left out of the published mouse rectangles.
        bool rendererDraws(const LLView* view);

        // Logout / session end.
        void reset();
    }
}

#endif // CF_CONTEXT_MENU_MODEL_H
