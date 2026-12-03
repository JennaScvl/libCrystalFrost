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
    void update(bool terrain_changed_any);

    void publish();

    void reset();

    int32_t getFrame(cf_probe_frame* out, uint32_t have_serial);
}
