// libcrystalfrost - newview/llviewerparcelmedia.cpp ported to C#, the audio half: LLViewerParcelMedia::filterAudioUrl,
// callback_enable_audio_filter, callback_audio_alert / callback_audio_alert2 / callback_audio_alert_single, the
// domain list (loadDomainFilterList / saveDomainFilterList, medialist.xml) and extractDomain. The video media half is
// unity/Runtime/Media/LLViewerParcelMedia.cs (the media thread); the domain list both halves share is
// Media/MediaFilterDomainList.cs.
// This library is derived from the Firestorm viewer and is licensed under the GNU Lesser General Public License,
// version 2.1.
using System;
using CrystalFrost.Runtime.Teleport;

namespace CrystalFrost.Runtime.Audio
{
    internal sealed class LLViewerParcelMedia
    {
        // CF-DEVIATION: the list is shared with the media half on the media thread (MediaFilterDomainList)
        public JsonValue mMediaFilterList => CrystalFrost.Runtime.Media.MediaFilterDomainList.List;
        public string mAudioLastURL = string.Empty;
        public bool mAudioLastActionPlay;
        public bool mMediaReFilter;
        public bool mMediaFilterAlertActive;
        public string mQueuedMusic = string.Empty;
        public string mCurrentMusic = string.Empty;
        public bool mMusicQueueEmpty = true;
        // video media's queue: always empty here. CF-DEVIATION: the media half (Media/LLViewerParcelMedia.cs) runs on the
        // media thread with its own alert flag, media queue and command queue.
        public bool mMediaQueueEmpty = true;
        public uint mMediaCommandQueue;

        private bool mListLoaded;

        private static LLAudioEngine gAudiop => ParcelMusicService.gAudiop;
        private static AudioSettings gSavedSettings => ParcelMusicService.gSavedSettings;
        private static LLViewerAudio ViewerAudio => ParcelMusicService.ViewerAudio;

        // The constructor's loadDomainFilterList(). CF-DEVIATION: loaded on first use, once the snapshot names the
        // settings folder (the singleton is made after login in Firestorm too).
        private void EnsureListLoaded()
        {
            if (mListLoaded || gSavedSettings.PerAccountDir.Length == 0) return;
            mListLoaded = true;
            loadDomainFilterList();
        }

        // llviewerparcelmedia.cpp callback_enable_audio_filter
        private void callback_enable_audio_filter(NotificationResponse response, string media_url)
        {
            int option = response.Option;
            gSavedSettings.setWarningBOOL("FirstMediaFilter", false);
            if (option == 0)
            {
                filterAudioUrl(media_url);
            }
            else // option == 1
            {
                gSavedSettings.setBOOL("MediaEnableFilter", false);
                if (gAudiop != null)
                {
                    ViewerAudio.startInternetStreamWithAutoFade(media_url);
                }
            }
        }

        public void filterAudioUrl(string media_url)
        {
            media_url = media_url ?? string.Empty;
            EnsureListLoaded();

            // First use dialog
            if (gSavedSettings.getWarningBOOL("FirstMediaFilter"))
            {
                ParcelMusicService.AddNotification("EnableMediaFilter", JsonValue.Object(),
                    r => callback_enable_audio_filter(r, media_url));
                return;
            }

            // If there is no alert active, filter the media and flag the music
            //  queue empty.
            if (!mMediaFilterAlertActive)
            {
                if (media_url == mCurrentMusic && !mMediaReFilter)
                {
                    AudioLog.Info("Audio URL filter: no active alert, same URL as previous: " + media_url);
                    // The music hasn't changed, so keep playing if we were.
                    if (gAudiop != null && mAudioLastActionPlay)
                    {
                        ViewerAudio.startInternetStreamWithAutoFade(media_url);
                    }
                    mMusicQueueEmpty = true;
                    return;
                }
                // New music, so flag the queue empty and filter it.
                AudioLog.Info("Audio URL filter: no active alert, filtering new URL: " + media_url);
                mMusicQueueEmpty = true;
            }
            // If an alert is active, place the media url in the music queue
            //  if not the same as previous request.
            else
            {
                if (!mMusicQueueEmpty)
                {
                    if (media_url != mQueuedMusic)
                    {
                        AudioLog.Info("Audio URL filter: active alert, replacing existing queue with: " + media_url);
                        mQueuedMusic = media_url;
                        mMusicQueueEmpty = false;
                    }
                    return;
                }
                else
                {
                    if (media_url != mCurrentMusic)
                    {
                        AudioLog.Info("Audio URL filter: active alert, nothing queued, adding queue with: " + media_url);
                        mQueuedMusic = media_url;
                        mMusicQueueEmpty = false;
                    }
                    return;
                }
            }

            mCurrentMusic = media_url;

            // If the new URL is empty, just play it.
            if (media_url.Length == 0)
            {
                // Treat it as allowed; it'll get stopped elsewhere
                if (gAudiop != null)
                {
                    ViewerAudio.startInternetStreamWithAutoFade(media_url);
                }
                return;
            }

            // If this is the same as the last one we asked about, don't bug the
            //  user with it again.
            if (media_url == mAudioLastURL)
            {
                if (mAudioLastActionPlay)
                {
                    if (gAudiop != null)
                    {
                        ViewerAudio.startInternetStreamWithAutoFade(media_url);
                    }
                }
                return;
            }

            mAudioLastURL = media_url;

            string media_action = string.Empty;
            string domain = extractDomain(media_url);

            media_action = CrystalFrost.Runtime.Media.MediaFilterDomainList.FindAction(media_url, domain);
            if (media_action == "allow")
            {
                if (gAudiop != null)
                {
                    AudioLog.Info("Audio filter: URL allowed by whitelist");
                    ViewerAudio.startInternetStreamWithAutoFade(media_url);
                }
                mAudioLastActionPlay = true;
            }
            else if (media_action == "deny")
            {
                ParcelMusicService.ReportToNearbyChat("MediaFilterAudioContentBlocked", JsonValue.Object().Set("DOMAIN", domain));
                ViewerAudio.stopInternetStreamWithAutoFade();
                mAudioLastActionPlay = false;
            }
            else
            {
                JsonValue args = JsonValue.Object().Set("AUDIOURL", media_url).Set("AUDIODOMAIN", domain);
                mMediaFilterAlertActive = true;
                if (gSavedSettings.getBOOL("MediaFilterSinglePrompt"))
                {
                    ParcelMusicService.AddNotification("AudioAlertSingle", args, r => callback_audio_alert_single(r, media_url));
                }
                else
                {
                    ParcelMusicService.AddNotification("AudioAlert", args, r => callback_audio_alert(r, media_url));
                }
            }

            // No need to refilter now.
            mMediaReFilter = false;
        }

        private void callback_audio_alert(NotificationResponse response, string media_url)
        {
            int option = response.Option;

            JsonValue args = JsonValue.Object();
            bool allow;
            string domain = extractDomain(media_url);
            if (option == 0) // allow
            {
                args.Set("ACTION", TeleportStrings.Trans("MediaFilterActionAllow"));
                args.Set("CONDITION", TeleportStrings.Trans("MediaFilterConditionAlways"));
                args.Set("LCONDITION", TeleportStrings.Trans("MediaFilterConditionAlwaysLower"));
                allow = true;
            }
            else
            {
                args.Set("ACTION", TeleportStrings.Trans("MediaFilterActionDeny"));
                args.Set("CONDITION", TeleportStrings.Trans("MediaFilterConditionNever"));
                args.Set("LCONDITION", TeleportStrings.Trans("MediaFilterConditionNeverLower"));
                allow = false;
            }
            args.Set("AUDIOURL", media_url);
            args.Set("AUDIODOMAIN", domain);
            ParcelMusicService.AddNotification("AudioAlert2", args, r => callback_audio_alert2(r, media_url, allow));
        }

        private void AddToList(string domain, string action)
        {
            // mMediaFilterList.append(newmedia); saveDomainFilterList();
            CrystalFrost.Runtime.Media.MediaFilterDomainList.Append(domain, action, gSavedSettings.PerAccountDir);
        }

        private void AllowNow(string media_url)
        {
            if (gAudiop != null)
            {
                mCurrentMusic = media_url;
                ViewerAudio.startInternetStreamWithAutoFade(media_url);
            }
            mAudioLastActionPlay = true;
        }

        private void DenyNow()
        {
            if (gAudiop != null)
            {
                mCurrentMusic = "";
                ViewerAudio.stopInternetStreamWithAutoFade();
            }
            mAudioLastActionPlay = false;
        }

        private void callback_audio_alert2(NotificationResponse response, string media_url, bool allow)
        {
            mMediaFilterAlertActive = true;
            int option = response.Option;
            string domain = extractDomain(media_url);

            if (option == 0 && allow) // allow now
            {
                AllowNow(media_url);
            }
            else if (option == 0 && !allow) //deny now
            {
                DenyNow();
            }
            else if (option == 1 && allow) // Whitelist domain
            {
                AddToList(domain, "allow");
                ParcelMusicService.ReportToNearbyChat("MediaFilterAudioContentDomainAlwaysAllowed", JsonValue.Object().Set("DOMAIN", domain));
                AllowNow(media_url);
            }
            else if (option == 1 && !allow) //Blacklist domain
            {
                AddToList(domain, "deny");
                ParcelMusicService.ReportToNearbyChat("MediaFilterAudioContentDomainAlwaysBlocked", JsonValue.Object().Set("DOMAIN", domain));
                DenyNow();
            }
            else if (option == 2 && allow) // Whitelist URL
            {
                AddToList(media_url, "allow");
                ParcelMusicService.ReportToNearbyChat("MediaFilterAudioContentUrlAlwaysAllowed", JsonValue.Object().Set("MEDIAURL", media_url));
                AllowNow(media_url);
            }
            else if (option == 2 && !allow) //Blacklist URL
            {
                AddToList(media_url, "deny");
                ParcelMusicService.ReportToNearbyChat("MediaFilterAudioContentUrlAlwaysBlocked", JsonValue.Object().Set("MEDIAURL", media_url));
                DenyNow();
            }
            mMediaFilterAlertActive = false;

            CheckQueues();
        }

        private void callback_audio_alert_single(NotificationResponse response, string media_url)
        {
            mMediaFilterAlertActive = true;
            int option = response.Option;
            string domain = extractDomain(media_url);

            // Verbatim Firestorm: the template's buttons are Allow 0, Deny 1, BlacklistDomain 2, WhitelistDomain 3,
            // but the callback tests 3 = whitelist and 4 = blacklist, so "Blacklist domain" does nothing.
            if (option == 0) // allow now
            {
                AllowNow(media_url);
            }
            else if (option == 1) //deny now
            {
                DenyNow();
            }
            else if (option == 3) // Whitelist domain
            {
                AddToList(domain, "allow");
                ParcelMusicService.ReportToNearbyChat("MediaFilterAudioContentDomainAlwaysAllowed", JsonValue.Object().Set("DOMAIN", domain));
                AllowNow(media_url);
            }
            else if (option == 4) //Blacklist domain
            {
                AddToList(domain, "deny");
                ParcelMusicService.ReportToNearbyChat("MediaFilterAudioContentDomainAlwaysBlocked", JsonValue.Object().Set("DOMAIN", domain));
                DenyNow();
            }
            mMediaFilterAlertActive = false;

            CheckQueues();
        }

        // "Check for queues"
        private void CheckQueues()
        {
            if (!mMusicQueueEmpty)
            {
                filterAudioUrl(mQueuedMusic);
            }
            else if (!mMediaQueueEmpty)
            {
                // CF-DEVIATION: filterMediaUrl(&mQueuedMedia) is the media thread's (its own queue, see above)
            }
            else if (mMediaCommandQueue != 0)
            {
                // CF-DEVIATION: the queued PARCEL_MEDIA_COMMAND_* are the media thread's (see above)
                mMediaCommandQueue = 0;
            }
        }

        public void saveDomainFilterList()
        {
            CrystalFrost.Runtime.Media.MediaFilterDomainList.saveDomainFilterList(gSavedSettings.PerAccountDir);
        }

        public void loadDomainFilterList()
        {
            CrystalFrost.Runtime.Media.MediaFilterDomainList.loadDomainFilterList(gSavedSettings.PerAccountDir);
        }

        public string extractDomain(string url) => CrystalFrost.Runtime.Media.MediaFilterDomainList.extractDomain(url);
    }
}
