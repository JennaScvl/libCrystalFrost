/**
 * libcrystalfrost seam standing in for newview/lldonotdisturbnotificationstorage.h.
 *
 * CF-PORT-NEXT(NOTIFICATIONS): the do-not-disturb notification storage is not ported. Nothing is
 * stored.
 *
 * This library is derived from the Firestorm viewer and is licensed under
 * the GNU Lesser General Public License, version 2.1.
 */
#ifndef LL_LLDONOTDISTURBNOTIFICATIONSTORAGE_H
#define LL_LLDONOTDISTURBNOTIFICATIONSTORAGE_H

#include "llsingleton.h"
#include "lluuid.h"

#include <string>

class LLDoNotDisturbNotificationStorage : public LLSingleton<LLDoNotDisturbNotificationStorage>
{
    LLSINGLETON_EMPTY_CTOR(LLDoNotDisturbNotificationStorage);
public:
    static inline const char* offerName = "UserGiveItem";   // lldonotdisturbnotificationstorage.cpp
    // CF-PORT-NEXT(NOTIFICATIONS): nothing is stored, so there is nothing to remove
    void removeNotification(const char * name, const LLUUID& id) { }
};


#endif // LL_LLDONOTDISTURBNOTIFICATIONSTORAGE_H
