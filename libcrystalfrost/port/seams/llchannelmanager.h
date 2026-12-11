/*
 * libcrystalfrost - seam for Firestorm's llchannelmanager.h (the toast channels).
 *
 * The notification channel (NOTIFICATION_CHANNEL_UUID) holds the toasts of the ported handlers (LLScriptHandler,
 * LLOfferHandler); the renderer draws them (port/seams/llscreenchannel.h). CF-PORT-NEXT(TOASTS): the nearby chat
 * toast channel (LLFloaterIMNearbyChatScreenChannel) and the start-up toast are not ported.
 *
 * This library is derived from the Firestorm viewer and is licensed under
 * the GNU Lesser General Public License, version 2.1.
 */
#ifndef LL_LLCHANNELMANAGER_H
#define LL_LLCHANNELMANAGER_H

#include <vector>
#include "llhandle.h"
#include "llscreenchannel.h"
#include "llsingleton.h"
#include "lluuid.h"

namespace LLNotificationsUI
{

class LLChannelManager : public LLSingleton<LLChannelManager>
{
    LLSINGLETON_EMPTY_CTOR(LLChannelManager);
    virtual ~LLChannelManager();
public:
    // llchannelmanager.cpp: a new channel with the notification channel's id (each handler creates its own)
    LLScreenChannel* createNotificationChannel();

    // llchannelmanager.cpp: the channel with the params' id, created if there is none (the alert channel)
    LLScreenChannelBase* getChannel(LLScreenChannelBase::Params& p);

    // llchannelmanager.cpp, verbatim
    LLScreenChannelBase* findChannelByID(const LLUUID& id);
    // llchannelmanager.cpp, verbatim (seams/llscreenchannel.cpp)
    static LLNotificationsUI::LLScreenChannel* getNotificationScreenChannel();
    void killToastsFromChannel(const LLUUID& channel_id, const LLScreenChannel::Matcher& matcher);
    // llchannelmanager.cpp, verbatim but for the channel list (mChannels here)
    void muteAllChannels(bool mute)
    {
        for (LLScreenChannel* channel : mChannels)
        {
            if (channel)
            {
                channel->setShowToasts(!mute);
            }
        }
    }

    // CF-PORT-NEXT(TOASTS): the start-up toast isn't ported
    bool getStartUpToastInited() { return mStartUpToastInited; }
    void onStartUpToastClose() { LLScreenChannel::setStartUpToastShown(); }

    // every channel (the notification bridge finds a toast's channel)
    const std::vector<LLScreenChannel*>& getChannels() const { return mChannels; }

private:
    std::vector<LLScreenChannel*> mChannels;
    bool mStartUpToastInited = false;
};

}

#endif // LL_LLCHANNELMANAGER_H
