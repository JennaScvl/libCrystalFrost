/*
 * libcrystalfrost - seam for Firestorm's lltoastgroupnotifypanel.h (a group notice toast's panel).
 *
 * The renderer draws the group notice toast from its notification (port/cf_notify_bridge.cpp), like the other
 * toast panels (lltoastpanel.h).
 *
 * This library is derived from the Firestorm viewer and is licensed under
 * the GNU Lesser General Public License, version 2.1.
 */
#ifndef LL_LLGROUPNOTIFY_H
#define LL_LLGROUPNOTIFY_H

#include "lltoastpanel.h"

class LLToastGroupNotifyPanel : public LLToastPanel
{
public:
    LLToastGroupNotifyPanel(const LLNotificationPtr& notification) : LLToastPanel(notification) {}
    virtual ~LLToastGroupNotifyPanel() {}
};

#endif // LL_LLGROUPNOTIFY_H
