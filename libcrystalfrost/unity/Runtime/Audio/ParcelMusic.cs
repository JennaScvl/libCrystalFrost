// This library is derived from the Firestorm viewer and is licensed under the GNU Lesser General Public License,
using CrystalFrost.Runtime.Teleport;

namespace CrystalFrost.Runtime.Audio
{
    internal sealed class LLViewerParcelMgrMusic
    {
        private static LLAudioEngine gAudiop => ParcelMusicService.gAudiop;
        private static AudioSettings gSavedSettings => ParcelMusicService.gSavedSettings;
        private static LLViewerAudio ViewerAudio => ParcelMusicService.ViewerAudio;

        public void processParcelPropertiesMusic(bool has_parcel, bool agent_parcel_update, string music_url_raw,
            int local_id, bool has_region, LLUUID region_id)
        {
            if (gAudiop != null)
            {
                if (has_parcel)
                {
                    // Only update stream if parcel changed (recreated) or music is playing (enabled)
                    bool already_playing = gSavedSettings.getBOOL("MediaTentativeAutoPlay", true);
                    if (!agent_parcel_update || already_playing)
                    {

                        // Trim off whitespace from front and back
                        string music_url = LLStringUtilTrim(music_url_raw);

                        // If there is a new music URL and it's valid, play it.
                        if (music_url.Length > 12)
                        {
                            if (music_url.Substring(0, 7) == "http://"
                                || music_url.Substring(0, 8) == "https://")
                            {
                                if (has_region)
                                {
                                    optionallyStartMusic(music_url, local_id, region_id, !agent_parcel_update);
                                }
                            }
                            else
                            {
                                AudioLog.Info("Stopping parcel music (invalid audio stream URL)");
                                // clears the URL
                                // null value causes fade out
                                ViewerAudio.startInternetStreamWithAutoFade(string.Empty);
                            }
                        }
                        else if (gAudiop.getInternetStreamURL().Length != 0)
                        {
                            AudioLog.Info("Stopping parcel music (parcel stream URL is empty)");
                            // null value causes fade out
                            ViewerAudio.startInternetStreamWithAutoFade(string.Empty);
                        }
                    }
                }
                else
                {
                    // Public land has no music
                    ViewerAudio.stopInternetStreamWithAutoFade();
                }
            }
        }

        private static string LLStringUtilTrim(string s) => (s ?? string.Empty).Trim(' ', '\t', '\n', '\v', '\f', '\r');

        //static
        public static void onStartMusicResponse(LLUUID region_id, int parcel_id, string url, bool play)
        {
            if (play)
            {
                AudioLog.Info("Starting parcel music " + url);
                ParcelMusicService.ViewerAudio.startInternetStreamWithAutoFade(url);
            }
            else
            {
                ParcelMusicService.ViewerAudio.startInternetStreamWithAutoFade(string.Empty);
            }
        }

        public void optionallyStartMusic(string music_url, int local_id, LLUUID region_id, bool switched_parcel)
        {
            bool streaming_music = gSavedSettings.getBOOL("AudioStreamingMusic", true);
            if (streaming_music)
            {
                bool tentative_autoplay = gSavedSettings.getBOOL("MediaTentativeAutoPlay", true);
                // only play music when you enter a new parcel if the UI control for this
                // was not *explicitly* stopped by the user. (part of SL-4878)
                LLViewerAudio viewer_audio = ViewerAudio;

                if (ParcelMusicService.StatusBar.getAudioStreamEnabled() ||
                    // or they have expressed no opinion in the UI, but have autoplay on...
                    (gSavedSettings.getBOOL("FSParcelMusicAutoPlay") && tentative_autoplay))
                {
                    if (gSavedSettings.getBOOL("MediaEnableFilter"))
                    {
                        ParcelMusicService.ParcelMedia.filterAudioUrl(music_url);
                    }
                    else
                    {
                        AudioLog.Info("Starting parcel music " + music_url);
                        viewer_audio.startInternetStreamWithAutoFade(music_url);
                    }
                }
                // autoplay off
                else if (switched_parcel || music_url != viewer_audio.getNextStreamURI())
                {
                    viewer_audio.startInternetStreamWithAutoFade(string.Empty);
                }
            }
        }
    }

    internal sealed class LLViewerMediaMusic
    {
        private static LLAudioEngine gAudiop => ParcelMusicService.gAudiop;
        private static AudioSettings gSavedSettings => ParcelMusicService.gSavedSettings;

        private bool restore_parcel_audio;

        public static string getParcelAudioURL() => gSavedSettings.ParcelMusicURL;
        public static bool hasParcelAudio() => getParcelAudioURL().Length != 0;
        public static bool isParcelAudioPlaying() =>
            hasParcelAudio() && gAudiop != null
            && gAudiop.isInternetStreamPlaying() == LLAudioEngine.LLAudioPlayState.AUDIO_PLAYING;

        public void updateMediaMusic()
        {
            bool inworld_audio_enabled = gSavedSettings.getBOOL("AudioStreamingMusic", true);
            if (!inworld_audio_enabled)
            {
                if (isParcelAudioPlaying() && gAudiop != null && hasParcelAudio())
                {
                    ParcelMusicService.ViewerAudio.stopInternetStreamWithAutoFade();
                    restore_parcel_audio = true;
                }
            }
            else
            {
                bool auto_play = gSavedSettings.getBOOL("MediaTentativeAutoPlay", true);
                if (gAudiop != null && hasParcelAudio() && restore_parcel_audio && auto_play)
                {
                    ParcelMusicService.ViewerAudio.startInternetStreamWithAutoFade(getParcelAudioURL());
                    restore_parcel_audio = false;
                }
            }
        }

        public void setAllMediaPaused(bool val)
        {
            // Set "tentative" autoplay first.  We need to do this here or else
            // re-enabling won't start up the media below.
            gSavedSettings.setBOOL("MediaTentativeAutoPlay", !val);

            // Also do Parcel Media and Parcel Audio
            if (!val)
            {
                bool audio_streaming_music = gSavedSettings.getBOOL("AudioStreamingMusic", true);
                if (audio_streaming_music &&
                    !isParcelAudioPlaying() &&
                    gAudiop != null &&
                    hasParcelAudio())
                {
                    if (LLAudioEngine.LLAudioPlayState.AUDIO_PAUSED == gAudiop.isInternetStreamPlaying())
                    {
                        // 'false' means unpause
                        gAudiop.pauseInternetStream(0);
                    }
                    else
                    {
                        ParcelMusicService.ViewerAudio.startInternetStreamWithAutoFade(getParcelAudioURL());
                    }
                }
            }
            else
            {
                if (gAudiop != null)
                {
                    ParcelMusicService.ViewerAudio.stopInternetStreamWithAutoFade();
                }
            }
        }

        public static void SetAllMediaPausedAsync(bool val) =>
            ParcelMusicService.Post(() => ParcelMusicService.ViewerMedia.setAllMediaPaused(val));
    }

    internal sealed class LLStatusBarStream
    {
        private bool mAudioStreamEnabled;   // <FS:Zi> Media/Stream separation

        public bool getAudioStreamEnabled() => mAudioStreamEnabled;

        public void toggleStream(bool enable)
        {
            LLAudioEngine gAudiop = ParcelMusicService.gAudiop;
            if (gAudiop == null)
            {
                return;
            }

            if (enable)
            {
                if (LLAudioEngine.LLAudioPlayState.AUDIO_PAUSED == gAudiop.isInternetStreamPlaying())
                {
                    // 'false' means unpause
                    ParcelMusicService.ViewerAudio.startInternetStreamWithAutoFade(LLViewerMediaMusic.getParcelAudioURL());
                }
                else
                {
                    if (ParcelMusicService.gSavedSettings.getBOOL("MediaEnableFilter"))
                    {
                        ParcelMusicService.ParcelMedia.filterAudioUrl(LLViewerMediaMusic.getParcelAudioURL());
                    }
                    else
                    {
                        ParcelMusicService.ViewerAudio.startInternetStreamWithAutoFade(LLViewerMediaMusic.getParcelAudioURL());
                    }
                }
            }
            else
            {
                ParcelMusicService.ViewerAudio.stopInternetStreamWithAutoFade();
            }

            mAudioStreamEnabled = enable;
        }
    }
}
