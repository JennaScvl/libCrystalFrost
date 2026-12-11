/**
 * libcrystalfrost: the library's memory counters for the renderer (see cf_memory_stats.h).
 *
 * This library is derived from the Firestorm viewer and is licensed under
 * the GNU Lesser General Public License, version 2.1.
 */
#include "llviewerprecompiledheaders.h"

#include "cf_memory_stats.h"

#include <atomic>
#include <chrono>
#include <cstdint>

#include "cf_latest.h"

#include <unordered_set>
#include <vector>

#include "llcharacter.h"
#include "llimage.h"
#include "llviewerobject.h"
#include "llviewerobjectlist.h"
#include "llvolume.h"
#include "llvolumeoctree.h"
#include "llworld.h"

#if LL_WINDOWS
#include <psapi.h>
#include <dxgi1_4.h>
#endif

namespace
{
    std::atomic<int64_t> sVertexBytes{ 0 };
    std::atomic<int32_t> sVertexBuffers{ 0 };

    cf::LatestValue<cf_memory_stats> sPublished;
    uint32_t sSerial = 0;
    std::chrono::steady_clock::time_point sLast{};
    // When the renderer last asked (get(), any thread; steady_clock ticks). Gathering walks every process heap under
    // its lock (HeapSummary), which stalls every thread that allocates, so it only runs while someone is reading.
    std::atomic<int64_t> sLastRequest{ INT64_MIN };

    // llvolume.cpp resizeVertices() / resizeIndices() / allocateTangents() / allocateWeights(): the face's blocks.
    uint64_t face_bytes(const LLVolumeFace& face)
    {
        const uint64_t verts = (uint64_t)face.mNumAllocatedVertices;
        uint64_t bytes = sizeof(LLVector4a) * 2 * verts + (((verts * sizeof(LLVector2)) + 0xF) & ~0xFull);
        if (face.mTangents)
        {
            bytes += sizeof(LLVector4a) * verts;
        }
        if (face.mWeights)
        {
            bytes += sizeof(LLVector4a) * verts;
        }
        if (face.mIndices)
        {
            bytes += (((uint64_t)face.mNumIndices * sizeof(U16)) + 0xF) & ~0xFull;
        }
        return bytes;
    }

    void volume_memory(cf_memory_stats& out)
    {
        static std::unordered_set<const LLVolume*> seen;
        seen.clear();
        const S32 count = gObjectList.getNumObjects();
        for (S32 i = 0; i < count; ++i)
        {
            LLViewerObject* object = gObjectList.getObject(i);
            const LLVolume* volume = object ? object->getVolume() : nullptr;
            if (!volume || !seen.insert(volume).second)
            {
                continue;
            }
            ++out.volume_count;
            const S32 faces = volume->getNumVolumeFaces();
            out.volume_face_count += faces;
            for (S32 f = 0; f < faces; ++f)
            {
                const LLVolumeFace& face = volume->getVolumeFace(f);
                out.volume_geometry_bytes += face_bytes(face);
                if (face.getOctree())
                {
                    // one LLVolumeTriangle per triangle, plus about a node pointer and an element slot each
                    out.volume_octree_bytes += (uint64_t)(face.mNumIndices / 3) * (sizeof(LLVolumeTriangle) + 32);
                }
            }
        }
    }

#if LL_WINDOWS
    void heap_memory(cf_memory_stats& out)
    {
        HANDLE heaps[256];
        const DWORD n = GetProcessHeaps(256, heaps);
        for (DWORD i = 0; i < n && i < 256; ++i)
        {
            HEAP_SUMMARY summary{};
            summary.cb = sizeof(summary);
            if (HeapSummary(heaps[i], 0, &summary))
            {
                out.heap_committed += summary.cbCommitted;
                out.heap_allocated += summary.cbAllocated;
            }
        }
    }

    void gpu_memory(cf_memory_stats& out)
    {
        static std::vector<IDXGIAdapter3*> adapters;
        static bool looked = false;
        if (!looked)
        {
            looked = true;
            using CreateFactoryFn = HRESULT(WINAPI*)(REFIID, void**);
            HMODULE dxgi = LoadLibraryW(L"dxgi.dll");   // stays loaded
            auto create = dxgi ? reinterpret_cast<CreateFactoryFn>(GetProcAddress(dxgi, "CreateDXGIFactory1")) : nullptr;
            IDXGIFactory1* factory = nullptr;
            if (create && SUCCEEDED(create(__uuidof(IDXGIFactory1), (void**)&factory)) && factory)
            {
                IDXGIAdapter1* adapter = nullptr;
                for (UINT i = 0; factory->EnumAdapters1(i, &adapter) != DXGI_ERROR_NOT_FOUND; ++i)
                {
                    IDXGIAdapter3* adapter3 = nullptr;
                    if (SUCCEEDED(adapter->QueryInterface(__uuidof(IDXGIAdapter3), (void**)&adapter3)) && adapter3)
                    {
                        adapters.push_back(adapter3);
                    }
                    adapter->Release();
                }
                factory->Release();
            }
        }
        for (IDXGIAdapter3* adapter : adapters)
        {
            DXGI_QUERY_VIDEO_MEMORY_INFO info{};
            if (SUCCEEDED(adapter->QueryVideoMemoryInfo(0, DXGI_MEMORY_SEGMENT_GROUP_LOCAL, &info)))
            {
                out.gpu_local_bytes += info.CurrentUsage;
            }
            if (SUCCEEDED(adapter->QueryVideoMemoryInfo(0, DXGI_MEMORY_SEGMENT_GROUP_NON_LOCAL, &info)))
            {
                out.gpu_nonlocal_bytes += info.CurrentUsage;
            }
        }
    }
#endif

    void process_memory(cf_memory_stats& out)
    {
#if LL_WINDOWS
        heap_memory(out);
        gpu_memory(out);
        PROCESS_MEMORY_COUNTERS_EX counters{};
        counters.cb = sizeof(counters);
        if (GetProcessMemoryInfo(GetCurrentProcess(), (PROCESS_MEMORY_COUNTERS*)&counters, sizeof(counters)))
        {
            out.process_private_bytes = counters.PrivateUsage;
            out.process_working_set = counters.WorkingSetSize;
        }
#endif
    }
}

void cf::memory_stats::addVertexBuffer(int64_t bytes, int32_t buffers)
{
    sVertexBytes.fetch_add(bytes, std::memory_order_relaxed);
    sVertexBuffers.fetch_add(buffers, std::memory_order_relaxed);
}

void cf::memory_stats::tick(uint64_t texture_emitted_bytes, int32_t texture_entries)
{
    const auto now = std::chrono::steady_clock::now();
    const int64_t asked = sLastRequest.load(std::memory_order_relaxed);
    if (asked == INT64_MIN || now - std::chrono::steady_clock::time_point(std::chrono::steady_clock::duration(asked))
                                  > std::chrono::seconds(3))
    {
        return;     // nobody is reading the stats
    }
    if (sSerial != 0 && now - sLast < std::chrono::seconds(1))
    {
        return;
    }
    sLast = now;

    // The writer's slot holds an older snapshot: every field is rewritten.
    cf_memory_stats& s = sPublished.back();
    s = cf_memory_stats{};
    process_memory(s);
    const int64_t vertex_bytes = sVertexBytes.load(std::memory_order_relaxed);
    s.vertex_buffer_bytes = vertex_bytes > 0 ? (uint64_t)vertex_bytes : 0;
    s.vertex_buffer_count = sVertexBuffers.load(std::memory_order_relaxed);
    // Updated by the decode threads without synchronization: a close enough reading for a stat.
    s.formatted_image_bytes = (uint64_t)(uint32_t)LLImageFormatted::sGlobalFormattedMemory;
    s.raw_image_count = LLImageRaw::sRawImageCount;
    s.texture_emitted_bytes = texture_emitted_bytes;
    s.texture_entries = texture_entries;
    s.object_count = gObjectList.getNumObjects();
    s.avatar_count = (int32_t)LLCharacter::sInstances.size();
    volume_memory(s);
    s.region_count = LLWorld::instanceExists() ? (int32_t)LLWorld::getInstance()->getRegionList().size() : 0;
    s.serial = ++sSerial;
    sPublished.publish();
}

int32_t cf::memory_stats::get(cf_memory_stats* out)
{
    if (!out)
    {
        return 0;
    }
    sLastRequest.store(std::chrono::steady_clock::now().time_since_epoch().count(), std::memory_order_relaxed);
    const cf_memory_stats* fresh = sPublished.acquire();
    const cf_memory_stats& reader = fresh ? *fresh : *sPublished.current();
    if (reader.serial == 0)
    {
        return 0;
    }
    *out = reader;
    return 1;
}
