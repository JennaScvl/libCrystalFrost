/**
 * libcrystalfrost seam standing in for newview/llviewerattachmenu.h.
 *
 * The attach-to menus (llviewerattachmenu.cpp): the sort functor is
 * verbatim. CF-PORT-NEXT(MENUS): populateMenus() and attachObjects() (the
 * inventory's "Attach To" submenu) do nothing until the menus are ported.
 *
 * This library is derived from the Firestorm viewer and is licensed under
 * the GNU Lesser General Public License, version 2.1.
 */
#ifndef LL_LLVIEWERATTACHMENU_H
#define LL_LLVIEWERATTACHMENU_H

#include "llmenugl.h"
#include "lluuid.h"

#include <string>

class LLViewerAttachMenu
{
public:
    static void populateMenus(const std::string& attach_to_menu_name, const std::string& attach_to_hud_menu_name) { }
    static void attachObjects(const uuid_vec_t& items, const std::string& joint_name) { }

    // <FS:Ansariel> FIRE-21200: Attachment Points List in Alphabetical Order
    struct sort
    {
        bool operator()(const LLMenuItemGL* i1, const LLMenuItemGL* i2)
        {
            return i1->getName().compare(i2->getName()) <= 0;
        }
    };
    // </FS:Ansariel>
};

#endif // LL_LLVIEWERATTACHMENU_H
