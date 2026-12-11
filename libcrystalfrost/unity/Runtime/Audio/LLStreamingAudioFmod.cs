// libcrystalfrost - llaudio/llstreamingaudio_fmodstudio.cpp ported to C#: LLStreamingAudio_FMODSTUDIO (the parcel
// music stream: start/stop/pause/update, open state, starvation pause, dead streams, auto-reconnect, stream metadata
// tags, setBufferSizes, squared gain) and LLAudioStreamManagerFMODSTUDIO. Runs on the parcel music thread only.
// This library is derived from the Firestorm viewer and is licensed under the GNU Lesser General Public License,
// version 2.1.
using System;
using System.Collections.Generic;
using System.Runtime.InteropServices;
using System.Text;
using System.Threading;
using CrystalFrost.Runtime.Teleport;
using static CrystalFrost.Runtime.Audio.FmodCore;

namespace CrystalFrost.Runtime.Audio
{
    internal static class AudioLog
    {
        public static void Info(string text) => TeleportService.Log("INFO", "[Audio] " + text);
        public static void Warn(string text) => TeleportService.Log("WARNING", "[Audio] " + text);

        // llstreamingaudio_fmodstudio.cpp Check_FMOD_Error
        public static bool Check_FMOD_Error(int result, string what)
        {
            if (result == FMOD_OK) return false;
            Warn(what + " Error: " + ErrorString(result));
            return true;
        }
    }

    /// <summary>llstreamingaudio_fmodstudio.cpp LLAudioStreamManagerFMODSTUDIO.</summary>
    internal sealed class LLAudioStreamManagerFMODSTUDIO
    {
        private readonly IntPtr mSystem;
        private readonly IntPtr mChannelGroup;
        private IntPtr mStreamChannel;
        private IntPtr mInternetStream;
        private bool mReady;
        private readonly string mInternetStreamURL;

        public LLAudioStreamManagerFMODSTUDIO(IntPtr system, IntPtr group, string url)
        {
            mSystem = system;
            mChannelGroup = group;
            mInternetStreamURL = url;

            int result = System_CreateStream(mSystem, url, FMOD_2D | FMOD_NONBLOCKING | FMOD_IGNORETAGS, out mInternetStream);
            if (result != FMOD_OK)
            {
                AudioLog.Warn("Couldn't open fmod stream, error " + ErrorString(result));
                mReady = false;
                return;
            }
            mReady = true;
        }

        public string getURL() => mInternetStreamURL;

        public IntPtr startStream()
        {
            // We need a live and opened stream before we try and play it.
            if (mInternetStream == IntPtr.Zero
                || AudioLog.Check_FMOD_Error(getOpenState(out FMOD_OPENSTATE open_state, out _, out _, out _), "FMOD::Sound::getOpenState")
                || open_state != FMOD_OPENSTATE.FMOD_OPENSTATE_READY)
            {
                AudioLog.Warn("No internet stream to start playing!");
                return IntPtr.Zero;
            }

            if (mStreamChannel != IntPtr.Zero)
                return mStreamChannel;  //Already have a channel for this stream.

            AudioLog.Check_FMOD_Error(System_PlaySound(mSystem, mInternetStream, mChannelGroup, 1, out mStreamChannel), "FMOD::System::playSound");
            return mStreamChannel;
        }

        /// <summary>Returns true if the stream was successfully stopped.</summary>
        public bool stopStream()
        {
            if (mInternetStream != IntPtr.Zero)
            {
                bool close = true;
                if (!AudioLog.Check_FMOD_Error(getOpenState(out FMOD_OPENSTATE open_state, out _, out _, out _), "FMOD::Sound::getOpenState"))
                {
                    switch (open_state)
                    {
                        case FMOD_OPENSTATE.FMOD_OPENSTATE_CONNECTING:
                            close = false;
                            break;
                        default:
                            close = true;
                            break;
                    }
                }

                if (close && !AudioLog.Check_FMOD_Error(Sound_Release(mInternetStream), "FMOD::Sound::release"))
                {
                    mStreamChannel = IntPtr.Zero;
                    mInternetStream = IntPtr.Zero;
                    return true;
                }
                return false;
            }
            return true;
        }

        public int getOpenState(out FMOD_OPENSTATE state, out uint percentbuffered, out bool starving, out bool diskbusy)
        {
            state = FMOD_OPENSTATE.FMOD_OPENSTATE_CONNECTING;
            percentbuffered = 0;
            starving = false;
            diskbusy = false;
            if (mInternetStream == IntPtr.Zero)
                return FMOD_ERR_INVALID_HANDLE;
            int result = Sound_GetOpenState(mInternetStream, out state, out percentbuffered, out int s, out int d);
            starving = s != 0;
            diskbusy = d != 0;
            AudioLog.Check_FMOD_Error(result, "FMOD::Sound::getOpenState");
            return result;
        }
    }

    /// <summary>llstreamingaudio_fmodstudio.cpp LLStreamingAudio_FMODSTUDIO (an LLStreamingAudioInterface).</summary>
    internal sealed class LLStreamingAudio_FMODSTUDIO
    {
        private readonly IntPtr mSystem;
        private LLAudioStreamManagerFMODSTUDIO mCurrentInternetStreamp;
        private readonly IntPtr mStreamGroup;
        private IntPtr mFMODInternetStreamChannelp;
        private readonly List<LLAudioStreamManagerFMODSTUDIO> mDeadStreams = new List<LLAudioStreamManagerFMODSTUDIO>();

        private string mURL = string.Empty;
        private string mPendingURL = string.Empty;
        private float mGain = 1.0f;
        // <DKO> Streamtitle display
        private JsonValue mMetadata = JsonValue.Object();
        private bool mWasAlreadyPlaying;

        /// <summary>llstreamingaudio.h mMetadataUpdateSignal (Firestorm addition).</summary>
        public event Action<JsonValue> MetadataUpdate;

        public LLStreamingAudio_FMODSTUDIO(IntPtr system)
        {
            mSystem = system;
            // Number of milliseconds of audio to buffer for the audio card.
            // Must be larger than the usual Second Life frame stutter time.
            const uint buffer_seconds = 10;     //sec
            const uint estimated_bitrate = 128; //kbit/sec
            AudioLog.Check_FMOD_Error(System_SetStreamBufferSize(mSystem, estimated_bitrate * buffer_seconds * 128/*bytes/kbit*/, FMOD_TIMEUNIT_RAWBYTES), "FMOD::System::setStreamBufferSize");

            AudioLog.Check_FMOD_Error(System_CreateChannelGroup(system, "stream", out mStreamGroup), "FMOD::System::createChannelGroup");
        }

        /// <summary>~LLStreamingAudio_FMODSTUDIO().</summary>
        public void Destroy()
        {
            stop();
            for (int i = 0; i < 100; ++i)
            {
                if (releaseDeadStreams())
                    break;
                Thread.Sleep(10);
            }
        }

        public JsonValue getCurrentMetadata() => mMetadata;
        public bool supportsAdjustableBufferSizes() => true;

        private void FireMetadata() => MetadataUpdate?.Invoke(mMetadata);

        public void start(string url)
        {
            // "stop" stream but don't clear url, etc. in case url == mInternetStreamURL
            stop();

            if (!string.IsNullOrEmpty(url))
            {
                if (mDeadStreams.Count == 0)
                {
                    AudioLog.Info("Starting internet stream: " + url);
                    mCurrentInternetStreamp = new LLAudioStreamManagerFMODSTUDIO(mSystem, mStreamGroup, url);
                    mURL = url;
                }
                else
                {
                    AudioLog.Info("Deferring stream load until buffer release: " + url);
                    mPendingURL = url;
                }
            }
            else
            {
                AudioLog.Info("Set internet stream to null");
                mURL = string.Empty;
            }
        }

        public void update()
        {
            if (!releaseDeadStreams())
            {
                return;
            }

            if (mPendingURL.Length != 0)
            {
                AudioLog.Info("Starting internet stream: " + mPendingURL);
                mCurrentInternetStreamp = new LLAudioStreamManagerFMODSTUDIO(mSystem, mStreamGroup, mPendingURL);
                mURL = mPendingURL;
                mPendingURL = string.Empty;
            }

            // Don't do anything if there are no streams playing
            if (mCurrentInternetStreamp == null)
            {
                return;
            }

            if (AudioLog.Check_FMOD_Error(mCurrentInternetStreamp.getOpenState(out FMOD_OPENSTATE open_state, out uint progress, out bool starving, out bool diskbusy), "FMOD::Sound::getOpenState"))
            {
                AudioLog.Warn("Internet stream openstate error: open_state = " + open_state + " - progress = " + progress + " - starving = " + starving + " - diskbusy = " + diskbusy);
                bool was_playing = mWasAlreadyPlaying;
                stop();
                // Try to restart previously playing stream on socket error
                if (open_state == FMOD_OPENSTATE.FMOD_OPENSTATE_ERROR && was_playing)
                {
                    AudioLog.Warn("Stream was playing before - trying to restart");
                    start(mURL);
                }
                return;
            }
            else if (open_state == FMOD_OPENSTATE.FMOD_OPENSTATE_READY)
            {
                // Stream is live

                // start the stream if it's ready
                if (mFMODInternetStreamChannelp == IntPtr.Zero &&
                    (mFMODInternetStreamChannelp = mCurrentInternetStreamp.startStream()) != IntPtr.Zero)
                {
                    // Reset volume to previously set volume
                    setGain(getGain());
                    AudioLog.Check_FMOD_Error(Channel_SetPaused(mFMODInternetStreamChannelp, 0), "FMOD::Channel::setPaused");
                    mWasAlreadyPlaying = true;
                }
            }
            else if (open_state == FMOD_OPENSTATE.FMOD_OPENSTATE_PLAYING)
            {
                if (!mWasAlreadyPlaying)
                {
                    mWasAlreadyPlaying = true;
                }
            }

            if (mFMODInternetStreamChannelp != IntPtr.Zero)
            {
                if (!AudioLog.Check_FMOD_Error(Channel_GetCurrentSound(mFMODInternetStreamChannelp, out IntPtr sound), "FMOD::Channel::getCurrentSound") && sound != IntPtr.Zero)
                {
                    if (!AudioLog.Check_FMOD_Error(Sound_GetNumTags(sound, out int tagcount, out int numtagsupdated), "FMOD::Sound::getNumTags") && numtagsupdated > 0)
                    {
                        // <DKO> Stream metadata - originally by Shyotl Khur
                        // CF: a fresh map instead of clear(), so a listener's copy stays as it was
                        mMetadata = JsonValue.Object();
                        for (int i = 0; i < tagcount; ++i)
                        {
                            if (AudioLog.Check_FMOD_Error(Sound_GetTag(sound, IntPtr.Zero, i, out FMOD_TAG tag), "FMOD::Sound::getTag"))
                                continue;

                            string tagName = Marshal.PtrToStringAnsi(tag.name) ?? string.Empty;
                            // <FS:TJ> [FIRE-36403] Sometimes tag.data is nullptr and causes a crash
                            if (tag.data == IntPtr.Zero)
                            {
                                AudioLog.Warn(tagName + ": NULL data with datalen: " + tag.datalen);
                                continue;
                            }

                            string name = tagName;
                            bool skip = false;
                            switch (tag.type)
                            {
                                case FMOD_TAGTYPE.FMOD_TAGTYPE_ID3V2:
                                    if (name == "TIT2") name = "TITLE";
                                    else if (name == "TPE1") name = "ARTIST";
                                    break;
                                case FMOD_TAGTYPE.FMOD_TAGTYPE_ASF:
                                    if (name == "Title") name = "TITLE";
                                    else if (name == "WM/AlbumArtist") name = "ARTIST";
                                    break;
                                case FMOD_TAGTYPE.FMOD_TAGTYPE_VORBISCOMMENT:
                                    if (name == "title") name = "TITLE";
                                    else if (name == "artist") name = "ARTIST";
                                    break;
                                case FMOD_TAGTYPE.FMOD_TAGTYPE_SHOUTCAST:
                                case FMOD_TAGTYPE.FMOD_TAGTYPE_ICECAST:
                                    if (name == "title") name = "TITLE";
                                    break;
                                case FMOD_TAGTYPE.FMOD_TAGTYPE_FMOD:
                                    if (name == "Sample Rate Change")
                                    {
                                        float rate = Marshal.PtrToStructure<float>(tag.data);
                                        AudioLog.Info("Stream forced changing sample rate to " + rate);
                                        Channel_SetFrequency(mFMODInternetStreamChannelp, rate);
                                    }
                                    skip = true;    // continue;
                                    break;
                            }
                            if (skip) continue;

                            switch (tag.datatype)
                            {
                                case FMOD_TAGDATATYPE.FMOD_TAGDATATYPE_INT:
                                    mMetadata.Set(name, Marshal.ReadInt32(tag.data));
                                    break;
                                case FMOD_TAGDATATYPE.FMOD_TAGDATATYPE_FLOAT:
                                    // Firestorm reads *(LLSD::Real*) (a double) from FMOD's float data; we read the float
                                    // CF-DEVIATION: reading 8 bytes from a 4-byte tag is an over-read; the float is read
                                    mMetadata.Set(name, (double)Marshal.PtrToStructure<float>(tag.data));
                                    break;
                                case FMOD_TAGDATATYPE.FMOD_TAGDATATYPE_STRING:
                                {
                                    // rawstr_to_utf8(std::string((char*)tag.data, tag.datalen))
                                    var bytes = new byte[tag.datalen];
                                    Marshal.Copy(tag.data, bytes, 0, bytes.Length);
                                    mMetadata.Set(name, Encoding.UTF8.GetString(bytes));
                                    break;
                                }
                                case FMOD_TAGDATATYPE.FMOD_TAGDATATYPE_STRING_UTF8:
                                    mMetadata.Set(name, PtrToStringUtf8(tag.data, tag.datalen));
                                    break;
                                case FMOD_TAGDATATYPE.FMOD_TAGDATATYPE_STRING_UTF16:
                                {
                                    var bytes = new byte[(tag.datalen / 2) * 2];
                                    Marshal.Copy(tag.data, bytes, 0, bytes.Length);
                                    mMetadata.Set(name, Encoding.Unicode.GetString(bytes));
                                    break;
                                }
                                case FMOD_TAGDATATYPE.FMOD_TAGDATATYPE_STRING_UTF16BE:
                                {
                                    // UTF-16 Big Endian encoded (Firestorm swaps the bytes in place, then decodes)
                                    var bytes = new byte[(tag.datalen / 2) * 2];
                                    Marshal.Copy(tag.data, bytes, 0, bytes.Length);
                                    mMetadata.Set(name, Encoding.BigEndianUnicode.GetString(bytes));
                                    break;
                                }
                            }
                        }

                        FireMetadata();
                    }

                    if (starving)
                    {
                        if (!AudioLog.Check_FMOD_Error(Channel_GetPaused(mFMODInternetStreamChannelp, out int paused), "FMOD:Channel::getPaused") && paused == 0)
                        {
                            AudioLog.Info("Stream starvation detected! Pausing stream until buffer nearly full.");
                            AudioLog.Info("  (diskbusy=" + diskbusy + ")");
                            AudioLog.Info("  (progress=" + progress + ")");
                            AudioLog.Check_FMOD_Error(Channel_SetPaused(mFMODInternetStreamChannelp, 1), "FMOD::Channel::setPaused");
                        }
                    }
                    else if (progress > 80)
                    {
                        AudioLog.Check_FMOD_Error(Channel_SetPaused(mFMODInternetStreamChannelp, 0), "FMOD::Channel::setPaused");
                    }
                }
            }
        }

        // std::string out((char*)tag.data): up to the first NUL
        private static string PtrToStringUtf8(IntPtr p, uint max)
        {
            int n = 0;
            while (n < max && Marshal.ReadByte(p, n) != 0) n++;
            if (n == max)
            {
                // no NUL inside datalen: keep reading to the terminator, as the C string read does
                while (Marshal.ReadByte(p, n) != 0) n++;
            }
            var bytes = new byte[n];
            Marshal.Copy(p, bytes, 0, n);
            return Encoding.UTF8.GetString(bytes);
        }

        public void stop()
        {
            mPendingURL = string.Empty;
            mWasAlreadyPlaying = false;

            if (mFMODInternetStreamChannelp != IntPtr.Zero)
            {
                AudioLog.Check_FMOD_Error(Channel_SetPaused(mFMODInternetStreamChannelp, 1), "FMOD::Channel::setPaused");
                AudioLog.Check_FMOD_Error(Channel_SetPriority(mFMODInternetStreamChannelp, 0), "FMOD::Channel::setPriority");
                mFMODInternetStreamChannelp = IntPtr.Zero;

                // <FS:Ansariel> Stream meta data display
                mMetadata = JsonValue.Object();
                FireMetadata();
            }

            if (mCurrentInternetStreamp != null)
            {
                AudioLog.Info("Stopping internet stream: " + mCurrentInternetStreamp.getURL());
                if (!mCurrentInternetStreamp.stopStream())
                {
                    AudioLog.Warn("Pushing stream to dead list: " + mCurrentInternetStreamp.getURL());
                    mDeadStreams.Add(mCurrentInternetStreamp);
                }
                mCurrentInternetStreamp = null;
            }
        }

        public void pause(int pauseopt)
        {
            if (pauseopt < 0)
            {
                pauseopt = mCurrentInternetStreamp != null ? 1 : 0;
            }

            if (pauseopt != 0)
            {
                if (mCurrentInternetStreamp != null)
                {
                    stop();
                }
            }
            else
            {
                start(getURL());
            }
        }

        // A stream is "playing" if it has been requested to start.  That
        // doesn't necessarily mean audio is coming out of the speakers.
        public int isPlaying()
        {
            if (mCurrentInternetStreamp != null)
                return 1; // Active and playing
            if (mURL.Length != 0 || mPendingURL.Length != 0)
                return 2; // "Paused"
            return 0;
        }

        public float getGain() => mGain;

        public string getURL() => mURL;

        public void setGain(float vol)
        {
            mGain = vol;

            if (mFMODInternetStreamChannelp != IntPtr.Zero)
            {
                vol = Math.Min(Math.Max(vol * vol, 0f), 1f); //should vol be squared here?

                AudioLog.Check_FMOD_Error(Channel_SetVolume(mFMODInternetStreamChannelp, vol), "FMOD::Channel::setVolume");
            }
        }

        public void setBufferSizes(uint streambuffertime, uint decodebuffertime)
        {
            if (AudioLog.Check_FMOD_Error(System_SetStreamBufferSize(mSystem, streambuffertime / 1000 * 128 * 128, FMOD_TIMEUNIT_RAWBYTES), "FMOD::System::setStreamBufferSize"))
                return;
            var settings = new FMOD_ADVANCEDSETTINGS();
            settings.cbSize = SizeOfAdvancedSettings;
            settings.defaultDecodeBufferSize = decodebuffertime;//ms
            AudioLog.Check_FMOD_Error(System_SetAdvancedSettings(mSystem, ref settings), "FMOD::System::setAdvancedSettings");
        }

        private bool releaseDeadStreams()
        {
            // Kill dead internet streams, if possible
            for (int i = 0; i < mDeadStreams.Count;)
            {
                if (mDeadStreams[i].stopStream())
                {
                    AudioLog.Info("Closed dead stream");
                    mDeadStreams.RemoveAt(i);
                }
                else
                {
                    i++;
                }
            }
            return mDeadStreams.Count == 0;
        }
    }
}
