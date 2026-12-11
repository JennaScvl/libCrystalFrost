/**
 * libcrystalfrost: texture pick masks (see cf_pick_mask.h).
 *
 * This library is derived from the Firestorm viewer and is licensed under
 * the GNU Lesser General Public License, version 2.1.
 */
#include "linden_common.h"

#include "cf_pick_mask.h"

#include <unordered_map>

#include "llmath.h"

namespace cf::pickmask
{
    namespace
    {
        struct AlphaInfo
        {
            S32  components = 0;
            bool alphaMask = false;
        };
        std::unordered_map<LLUUID, AlphaInfo>& alphaInfos()
        {
            static std::unordered_map<LLUUID, AlphaInfo> sInfos;
            return sInfos;
        }

        std::unordered_map<LLUUID, std::shared_ptr<const Mask>>& masks()
        {
            static std::unordered_map<LLUUID, std::shared_ptr<const Mask>> sMasks;
            return sMasks;
        }
    }

    std::shared_ptr<const Mask> build(S32 width, S32 height, S32 components, const U8* data_in)
    {
        auto mask = std::make_shared<Mask>();
        // LLImageGL::updatePickMask(): only GL_RGBA (GL_UNSIGNED_BYTE) textures get a mask
        if (components != 4 || width <= 0 || height <= 0 || !data_in)
        {
            return mask;
        }

        // LLImageGL::createPickMask(), verbatim
        U32 pick_width = width/2 + 1;
        U32 pick_height = height/2 + 1;

        U32 size = pick_width * pick_height;
        size = (size + 7) / 8; // pixelcount-to-bits
        mask->bits.assign(size, 0);
        mask->width = (U16)(pick_width - 1);
        mask->height = (U16)(pick_height - 1);

        // LLImageGL::updatePickMask(), verbatim
        U32 pick_bit = 0;

        for (S32 y = 0; y < height; y += 2)
        {
            for (S32 x = 0; x < width; x += 2)
            {
                U8 alpha = data_in[(y*width+x)*4+3];

                if (alpha > 32)
                {
                    U32 pick_idx = pick_bit/8;
                    U32 pick_offset = pick_bit%8;
                    llassert(pick_idx < size);

                    mask->bits[pick_idx] |= 1 << pick_offset;
                }

                ++pick_bit;
            }
        }
        return mask;
    }

    void store(const LLUUID& id, std::shared_ptr<const Mask> mask)
    {
        masks()[id] = std::move(mask);
    }

    void forget(const LLUUID& id)
    {
        masks().erase(id);
        alphaInfos().erase(id);
    }

    void clear()
    {
        masks().clear();
        alphaInfos().clear();
    }

    void storeAlphaInfo(const LLUUID& id, S32 components, bool alpha_mask)
    {
        alphaInfos()[id] = AlphaInfo{ components, alpha_mask };
    }

    bool alphaInfo(const LLUUID& id, S32& components, bool& alpha_mask)
    {
        auto it = alphaInfos().find(id);
        if (it == alphaInfos().end())
        {
            return false;
        }
        components = it->second.components;
        alpha_mask = it->second.alphaMask;
        return true;
    }

    bool decoded(const LLUUID& id)
    {
        return masks().count(id) != 0;
    }

    bool getMask(const LLUUID& id, const LLVector2& tc)
    {
        auto it = masks().find(id);
        if (it == masks().end() || !it->second || it->second->bits.empty())
        {
            return true;
        }
        const Mask& mask = *it->second;
        const U8* mPickMask = mask.bits.data();
        const U16 mPickMaskWidth = mask.width;
        const U16 mPickMaskHeight = mask.height;

        // LLImageGL::getMask(), verbatim
        bool res = true;

        if (mPickMask)
        {
            F32 u,v;
            if (LL_LIKELY(tc.isFinite()))
            {
                u = tc.mV[0] - floorf(tc.mV[0]);
                v = tc.mV[1] - floorf(tc.mV[1]);
            }
            else
            {
                LL_WARNS_ONCE("render") << "Ugh, non-finite u/v in mask pick" << LL_ENDL;
                u = v = 0.f;
                // removing assert per EXT-4388
                // llassert(false);
            }

            if (LL_UNLIKELY(u < 0.f || u > 1.f ||
                    v < 0.f || v > 1.f))
            {
                LL_WARNS_ONCE("render") << "Ugh, u/v out of range in image mask pick" << LL_ENDL;
                u = v = 0.f;
                // removing assert per EXT-4388
                // llassert(false);
            }

            S32 x = llfloor(u * mPickMaskWidth);
            S32 y = llfloor(v * mPickMaskHeight);

            if (LL_UNLIKELY(x > mPickMaskWidth))
            {
                LL_WARNS_ONCE("render") << "Ooh, width overrun on pick mask read, that coulda been bad." << LL_ENDL;
                x = llmax((U16)0, mPickMaskWidth);
            }
            if (LL_UNLIKELY(y > mPickMaskHeight))
            {
                LL_WARNS_ONCE("render") << "Ooh, height overrun on pick mask read, that woulda been bad." << LL_ENDL;
                y = llmax((U16)0, mPickMaskHeight);
            }

            S32 idx = y*mPickMaskWidth+x;
            S32 offset = idx%8;

            res = (mPickMask[idx/8] & (1 << offset)) != 0;
        }

        return res;
    }
}
