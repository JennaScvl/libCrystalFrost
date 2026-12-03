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
    extern const LLUUID ALPHA_RAMP_TEXTURE;

    extern const std::array<LLUUID, 4> DEFAULT_DETAIL_TEXTURES;

    constexpr F32 LEGACY_TILE_METERS = 12.f;

    struct Params
    {
        std::array<F32, 4> startHeight{ 20.f, 20.f, 20.f, 20.f };
        std::array<F32, 4> heightRange{ 60.f, 60.f, 60.f, 60.f };
    };

    struct Ramp
    {
        S32             width = 0;
        S32             height = 0;
        std::vector<U8> alpha;
    };

    std::shared_ptr<const Ramp> makeRamp(const LLImageRaw& raw);

    void initNoise();

    struct BakeJob
    {
        U64                         handle = 0;
        U32                         width = 256;
        U32                         originX = 0;
        U32                         originY = 0;
        std::vector<F32>            heights;
        Params                      params;
        std::shared_ptr<const Ramp> ramp;
        S32                         texelsPerMeter = 4;
        bool                        pbr = false;
    };

    void bake(const BakeJob& job);
}
