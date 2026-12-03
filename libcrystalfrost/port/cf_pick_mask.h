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
        std::vector<U8> bits;
        U16 width = 0;
        U16 height = 0;
    };

    std::shared_ptr<const Mask> build(S32 width, S32 height, S32 components, const U8* rgba);

    void store(const LLUUID& id, std::shared_ptr<const Mask> mask);
    void forget(const LLUUID& id);
    void clear();

    bool decoded(const LLUUID& id);

    bool getMask(const LLUUID& id, const LLVector2& tc);

    void storeAlphaInfo(const LLUUID& id, S32 components, bool alpha_mask);
    bool alphaInfo(const LLUUID& id, S32& components, bool& alpha_mask);
}

#endif
