/*
 * libcrystalfrost - legacy terrain texture composition.
 *
 * Reproduces how the viewer blends a region's four terrain detail
 * textures: LLVLComposition::generateHeights (height + Perlin noise ->
 * 0..3 composition value per metre), LLSurfacePatch::eval (per-vertex ramp
 * row noise) and terrainF.glsl (three alpha-ramp lookups). The result is
 * baked into an RGBA8 layer mask for HDRP LayeredLit.
 *
 * This library is derived from the Firestorm viewer and is licensed under
 * the GNU Lesser General Public License, version 2.1.
 */
#pragma once

#include <array>
#include <memory>
#include <vector>

#include "llimage.h"
#include "llpointer.h"
#include "lluuid.h"

namespace cf::composition
{
    // IMG_ALPHA_GRAD_2D (llcommon/indra_constants.cpp): the ramp the shader samples.
    extern const LLUUID ALPHA_RAMP_TEXTURE;

    // TERRAIN_*_DETAIL defaults (llcommon/indra_constants.cpp), used when a
    // region leaves a detail texture unset.
    extern const std::array<LLUUID, 4> DEFAULT_DETAIL_TEXTURES;

    // Legacy terrain textures repeat every RenderTerrainScale metres.
    constexpr F32 LEGACY_TILE_METERS = 12.f;

    struct Params
    {
        // Corners in RegionHandshake order: 00, 01, 10, 11.
        std::array<F32, 4> startHeight{ 20.f, 20.f, 20.f, 20.f };
        std::array<F32, 4> heightRange{ 60.f, 60.f, 60.f, 60.f };
    };

    // The alpha channel of the ramp texture, as the shader sees it.
    struct Ramp
    {
        S32             width = 0;
        S32             height = 0;
        std::vector<U8> alpha;
    };

    std::shared_ptr<const Ramp> makeRamp(const LLImageRaw& raw);

    // Builds the Perlin tables. Call once on the network thread before any
    // bake runs; afterwards the tables are read-only and thread-safe.
    void initNoise();

    struct BakeJob
    {
        U64                         handle = 0;
        U32                         width = 256;     // metres per edge
        U32                         originX = 0;     // global metres
        U32                         originY = 0;
        std::vector<F32>            heights;         // (width+1)^2, pitch width+1
        Params                      params;
        std::shared_ptr<const Ramp> ramp;
        S32                         texelsPerMeter = 4;
        bool                        pbr = false;     // PBR terrain weight rule
    };

    // Worker-thread safe. Bakes the mask and pushes CF_EVENT_TERRAIN_MASK.
    void bake(const BakeJob& job);
}
