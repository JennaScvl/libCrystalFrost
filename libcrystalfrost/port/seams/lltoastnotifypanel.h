/*
 * libcrystalfrost - seam for Firestorm's lltoastnotifypanel.h.
 *
 * CF-CUT(UI): LLToastNotifyPanel builds the notification's text, buttons and check box. The renderer builds them
 * (port/cf_notify_bridge.cpp describes the form to it, and answers its clicks as onClickButton() does). The stand-in
 * keeps the instance tracking by notification id that the handlers use.
 *
 * This library is derived from the Firestorm viewer and is licensed under
 * the GNU Lesser General Public License, version 2.1.
 */
#ifndef LL_LLTOASTNOTIFYPANEL_H
#define LL_LLTOASTNOTIFYPANEL_H

#include "llinstancetracker.h"
#include "llrect.h"
#include "lltoastpanel.h"

class LLToastNotifyPanel : public LLToastPanel, public LLInstanceTracker<LLToastNotifyPanel, LLUUID, LLInstanceTrackerReplaceOnCollision>
{
public:
    LLToastNotifyPanel(const LLNotificationPtr& notification, const LLRect& rect = LLRect::null, bool show_images = true);
    virtual ~LLToastNotifyPanel() {}

    virtual void updateNotification() {}

    bool isControlPanelEnabled() const { return mNotification && !mNotification->isRespondedTo(); }
};

class LLIMToastNotifyPanel : public LLToastNotifyPanel
{
public:
    LLIMToastNotifyPanel(const LLNotificationPtr& notification, const LLUUID& session_id, const LLRect& rect = LLRect::null, bool show_images = true)
        : LLToastNotifyPanel(notification, rect, show_images) {}
};

#endif
