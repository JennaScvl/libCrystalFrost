/*
 * libcrystalfrost - seam for Firestorm's lltoastalertpanel.h (an alert's dialog panel).
 *
 * CF-CUT(UI): the alert dialog (its text, buttons, line editor and check box) is built by the renderer from the
 * notification (port/cf_notify_bridge.cpp describes it, and answers its buttons as onButtonPressed() does).
 *
 * This library is derived from the Firestorm viewer and is licensed under
 * the GNU Lesser General Public License, version 2.1.
 */
#ifndef LL_TOASTALERTPANEL_H
#define LL_TOASTALERTPANEL_H

#include "lltoastpanel.h"

class LLToastAlertPanel : public LLToastPanel
{
public:
    LLToastAlertPanel(LLNotificationPtr notep, bool is_modal) : LLToastPanel(notep) {}
};

#endif // LL_TOASTALERTPANEL_H
