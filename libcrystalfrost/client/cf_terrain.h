/*
 * libcrystalfrost - terrain: LayerData decoding and render-ready patch
 * vertex buffers.
 *
 * Decoding follows LLVLManager::unpackData and LLSurface::decompressDCTPatch
 * (indra/newview) using llmessage's unmodified patch decoder. Network
 * thread only: the llmessage patch decoder keeps global state.
 *
 * This library is derived from the Firestorm viewer and is licensed under
 * the GNU Lesser General Public License, version 2.1.
 */
#pragma once

#include "cf_region.h"

namespace cf::terrain
{
    constexpr U8 LAND_LAYER_CODE        = 'L';
    constexpr U8 AURORA_LAND_LAYER_CODE = 'M';

    void decodeLand(RegionTable& regions, Region& region, U8* data, S32 size, bool large);

    void flushDirty(RegionTable& regions);

    void markNeighbourEdges(RegionTable& regions, const Region& region);
}
