/**
 * libcrystalfrost seam standing in for newview/fsfloaterwearablefavorites.h.
 *
 * CF-PORT-NEXT(UI): Firestorm's wearable favorites floater is not ported.
 * It owns the favorites folder (getFavoritesFolder(), set when the floater
 * finds or creates the folder); with no floater it is the null UUID, as in
 * Firestorm before the floater initialized.
 *
 * This library is derived from the Firestorm viewer and is licensed under
 * the GNU Lesser General Public License, version 2.1.
 */
#ifndef FS_FLOATERWEARABLEFAVORITES_H
#define FS_FLOATERWEARABLEFAVORITES_H

#include "lluuid.h"

class FSFloaterWearableFavorites
{
public:
    static LLUUID getFavoritesFolder() { return LLUUID::null; }
};

#endif // FS_FLOATERWEARABLEFAVORITES_H
