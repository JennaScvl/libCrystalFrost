/**
 * libcrystalfrost seam standing in for newview/fsfloaterpartialinventory.h.
 *
 * CF-PORT-NEXT(UI): Firestorm's partial inventory floater (a folder shown
 * on its own, "fs_partial_inventory") is not registered here, so no instance
 * exists. Its inventory panel accessor is what LLInventoryPanel reads; the
 * class is only a declaration of that.
 *
 * This library is derived from the Firestorm viewer and is licensed under
 * the GNU Lesser General Public License, version 2.1.
 */
#ifndef FS_FLOATERPARTIALINVENTORY_H
#define FS_FLOATERPARTIALINVENTORY_H

#include "llfloater.h"

class LLInventoryPanel;

class FSFloaterPartialInventory : public LLFloater
{
public:
    LLInventoryPanel* getInventoryPanel() { return nullptr; }
};

#endif // FS_FLOATERPARTIALINVENTORY_H
