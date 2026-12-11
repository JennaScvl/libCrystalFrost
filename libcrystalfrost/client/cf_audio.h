/*
 * libcrystalfrost - in-world sounds for the renderer (CF_EVENT_SOUND_BUFFER, CF_EVENT_SOUND_BUFFER_RELEASED,
 * CF_EVENT_SOUNDS; see "Sounds" in libcrystalfrost.h).
 *
 * Firestorm's audio engine runs in the library unchanged (indra/llaudio: LLAudioEngine, its sources, data, decode
 * manager and the priority-based channel allocation). This is its back end, in place of the OpenAL / FMOD ones:
 * - a buffer (LLAudioBufferUnity) is a decoded sound handed to the renderer once, as CF_EVENT_SOUND_BUFFER, and
 *   released with CF_EVENT_SOUND_BUFFER_RELEASED when the engine flushes it;
 * - a channel (LLAudioChannelUnity) is one of the engine's LL_MAX_AUDIO_CHANNELS voices. It keeps its own playback
 *   clock (when it started, the buffer's length), so isPlaying() and the loop detection the engine's queueing and
 *   syncing rely on are answered in the library without asking the renderer;
 * - at the end of each engine idle the voices that play, with the listener, go out as CF_EVENT_SOUNDS when they
 *   changed. The renderer plays them; it never answers.
 *
 * Network thread only.
 *
 * This library is derived from the Firestorm viewer and is licensed under
 * the GNU Lesser General Public License, version 2.1.
 */
#pragma once

#include <string>

class LLUUID;

namespace cf
{
    namespace audio
    {
        // llstartup.cpp STATE_FIRST: the audio engine (gAudiop), once per process (NoAudio leaves it NULL).
        void create();
        // llappviewer.cpp LLAppViewer::cleanup(): gAudiop->shutdown(), delete gAudiop.
        void destroy();
        // llvieweraudio.cpp init_audio() (STATE_WORLD_INIT): the listener and the UI sound preloads.
        void initAudio();
        // llappviewer.cpp idle(), "audio update": the volumes, the listener, gAudiop->idle() (which publishes).
        void idle();
        // Logout: the sources of the old session go (their objects are gone), the renderer stops what plays.
        void reset();

        // UI sounds are played by the renderer, not the audio engine (llui's audio callbacks, client/cf_ui.cpp):
        // CF_EVENT_UI_SOUND code 0 with the gain Firestorm's engine would have used.
        void uiSound(const LLUUID& id, bool deferred);
        // init_audio's preloads: CF_EVENT_UI_SOUND code 2, so the renderer fetches and keeps them.
        void uiSoundPreload(const LLUUID& id);
        // cf_request_ui_sound(), any thread: queued; idle() fetches, decodes and answers CF_EVENT_UI_SOUND_DATA.
        void requestUiSound(const char* uuid);
    }
}

// llvieweraudio.h, verbatim (the parts that are ported)
void init_audio();
void audio_update_volume(bool force_update = true);
void audio_update_listener();
void audio_update_wind(bool force_update = true);
