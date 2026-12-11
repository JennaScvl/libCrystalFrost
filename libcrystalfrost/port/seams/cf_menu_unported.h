/**
 * libcrystalfrost: right-click menu items whose Firestorm handler is not ported.
 *
 * The user's choice (2026-11-20): such items are shown in red, not grey (grey is a real Firestorm state with
 * its own meaning). They stay clickable; the click closes the menu as in Firestorm and logs a "not ported" line.
 * The handlers that are stubs call notPorted(); markMenus() colours the items after init_menus() builds them.
 *
 * This library is derived from the Firestorm viewer and is licensed under
 * the GNU Lesser General Public License, version 2.1.
 */
#ifndef CF_MENU_UNPORTED_H
#define CF_MENU_UNPORTED_H

class LLView;
class LLColor4;

namespace cf { namespace menu {

// Logs that a menu handler's target is not ported (once per click).
void notPorted(const char* what);

// After init_menus(): colours every right-click menu item that is not ported. Context menu items are drawn red by
// llui; pie slices are drawn red by PieMenu::draw(), which asks isRed().
void markMenus();
bool isRed(const LLView* view);
const LLColor4& redColor();

}} // namespace cf::menu

#endif // CF_MENU_UNPORTED_H
