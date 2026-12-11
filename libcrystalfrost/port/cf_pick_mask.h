/**
 * libcrystalfrost: texture pick masks.
 *
 * Firestorm keeps a 1-bit alpha mask for every RGBA texture it uploads
 * (LLImageGL::updatePickMask()) so picking can ignore clicks on transparent
 * texels (LLImageGL::getMask(), via LLVOVolume::lineSegmentIntersect()).
 * Textures upload in the renderer here, so the fetcher builds the same mask
 * when it decodes (build(), any thread) and stores it on the network thread
 * (store()); LLGLTexture::getMask() reads it. Masks go when the fetcher drops
 * the texture.
 *
 * This library is derived from the Firestorm viewer and is licensed under
 * the GNU Lesser General Public License, version 2.1.
 */
#ifndef CF_PICK_MASK_H
#define CF_PICK_MASK_H

#include <memory>
#include <vector>

#include "lluuid.h"
#include "v2math.h"

namespace cf::pickmask
{
    struct Mask
    {
        std::vector<U8> bits;   // empty: no mask (not RGBA): every texel picks
        U16 width = 0;          // LLImageGL::mPickMaskWidth
        U16 height = 0;         // LLImageGL::mPickMaskHeight
    };

    // LLImageGL::updatePickMask() / createPickMask(): the mask of a decoded image (rgba: 4 bytes per texel;
    // components: the decoded image's; only 4-component images get a mask, as only GL_RGBA uploads do).
    std::shared_ptr<const Mask> build(S32 width, S32 height, S32 components, const U8* rgba);

    // Network thread.
    void store(const LLUUID& id, std::shared_ptr<const Mask> mask);
    void forget(const LLUUID& id);
    void clear();

    // Whether the texture has been decoded (Firestorm: its GL texture exists).
    bool decoded(const LLUUID& id);

    // LLImageGL::getMask(): true unless the texel at tc is transparent (or the texture has no mask).
    bool getMask(const LLUUID& id, const LLVector2& tc);

    // LLImageGL::getComponents() / getIsAlphaMask() of a decoded texture (the decoded image's component count and
    // the fetcher's alpha analysis), which Firestorm's pool rules read (LLPipeline::getPoolTypeFromTE,
    // LLFace::canRenderAsMask). Network thread; forget()/clear() drop them with the masks.
    void storeAlphaInfo(const LLUUID& id, S32 components, bool alpha_mask);
    bool alphaInfo(const LLUUID& id, S32& components, bool& alpha_mask);
}

#endif // CF_PICK_MASK_H
