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
        // ---- from Firestorm's code (the seams) ----

        // LLScriptFloater::show(): the notification's script floater (llDialog, llTextBox, llLoadURL, an object's
        // inventory offer)
        void showScriptFloater(const LLUUID& notification_id);
        // its closeFloater()
        void closeScriptFloater(const LLUUID& notification_id);
        // LLScreenChannel::addToast() decided to show the toast
        void showToast(const LLHandle<LLNotificationsUI::LLScreenChannelBase>& channel,
                       const LLNotificationsUI::LLToast& toast);
        // the toast was deleted (removeToastByNotificationID and friends)
        void removeToast(const LLUUID& notification_id);
        // LLWeb::loadURL(): the renderer opens the page in the system browser (spawnWebBrowser, after
        // WebLaunchExternalTarget), or with internal (LLWeb::loadURLInternal) in its built-in web window
        void openUrl(const std::string& url, bool internal = false);
        // LLWindow::flashIcon() (FSFlashOnScriptDialog): flash the renderer's window
        void flashWindow(F32 seconds);

        // ---- from the renderer ----

        // cf_ui_input {"op":"notification", "id": notification id, "action": ...}:
        //   "button", "name": a form button's name ("" = the default OK button the renderer was told to add);
        //             alerts with a line editor also send "text" (its contents)
        //   "text", "text": the llTextBox text (submit)
        //   "ignore": the llTextBox's Ignore
        //   "check", "value": bool  the form's check box ("don't show again" etc.)
        //   "link", "url": a link in the message was clicked
        //   "close": the user closed the window (a script floater: LLScriptFloater::onClose; a toast: closed)
        //   "faded": a toast faded out (its lifetime ran out)
        void respond(const LLSD& op);

        // ---- to the client ----

        enum class Kind { Show, Close, OpenUrl, Flash };
        struct Outgoing
        {
            Kind        kind = Kind::Show;
            std::string id;     // notification id, or the url (OpenUrl)
            LLSD        desc;   // Show: the description (the client serializes it)
            S32         code = 0;   // Flash: milliseconds; OpenUrl: 1 = the built-in web window
        };

        // Republishes windows whose text changed (names resolved since), then hands over what was queued. Library
        // thread, once per frame.
        void takeOutgoing(std::vector<Outgoing>& out);

        // Logout: every window goes away (the notifications are cleared with the session).
        void reset();
    }
}

#endif // CF_NOTIFY_BRIDGE_H
