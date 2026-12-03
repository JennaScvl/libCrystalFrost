/*
 * libcrystalfrost - the library's memory counters for the renderer's debug overlay (cf_memory_get_stats).
 *
 * The library thread gathers the counters Firestorm already keeps (images, objects, avatars) plus the CPU vertex
 * buffers (cf_llvertexbuffer.cpp) and the process totals, once a second, and publishes them through a
 * cf::LatestValue. Unity's main thread reads the newest snapshot without waiting.
 *
 * This library is derived from the Firestorm viewer and is licensed under
 * the GNU Lesser General Public License, version 2.1.
 */
#pragma once

#include <cstdint>

#include "libcrystalfrost.h"

namespace cf::memory_stats
{
    void addVertexBuffer(int64_t bytes, int32_t buffers);

    void tick(uint64_t texture_emitted_bytes, int32_t texture_entries);

    int32_t get(cf_memory_stats* out);
}
