/*
 * libcrystalfrost - the toast channels' library side (see llscreenchannel.h, llchannelmanager.h, lltoast.h,
 * lltoastpanel.h, lltoastnotifypanel.h): Firestorm's decisions about toasts, with their display handed to the
 * renderer through port/cf_notify_bridge.h.
 *
 * Function bodies marked "verbatim" are copied from Firestorm's llscreenchannel.cpp / llchannelmanager.cpp; the
 * rest stand in for the floaters.
 *
 * This library is derived from the Firestorm viewer and is licensed under
 * the GNU Lesser General Public License, version 2.1.
 */
#include "llviewerprecompiledheaders.h"

#include "llchannelmanager.h"
#include "llscreenchannel.h"
#include "lltoast.h"
#include "lltoastnotifypanel.h"
#include "lltoastpanel.h"

#include "llagent.h"
#include "llnotifications.h"

#include "cf_notify_bridge.h"

using namespace LLNotificationsUI;

// ---- LLToastPanel / LLToastNotifyPanel ----------------------------------------------------------------------------

const LLUUID& LLToastPanel::getID()
{
    return mNotification->id();
}

// static
LLToastPanel* LLToastPanel::buidPanelFromNotification(const LLNotificationPtr& notification)
{
    // CF-CUT(UI): Firestorm picks the panel class by notification name (group notices, offers, the inspect
    // notification panels); the renderer builds every toast from the notification itself.
    return new LLToastNotifyPanel(notification);
}

LLToastNotifyPanel::LLToastNotifyPanel(const LLNotificationPtr& notification, const LLRect& rect, bool show_images)
:   LLToastPanel(notification)
,   LLInstanceTracker<LLToastNotifyPanel, LLUUID, LLInstanceTrackerReplaceOnCollision>(notification->getID())
{
}

// ---- LLToast -------------------------------------------------------------------------------------------------------

LLToast::LLToast(const Params& p)
:   mNotificationID(p.notif_id)
,   mSessionID(p.session_id)
,   mNotification(p.notification)
,   mPanel(p.panel)
,   mOnDeleteToast(p.on_delete_toast)
,   mCanBeStored(p.can_be_stored)
,   mCanFade(p.can_fade)
,   mForceShow(p.force_show)
,   mIsModal(p.is_modal)
{
}

LLToast::~LLToast()
{
    if (mPanel)
    {
        mPanel->die();
        mPanel = nullptr;
    }
}

void LLToast::replacePanel(LLToastPanel* panel)
{
    if (mPanel)
    {
        mPanel->die();
    }
    mPanel = panel;
}

void LLToast::fireDeleted()
{
    if (mOnDeleteToast)
    {
        mOnDeleteToast(this);
    }
}

// ---- LLScreenChannel -----------------------------------------------------------------------------------------------

bool LLScreenChannel::mWasStartUpToastShown = true;    // CF-DEVIATION: see llscreenchannel.h

LLScreenChannel::~LLScreenChannel()
{
    // the channels go with the notification manager at shutdown; their windows were dismissed at logout
    // (cf::notify::reset()), and the bridge may already be gone, so it isn't told
}

// llscreenchannel.cpp addToast(): the show/store/cancel decision, verbatim
void LLScreenChannel::addToast(const LLToast::Params& p)
{
    LL_PROFILE_ZONE_SCOPED;
    bool store_toast = false, show_toast = false;

    // CF-CUT(UI): the alert channel's modal toasts (is_modal) are drawn modal by the renderer
    if (mDisplayToastsAlways)
    {
        show_toast = true;
    }
    else
    {
        show_toast = mWasStartUpToastShown && (mShowToasts || p.force_show);
    }
    store_toast = !show_toast && p.can_be_stored && mCanStoreToasts;

    if(!show_toast && !store_toast)
    {
        if(gAgent.isDoNotDisturb())
        {
            return;
        }
        LLNotificationPtr notification = LLNotifications::instance().find(p.notif_id);

        if (notification &&
            (!notification->canLogToIM() || !notification->hasFormElements()))
        {
            // only cancel notification if it isn't being used in IM session
            LLNotifications::instance().cancel(notification);
        }

        // It was assumed that the toast would take ownership of the panel pointer.
        // But since we have decided not to display the toast, kill the panel to
        // prevent the memory leak.
        if (p.panel != NULL)
        {
            p.panel->die();
        }
        return;
    }

    // a notification shows in one toast per channel (Firestorm's handlers remove the old toast before re-adding)
    deleteToast(p.notif_id, false);
    LLToast* toast = new LLToast(p);
    mToasts[p.notif_id].reset(toast);

    if(show_toast)
    {
        // CF-CUT(UI): mToastList, redrawToasts(): the renderer shows and stacks it. Firestorm stores a storable
        // toast in the well at once (EXT-3762); CF-PORT-NEXT(WELL).
        cf::notify::showToast(getHandle(), *toast);
    }
    else // store_toast
    {
        // CF-PORT-NEXT(WELL): mHiddenToastsNum++; storeToast(new_toast_elem);
    }
}

void LLScreenChannel::deleteToast(const LLUUID& notification_id, bool fire_deleted)
{
    auto it = mToasts.find(notification_id);
    if (it == mToasts.end())
    {
        return;
    }
    std::unique_ptr<LLToast> toast = std::move(it->second);
    mToasts.erase(it);
    mHiddenToasts.erase(notification_id);
    cf::notify::removeToast(notification_id);
    if (fire_deleted)
    {
        toast->fireDeleted();
    }
}

// llscreenchannel.cpp removeToastByNotificationID(): the toast (shown or stored) goes away
void LLScreenChannel::removeToastByNotificationID(LLUUID id)
{
    deleteToast(id, true);
}

// llscreenchannel.cpp killToastByNotificationID(), verbatim but for the toast list
void LLScreenChannel::killToastByNotificationID(LLUUID id)
{
    // searching among toasts on a screen
    auto it = mToasts.find(id);
    LLNotificationPtr notification = LLNotifications::instance().find(id);
    if (!notification) return;

    if( it != mToasts.end())
    {
        LLToast* toast = it->second.get();
        // if it is a notification toast and notification is UnResponded - then respond on it
        // else - simply destroy a toast
        //
        // NOTE:    if a notification is unresponded this function will be called twice for the same toast.
        //          At first, the notification will be discarded, at second (it will be caused by discarding),
        //          the toast will be destroyed.
        // (LLToast::isNotificationValid(): the notification is neither responded to nor cancelled)
        LLNotificationPtr toast_notification = toast->getNotification();
        if(toast_notification && !toast_notification->isCancelled() && !toast_notification->isRespondedTo())
        {
            if (!notification->canLogToIM() || !notification->hasFormElements())
            {
                // only cancel notification if it isn't being used in IM session
                LLNotifications::instance().cancel(notification);
            }
        }
        else
        {
            removeToastByNotificationID(id);
        }
    }
    // CF-PORT-NEXT(WELL): else the stored toast's notification is cancelled through the well
}

// llscreenchannel.cpp killMatchedToasts(), verbatim (findToasts over the toast list)
void LLScreenChannel::killMatchedToasts(const Matcher& matcher)
{
    std::list<LLUUID> to_delete;
    for (auto& toast : mToasts)
    {
        LLNotificationPtr notification = toast.second->getNotification();
        if (notification && matcher.matches(notification))
        {
            to_delete.push_back(toast.first);
        }
    }
    for (const LLUUID& id : to_delete)
    {
        killToastByNotificationID(id);
    }
}

void LLScreenChannel::removeToastsFromChannel()
{
    std::list<LLUUID> ids;
    for (auto& toast : mToasts)
    {
        ids.push_back(toast.first);
    }
    for (const LLUUID& id : ids)
    {
        deleteToast(id, true);
    }
}

LLToast* LLScreenChannel::getToastByNotificationID(LLUUID id)
{
    auto it = mToasts.find(id);
    return it == mToasts.end() ? nullptr : it->second.get();
}

// llscreenchannel.cpp modifyToastByNotificationID(): the toast takes the new panel and is shown again
void LLScreenChannel::modifyToastByNotificationID(LLUUID id, LLToastPanel* panel)
{
    auto it = mToasts.find(id);
    if (it == mToasts.end() || !panel)
    {
        if (panel)
        {
            panel->die();
        }
        return;
    }
    it->second->replacePanel(panel);
    cf::notify::showToast(getHandle(), *it->second);
}

// The renderer closed the toast or it faded out. CF-PORT-NEXT(WELL): Firestorm's onToastFade stores a storable toast
// in the well (the notification stays unanswered there); without a well it is deleted, like a toast that can't be
// stored, and its notification stays unanswered.
void LLScreenChannel::onToastClosed(const LLUUID& notification_id)
{
    deleteToast(notification_id, true);
}

// llscreenchannel.cpp, verbatim but for the toast list
void LLScreenChannel::removeToastsBySessionID(LLUUID id)
{
    if(mToasts.size() == 0)
        return;

    std::list<LLUUID> to_delete;
    for (auto& toast : mToasts)
    {
        if (toast.second && toast.second->getSessionID() == id)
        {
            to_delete.push_back(toast.first);
        }
    }
    for (const LLUUID& notification_id : to_delete)
    {
        deleteToast(notification_id, true);
    }
}

void LLScreenChannel::hideToast(const LLUUID& notification_id)
{
    auto it = mToasts.find(notification_id);
    if (it != mToasts.end())
    {
        mHiddenToasts.insert(notification_id);
        cf::notify::removeToast(notification_id);
    }
}

void LLScreenChannel::closeHiddenToasts(const Matcher& matcher)
{
    // since we can't guarantee that close toast operation doesn't change mToastList
    // we collect matched toasts that should be closed into separate list
    std::list<LLUUID> toasts;
    for (auto& toast : mToasts)
    {
        // add to list valid toast that match to provided matcher criteria
        if (mHiddenToasts.count(toast.first) && toast.second->getNotification() != NULL
                && matcher.matches(toast.second->getNotification()))
        {
            toasts.push_back(toast.first);
        }
    }

    // close collected toasts
    for (const LLUUID& id : toasts)
    {
        deleteToast(id, true);  // LLToast::closeToast()
    }
}

// ---- LLChannelManager ----------------------------------------------------------------------------------------------

// llchannelmanager.cpp, verbatim
LLNotificationsUI::LLScreenChannel* LLChannelManager::getNotificationScreenChannel()
{
    LLNotificationsUI::LLScreenChannel* channel = static_cast<LLNotificationsUI::LLScreenChannel*>
    (LLNotificationsUI::LLChannelManager::getInstance()->
                                        findChannelByID(NOTIFICATION_CHANNEL_UUID));

    if (channel == NULL)
    {
        LL_WARNS() << "Can't find screen channel by NotificationChannelUUID" << LL_ENDL;
        llassert(!"Can't find screen channel by NotificationChannelUUID");
    }

    return channel;
}

LLChannelManager::~LLChannelManager()
{
    for (LLScreenChannel* channel : mChannels)
    {
        delete channel;
    }
    mChannels.clear();
}

// llchannelmanager.cpp getChannel(), verbatim but for the channel list
LLScreenChannelBase* LLChannelManager::getChannel(LLScreenChannelBase::Params& p)
{
    LLScreenChannelBase* new_channel = findChannelByID(p.id);

    if(new_channel)
        return new_channel;

    LLScreenChannel* channel = new LLScreenChannel(p);
    mChannels.push_back(channel);
    return channel;
}

LLScreenChannel* LLChannelManager::createNotificationChannel()
{
    // CF-CUT(UI): the channel's alignment (CA_RIGHT, NA_TOP/NA_BOTTOM from InternalShowGroupNoticesTopRight) and
    // display are the renderer's
    LLScreenChannel* new_channel = new LLScreenChannel(NOTIFICATION_CHANNEL_UUID);
    mChannels.push_back(new_channel);
    return new_channel;
}

// llchannelmanager.cpp findChannelByID(), verbatim but for the channel list
LLScreenChannelBase* LLChannelManager::findChannelByID(const LLUUID& id)
{
    for (LLScreenChannel* channel : mChannels)
    {
        if (channel->getChannelID() == id)
        {
            return channel;
        }
    }
    return NULL;
}

// llchannelmanager.cpp, verbatim
void LLChannelManager::killToastsFromChannel(const LLUUID& channel_id, const LLScreenChannel::Matcher& matcher)
{
    LLScreenChannel
            * screen_channel =
                    dynamic_cast<LLScreenChannel*> (findChannelByID(channel_id));
    if (screen_channel != NULL)
    {
        screen_channel->killMatchedToasts(matcher);
    }
}
