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
    constexpr S32 TERRAIN_PATCH_GRIDS = 16;
    constexpr S32 TERRAIN_VERTS_PER_EDGE = TERRAIN_PATCH_GRIDS + 1;

    struct Region
    {
        U64         handle = 0;
        LLHost      host;
        U32         width = 256;
        bool        isAgent = false;
        bool        handshakeDone = false;
        std::string name;
        F32         waterHeight = 20.f;

        std::string seedCap;
        LLSD        caps;

        LLViewerRegion* viewerRegion = nullptr;
        std::unique_ptr<LLEventPoll> eventPoll;

        std::vector<F32> heights;
        std::vector<U8>  patchHasData;
        std::vector<U8>  patchDirty;
        bool             anyDirty = false;

        std::array<LLUUID, 4>   detailTextures;
        composition::Params     compositionParams;
        bool                    compositionParamsReady = false;
        bool                    compositionDirty = false;
        LLTimer                 terrainChanged;
        bool                    probesDirty = false;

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
