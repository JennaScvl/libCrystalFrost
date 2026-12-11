/**
 * libcrystalfrost - pixels of the textures the UI draws (see cf_ui_pixels.h).
 *
 * This library is derived from the Firestorm viewer and is licensed under
 * the GNU Lesser General Public License, version 2.1.
 */
#include "linden_common.h"

#include "cf_ui_pixels.h"

#include "llimage.h"

#include <cstring>
#include <unordered_map>

namespace
{
    struct Image
    {
        S32             width = 0;
        S32             height = 0;
        U32             version = 0;
        std::vector<U8> rgba;
    };

    // Never destroyed: textures release their entries from their destructors, which can run during static
    // destruction (the texture stand-ins' table), after a function-local static map would be gone.
    std::unordered_map<const LLTexture*, Image>& images()
    {
        static auto* sImages = new std::unordered_map<const LLTexture*, Image>();
        return *sImages;
    }

    U32 nextVersion()
    {
        static U32 sVersion = 0;
        return ++sVersion;  // never 0: 0 is "nothing sent yet"
    }

    // One pixel of 1-4 channels as RGBA8 (L -> LLL1, LA -> LLLA, RGB -> RGB1).
    void toRGBA(const U8* src, S32 components, U8* dst)
    {
        switch (components)
        {
        case 1: dst[0] = dst[1] = dst[2] = src[0]; dst[3] = 255; break;
        case 2: dst[0] = dst[1] = dst[2] = src[0]; dst[3] = src[1]; break;
        case 3: dst[0] = src[0]; dst[1] = src[1]; dst[2] = src[2]; dst[3] = 255; break;
        default: memcpy(dst, src, 4); break;
        }
    }
}

namespace cf
{
    namespace uipixels
    {
        void set(const LLTexture* texture, const LLImageRaw* raw)
        {
            if (!texture || !raw || raw->isBufferInvalid() || raw->getComponents() < 1 || raw->getComponents() > 4)
            {
                return;
            }
            Image& image = images()[texture];
            image.width = raw->getWidth();
            image.height = raw->getHeight();
            image.rgba.resize((size_t)image.width * image.height * 4);
            const S32 components = raw->getComponents();
            const U8* src = raw->getData();
            U8* dst = image.rgba.data();
            for (size_t i = 0, n = (size_t)image.width * image.height; i < n; ++i)
            {
                toRGBA(src + i * components, components, dst + i * 4);
            }
            image.version = nextVersion();
        }

        void update(const LLTexture* texture, const U8* data, S32 data_width, S32 data_height, S32 components,
                    S32 x_pos, S32 y_pos, S32 width, S32 height)
        {
            auto it = images().find(texture);
            if (it == images().end() || !data || components < 1 || components > 4)
            {
                return;
            }
            Image& image = it->second;
            // LLImageGL::setSubImage(): the sub image is the top-left width x height of the data, copied to
            // (x_pos, y_pos) of the texture. The version only changes when a pixel did (the mini map redraws its
            // object image twice a second; unchanged, the renderer is not sent it again).
            bool changed = false;
            for (S32 y = 0; y < height && y < data_height; ++y)
            {
                const S32 ty = y_pos + y;
                if (ty < 0 || ty >= image.height)
                {
                    continue;
                }
                for (S32 x = 0; x < width && x < data_width; ++x)
                {
                    const S32 tx = x_pos + x;
                    if (tx < 0 || tx >= image.width)
                    {
                        continue;
                    }
                    U8 rgba[4];
                    toRGBA(data + ((size_t)y * data_width + x) * components, components, rgba);
                    U8* dst = image.rgba.data() + ((size_t)ty * image.width + tx) * 4;
                    if (memcmp(dst, rgba, 4) != 0)
                    {
                        memcpy(dst, rgba, 4);
                        changed = true;
                    }
                }
            }
            if (changed)
            {
                image.version = nextVersion();
            }
        }

        void forget(const LLTexture* texture)
        {
            images().erase(texture);
        }

        bool has(const LLTexture* texture)
        {
            return images().count(texture) != 0;
        }

        bool get(const LLTexture* texture, U32 have_version, U32& version, S32& width, S32& height,
                 std::vector<U8>& rgba)
        {
            auto it = images().find(texture);
            if (it == images().end() || it->second.version == have_version)
            {
                return false;
            }
            version = it->second.version;
            width = it->second.width;
            height = it->second.height;
            rgba = it->second.rgba;
            return true;
        }
    }
}
