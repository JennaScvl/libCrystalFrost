/*
 * libcrystalfrost - terrain decoding and patch vertex buffers.
 *
 * This library is derived from the Firestorm viewer and is licensed under
 * the GNU Lesser General Public License, version 2.1.
 */
#include "linden_common.h"

#include "cf_terrain.h"

#include <algorithm>
#include <cmath>
#include <cstring>

#include "cf_event_queue.h"
#include "libcrystalfrost.h"

#include "llbitpack.h"
#include "llregionhandle.h"
#include "patch_code.h"
#include "patch_dct.h"

namespace cf::terrain
{
    namespace
    {
        static_assert(sizeof(cf_terrain_vertex) == 40, "cf_terrain_vertex layout changed");
        static_assert(sizeof(cf_terrain_patch) == 32, "cf_terrain_patch layout changed");

        Region* findNeighbour(RegionTable& regions, const Region& region, S32 dx, S32 dy)
        {
            const S64 x = static_cast<S64>(region.originX()) + dx * static_cast<S64>(region.width);
            const S64 y = static_cast<S64>(region.originY()) + dy * static_cast<S64>(region.width);
            if (x < 0 || y < 0)
            {
                return nullptr;
            }
            auto it = regions.find(to_region_handle(static_cast<U32>(x), static_cast<U32>(y)));
            return it == regions.end() ? nullptr : it->second.get();
        }

        // Resolves patch (px, py) of `region`, possibly in a neighbour when
        // px/py fall outside 0..ppe-1, and marks it dirty.
        void markPatchDirty(RegionTable& regions, Region& region, S32 px, S32 py)
        {
            const S32 ppe = region.patchesPerEdge();
            const S32 dx = px < 0 ? -1 : (px >= ppe ? 1 : 0);
            const S32 dy = py < 0 ? -1 : (py >= ppe ? 1 : 0);
            Region* target = &region;
            if (dx != 0 || dy != 0)
            {
                target = findNeighbour(regions, region, dx, dy);
                if (!target || target->patchesPerEdge() != ppe)
                {
                    return;
                }
                px -= dx * ppe;
                py -= dy * ppe;
            }
            const size_t index = static_cast<size_t>(py) * ppe + px;
            if (index < target->patchDirty.size())
            {
                target->patchDirty[index] = 1;
                target->anyDirty = true;
            }
        }

        // A patch's vertices read heights and normals from its 8
        // neighbours, so any change dirties the whole 3x3 block.
        void markNeighbourhoodDirty(RegionTable& regions, Region& region, S32 px, S32 py)
        {
            for (S32 dy = -1; dy <= 1; ++dy)
            {
                for (S32 dx = -1; dx <= 1; ++dx)
                {
                    markPatchDirty(regions, region, px + dx, py + dy);
                }
            }
        }

        bool tryHeight(RegionTable& regions, const Region& region, S32 gx, S32 gy, F32& out)
        {
            const S32 w = static_cast<S32>(region.width);
            const S32 dx = gx < 0 ? -1 : (gx >= w ? 1 : 0);
            const S32 dy = gy < 0 ? -1 : (gy >= w ? 1 : 0);
            const Region* source = &region;
            if (dx != 0 || dy != 0)
            {
                source = findNeighbour(regions, region, dx, dy);
                if (!source || source->width != region.width)
                {
                    return false;
                }
                gx -= dx * w;
                gy -= dy * w;
            }
            const S32 ppe = source->patchesPerEdge();
            const S32 patch = (gy / TERRAIN_PATCH_GRIDS) * ppe + (gx / TERRAIN_PATCH_GRIDS);
            if (!source->patchHasData[patch])
            {
                return false;
            }
            out = source->heights[static_cast<size_t>(gx) + static_cast<size_t>(gy) * source->pitch()];
            return true;
        }

        // Height at grid (gx, gy) relative to `region`, crossing into
        // neighbours where they have data, otherwise clamped into the patch
        // being built (like LLSurfacePatch edge duplication).
        F32 sampleHeight(RegionTable& regions, const Region& region, S32 px, S32 py, S32 gx, S32 gy)
        {
            F32 h = 0.f;
            if (tryHeight(regions, region, gx, gy, h))
            {
                return h;
            }
            const S32 x0 = px * TERRAIN_PATCH_GRIDS;
            const S32 y0 = py * TERRAIN_PATCH_GRIDS;
            gx = std::clamp(gx, x0, x0 + TERRAIN_PATCH_GRIDS - 1);
            gy = std::clamp(gy, y0, y0 + TERRAIN_PATCH_GRIDS - 1);
            return region.heights[static_cast<size_t>(gx) + static_cast<size_t>(gy) * region.pitch()];
        }

        void emitPatch(RegionTable& regions, const Region& region, S32 px, S32 py)
        {
            constexpr S32 N = TERRAIN_VERTS_PER_EDGE;
            Event event;
            event.type = CF_EVENT_TERRAIN_PATCH;
            event.data.resize(sizeof(cf_terrain_patch) + sizeof(cf_terrain_vertex) * N * N);

            auto* header = reinterpret_cast<cf_terrain_patch*>(event.data.data());
            auto* vertices = reinterpret_cast<cf_terrain_vertex*>(event.data.data() + sizeof(cf_terrain_patch));
            header->region_handle = region.handle;
            header->patch_x = px;
            header->patch_y = py;
            header->patches_per_edge = region.patchesPerEdge();
            header->vertices_per_edge = N;

            // Heights for the 17x17 vertices plus a 1-grid border for normals.
            F32 h[N + 2][N + 2];
            const S32 gx0 = px * TERRAIN_PATCH_GRIDS;
            const S32 gy0 = py * TERRAIN_PATCH_GRIDS;
            for (S32 j = -1; j <= N; ++j)
            {
                for (S32 i = -1; i <= N; ++i)
                {
                    h[j + 1][i + 1] = sampleHeight(regions, region, px, py, gx0 + i, gy0 + j);
                }
            }

            const F32 inv_width = 1.f / static_cast<F32>(region.width);
            F32 min_h = h[1][1];
            F32 max_h = h[1][1];
            for (S32 j = 0; j < N; ++j)
            {
                for (S32 i = 0; i < N; ++i)
                {
                    const F32 z = h[j + 1][i + 1];
                    min_h = std::min(min_h, z);
                    max_h = std::max(max_h, z);

                    // Central differences, 1 m grid spacing. SL normal is
                    // (-dz/dx, -dz/dy, 1); Unity swaps y (up) and z (north).
                    const F32 dzdx = (h[j + 1][i + 2] - h[j + 1][i]) * 0.5f;
                    const F32 dzdy = (h[j + 2][i + 1] - h[j][i + 1]) * 0.5f;
                    F32 nx = -dzdx;
                    F32 ny = 1.f;
                    F32 nz = -dzdy;
                    const F32 inv_len = 1.f / std::sqrt(nx * nx + ny * ny + nz * nz);

                    const F32 gx = static_cast<F32>(gx0 + i);
                    const F32 gy = static_cast<F32>(gy0 + j);
                    cf_terrain_vertex& v = vertices[j * N + i];
                    v.px = gx;
                    v.py = z;
                    v.pz = gy;
                    v.nx = nx * inv_len;
                    v.ny = ny * inv_len;
                    v.nz = nz * inv_len;
                    v.u0 = gx * inv_width;
                    v.v0 = gy * inv_width;
                    v.u1 = gx;
                    v.v1 = gy;
                }
            }
            header->min_height = min_h;
            header->max_height = max_h;
            events().push(std::move(event));
        }
    }

    void decodeLand(RegionTable& regions, Region& region, U8* data, S32 size, bool large)
    {
        if (!data || size <= 0)
        {
            return;
        }
        LLBitPack bitpack(data, static_cast<U32>(size));
        LLGroupHeader goph;
        decode_patch_group_header(bitpack, &goph);
        if (goph.patch_size != TERRAIN_PATCH_GRIDS)
        {
            LL_WARNS("libcrystalfrost") << "Unsupported terrain patch size " << (S32)goph.patch_size << LL_ENDL;
            return;
        }

        LLPatchHeader ph;
        S32 patch[LARGE_PATCH_SIZE * LARGE_PATCH_SIZE];
        init_patch_decompressor(goph.patch_size);
        goph.stride = static_cast<U16>(region.pitch());
        set_group_of_patch_header(&goph);

        const S32 ppe = region.patchesPerEdge();
        while (true)
        {
            decode_patch_header(bitpack, &ph, large);
            if (ph.quant_wbits == END_OF_PATCHES)
            {
                break;
            }
            const S32 i = large ? static_cast<S32>(ph.patchids >> 16) : static_cast<S32>(ph.patchids >> 5);
            const S32 j = large ? static_cast<S32>(ph.patchids & 0xFFFF) : static_cast<S32>(ph.patchids & 0x1F);
            if (i >= ppe || j >= ppe)
            {
                LL_WARNS("libcrystalfrost") << "Invalid terrain patch id " << i << "," << j
                                         << " (patches per edge " << ppe << ")" << LL_ENDL;
                return;
            }

            decode_patch(bitpack, patch);
            F32* dest = &region.heights[static_cast<size_t>(i) * TERRAIN_PATCH_GRIDS
                                        + static_cast<size_t>(j) * TERRAIN_PATCH_GRIDS * region.pitch()];
            decompress_patch(dest, patch, &ph);

            region.patchHasData[static_cast<size_t>(j) * ppe + i] = 1;
            markNeighbourhoodDirty(regions, region, i, j);
        }
    }

    void flushDirty(RegionTable& regions)
    {
        for (auto& entry : regions)
        {
            Region& region = *entry.second;
            if (!region.anyDirty)
            {
                continue;
            }
            region.anyDirty = false;
            const S32 ppe = region.patchesPerEdge();
            for (S32 py = 0; py < ppe; ++py)
            {
                for (S32 px = 0; px < ppe; ++px)
                {
                    const size_t index = static_cast<size_t>(py) * ppe + px;
                    if (region.patchDirty[index])
                    {
                        region.patchDirty[index] = 0;
                        if (region.patchHasData[index])
                        {
                            emitPatch(regions, region, px, py);
                        }
                    }
                }
            }

            // CF_EVENT_LAND_HEIGHTS: the heights the land height lookup reads (Session::Impl::landHeight), for the
            // renderer's per-frame motion (resolveLandHeightGlobal() in interpolateLinearMotion()).
            if (!region.heights.empty())
            {
                cf_land_heights header{};
                header.handle = region.handle;
                header.width = static_cast<S32>(region.width);
                header.pitch = region.pitch();
                Event event;
                event.type = CF_EVENT_LAND_HEIGHTS;
                event.data.resize(sizeof(header) + region.heights.size() * sizeof(F32));
                std::memcpy(event.data.data(), &header, sizeof(header));
                std::memcpy(event.data.data() + sizeof(header), region.heights.data(), region.heights.size() * sizeof(F32));
                events().push(std::move(event));
            }
        }
    }

    void markNeighbourEdges(RegionTable& regions, const Region& region)
    {
        // Every patch along the region's border (one patch outside it) may
        // read heights from it; mark them in whichever neighbour owns them.
        Region& mutable_region = const_cast<Region&>(region);
        const S32 ppe = region.patchesPerEdge();
        for (S32 k = -1; k <= ppe; ++k)
        {
            markPatchDirty(regions, mutable_region, k, -1);
            markPatchDirty(regions, mutable_region, k, ppe);
            markPatchDirty(regions, mutable_region, -1, k);
            markPatchDirty(regions, mutable_region, ppe, k);
        }
    }
}
