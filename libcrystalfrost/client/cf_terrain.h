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
    // LayerData type codes (llvlmanager.cpp).
    constexpr U8 LAND_LAYER_CODE        = 'L';
    constexpr U8 AURORA_LAND_LAYER_CODE = 'M'; // large / variable regions

    // Decodes one LayerData land blob into the region's heights and marks
    // the affected patches (and their neighbours, across regions) dirty.
    void decodeLand(RegionTable& regions, Region& region, U8* data, S32 size, bool large);

    // Emits CF_EVENT_TERRAIN_PATCH for every dirty patch that has data.
    void flushDirty(RegionTable& regions);

    // Marks the patches of `region`'s neighbours that border it dirty, so
    // their edges are rebuilt when the region appears or disappears.
    void markNeighbourEdges(RegionTable& regions, const Region& region);
}
