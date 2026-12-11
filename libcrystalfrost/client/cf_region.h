/*
 * libcrystalfrost - per-region state (agent region and neighbours).
 *
 * Headless counterpart of the parts of newview's LLViewerRegion and
 * LLSurface a renderer needs.
 *
 * This library is derived from the Firestorm viewer and is licensed under
 * the GNU Lesser General Public License, version 2.1.
 */
#pragma once

#include <array>
#include <map>
#include <memory>
#include <string>
#include <vector>

#include "cf_composition.h"

#include "lleventpoll.h"
#include "llhost.h"
#include "llsd.h"
#include "lltimer.h"
#include "lluuid.h"

namespace LLCoreHttpUtil
{
    class HttpCoroutineAdapter;
}
class LLViewerRegion;

namespace cf
{
    // Grids (metres) per terrain patch edge, as WORLD_PATCH_SIZE in newview.
    constexpr S32 TERRAIN_PATCH_GRIDS = 16;
    constexpr S32 TERRAIN_VERTS_PER_EDGE = TERRAIN_PATCH_GRIDS + 1;

    struct Region
    {
        U64         handle = 0;          // global (x << 32 | y), metres
        LLHost      host;
        U32         width = 256;         // metres per edge (square regions)
        bool        isAgent = false;
        bool        handshakeDone = false;
        std::string name;
        F32         waterHeight = 20.f;

        std::string seedCap;
        LLSD        caps;

        // The ported object layer's region (created and listed by LLWorld::addRegion(), deleted by
        // LLWorld::removeRegion()). Owned by LLWorld while listed.
        LLViewerRegion* viewerRegion = nullptr;
        // llviewerregion.cpp: LLViewerRegionImpl::mEventPoll, created when the EventQueueGet capability arrives
        // (LLViewerRegion::setCapability) and deleted with the region; deleting it stops the poll.
        std::unique_ptr<LLEventPoll> eventPoll;

        // Terrain heights, (width+1)^2 floats, index x + y*(width+1),
        // x east, y north, 1 m per grid. Column/row `width` are unused here:
        // edges are resolved from neighbour regions when building vertices.
        std::vector<F32> heights;
        std::vector<U8>  patchHasData;
        std::vector<U8>  patchDirty;
        bool             anyDirty = false;

        // Legacy terrain texturing (RegionHandshake).
        std::array<LLUUID, 4>   detailTextures;
        composition::Params     compositionParams;
        bool                    compositionParamsReady = false;
        bool                    compositionDirty = false;
        LLTimer                 terrainChanged;   // debounce mask bakes
        bool                    probesDirty = false; // LLSurface::idleUpdate(): patches changed, place the region's probes again

        U32 originX() const { return static_cast<U32>(handle >> 32); }
        U32 originY() const { return static_cast<U32>(handle & 0xFFFFFFFFu); }
        S32 patchesPerEdge() const { return static_cast<S32>(width) / TERRAIN_PATCH_GRIDS; }
        S32 pitch() const { return static_cast<S32>(width) + 1; }

        void initTerrain()
        {
            const S32 ppe = patchesPerEdge();
            heights.assign(static_cast<size_t>(pitch()) * pitch(), 0.f);
            patchHasData.assign(static_cast<size_t>(ppe) * ppe, 0);
            patchDirty.assign(static_cast<size_t>(ppe) * ppe, 0);
            anyDirty = false;
        }
    };

    using RegionTable = std::map<U64, std::unique_ptr<Region>>;
}
