/*
 * libcrystalfrost - seam for Firestorm's lltoastimpanel.h (the IM toast's panel).
 *
 * The renderer draws IM toasts (port/cf_notify_bridge.cpp describes the "IMToast" notification: its sender is the
 * title, as LLToastIMPanel's header). The panel keeps the params LLIMHandler gives it, verbatim; its click (the
 * toast's Respond) answers the notification, whose functor opens the IM window.
 *
 * This library is derived from the Firestorm viewer and is licensed under
 * the GNU Lesser General Public License, version 2.1.
 */
#ifndef LLTOASTIMPANEL_H_
#define LLTOASTIMPANEL_H_

#include <string>
#include "lltoastpanel.h"
#include "lluuid.h"

class LLToastIMPanel : public LLToastPanel
{
public:
    // lltoastimpanel.h, verbatim
    struct Params
    {
        LLNotificationPtr   notification;
        LLUUID              avatar_id,
                            session_id;
        std::string         from,
                            time,
                            message;

        Params() {}
    };

    LLToastIMPanel(LLToastIMPanel::Params &p) : LLToastPanel(p.notification), mParams(p) {}
    virtual ~LLToastIMPanel() {}

private:
    Params mParams;
};

#endif // LLTOASTIMPANEL_H_
