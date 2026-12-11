/*
 * libcrystalfrost - legacy terrain texture composition.
 *
 * This library is derived from the Firestorm viewer and is licensed under
 * the GNU Lesser General Public License, version 2.1.
 */
#include "linden_common.h"

#include "cf_composition.h"

#include <algorithm>
#include <cmath>

#include "cf_event_queue.h"
#include "cf_textures.h"
#include "libcrystalfrost.h"

#include "noise.h" // newview, compiled unmodified

namespace cf::composition
{
    const LLUUID ALPHA_RAMP_TEXTURE("38b86f85-2575-52a9-a531-23108d8da837");

    const std::array<LLUUID, 4> DEFAULT_DETAIL_TEXTURES =
    {
        LLUUID("0bc58228-74a0-7e83-89bc-5c23464bcec5"), // dirt
        LLUUID("63338ede-0037-c4fd-855b-015d77112fc8"), // grass
        LLUUID("303cd381-8560-7579-23f1-f0a880799740"), // mountain
        LLUUID("53a2f406-4895-1d13-d541-d2e3b86bc19c"), // rock
    };

    namespace
    {
        // Same argument order and math as llvlcomposition.cpp's bilinear().
        F32 bilinear(F32 v00, F32 v01, F32 v10, F32 v11, F32 x_frac, F32 y_frac)
        {
            const F32 inv_x = 1.f - x_frac;
            const F32 inv_y = 1.f - y_frac;
            return inv_x * inv_y * v00 + x_frac * inv_y * v10 + inv_x * y_frac * v01 + x_frac * y_frac * v11;
        }

        // Bilinear sample of a w x h grid at fractional grid coords, clamped
        // (LLViewerLayer::getValueScaled).
        F32 sampleGrid(const std::vector<F32>& grid, S32 w, S32 h, F32 x, F32 y)
        {
            S32 x1 = static_cast<S32>(std::floor(x));
            S32 y1 = static_cast<S32>(std::floor(y));
            const F32 fx = x - x1;
            const F32 fy = y - y1;
            S32 x2 = std::clamp(x1 + 1, 0, w - 1);
            S32 y2 = std::clamp(y1 + 1, 0, h - 1);
            x1 = std::clamp(x1, 0, w - 1);
            y1 = std::clamp(y1, 0, h - 1);
            const F32 a = grid[static_cast<size_t>(y1) * w + x1];
            const F32 b = grid[static_cast<size_t>(y1) * w + x2];
            const F32 c = grid[static_cast<size_t>(y2) * w + x1];
            const F32 d = grid[static_cast<size_t>(y2) * w + x2];
            return (a * (1.f - fx) + b * fx) * (1.f - fy) + (c * (1.f - fx) + d * fx) * fy;
        }

        // texture(alpha_ramp, uv).a with clamp-to-edge and bilinear filtering.
        F32 sampleRamp(const Ramp& ramp, F32 u, F32 v)
        {
            const F32 px = std::clamp(u * ramp.width - 0.5f, 0.f, static_cast<F32>(ramp.width - 1));
            const F32 py = std::clamp(v * ramp.height - 0.5f, 0.f, static_cast<F32>(ramp.height - 1));
            const S32 x1 = static_cast<S32>(px);
            const S32 y1 = static_cast<S32>(py);
            const S32 x2 = std::min(x1 + 1, ramp.width - 1);
            const S32 y2 = std::min(y1 + 1, ramp.height - 1);
            const F32 fx = px - x1;
            const F32 fy = py - y1;
            auto at = [&](S32 x, S32 y) { return ramp.alpha[static_cast<size_t>(y) * ramp.width + x] / 255.f; };
            return (at(x1, y1) * (1.f - fx) + at(x2, y1) * fx) * (1.f - fy)
                 + (at(x1, y2) * (1.f - fx) + at(x2, y2) * fx) * fy;
        }

        U8 toByte(F32 v)
        {
            return static_cast<U8>(std::clamp(v, 0.f, 1.f) * 255.f + 0.5f);
        }
    }

    std::shared_ptr<const Ramp> makeRamp(const LLImageRaw& raw)
    {
        auto ramp = std::make_shared<Ramp>();
        ramp->width = raw.getWidth();
        ramp->height = raw.getHeight();
        const S32 c = raw.getComponents();
        // .a of the GL texture: last channel when there is one, else opaque.
        const S32 alpha_channel = (c == 2) ? 1 : (c == 4 ? 3 : (c == 1 ? 0 : -1));
        const U8* src = raw.getData();
        ramp->alpha.resize(static_cast<size_t>(ramp->width) * ramp->height);
        for (size_t i = 0; i < ramp->alpha.size(); ++i)
        {
            ramp->alpha[i] = alpha_channel < 0 ? 255 : src[i * c + alpha_channel];
        }
        return ramp;
    }

    void initNoise()
    {
        F32 v[2] = { 0.f, 0.f };
        noise2(v); // first call builds the tables (srand(42) inside)
    }

    void bake(const BakeJob& job)
    {
        if (!job.ramp || job.ramp->width <= 0 || job.ramp->height <= 0)
        {
            return;
        }
        const S32 W = static_cast<S32>(job.width);
        const S32 pitch = W + 1;
        const F32 inv_width = 1.f / static_cast<F32>(W);

        // 1. Composition value per metre (LLVLComposition::generateHeights).
        const F32 slope_squared = 1.5f * 1.5f;
        const F32 xyScaleInv = 1.f / 4.9215f;
        const F32 zScaleInv = 1.f / 4.f;
        const F32 noise_magnitude = 2.f;
        std::vector<F32> comp(static_cast<size_t>(W) * W);
        for (S32 j = 0; j < W; ++j)
        {
            for (S32 i = 0; i < W; ++i)
            {
                const F32 start_height = bilinear(job.params.startHeight[0], job.params.startHeight[1],
                                                  job.params.startHeight[2], job.params.startHeight[3],
                                                  i * inv_width, j * inv_width);
                const F32 height_range = bilinear(job.params.heightRange[0], job.params.heightRange[1],
                                                  job.params.heightRange[2], job.params.heightRange[3],
                                                  i * inv_width, j * inv_width);
                const F32 height = job.heights[static_cast<size_t>(i) + static_cast<size_t>(j) * pitch];

                F32 vec[3];
                vec[0] = static_cast<F32>(static_cast<F64>(job.originX) + i) * xyScaleInv;
                vec[1] = static_cast<F32>(static_cast<F64>(job.originY) + j) * xyScaleInv;
                vec[2] = height * zScaleInv;
                F32 vec1[3] = { vec[0] * 0.2222222222f, vec[1] * 0.2222222222f, vec[2] * 0.2222222222f };
                F32 twiddle = noise2(vec1) * 6.5f;
                twiddle += turbulence2(vec, 2) * slope_squared;
                twiddle *= noise_magnitude;

                F32 scaled = (height + twiddle - start_height) * 4.f / height_range;
                comp[static_cast<size_t>(j) * W + i] = std::clamp(scaled, 0.f, 3.f);
            }
        }

        // 2. Ramp-row noise per vertex (LLSurfacePatch::eval, tex1.y).
        const S32 V = W + 1;
        std::vector<F32> row_noise(static_cast<size_t>(V) * V);
        {
            const F32 scale_inv = (1.f / (4.9215f * 7.f)) * 0.2222222222f;
            for (S32 j = 0; j < V; ++j)
            {
                for (S32 i = 0; i < V; ++i)
                {
                    F32 vec[3] =
                    {
                        static_cast<F32>(std::fmod(static_cast<F32>(static_cast<F64>(job.originX) + i) * scale_inv, 256.f)),
                        static_cast<F32>(std::fmod(static_cast<F32>(static_cast<F64>(job.originY) + j) * scale_inv, 256.f)),
                        0.f
                    };
                    row_noise[static_cast<size_t>(j) * V + i] = std::clamp(noise2(vec) * 0.75f + 0.5f, 0.f, 1.f);
                }
            }
        }

        // 3. Per texel: interpolate like the GPU, then terrainF.glsl's blend:
        //    color = mix(mix(c3, c2, a2), mix(c1, c0, a1), aF)
        const S32 M = std::max(1, job.texelsPerMeter);
        const S32 size = W * M;
        std::vector<U8> mask(static_cast<size_t>(size) * size * 4);
        for (S32 ty = 0; ty < size; ++ty)
        {
            const F32 y = (ty + 0.5f) / M;
            for (S32 tx = 0; tx < size; ++tx)
            {
                const F32 x = (tx + 0.5f) / M;
                const F32 c = sampleGrid(comp, W, W, x, y);
                const F32 n = sampleGrid(row_noise, V, V, x, y);
                const F32 a1 = sampleRamp(*job.ramp, c, n);
                const F32 a2 = sampleRamp(*job.ramp, c - 2.f, n);
                const F32 aF = sampleRamp(*job.ramp, c - 1.f, n);

                F32 w0 = aF * a1;
                F32 w1 = aF * (1.f - a1);
                F32 w2 = (1.f - aF) * a2;
                F32 w3 = (1.f - aF) * (1.f - a2);

                if (job.pbr)
                {
                    // pbrterrainUtilF.glsl get_terrain_mix_weights: drop
                    // weights at or under TERRAIN_RAMP_MIX_THRESHOLD (0.1),
                    // then renormalise.
                    constexpr F32 THRESHOLD = 0.1f;
                    w0 = std::max(0.f, w0 - THRESHOLD);
                    w1 = std::max(0.f, w1 - THRESHOLD);
                    w2 = std::max(0.f, w2 - THRESHOLD);
                    w3 = std::max(0.f, w3 - THRESHOLD);
                    const F32 sum = w0 + w1 + w2 + w3;
                    if (sum > 0.f)
                    {
                        w0 /= sum; w1 /= sum; w2 /= sum; w3 /= sum;
                    }
                }

                // LayeredLit layer mask: R = layer 1, G = 2, B = 3, A = main layer.
                U8* px = mask.data() + (static_cast<size_t>(ty) * size + tx) * 4;
                px[0] = toByte(w1);
                px[1] = toByte(w2);
                px[2] = toByte(w3);
                px[3] = toByte(w0);
            }
        }

        Event event;
        event.type = CF_EVENT_TERRAIN_MASK;
        event.data.resize(sizeof(cf_terrain_mask));
        const S32 mips = textures::buildMipChainRGBA8(mask.data(), size, size, event.data);
        auto* header = reinterpret_cast<cf_terrain_mask*>(event.data.data());
        header->region_handle = job.handle;
        header->width = size;
        header->height = size;
        header->mip_count = mips;
        header->format = CF_PIXEL_RGBA8;
        events().push(std::move(event));
    }
}
