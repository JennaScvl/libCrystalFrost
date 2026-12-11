// libcrystalfrost - the minimal FMOD Core C API the parcel music port calls (llaudio's LLAudioEngine_FMODSTUDIO and
// LLStreamingAudio_FMODSTUDIO use these through fmod.hpp). Our own declarations, not FMOD for Unity's wrapper: in
// the Unity integration the Core C API is exported from fmodstudio.dll with the FMOD5_ prefix. Struct layouts and
// enum values follow FMOD 2.03 (fmod_common.h). This is a separate FMOD Core system from FMOD for Unity's Studio
// system, created with FMOD_INIT_THREAD_UNSAFE: every call below must run on the parcel music thread.
// This library is derived from the Firestorm viewer and is licensed under the GNU Lesser General Public License,
// version 2.1.
using System;
using System.Runtime.InteropServices;
using System.Text;

namespace CrystalFrost.Runtime.Audio
{
    internal static class FmodCore
    {
        private const string Dll = "fmodstudio";

        public const uint FMOD_VERSION = 0x00020315;

        public const int FMOD_OK = 0;
        public const int FMOD_ERR_INVALID_HANDLE = 30;

        // FMOD_INITFLAGS
        public const uint FMOD_INIT_NORMAL = 0x00000000;
        public const uint FMOD_INIT_3D_RIGHTHANDED = 0x00000004;
        public const uint FMOD_INIT_PROFILE_ENABLE = 0x00010000;
        public const uint FMOD_INIT_THREAD_UNSAFE = 0x00100000;

        // FMOD_MODE
        public const uint FMOD_2D = 0x00000008;
        public const uint FMOD_NONBLOCKING = 0x00010000;
        public const uint FMOD_IGNORETAGS = 0x02000000;

        // FMOD_TIMEUNIT
        public const uint FMOD_TIMEUNIT_RAWBYTES = 0x00000008;

        // FMOD_SPEAKERMODE
        public const int FMOD_SPEAKERMODE_STEREO = 3;

        // FMOD_DSP_RESAMPLER
        public const int FMOD_DSP_RESAMPLER_LINEAR = 2;
        public const int FMOD_DSP_RESAMPLER_CUBIC = 3;
        public const int FMOD_DSP_RESAMPLER_SPLINE = 4;

        public enum FMOD_OPENSTATE
        {
            FMOD_OPENSTATE_READY,
            FMOD_OPENSTATE_LOADING,
            FMOD_OPENSTATE_ERROR,
            FMOD_OPENSTATE_CONNECTING,
            FMOD_OPENSTATE_BUFFERING,
            FMOD_OPENSTATE_SEEKING,
            FMOD_OPENSTATE_PLAYING,
            FMOD_OPENSTATE_SETPOSITION,
        }

        public enum FMOD_TAGTYPE
        {
            FMOD_TAGTYPE_UNKNOWN,
            FMOD_TAGTYPE_ID3V1,
            FMOD_TAGTYPE_ID3V2,
            FMOD_TAGTYPE_VORBISCOMMENT,
            FMOD_TAGTYPE_SHOUTCAST,
            FMOD_TAGTYPE_ICECAST,
            FMOD_TAGTYPE_ASF,
            FMOD_TAGTYPE_MIDI,
            FMOD_TAGTYPE_PLAYLIST,
            FMOD_TAGTYPE_FMOD,
            FMOD_TAGTYPE_USER,
        }

        public enum FMOD_TAGDATATYPE
        {
            FMOD_TAGDATATYPE_BINARY,
            FMOD_TAGDATATYPE_INT,
            FMOD_TAGDATATYPE_FLOAT,
            FMOD_TAGDATATYPE_STRING,
            FMOD_TAGDATATYPE_STRING_UTF16,
            FMOD_TAGDATATYPE_STRING_UTF16BE,
            FMOD_TAGDATATYPE_STRING_UTF8,
        }

        [StructLayout(LayoutKind.Sequential)]
        public struct FMOD_TAG
        {
            public FMOD_TAGTYPE type;
            public FMOD_TAGDATATYPE datatype;
            public IntPtr name;         // char*
            public IntPtr data;
            public uint datalen;
            public int updated;         // FMOD_BOOL
        }

        [StructLayout(LayoutKind.Sequential)]
        public struct FMOD_ADVANCEDSETTINGS
        {
            public int cbSize;
            public int maxMPEGCodecs;
            public int maxADPCMCodecs;
            public int maxXMACodecs;
            public int maxVorbisCodecs;
            public int maxAT9Codecs;
            public int maxFADPCMCodecs;
            public int maxOpusCodecs;
            public int ASIONumChannels;
            public IntPtr ASIOChannelList;
            public IntPtr ASIOSpeakerList;
            public float vol0virtualvol;
            public uint defaultDecodeBufferSize;
            public ushort profilePort;
            public uint geometryMaxFadeTime;
            public float distanceFilterCenterFreq;
            public int reverb3Dinstance;
            public int DSPBufferPoolSize;
            public int resamplerMethod;     // FMOD_DSP_RESAMPLER
            public uint randomSeed;
            public int maxConvolutionThreads;
            public int maxSpatialObjects;
        }

        public static int SizeOfAdvancedSettings => Marshal.SizeOf(typeof(FMOD_ADVANCEDSETTINGS));

        [DllImport(Dll, EntryPoint = "FMOD5_System_Create")]
        public static extern int System_Create(out IntPtr system, uint headerversion);
        [DllImport(Dll, EntryPoint = "FMOD5_System_Release")]
        public static extern int System_Release(IntPtr system);
        [DllImport(Dll, EntryPoint = "FMOD5_System_GetVersion")]
        public static extern int System_GetVersion(IntPtr system, out uint version, out uint buildnumber);
        [DllImport(Dll, EntryPoint = "FMOD5_System_SetSoftwareChannels")]
        public static extern int System_SetSoftwareChannels(IntPtr system, int numsoftwarechannels);
        [DllImport(Dll, EntryPoint = "FMOD5_System_SetSoftwareFormat")]
        public static extern int System_SetSoftwareFormat(IntPtr system, int samplerate, int speakermode, int numrawspeakers);
        [DllImport(Dll, EntryPoint = "FMOD5_System_SetAdvancedSettings")]
        public static extern int System_SetAdvancedSettings(IntPtr system, ref FMOD_ADVANCEDSETTINGS settings);
        [DllImport(Dll, EntryPoint = "FMOD5_System_Init")]
        public static extern int System_Init(IntPtr system, int maxchannels, uint flags, IntPtr extradriverdata);
        [DllImport(Dll, EntryPoint = "FMOD5_System_Update")]
        public static extern int System_Update(IntPtr system);
        [DllImport(Dll, EntryPoint = "FMOD5_System_SetStreamBufferSize")]
        public static extern int System_SetStreamBufferSize(IntPtr system, uint filebuffersize, uint filebuffersizetype);
        [DllImport(Dll, EntryPoint = "FMOD5_System_CreateChannelGroup")]
        private static extern int System_CreateChannelGroup(IntPtr system, byte[] name, out IntPtr channelgroup);
        [DllImport(Dll, EntryPoint = "FMOD5_System_GetMasterChannelGroup")]
        public static extern int System_GetMasterChannelGroup(IntPtr system, out IntPtr channelgroup);
        [DllImport(Dll, EntryPoint = "FMOD5_System_CreateStream")]
        private static extern int System_CreateStream(IntPtr system, byte[] name_or_data, uint mode, IntPtr exinfo, out IntPtr sound);
        [DllImport(Dll, EntryPoint = "FMOD5_System_PlaySound")]
        public static extern int System_PlaySound(IntPtr system, IntPtr sound, IntPtr channelgroup, int paused, out IntPtr channel);

        [DllImport(Dll, EntryPoint = "FMOD5_Sound_Release")]
        public static extern int Sound_Release(IntPtr sound);
        [DllImport(Dll, EntryPoint = "FMOD5_Sound_GetOpenState")]
        public static extern int Sound_GetOpenState(IntPtr sound, out FMOD_OPENSTATE openstate, out uint percentbuffered, out int starving, out int diskbusy);
        [DllImport(Dll, EntryPoint = "FMOD5_Sound_GetNumTags")]
        public static extern int Sound_GetNumTags(IntPtr sound, out int numtags, out int numtagsupdated);
        [DllImport(Dll, EntryPoint = "FMOD5_Sound_GetTag")]
        public static extern int Sound_GetTag(IntPtr sound, IntPtr name, int index, out FMOD_TAG tag);

        [DllImport(Dll, EntryPoint = "FMOD5_Channel_SetPaused")]
        public static extern int Channel_SetPaused(IntPtr channel, int paused);
        [DllImport(Dll, EntryPoint = "FMOD5_Channel_GetPaused")]
        public static extern int Channel_GetPaused(IntPtr channel, out int paused);
        [DllImport(Dll, EntryPoint = "FMOD5_Channel_SetVolume")]
        public static extern int Channel_SetVolume(IntPtr channel, float volume);
        [DllImport(Dll, EntryPoint = "FMOD5_Channel_SetPriority")]
        public static extern int Channel_SetPriority(IntPtr channel, int priority);
        [DllImport(Dll, EntryPoint = "FMOD5_Channel_SetFrequency")]
        public static extern int Channel_SetFrequency(IntPtr channel, float frequency);
        [DllImport(Dll, EntryPoint = "FMOD5_Channel_GetCurrentSound")]
        public static extern int Channel_GetCurrentSound(IntPtr channel, out IntPtr sound);

        [DllImport(Dll, EntryPoint = "FMOD5_ChannelGroup_SetVolume")]
        public static extern int ChannelGroup_SetVolume(IntPtr channelgroup, float volume);

        private static byte[] Z(string s)
        {
            int n = Encoding.UTF8.GetByteCount(s);
            var b = new byte[n + 1];
            Encoding.UTF8.GetBytes(s, 0, s.Length, b, 0);
            return b;
        }

        public static int System_CreateChannelGroup(IntPtr system, string name, out IntPtr channelgroup) =>
            System_CreateChannelGroup(system, Z(name), out channelgroup);

        public static int System_CreateStream(IntPtr system, string url, uint mode, out IntPtr sound) =>
            System_CreateStream(system, Z(url), mode, IntPtr.Zero, out sound);

        /// <summary>FMOD_ErrorString, reduced to the code (fmod_errors.h is not ported).</summary>
        public static string ErrorString(int result) => "FMOD_RESULT " + result;
    }
}
