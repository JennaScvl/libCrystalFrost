// libcrystalfrost - the parts of llaudio's LLAudioEngine / LLAudioEngine_FMODSTUDIO that parcel music needs: FMOD
// System init (llaudioengine_fmodstudio.cpp init()), setMasterGain / setMuted / setInternalGain (master channel group
// volume, stream gain re-asserted), the internet stream wrappers and idle()'s updateInternetStream + the FMOD update.
// The parcel music thread owns it ("gAudiop"); sound effects / wind / listener stay with Unity's own audio.
// This library is derived from the Firestorm viewer and is licensed under the GNU Lesser General Public License,
// version 2.1.
using System;
using static CrystalFrost.Runtime.Audio.FmodCore;

namespace CrystalFrost.Runtime.Audio
{
    internal sealed class LLAudioEngine
    {
        /// <summary>llaudioengine.h LLAudioEngine::LLAudioPlayState.</summary>
        public enum LLAudioPlayState
        {
            AUDIO_STOPPED = 0,
            AUDIO_PLAYING = 1,
            AUDIO_PAUSED = 2,
        }

        // llaudioengine.h / llaudioengine_fmodstudio.cpp
        private const int LL_MAX_AUDIO_CHANNELS = 30;
        private const int EXTRA_SOUND_CHANNELS = 10;
        // llaudioengine_fmodstudio.h
        private const uint RESAMPLE_LINEAR = 0, RESAMPLE_CUBIC = 1, RESAMPLE_SPLINE = 2;

        private IntPtr mSystem;
        private bool mInited;
        private bool mMuted;
        private float mMasterGain = 1f;
        // Setting mInternalGain to an out of range value fixes the issue reported in STORM-830.
        private float mInternalGain = -1f;
        private LLStreamingAudio_FMODSTUDIO mStreamingAudioImpl;

        public LLStreamingAudio_FMODSTUDIO getStreamingAudioImpl() => mStreamingAudioImpl;

        /// <summary>
        /// llstartup.cpp's audio engine creation + LLAudioEngine_FMODSTUDIO::init + setStreamingAudioImpl(
        /// createDefaultStreamingAudioImpl()) + setMuted(true). Null when FMOD is missing or fails (gAudiop == NULL).
        /// </summary>
        public static LLAudioEngine Create(uint resampleMethod)
        {
            var e = new LLAudioEngine();
            if (!e.init(resampleMethod))
            {
                e.shutdown();
                return null;
            }
            // CF-DEVIATION: UseMediaPluginsForStreamingAudio (LLStreamingAudio_MediaPlugins) is not ported; FMOD only.
            e.mStreamingAudioImpl = new LLStreamingAudio_FMODSTUDIO(e.mSystem);
            // <FS:Ansariel> Output device selection: gAudiop->setDevice(FSOutputDeviceUUID) is deliberately not
            // ported. CF-DEVIATION: the music uses the same device as the rest of the viewer (Unity: the Windows
            // default device); we never call System_SetDriver, so FMOD stays on driver 0 = the system default and
            // follows default-device changes by itself (WASAPI).
            e.setMuted(true);
            return e;
        }

        private bool init(uint resampleMethod)
        {
            int result = System_Create(out mSystem, FMOD_VERSION);
            if (AudioLog.Check_FMOD_Error(result, "FMOD::System_Create"))
                return false;

            result = System_GetVersion(mSystem, out uint version, out _);
            AudioLog.Check_FMOD_Error(result, "FMOD::System::getVersion");
            if (version < FMOD_VERSION)
            {
                AudioLog.Warn("FMOD Studio version mismatch, actual: " + version + " expected:" + FMOD_VERSION);
            }

            // In this case, all sounds, PLUS wind and stream will be software.
            result = System_SetSoftwareChannels(mSystem, LL_MAX_AUDIO_CHANNELS + EXTRA_SOUND_CHANNELS);
            AudioLog.Check_FMOD_Error(result, "FMOD::System::setSoftwareChannels");

            // CF-PORT-NEXT(AUDIO): setCallback(systemCallback) / setUserData - the device list callback serves
            // FSOutputDeviceUUID selection, which we do not port (the system default device is always used).

            var settings = new FMOD_ADVANCEDSETTINGS();
            settings.cbSize = SizeOfAdvancedSettings;
            switch (resampleMethod)
            {
                default:
                case RESAMPLE_LINEAR:
                    settings.resamplerMethod = FMOD_DSP_RESAMPLER_LINEAR;
                    break;
                case RESAMPLE_CUBIC:
                    settings.resamplerMethod = FMOD_DSP_RESAMPLER_CUBIC;
                    break;
                case RESAMPLE_SPLINE:
                    settings.resamplerMethod = FMOD_DSP_RESAMPLER_SPLINE;
                    break;
            }
            result = System_SetAdvancedSettings(mSystem, ref settings);
            AudioLog.Check_FMOD_Error(result, "FMOD::System::setAdvancedSettings");

            // FMOD_INIT_THREAD_UNSAFE Disables thread safety for API calls.
            // Only use this if FMOD is being called from a single thread, and if Studio API is not being used.
            // (CF: this system is ours alone - FMOD for Unity's Studio system is a different one - and every call
            // runs on the parcel music thread.) No FMOD_INIT_PROFILE_ENABLE: FMODProfilerEnable is not ported.
            uint fmod_flags = FMOD_INIT_NORMAL | FMOD_INIT_3D_RIGHTHANDED | FMOD_INIT_THREAD_UNSAFE;

            // initialize the FMOD engine (default output = the system default device; no System_SetDriver ever)
            result = System_Init(mSystem, LL_MAX_AUDIO_CHANNELS + EXTRA_SOUND_CHANNELS, fmod_flags, IntPtr.Zero);
            if (AudioLog.Check_FMOD_Error(result, "Error initializing FMOD Studio with default settins, retrying with other format"))
            {
                result = System_SetSoftwareFormat(mSystem, 44100, FMOD_SPEAKERMODE_STEREO, 0/*- ignore*/);
                if (AudioLog.Check_FMOD_Error(result, "Error setting sotware format. Can't init."))
                {
                    return false;
                }
                result = System_Init(mSystem, LL_MAX_AUDIO_CHANNELS + EXTRA_SOUND_CHANNELS, fmod_flags, IntPtr.Zero);
            }
            if (AudioLog.Check_FMOD_Error(result, "Error initializing FMOD Studio"))
            {
                return false;
            }

            AudioLog.Info("LLAudioEngine_FMODSTUDIO::init() FMOD Studio initialized correctly");
            mInited = true;
            return true;
        }

        /// <summary>LLAudioEngine::shutdown / LLAudioEngine_FMODSTUDIO::shutdown (the stream part).</summary>
        public void shutdown()
        {
            mStreamingAudioImpl?.Destroy();
            mStreamingAudioImpl = null;
            if (mSystem != IntPtr.Zero)
            {
                System_Release(mSystem);
                mSystem = IntPtr.Zero;
            }
            mInited = false;
        }

        /// <summary>LLAudioEngine::idle(): updateInternetStream(), then commitDeferredChanges()'s mSystem->update().</summary>
        public void idle()
        {
            updateInternetStream();
            if (mSystem != IntPtr.Zero) System_Update(mSystem);
        }

        public void startInternetStream(string url) => mStreamingAudioImpl?.start(url);
        public void stopInternetStream() => mStreamingAudioImpl?.stop();
        public void pauseInternetStream(int pause) => mStreamingAudioImpl?.pause(pause);
        public void updateInternetStream() => mStreamingAudioImpl?.update();

        public LLAudioPlayState isInternetStreamPlaying() =>
            mStreamingAudioImpl != null ? (LLAudioPlayState)mStreamingAudioImpl.isPlaying() : LLAudioPlayState.AUDIO_STOPPED;

        public void setInternetStreamGain(float vol) => mStreamingAudioImpl?.setGain(vol);
        public float getInternetStreamGain() => mStreamingAudioImpl != null ? mStreamingAudioImpl.getGain() : 1.0f;
        public string getInternetStreamURL() => mStreamingAudioImpl != null ? mStreamingAudioImpl.getURL() : string.Empty;

        public bool getMuted() => mMuted;

        public void setMuted(bool muted)
        {
            if (muted != mMuted)
            {
                mMuted = muted;
                setMasterGain(mMasterGain);
            }
            // enableWind(!mMuted): wind is not ours
        }

        public void setMasterGain(float gain)
        {
            mMasterGain = gain;
            float internal_gain = getMuted() ? 0f : gain;
            if (internal_gain != mInternalGain)
            {
                mInternalGain = internal_gain;
                setInternalGain(mInternalGain);
            }
        }

        public float getMasterGain() => mMasterGain;

        // llaudioengine_fmodstudio.cpp setInternalGain
        private void setInternalGain(float gain)
        {
            if (!mInited)
            {
                return;
            }

            gain = Math.Min(Math.Max(gain, 0f), 1f);

            if (!AudioLog.Check_FMOD_Error(System_GetMasterChannelGroup(mSystem, out IntPtr master_group), "FMOD::System::getMasterChannelGroup")
                && master_group != IntPtr.Zero)
            {
                ChannelGroup_SetVolume(master_group, gain);
            }

            LLStreamingAudio_FMODSTUDIO saimpl = getStreamingAudioImpl();
            if (saimpl != null)
            {
                // fmod likes its streaming audio channel gain re-asserted after
                // master volume change.
                saimpl.setGain(saimpl.getGain());
            }
        }
    }
}
