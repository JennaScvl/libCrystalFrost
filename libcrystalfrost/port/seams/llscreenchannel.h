/*
 * libcrystalfrost - seam for Firestorm's llscreenchannel.h (the screen channels that stack toasts).
 *
 * CF-CUT(UI): a channel is a view that positions its toasts on screen, redraws them as they come and go, and pauses
 * their fading while one is hovered. The renderer places and times the toasts. The library keeps the channel's
 * decisions: addToast()'s show/store/cancel choice (verbatim), the toast list the handlers search and kill from, and
 * the handles the handlers hold. Showing and removing a toast informs the renderer (port/cf_notify_bridge.h).
 *
 * CF-PORT-NEXT(WELL): storing a toast puts it in the notification well (LLFloaterNotificationsTabbed / the legacy
 * well); there is no well yet, so storeToast() keeps nothing. CF-DEVIATION: the start-up toast ("you have N
 * notifications") is not ported, so sWasStartUpToastShown starts true and toasts show from the start.
 *
 * This library is derived from the Firestorm viewer and is licensed under
 * the GNU Lesser General Public License, version 2.1.
 */
#ifndef LL_LLSCREENCHANNEL_H
#define LL_LLSCREENCHANNEL_H

#include <list>
#include <map>
#include <set>
#include <memory>
#include <boost/signals2.hpp>
#include "llhandle.h"
#include "llrect.h"
#include "llnotificationptr.h"
#include "lltoast.h"
#include "lluuid.h"

class LLPanel;

namespace LLNotificationsUI
{

// llscreenchannel.h, verbatim
    const LLUUID NOTIFICATION_CHANNEL_UUID("AEED3193-8709-4693-8558-7452CCA97AE5");
    const LLUUID NEARBY_CHAT_CHANNEL_UUID("E1158BD6-661C-4981-9DAD-4DCBFF062502");
    const LLUUID STARTUP_CHANNEL_UUID("B56AF90D-6684-48E4-B1E4-722D3DEB2CB6");
    const LLUUID ALERT_CHANNEL_UUID("F3E07BC8-A973-476D-8C7F-F3B7293975D1");
    const S32 NOTIFY_BOX_WIDTH = 305;

// llscreenchannel.h, verbatim
typedef enum e_notification_toast_alignment
{
    NA_TOP,
    NA_CENTRE,
    NA_BOTTOM,
} EToastAlignment;

typedef enum e_channel_alignment
{
    CA_LEFT,
    CA_CENTRE,
    CA_RIGHT,
} EChannelAlignment;

class LLScreenChannelBase : public LLHandleProvider<LLScreenChannelBase>
{
public:
    // llscreenchannel.h's Params, as plain fields (CF-CUT(UI): the alignments are the renderer's)
    struct Params
    {
        LLUUID              id;
        bool                display_toasts_always = false;
        EToastAlignment     toast_align = NA_BOTTOM;
        EChannelAlignment   channel_align = CA_LEFT;
    };

    LLScreenChannelBase(const LLUUID& id) : mID(id) {}
    LLScreenChannelBase(const Params& p) : mID(p.id), mDisplayToastsAlways(p.display_toasts_always) {}
    virtual ~LLScreenChannelBase() {}

    // llscreenchannel.cpp: init() sets the channel's rect from the world view and makes it visible
    virtual void init(S32 channel_left, S32 channel_right) { mVisible = true; }

    virtual void removeToastByNotificationID(LLUUID id) {}
    virtual void killToastByNotificationID(LLUUID id) {}
    virtual void removeToastsFromChannel() {}

    void setControlHovering(bool control) { mControlHovering = control; }
    bool getShowToasts() { return mShowToasts; }
    void setShowToasts(bool show) { mShowToasts = show; }
    void setCanStoreToasts(bool store) { mCanStoreToasts = store; }
    void setDisplayToastsAlways(bool display_toasts) { mDisplayToastsAlways = display_toasts; }
    bool getVisible() const { return mVisible; }
    void setVisible(bool visible) { mVisible = visible; }
    // CF-CUT(UI): the renderer places the channel's toasts
    void updatePositionAndSize(LLRect rect) {}

    LLUUID getChannelID() { return mID; }
    LLHandle<LLScreenChannelBase> getHandle() { return getDerivedHandle<LLScreenChannelBase>(); }

protected:
    bool    mControlHovering = false;
    bool    mShowToasts = true;
    bool    mCanStoreToasts = true;
    bool    mDisplayToastsAlways = false;
    bool    mVisible = false;
    LLUUID  mID;
};

class LLScreenChannel : public LLScreenChannelBase
{
public:
    LLScreenChannel(const LLUUID& id) : LLScreenChannelBase(id) {}
    LLScreenChannel(const Params& p) : LLScreenChannelBase(p) {}
    virtual ~LLScreenChannel();

    // llscreenchannel.h, verbatim
    class Matcher
    {
    public:
        Matcher(){}
        virtual ~Matcher() {}
        virtual bool matches(const LLNotificationPtr) const = 0;
    };

    void addToast(const LLToast::Params& p);
    void removeToastByNotificationID(LLUUID id) override;
    void killToastByNotificationID(LLUUID id) override;
    void killMatchedToasts(const Matcher& matcher);
    void removeToastsFromChannel() override;
    LLToast* getToastByNotificationID(LLUUID id);
    // the notification changed: the toast shows the new panel (the renderer gets the changed notification)
    void modifyToastByNotificationID(LLUUID id, LLToastPanel* panel);

    // CF-CUT(UI): the renderer lays its toasts out
    void updateShowToastsState() {}
    void redrawToasts() {}

    // the renderer reports the toast closed or faded (cf_notify_bridge)
    void onToastClosed(const LLUUID& notification_id);

    // llscreenchannel.cpp hideToast(): the toast leaves the screen but stays in the channel (LLToast::hide()); the
    // renderer is told to remove it. closeHiddenToasts(): the hidden toasts that match close (verbatim but for the
    // toast list).
    void hideToast(const LLUUID& notification_id);
    void closeHiddenToasts(const Matcher& matcher);
    void removeToastsBySessionID(LLUUID id);    // llscreenchannel.h, verbatim (seams/llscreenchannel.cpp)

    // llscreenchannel.h, verbatim. CF-PORT-NEXT(WELL): toasts are never stored in the legacy well, so the signal
    // never fires and there is nothing to store.
    typedef boost::signals2::signal<void (LLPanel* info_panel, const LLUUID id)> store_toast_signal_t;
    boost::signals2::connection addOnStoreToastCallback(store_toast_signal_t::slot_type cb) { return mOnStoreToast.connect(cb); }
    void removeAndStoreAllStorableToasts() {}
    static bool getStartUpToastShown() { return mWasStartUpToastShown; }

    static void setStartUpToastShown() { mWasStartUpToastShown = true; }

private:
    void deleteToast(const LLUUID& notification_id, bool fire_deleted);

    std::map<LLUUID, std::unique_ptr<LLToast>> mToasts;
    std::set<LLUUID> mHiddenToasts;     // hidden by hideToast() (LLToast::getVisible() false)
    store_toast_signal_t mOnStoreToast;

    // CF-DEVIATION: true from the start (no start-up toast; see above)
    static bool mWasStartUpToastShown;
};

}

#endif // LL_LLSCREENCHANNEL_H
