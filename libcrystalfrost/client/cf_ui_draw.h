/*
 * libcrystalfrost - the UI draw list.
 *
 * Firestorm's llui draws itself every frame through llrender: llrender2dutils'
 * gl_* helpers (verbatim, port of llrender2dutils.cpp) and widgets calling
 * gGL's immediate mode, textures bound on texture unit 0, the scissor set by
 * LLScreenClipRect, and text through LLFontGL::render(). The library has no
 * GL: those llrender entry points are defined in cf_ui_draw.cpp and record
 * what would have been drawn, in draw order, in window pixels (y up, origin
 * at the bottom left, after the UI scale), while ui::draw() runs:
 *
 *  - meshes: triangles (lines and points widened to quads of the line width)
 *    with the bound texture, per-vertex colour and UV, the scissor rectangle,
 *    and whether the solid-colour shader was bound (the texture's alpha only);
 *  - glyphs: grouped into runs by font, colour, style, shadow and scissor, each
 *    with its character, pen position and Firestorm's glyph quad.
 *
 * The bridge (cf_ui_bridge.cpp) serializes the frame (CF_EVENT_UI_DRAW).
 *
 * This library is derived from the Firestorm viewer and is licensed under
 * the GNU Lesser General Public License, version 2.1.
 */
#ifndef CF_UI_DRAW_H
#define CF_UI_DRAW_H

#include "llrect.h"
#include "v4coloru.h"

#include <cstdint>
#include <functional>
#include <string>
#include <vector>

class LLFontGL;
class LLTexture;

namespace cf
{
    namespace ui
    {
        namespace drawlist
        {
            struct FontInfo
            {
                std::string              file;               // the head face's font file
                F32                      pixels_per_em = 0.f;
                S32                      weight = -1;        // variable-font weight, -1 = the face's own
                U8                       style = 0;          // LLFontGL style bits the face itself has
                F32                      ascender = 0.f;
                F32                      descender = 0.f;
                std::vector<std::string> fallbacks;          // LLFontRegistry::createFont()'s fallback files
            };

            // port/llfontgl.cpp
            bool hasFont(const LLFontGL* font);
            void addFont(const LLFontGL* font, const FontInfo& info);
            void glyph(const LLFontGL* font, U32 ch, F32 pen_x, F32 pen_y, const LLRectf& quad, const LLColor4U& color,
                       U8 style, S32 shadow, const LLColor4U& shadow_color, bool color_glyph);

            // Textures are named by the core (an LLUIImage's skin file, a fetched texture's id).
            using texture_namer_t = std::function<std::string(const LLTexture*)>;
            void setTextureNamer(texture_namer_t namer);

            // A texture whose pixels the library owns (the namer names it "pixels:<id>": a local GL texture, a
            // map tile): its RGBA8 pixels, bottom row first, when their version differs from have_version. The
            // frame carries them (CMD_PIXELS) until the renderer has that version.
            using texture_pixels_t = std::function<bool(const LLTexture*, U32 have_version, U32& version,
                                                        S32& width, S32& height, std::vector<U8>& rgba)>;
            void setTexturePixels(texture_pixels_t pixels);

            // While a Mute is alive (nestable), the draw pass records nothing: views still run their draw-time logic
            // (a view the renderer draws itself, e.g. the toolbars: port/cf_toolbar_model.h). An Unmute inside it
            // records again until it ends (a part of a muted view llui still draws, e.g. the chiclet bar inside
            // the toolbar view). Library thread, during the draw pass.
            class Mute
            {
            public:
                Mute();
                ~Mute();
                Mute(const Mute&) = delete;
                Mute& operator=(const Mute&) = delete;
            };

            class Unmute
            {
            public:
                explicit Unmute(bool active = true);
                ~Unmute();
                Unmute(const Unmute&) = delete;
                Unmute& operator=(const Unmute&) = delete;

            private:
                bool mActive;
                S32  mSaved = 0;
            };

            // ui::draw() brackets the draw pass; the window size is in pixels.
            void beginFrame();
            void endFrame(F32 width, F32 height);

            // The last frame, serialized (see cf_ui_draw.cpp for the format), and its hash. After publishing a
            // frame, markPublished(): its texture and font definitions are not repeated.
            const std::vector<uint8_t>& frameData();
            size_t                      frameHash();
            void                        markPublished();
        }
    }
}

#endif // CF_UI_DRAW_H
