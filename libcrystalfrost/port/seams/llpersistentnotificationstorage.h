/*
 * libcrystalfrost - seam for Firestorm's llpersistentnotificationstorage.h (notifications saved across sessions).
 *
 * Persistent notifications (open_notifications.xml) aren't ported: nothing is saved or restored.
 * CF-PORT-NEXT(NOTIFICATIONS): port llpersistentnotificationstorage.cpp with the notification well.
 *
 * This library is derived from the Firestorm viewer and is licensed under
 * the GNU Lesser General Public License, version 2.1.
 */
#ifndef LL_LLPERSISTENTNOTIFICATIONSTORAGE_H
#define LL_LLPERSISTENTNOTIFICATIONSTORAGE_H

#include "llsingleton.h"

class LLPersistentNotificationStorage : public LLSingleton<LLPersistentNotificationStorage>
{
    LLSINGLETON_EMPTY_CTOR(LLPersistentNotificationStorage);
public:
    void saveNotifications() {}
    void loadNotifications() {}
    void startBulkUpdate() {}
    void endBulkUpdate() {}
};

#endif // LL_LLPERSISTENTNOTIFICATIONSTORAGE_H
