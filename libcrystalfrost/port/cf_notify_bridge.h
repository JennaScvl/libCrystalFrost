/*
 * libcrystalfrost - the notification bridge: Firestorm's notification windows (script floaters and toasts) are built by
 * the renderer's main thread, not drawn by llui.
 *
 * Firestorm's handlers decide WHAT shows and WHEN (LLScriptHandler, LLOfferHandler, LLScriptFloaterManager with its
 * ScriptDialogLimitations, LLScreenChannel::addToast). Where the floater or the toast would be created, this bridge
 * describes the notification to the renderer instead (CF_EVENT_NOTIFICATION); the renderer builds, places, stacks,
 * animates and times the window itself, and sends the user's answer back (cf_ui_input {"op":"notification", ...}),
 * which is applied as LLToastNotifyPanel / LLToastScriptTextbox / LLScriptFloater would.
 *
 * Everything here runs on the library's thread. The client drains the outgoing records once per frame
 * (client/cf_ui_bridge.cpp) and publishes them as events.
 *
 * This library is derived from the Firestorm viewer and is licensed under
 * the GNU Lesser General Public License, version 2.1.
 */
#ifndef CF_NOTIFY_BRIDGE_H
#define CF_NOTIFY_BRIDGE_H

#include <string>
#include <vector>
#include "llhandle.h"
#include "llsd.h"
#include "lluuid.h"

namespace LLNotificationsUI
{
    class LLScreenChannelBase;
    class LLToast;
}

namespace cf
{
    namespace notify
    {

        void showScriptFloater(const LLUUID& notification_id);
        void closeScriptFloater(const LLUUID& notification_id);
        void showToast(const LLHandle<LLNotificationsUI::LLScreenChannelBase>& channel,
                       const LLNotificationsUI::LLToast& toast);
        void removeToast(const LLUUID& notification_id);
        void openUrl(const std::string& url, bool internal = false);
        void flashWindow(F32 seconds);


        void respond(const LLSD& op);


        enum class Kind { Show, Close, OpenUrl, Flash };
        struct Outgoing
        {
            Kind        kind = Kind::Show;
            std::string id;
            LLSD        desc;
            S32         code = 0;
        };

        void takeOutgoing(std::vector<Outgoing>& out);

        void reset();
    }
}

#endif
