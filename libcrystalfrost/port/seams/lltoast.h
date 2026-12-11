/*
 * libcrystalfrost - seam for Firestorm's lltoast.h.
 *
 * CF-CUT(UI): a toast is a floater (LLModalDialog) that fades out after its lifetime, stops fading while hovered and
 * can be closed. The renderer draws and times it (NotificationToastLifeTime, ToastFadingTime, the hover pause); the
 * library keeps what the handlers and the channel read: its notification, its panel, whether it can be stored, and
 * its delete callback (fired when the renderer reports the toast closed or faded).
 *
 * This library is derived from the Firestorm viewer and is licensed under
 * the GNU Lesser General Public License, version 2.1.
 */
#ifndef LL_LLTOAST_H
#define LL_LLTOAST_H

#include <boost/function.hpp>
#include "llnotificationptr.h"
#include "lltoastpanel.h"
#include "lluuid.h"

namespace LLNotificationsUI
{

class LLToast
{
public:
    typedef boost::function<void (LLToast* toast)> toast_callback_t;

    // lltoast.h's LLToast::Params, as plain fields (the handlers assign and read them the same way)
    struct Params
    {
        LLToastPanel*       panel = nullptr;
        LLUUID              notif_id;
        LLUUID              session_id;
        LLNotificationPtr   notification;
        F32                 lifetime_secs = 0.f;
        F32                 fading_time_secs = 0.f;
        toast_callback_t    on_delete_toast;
        bool                can_fade = true;
        bool                can_be_stored = true;
        bool                enable_hide_btn = true;
        bool                is_modal = false;
        bool                is_tip = false;
        bool                force_show = false;
        bool                force_store = false;
    };

    LLToast(const Params& p);
    ~LLToast();

    const LLUUID getNotificationID() const { return mNotificationID;}
    const LLUUID getSessionID() const { return mSessionID;}     // lltoast.h, verbatim
    LLNotificationPtr getNotification() const { return mNotification; }
    LLToastPanel* getPanel() const { return mPanel; }
    bool getCanBeStored() { return mCanBeStored; }
    bool getCanFade() const { return mCanFade; }
    bool getForceShow() const { return mForceShow; }
    bool isModal() const { return mIsModal; }
    void replacePanel(LLToastPanel* panel);

    // the renderer closed the toast or it faded: Firestorm's ~LLToast fires mOnDeleteToastSignal
    void fireDeleted();

private:
    LLUUID              mNotificationID;
    LLUUID              mSessionID;
    LLNotificationPtr   mNotification;
    LLToastPanel*       mPanel;
    toast_callback_t    mOnDeleteToast;
    bool                mCanBeStored;
    bool                mCanFade;
    bool                mForceShow;
    bool                mIsModal;
};

}

#endif // LL_LLTOAST_H
