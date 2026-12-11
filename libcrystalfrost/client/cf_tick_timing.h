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
        COMMANDS,       // the renderer's queued commands (UI input, picks, login...)
        CAMERA_MIRROR,  // camera_mirror::beginFrame / endFrame
        COROUTINES,     // the "mainloop" pump post + llcoro::suspend (coroutines, llcorehttp)
        MAINLOOP,       // the mainloop WorkQueue slice
        INPUT,          // settings bridge, keyboard / mouse scan
        FRAME_TIMERS,   // idle(): frame timers, startup
        AGENT_UPDATE,   // idle(): autopilot, send_agent_update
        NETWORK,        // idle(): idleNameCache, the message loop (object updates run here), acks, xfers
        CALLBACKS,      // idle(): requestCacheMisses, gIdleCallbacks, inventory / tracker observers
        AGENT,          // idle(): deselect, updateAgentPosition
        OBJECTS,        // idle(): gObjectList.update + dead object cleanup
        REGIONS,        // idle(): updateRegions, gPipeline.updateMove
        CAMERA,         // idle(): updateCamera, updateApparentAngles
        UI_UPDATE,      // ui::update
        PICK,           // display(): performPick
        GEOMETRY,       // display(): createObjects, processPartitionQ, updateGeom, updateGL
        CULL,           // display(): occlusion answers, camera, environment, updateCull, stateSort
        SKY,            // display(): updateSky, calcNearbyLights, sky_draw, probes publish
        OCCLUSION,      // display(): doOcclusion, GLTF flush, HUD zoom
        EMIT,           // display(): the render bridge's flush, emitCamera, probes update
        UI_DRAW,        // ui::draw + ui::bridge::tick
        FETCHER,        // the texture fetcher
        MESH_REPO,      // gMeshRepo.update
        TERRAIN,        // terrain materials + terrain bakes
        SLEEP,          // the frame loop's sleep
        PHASE_COUNT
    };

    // Library thread. Starts timing `phase` and ends the phase that was running (if any).
    void begin(Phase phase);
    // Library thread. Ends the running phase; the time until the next begin() counts as "other".
    void end();
    // Library thread, once at the end of each library frame (after the sleep).
    void endFrame();
    // Library thread. The last one-second summary ("" before the first).
    const std::string& lastSummary();

    // Times one phase for the scope, then ends it.
    struct Scope
    {
        explicit Scope(Phase phase) { begin(phase); }
        ~Scope() { end(); }
        Scope(const Scope&) = delete;
        Scope& operator=(const Scope&) = delete;
    };
}
