/*
 * libcrystalfrost - the renderer camera (cf_set_camera_control(2); "Renderer camera" in include/libcrystalfrost.h).
 *
 * The renderer runs Firestorm's camera itself every one of its frames; the library mirrors it and never makes the
 * renderer wait:
 *
 *   - setState() (the renderer's thread): its camera after its frame, handed over through a wait-free triple
 *     buffer (cf::LatestValue).
 *   - beginFrame() (network thread, before the frame's commands and tick): adopts the newest state's CONTINUOUS
 *     and MIXED fields and the DISCRETE fields the renderer changed into gAgentCamera, gAgent.mFrameAgent,
 *     LLViewerCamera and the settings, runs the non-camera parts of the renderer's mode changes and resetView()s,
 *     ORs its control flags into the next AgentUpdate, and keeps a copy of the result (never echoed back). When
 *     mode 2 starts it sends the full state, the world facts, the key bindings and the follow cams at once.
 *   - updateTransitions() (in place of gAgentCamera.updateCamera()): the parts of updateCamera() that are not the
 *     camera (attachment visibility, the customize look-at, the travel stat, the mouselook pelvis).
 *   - endFrame() (after the tick): compares the library's camera with that copy and reports what library code
 *     changed (CF_EVENT_CAMERA_STATE), and sends CF_EVENT_CAMERA_WORLD, CF_EVENT_FOLLOW_CAM and
 *     CF_EVENT_KEY_BINDINGS when they change.
 *   - pick() (network thread, a posted command): cf_camera_pick's alt-click focus pick, with the renderer's camera
 *     for that frame; answers once (CF_EVENT_CAMERA_PICK) and sets no focus.
 *
 * The ported input paths that would turn the agent or move the camera ask cf::renderer_camera::active()
 * (port/cf_renderer_camera.h) and leave that to the renderer.
 *
 * This library is derived from the Firestorm viewer and is licensed under
 * the GNU Lesser General Public License, version 2.1.
 */
#pragma once

#include <cstdint>
#include <functional>

#include "libcrystalfrost.h"

namespace cf
{
    class RenderEmitter;

    namespace camera_mirror
    {
        // Any thread: cf_set_camera_control (0 Firestorm's camera, 1 the renderer's free camera, 2 the renderer
        // runs Firestorm's camera). The network thread takes it up at its next beginFrame().
        void    requestMode(int32_t mode);

        // One writer thread at a time (the renderer's): cf_set_camera_state. Never blocks.
        void    setState(const cf_camera_state& state);

        // Network thread.
        int32_t mode();                 // as of this library frame
        void    beginFrame(const RenderEmitter& emitter, float autopilot_yaw_rate);
        void    updateTransitions();
        void    endFrame(const RenderEmitter& emitter, float autopilot_yaw_rate);
        void    pick(const cf_camera_pick_request& request,
                     const std::function<void(const cf_camera_pick_result&)>& answer);
    }
}
