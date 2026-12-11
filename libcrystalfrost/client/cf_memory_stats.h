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
    // Any thread: an LLVertexBuffer's storage grew (bytes > 0) or shrank (bytes < 0). `buffers` likewise.
    void addVertexBuffer(int64_t bytes, int32_t buffers);

    // Library thread, every frame: publishes a snapshot when a second has passed since the last one.
    void tick(uint64_t texture_emitted_bytes, int32_t texture_entries);

    // One reader thread (Unity's main thread). Copies the newest snapshot into *out and returns 1, or 0 before the
    // first one.
    int32_t get(cf_memory_stats* out);
}
