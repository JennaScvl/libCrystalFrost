/*
 * libcrystalfrost - llui's popup menus (LLMenuGL, LLContextMenu) that a renderer-drawn floater opens, drawn by the
 * renderer: the right-click menus of the inventory's folder views and of an object's contents.
 *
 * llui keeps the menu: Firestorm builds and shows it as always (LLFolderView::handleRightMouseDown, the bridges'
 * buildContextMenu hide and disable its items), runs its items and closes it. The menu is left out of llui's draw
 * while the renderer draws it; the renderer shows the items, submenus included, and sends the choice back.
 *
 * Library -> renderer, on the owner's channel:
 *   "popup"       {id, items, left, top}  a menu opened; left / top: llui's placement of its top left corner in
 *                 the window (UI pixels, origin bottom left)
 *     items       [{index, name, kind: "call"|"check"|"separator"|"branch", label, enabled, visible, checked,
 *                   shortcut, items (a branch's submenu)}]
 *   "popup_items" {id, items}  the open menu's items changed (llui's buildDrawLabels; checked every frame)
 *   "popup_close" {id}  llui closed it (an item ran, a click elsewhere, Escape...)
 *
 * Renderer -> library:
 *   "popup_click" {id, path: [index, ...]}  an item was chosen: the indices down the submenus to it
 *                 (LLMenuItemGL::onCommit: the menus close, it runs)
 *   "popup_close" {id}  the renderer closed it: LLMenuGL::setVisible(false)
 *
 * Everything here runs on the library's thread.
 *
 * This library is derived from the Firestorm viewer and is licensed under
 * the GNU Lesser General Public License, version 2.1.
 */
#ifndef CF_POPUP_MIRROR_H
#define CF_POPUP_MIRROR_H

#include "llhandle.h"
#include "llsd.h"

#include <set>
#include <string>
#include <vector>

class LLView;

namespace cf
{
    namespace popups
    {
        class Mirror
        {
        public:
            explicit Mirror(const std::string& channel);
            ~Mirror();

            // Around an action that may open a menu: capture() before, adopt() after (publishes the new menus).
            void capture();
            void adopt();

            // Every frame (the owner's flush): items that changed, menus llui closed.
            void flush();

            // "popup_click" / "popup_close"; false for other actions.
            bool handleAction(const LLSD& in);

            void reset();

            // client/cf_ui.cpp, around llui's draw: the menus the renderer draws are left out.
            static void beforeDrawAll();
            static void afterDrawAll();

        private:
            struct Popup
            {
                int              id = 0;
                LLHandle<LLView> menu;
                std::string      published;
                bool             hidden = false;
            };
            std::string         mChannel;
            std::vector<Popup>  mPopups;
            std::set<LLView*>   mBefore;
            int                 mNext = 1;
        };
    }
}

#endif // CF_POPUP_MIRROR_H
