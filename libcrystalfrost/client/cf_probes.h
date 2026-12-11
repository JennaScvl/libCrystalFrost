/**
 * libcrystalfrost: the reflection probes for the renderer (cf_probe_get_frame).
 *
 * Firestorm's LLReflectionMapManager (port/llreflectionmapmanager.cpp) places and schedules the probes; Firestorm
 * captures them with cube snapshots and its deferred shaders read the manager's ReflectionProbeData. Here the
 * renderer captures them (a probe's render serial bumps when the manager starts a full update of it) and reads the
 * same data. Network thread: update() once a frame where llappviewer.cpp updates the manager (after display),
 * publish() where the deferred render would update the uniforms. getFrame(): any one reader thread.
 *
 * This library is derived from the Firestorm viewer and is licensed under
 * the GNU Lesser General Public License, version 2.1.
 */
#pragma once

#include "libcrystalfrost.h"

namespace cf::probes
{
    // llsurface.cpp LLSurface::idleUpdate(): the regions' terrain / water probes (full: the terrain changed), then
    // llappviewer.cpp: gPipeline.mReflectionMapManager.update() (STATE_STARTED only)
    void update(bool terrain_changed_any);

    // pipeline.cpp renderDeferredLighting(): mReflectionMapManager.updateUniforms() with gGLModelView = the world
    // camera's modelview (LLViewerCamera::setPerspective()), then publishes the probes and the data
    void publish();

    // Session ended
    void reset();

    int32_t getFrame(cf_probe_frame* out, uint32_t have_serial);
}
