/*
 * libcrystalfrost - seam for Firestorm's llfloaternotificationstabbed.h (the tabbed notification well).
 *
 * The notification well isn't ported (FSLegacyNotificationWell is off by default, so this is Firestorm's
 * well): it holds no notifications, so the notification chiclet counts none.
 * CF-PORT-NEXT(NOTIFICATIONS): port llfloaternotificationstabbed.cpp and its list items.
 *
 * This library is derived from the Firestorm viewer and is licensed under
 * the GNU Lesser General Public License, version 2.1.
 */
#ifndef LL_FLOATERNOTIFICATIONSTABBED_H
#define LL_FLOATERNOTIFICATIONSTABBED_H

#include <string>
#include "lluuid.h"

class LLPanel;
class LLSysWellChiclet;

class LLFloaterNotificationsTabbed
{
public:
    static LLFloaterNotificationsTabbed* getInstance() { static LLFloaterNotificationsTabbed sInstance; return &sInstance; }

    bool isWindowEmpty() { return true; }
    LLPanel * findItemByID(const LLUUID& id, std::string type) { return nullptr; }
    void setSysWellChiclet(LLSysWellChiclet* chiclet) {}
    void closeAll() {}
};

#endif // LL_FLOATERNOTIFICATIONSTABBED_H
