// libcrystalfrost - newview/llvieweraudio.cpp ported to C#: LLViewerAudio (the music fade state machine, the teleport
// hooks) and audio_update_volume's master / mute part (the FMOD master channel group) and streaming music part.
// Sound effects, wind, listener, doppler / rolloff and deferred sounds stay with Unity's own audio.
// This library is derived from the Firestorm viewer and is licensed under the GNU Lesser General Public License,
// version 2.1.
using System;
using System.Diagnostics;

namespace CrystalFrost.Runtime.Audio
{
    /// <summary>llframetimer.h LLFrameTimer, as stream_fade_timer uses it (expiry is absolute; 0 = expired).</summary>
    internal sealed class LLFrameTimer
    {
        private static readonly Stopwatch sClock = Stopwatch.StartNew();
        private static double FrameTime => sClock.Elapsed.TotalSeconds;
        private double mStartTime = FrameTime;
        private double mExpiry;

        public void reset()
        {
            mStartTime = FrameTime;
            mExpiry = FrameTime;
        }

        public void setTimerExpirySec(float expiration) => mExpiry = expiration + mStartTime;
        public bool hasExpired() => FrameTime >= mExpiry;
        public float getElapsedTimeF32() => (float)(FrameTime - mStartTime);
    }

    internal sealed class LLViewerAudio
    {
        public enum EFadeState
        {
            FADE_IDLE,
            FADE_IN,
            FADE_OUT,
        }

        // llvieweraudio.cpp
        private const uint FMODEX_DECODE_BUFFER_SIZE = 1000; // in milliseconds
        private const uint FMODEX_STREAM_BUFFER_SIZE = 7000; // in milliseconds

        private bool mDone = true;
        private float mFadeTime;
        private string mNextStreamURI = string.Empty;
        private EFadeState mFadeState = EFadeState.FADE_IDLE;
        private readonly LLFrameTimer stream_fade_timer = new LLFrameTimer();
        private bool mIdleListnerActive;
        private bool mForcedTeleportFade;
        private bool mWasPlaying;

        private static LLAudioEngine gAudiop => ParcelMusicService.gAudiop;
        private static AudioSettings gSavedSettings => ParcelMusicService.gSavedSettings;
        private static LLViewerAudio getInstance() => ParcelMusicService.ViewerAudio;

        public EFadeState getFadeState() => mFadeState;
        public bool isDone() => mDone;
        public bool getForcedTeleportFade() => mForcedTeleportFade;
        public void setForcedTeleportFade(bool fade) => mForcedTeleportFade = fade;
        public string getNextStreamURI() => mNextStreamURI;
        public void setNextStreamURI(string stream) => mNextStreamURI = stream ?? string.Empty;
        public void setWasPlaying(bool playing) => mWasPlaying = playing;

        // doOnIdleRepeating(onIdleUpdate) while registered
        private void registerIdleListener()
        {
            if (!mIdleListnerActive)
            {
                mIdleListnerActive = true;
                mIdleCallbackRegistered = true;
            }
        }

        private void deregisterIdleListener() => mIdleListnerActive = false;

        private bool mIdleCallbackRegistered;

        /// <summary>The idle callback list's call: onIdleUpdate while registered, dropped when it returns true.</summary>
        public void IdleCallback()
        {
            if (!mIdleCallbackRegistered) return;
            if (onIdleUpdate()) mIdleCallbackRegistered = false;
        }

        public void startInternetStreamWithAutoFade(string streamURI)
        {
            streamURI = streamURI ?? string.Empty;

            // Old and new stream are identical
            // <FS:CR> FIRE-8419 - Don't return here. It can keep the user from toggling audio streams off/on.

            if (gAudiop == null)
            {
                AudioLog.Warn("LLAudioEngine instance doesn't exist!");
                return;
            }

            // Record the URI we are going to be switching to
            mNextStreamURI = streamURI;

            // <FS:Ansariel> Optional audio stream fading
            if (!gSavedSettings.getBOOL("FSFadeAudioStream"))
            {
                gAudiop.startInternetStream(mNextStreamURI);
                return;
            }

            switch (mFadeState)
            {
                case EFadeState.FADE_IDLE:
                    // If a stream is playing fade it out first
                    if (gAudiop.getInternetStreamURL().Length != 0)
                    {
                        // The order of these tests is important, state FADE_OUT will be processed below
                        mFadeState = EFadeState.FADE_OUT;
                    }
                    // Otherwise the new stream can be faded in
                    else
                    {
                        mFadeState = EFadeState.FADE_IN;

                        LLStreamingAudio_FMODSTUDIO stream = gAudiop.getStreamingAudioImpl();
                        if (stream != null && stream.supportsAdjustableBufferSizes())
                            stream.setBufferSizes(FMODEX_STREAM_BUFFER_SIZE, FMODEX_DECODE_BUFFER_SIZE);

                        gAudiop.startInternetStream(mNextStreamURI);
                    }

                    startFading();
                    break;

                case EFadeState.FADE_OUT:
                    startFading();
                    break;

                case EFadeState.FADE_IN:
                    break;

                default:
                    AudioLog.Warn("Unknown fading state: " + mFadeState);
                    return;
            }

            registerIdleListener();
        }

        // A return of false from onIdleUpdate means it will be called again next idle update.
        // A return of true means we have finished with it and the callback will be deleted.
        public bool onIdleUpdate()
        {
            bool fadeIsFinished = false;

            // There is a delay in the login sequence between when the parcel information has
            // arrived and the music stream is started and when the audio system is called to set
            // initial volume levels.  This code extends the fade time so you hear a full fade in.
            if (!gSavedSettings.StartupStarted)
            {
                stream_fade_timer.reset();
                stream_fade_timer.setTimerExpirySec(mFadeTime);
            }

            if (mDone)
            {
                //  This should be a rare or never occurring state.
                if (mFadeState == EFadeState.FADE_IDLE)
                {
                    deregisterIdleListener();
                    fadeIsFinished = true; // Stop calling onIdleUpdate
                }

                // we have finished the current fade operation
                if (mFadeState == EFadeState.FADE_OUT)
                {
                    if (gAudiop != null)
                    {
                        // Clear URI
                        gAudiop.startInternetStream(string.Empty);
                        gAudiop.stopInternetStream();
                    }

                    if (mNextStreamURI.Length != 0)
                    {
                        mFadeState = EFadeState.FADE_IN;

                        if (gAudiop != null)
                        {
                            LLStreamingAudio_FMODSTUDIO stream = gAudiop.getStreamingAudioImpl();
                            if (stream != null && stream.supportsAdjustableBufferSizes())
                                stream.setBufferSizes(FMODEX_STREAM_BUFFER_SIZE, FMODEX_DECODE_BUFFER_SIZE);

                            gAudiop.startInternetStream(mNextStreamURI);
                        }

                        startFading();
                    }
                    else
                    {
                        mFadeState = EFadeState.FADE_IDLE;
                        deregisterIdleListener();
                        fadeIsFinished = true; // Stop calling onIdleUpdate
                    }
                }
                else if (mFadeState == EFadeState.FADE_IN)
                {
                    if (gAudiop != null && mNextStreamURI != gAudiop.getInternetStreamURL())
                    {
                        mFadeState = EFadeState.FADE_OUT;
                        startFading();
                    }
                    else
                    {
                        mFadeState = EFadeState.FADE_IDLE;
                        deregisterIdleListener();
                        fadeIsFinished = true; // Stop calling onIdleUpdate
                    }
                }
            }

            return fadeIsFinished;
        }

        public void stopInternetStreamWithAutoFade()
        {
            // <FS:Ansariel> Optional audio stream fading
            if (!gSavedSettings.getBOOL("FSFadeAudioStream"))
            {
                mNextStreamURI = string.Empty;
                // CF-DEVIATION: null-checked (Firestorm dereferences gAudiop here unchecked)
                gAudiop?.stopInternetStream();
                return;
            }

            mFadeState = EFadeState.FADE_IDLE;
            mNextStreamURI = string.Empty;
            mDone = true;

            if (gAudiop != null)
            {
                gAudiop.startInternetStream(string.Empty);
                gAudiop.stopInternetStream();
            }
        }

        private void startFading()
        {
            // <FS:Ansariel> Make fadint time configurable again
            float AUDIO_MUSIC_FADE_IN_TIME = gSavedSettings.getF32("FSAudioMusicFadeIn");
            float AUDIO_MUSIC_FADE_OUT_TIME = gSavedSettings.getF32("FSAudioMusicFadeOut");
            // This minimum fade time prevents divide by zero and negative times
            const float AUDIO_MUSIC_MINIMUM_FADE_TIME = 0.01f;

            if (mDone)
            {
                // The fade state here should only be one of FADE_IN or FADE_OUT, but, in case it is not,
                // rather than check for both states assume a fade in and check for the fade out case.
                mFadeTime = getInstance().getFadeState() == EFadeState.FADE_OUT ?
                    AUDIO_MUSIC_FADE_OUT_TIME : AUDIO_MUSIC_FADE_IN_TIME;

                // Prevent invalid fade time
                mFadeTime = Math.Max(mFadeTime, AUDIO_MUSIC_MINIMUM_FADE_TIME);

                stream_fade_timer.reset();
                stream_fade_timer.setTimerExpirySec(mFadeTime);
                mDone = false;
            }
        }

        public float getFadeVolume()
        {
            float fade_volume = 1.0f;

            if (stream_fade_timer.hasExpired())
            {
                mDone = true;
                // If we have been fading out set volume to 0 until the next fade state occurs to prevent
                // an audio transient.
                if (getInstance().getFadeState() == EFadeState.FADE_OUT)
                {
                    fade_volume = 0.0f;
                }
            }

            if (!mDone)
            {
                // Calculate how far we are into the fade time
                fade_volume = stream_fade_timer.getElapsedTimeF32() / mFadeTime;

                if (getInstance().getFadeState() == EFadeState.FADE_OUT)
                {
                    // If we are not fading in then we are fading out, so invert the fade
                    // direction; start loud and move towards zero volume.
                    fade_volume = 1.0f - fade_volume;
                }
            }

            return fade_volume;
        }

        public void onTeleportStarted()
        {
            if (gAudiop != null && !getInstance().getForcedTeleportFade())
            {
                // Even though the music was turned off it was starting up (with autoplay disabled) occasionally
                // after a failed teleport or after an intra-parcel teleport.  Also, the music sometimes was not
                // restarting after a successful intra-parcel teleport. Setting mWasPlaying fixes these issues.
                getInstance().setWasPlaying(gAudiop.getInternetStreamURL().Length != 0);

                // <FS:Ansariel> Optional audio stream fading
                if (!gSavedSettings.getBOOL("FSFadeAudioStream"))
                {
                    return;
                }

                // <FS:TM> FIRE-7093 - Don't attempt to switch music streams when the URL hasn't changed
                if (mNextStreamURI == gAudiop.getInternetStreamURL())
                {
                    return;
                }

                getInstance().setForcedTeleportFade(true);
                getInstance().startInternetStreamWithAutoFade(string.Empty);
                getInstance().setNextStreamURI(string.Empty);
            }
        }

        public void onTeleportFailed()
        {
            // Calling audio_update_volume makes sure that the music stream is properly set to be restored to
            // its previous value
            audio_update_volume(false);

            if (gAudiop != null && mWasPlaying)
            {
                if (gSavedSettings.HasAgentParcel)
                {
                    mNextStreamURI = gSavedSettings.ParcelMusicURL;
                    AudioLog.Info("Teleport failed -- setting music stream to " + mNextStreamURI);
                }
            }
            mWasPlaying = false;
        }

        public void onTeleportFinished(bool local)
        {
            // Calling audio_update_volume makes sure that the music stream is properly set to be restored to
            // its previous value
            audio_update_volume(false);

            if (gAudiop != null && local && mWasPlaying)
            {
                if (gSavedSettings.HasAgentParcel)
                {
                    mNextStreamURI = gSavedSettings.ParcelMusicURL;
                    AudioLog.Info("Intraparcel teleport -- setting music stream to " + mNextStreamURI);
                }
            }
            mWasPlaying = false;
        }

        /// <summary>
        /// llvieweraudio.cpp audio_update_volume: the master gain / mute (the FMOD master channel group) and the
        /// streaming music gain, verbatim - master volume is applied twice (master group and music_volume), and the
        /// stream squares its gain. Sound effects / UI / ambient / doppler / rolloff / wind / media are not ours.
        /// </summary>
        public static void audio_update_volume(bool force_update)
        {
            float master_volume = gSavedSettings.getF32("AudioLevelMaster", 1f);
            bool mute_audio_setting = gSavedSettings.getBOOL("MuteAudio");
            bool mute_when_minimized = gSavedSettings.getBOOL("MuteWhenMinimized");
            bool mute_audio = mute_audio_setting;

            if (!ParcelMusicState.WindowActive && mute_when_minimized)
            {
                mute_audio = true;
            }
            float mute_volume = mute_audio ? 0.0f : 1.0f;

            if (gAudiop != null)
            {
                // Sound Effects
                gAudiop.setMasterGain(master_volume);

                bool progress_view_visible = gSavedSettings.ProgressVisible;
                gAudiop.setMuted(mute_audio || progress_view_visible);

                // Streaming Music
                LLViewerAudio va = getInstance();
                if (!progress_view_visible && va.getForcedTeleportFade())
                {
                    va.setWasPlaying(gAudiop.getInternetStreamURL().Length != 0);
                    va.setForcedTeleportFade(false);
                }

                float fade_volume = va.getFadeVolume();

                bool mute_music = gSavedSettings.getBOOL("MuteMusic");
                float al_music = gSavedSettings.getF32("AudioLevelMusic", 1f);
                float music_volume = mute_volume * master_volume * al_music * fade_volume;
                gAudiop.setInternetStreamGain(mute_music ? 0f : music_volume);
            }
        }
    }
}
