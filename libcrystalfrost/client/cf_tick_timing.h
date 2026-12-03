/*
 * libcrystalfrost - where the library frame's time goes
 *
 * The library thread's frame (Session::frameLoop: the renderer's commands, Impl::tick(), the camera
 * mirror, the sleep) is split into phases timed with the high-resolution clock. Once a second a
 * one-line summary (per phase: average and worst ms per frame) goes to the renderer as
 * CF_EVENT_LIBRARY_TIMING; a frame slower than SLOW_FRAME_MS writes its own breakdown to the log.
 * Library thread only (no locks): the summary text is published by the event.
 *
 * This library is derived from the Firestorm viewer and is licensed under
 * the GNU Lesser General Public License, version 2.1.
 */
#pragma once

#include <string>

namespace cf::tick_timing
{
    enum Phase
    {
        COMMANDS,
        CAMERA_MIRROR,
        COROUTINES,
        MAINLOOP,
        INPUT,
        FRAME_TIMERS,
        AGENT_UPDATE,
        NETWORK,
        CALLBACKS,
        AGENT,
        OBJECTS,
        REGIONS,
        CAMERA,
        UI_UPDATE,
        PICK,
        GEOMETRY,
        CULL,
        SKY,
        OCCLUSION,
        EMIT,
        UI_DRAW,
        FETCHER,
        MESH_REPO,
        TERRAIN,
        SLEEP,
        PHASE_COUNT
    };

    void begin(Phase phase);
    void end();
    void endFrame();
    const std::string& lastSummary();

    struct Scope
    {
        explicit Scope(Phase phase) { begin(phase); }
        ~Scope() { end(); }
        Scope(const Scope&) = delete;
        Scope& operator=(const Scope&) = delete;
    };
}
