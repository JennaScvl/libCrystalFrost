/*
 * libcrystalfrost - voice for the renderer (cf_voice_command, cf_voice_get_state, CF_EVENT_VOICE_STATUS,
 * CF_EVENT_VOICE_DEVICES, CF_EVENT_VOICE_PARTICIPANT; see "Voice" in libcrystalfrost.h).
 *
 * Firestorm's voice client (port/llvoiceclient.cpp, port/llvoicewebrtc.cpp) does the voice. This is the crossing to
 * the renderer only:
 * - apply() carries out a queued cf_voice_command on the network thread (Session::voiceCommand() posts it), mostly
 *   by setting the gSavedSettings Firestorm's Preferences set, so the voice client takes them up as it does there;
 * - idle(), once per library frame after the voice client and audio ran, sends the status changes its
 *   LLVoiceClientStatusObserver saw, the device lists and participants when they changed, and publishes the state
 *   snapshot (cf::LatestValue) when anything in it changed;
 * - getState() is the renderer's wait-free read of that snapshot (any one reader thread).
 *
 * This library is derived from the Firestorm viewer and is licensed under
 * the GNU Lesser General Public License, version 2.1.
 */
#pragma once

#include <string>

#include "libcrystalfrost.h"

namespace cf
{
    namespace voice
    {
        struct Command
        {
            int32_t     op = 0;
            float       value = 0.f;
            uint8_t     id[16] = {};
            std::string text;
        };

        bool validOp(int32_t op);

        void apply(const Command& command);
        void idle();
        void shutdown();
        bool micMutedByRenderer();

        int32_t getState(cf_voice_state* out, cf_voice_participant* participants, int32_t capacity,
                         uint32_t have_serial);
    }
}
