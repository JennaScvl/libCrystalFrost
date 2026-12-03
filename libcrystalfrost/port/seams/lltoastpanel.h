/*
 * libcrystalfrost - seam for Firestorm's lltoastpanel.h (the panel inside a toast).
 *
 * CF-CUT(UI): a toast's panel (LLToastPanel, LLCheckBoxToastPanel and the panels buidPanelFromNotification()
 * picks) is the renderer's: the library tells the renderer's main thread which notification a toast shows
 * (port/cf_notify_bridge.h) and the renderer builds the window. These stand-ins only carry the notification, so the
 * handlers can create, find and delete them as Firestorm does.
 *
 * This library is derived from the Firestorm viewer and is licensed under
 * the GNU Lesser General Public License, version 2.1.
 */
#ifndef LL_LLTOASTPANEL_H
#define LL_LLTOASTPANEL_H

#include "llnotificationptr.h"
#include "lluuid.h"
#include "llnotifications.h"

class LLToastPanel
{
public:
    LLToastPanel(const LLNotificationPtr& notification) : mNotification(notification) {}
    virtual ~LLToastPanel() {}

    void die() { delete this; }

    virtual const LLUUID& getID();
    virtual const std::string& getNotificationName() { return mNotification->getName(); }

    static LLToastPanel* buidPanelFromNotification(const LLNotificationPtr& notification);

protected:
    LLNotificationPtr mNotification;
};

#endif
