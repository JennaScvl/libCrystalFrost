/**
 * libcrystalfrost - pixels of the textures the UI draws that have no file and no
 * asset id for the renderer to load: local GL textures made from a raw image
 * (LLViewerTextureManager::getLocalTexture(raw): the mini map's object and
 * parcel images, updated with setSubImage()) and fetched images the renderer
 * does not get as world textures (map tiles, FTT_MAP_TILE).
 *
 * Firestorm uploads these to GL (LLImageGL). Here the GL entry points
 * (LLGLTexture::createGLTexture / setSubImage, the texture stand-in's
 * setRawImage) copy the pixels into this store as RGBA8, bottom row first
 * (LLImageRaw's order), with a version that changes on every update. The UI
 * draw list (client/cf_ui_draw.cpp) sends a texture's pixels when the version
 * differs from the one it last sent.
 *
 * Main thread only (the UI's thread).
 *
 * This library is derived from the Firestorm viewer and is licensed under
 * the GNU Lesser General Public License, version 2.1.
 */
#ifndef CF_UI_PIXELS_H
#define CF_UI_PIXELS_H

#include "stdtypes.h"

#include <vector>

class LLImageRaw;
class LLTexture;

namespace cf
{
    namespace uipixels
    {
        // The texture's whole image: replaces what was stored (registers the texture).
        void set(const LLTexture* texture, const LLImageRaw* raw);
        // A part of a registered texture's image (setSubImage()); ignored for unregistered textures.
        void update(const LLTexture* texture, const U8* data, S32 data_width, S32 data_height, S32 components,
                    S32 x_pos, S32 y_pos, S32 width, S32 height);
        // The texture is gone (its destructor).
        void forget(const LLTexture* texture);

        bool has(const LLTexture* texture);
        // The pixels when their version differs from `have_version`; false when unchanged or unregistered.
        bool get(const LLTexture* texture, U32 have_version, U32& version, S32& width, S32& height,
                 std::vector<U8>& rgba);
    }
}

#endif // CF_UI_PIXELS_H
