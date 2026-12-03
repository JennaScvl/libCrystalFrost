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
    struct CameraMirrorAccess;

    namespace renderer_camera
    {
        bool active();

        void keyBindingsChanged();
    }
}
