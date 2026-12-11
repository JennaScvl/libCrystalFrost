/*
 * libcrystalfrost - renderer camera hooks for the ported classes.
 *
 * With cf_set_camera_control(2) the renderer runs Firestorm's camera itself (LLAgentCamera, LLFollowCam, the
 * agent's facing, the camera and mouselook tools' mouse handling) and the library mirrors it (see "Renderer
 * camera" in include/libcrystalfrost.h and client/cf_camera_mirror.h). The ported input paths that turn the agent
 * or move the camera ask active() and leave that to the renderer; LLViewerInput reports its key bindings.
 *
 * Network thread only. Implemented in client/cf_camera_mirror.cpp.
 *
 * This library is derived from the Firestorm viewer and is licensed under
 * the GNU Lesser General Public License, version 2.1.
 */
#pragma once

namespace cf
{
    // The accessor client/cf_camera_mirror.cpp uses for the private camera state of LLAgentCamera, LLAgent and
    // LLFollowCamMgr (their headers befriend it).
    struct CameraMirrorAccess;

    namespace renderer_camera
    {
        // True while the renderer runs the camera (cf_set_camera_control(2)), as of this library frame.
        bool active();

        // LLViewerInput loaded or reset its key bindings (CF_EVENT_KEY_BINDINGS is sent at the frame's end).
        void keyBindingsChanged();
    }
}
