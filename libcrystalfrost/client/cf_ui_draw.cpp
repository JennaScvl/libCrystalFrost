/*
 * libcrystalfrost - the UI draw list (see cf_ui_draw.h).
 *
 * The llrender entry points the UI draws through, recording instead of
 * drawing. The UI matrix stack (translateUI .. loadUIIdentity) and the vertex
 * transform are llrender.cpp's, verbatim; the rest records.
 *
 * Frame format (CF_EVENT_UI_DRAW data), little endian:
 *   u32 'FSUD', u32 version (1), f32 window width, f32 window height (pixels),
 *   i32 command count, then the commands, each a u8 type and:
 *   1 texture:  i32 id, str key        (str = u16 byte length + UTF-8)
 *   2 font:     i32 id, str file, f32 pixels per em, i32 weight, u8 style,
 *               f32 ascender, f32 descender, u16 n, n x str fallback file
 *   3 pixels:   i32 texture id, u32 version, i32 width, i32 height, then
 *               width x height x u8 rgba[4], bottom row first (a "pixels:"
 *               texture's image, sent when it changed since the version the
 *               renderer was last sent)
 *   16 mesh:    i32 texture (-1 none), u8 flags (1 = solid colour: the
 *               texture's alpha with the vertex colour), i32 clip[4] (x, y,
 *               w, h; w < 0 = none), i32 n, n x {f32 x, y, u, v; u8 rgba[4]}
 *               (triangles)
 *   17 text:    i32 font, i32 clip[4], u8 rgba[4], u8 style (LLFontGL bits
 *               the renderer adds: BOLD, ITALIC, UNDERLINE drawn as a mesh),
 *               u8 shadow (0 none, 1 drop, 2 soft), u8 shadow rgba[4], i32 n,
 *               n x {u32 char, f32 pen x, pen y (baseline), f32 quad left,
 *               top, right, bottom (Firestorm's glyph bitmap rectangle),
 *               u8 colour glyph (emoji)}
 * Texture and font definitions come once, in the first frame published
 * after they are first used; ids hold for the library's lifetime. Pixels
 * come with the definitions, before the commands.
 *
 * This library is derived from the Firestorm viewer and is licensed under
 * the GNU Lesser General Public License, version 2.1.
 */
#include "linden_common.h"

#include "cf_ui_draw.h"
#include "cf_bake_raster.h"
#include "../port/seams/cf_sky_draw.h"

#include "llfontgl.h"
#include "llgl.h"
#include "llglheaders.h"
#include "llglslshader.h"
#include "llimagegl.h"
#include "llrender.h"
#include "llrendertarget.h"
#include "lltexture.h"

#include "glm/gtc/matrix_transform.hpp"
#include "glm/gtc/type_ptr.hpp"

#include <cstring>
#include <map>
#include <string_view>
#include <thread>
#include <unordered_map>

extern LLGLSLShader gSolidColorProgram;     // port/stubs/cf_llui_stubs.cpp

namespace
{
    enum : U8
    {
        CMD_TEXTURE = 1,
        CMD_FONT = 2,
        CMD_PIXELS = 3,
        CMD_MESH = 16,
        CMD_TEXT = 17,
    };

    constexpr S32 TEXTURE_NONE = -1;
    constexpr S32 TEXTURE_UNKNOWN = -2;     // bound but not nameable (a render target, a raw GL image): not drawn

    struct UiVertex
    {
        F32       x, y, u, v;
        LLColor4U color;
    };

    struct Clip
    {
        S32 x = 0, y = 0, w = -1, h = -1;
        bool operator==(const Clip& o) const { return x == o.x && y == o.y && w == o.w && h == o.h; }
    };

    struct Recorder
    {
        bool                 recording = false;
        std::thread::id      thread;
        S32                  mute = 0;          // cf::ui::drawlist::Mute depth: nothing is recorded while > 0

        // immediate mode
        U8                   mode = LLRender::TRIANGLES;
        bool                 inPrimitive = false;
        std::vector<UiVertex>  primitive;
        LLColor4U            color = LLColor4U(255, 255, 255, 255);
        F32                  u = 0.f, v = 0.f;
        F32                  lineWidth = 1.f;
        S32                  texture = TEXTURE_NONE;
        bool                 solid = false;
        bool                 scissorOn = false;
        Clip                 scissor;

        // the frame
        std::vector<uint8_t> commands;
        S32                  commandCount = 0;
        U8                   openType = 0;      // the command being appended to (CMD_MESH, CMD_TEXT) or 0
        size_t               openCountAt = 0;   // where its element count is
        S32                  openCount = 0;
        S32                  openTexture = 0;
        bool                 openSolid = false;
        Clip                 openClip;
        const LLFontGL*      openFont = nullptr;
        LLColor4U            openColor, openShadowColor;
        U8                   openStyle = 0, openShadow = 0;

        // definitions
        std::vector<uint8_t> pendingDefs;
        S32                  pendingDefCount = 0;
        std::unordered_map<std::string, S32>    textureIds;
        std::map<const LLFontGL*, S32>          fontIds;
        cf::ui::drawlist::texture_namer_t           namer;

        // "pixels:" textures: the version the renderer was sent, and the pixels to send with the next frame
        struct Pixels
        {
            U32             version = 0;
            S32             width = 0, height = 0;
            std::vector<U8> rgba;
        };
        cf::ui::drawlist::texture_pixels_t      pixels;
        std::unordered_map<S32, U32>            sentPixels;
        std::map<S32, Pixels>                   pendingPixels;

        std::vector<uint8_t> frame;
        size_t               hash = 0;
    };

    Recorder& rec()
    {
        static Recorder r;
        return r;
    }

    bool recording()
    {
        Recorder& r = rec();
        return r.recording && r.mute == 0 && r.thread == std::this_thread::get_id();
    }

    template <typename T> void put(std::vector<uint8_t>& out, const T& value)
    {
        const size_t at = out.size();
        out.resize(at + sizeof(T));
        memcpy(out.data() + at, &value, sizeof(T));
    }

    void putString(std::vector<uint8_t>& out, const std::string& s)
    {
        const U16 len = (U16)llmin(s.size(), (size_t)65535);
        put(out, len);
        out.insert(out.end(), s.begin(), s.begin() + len);
    }

    void putColor(std::vector<uint8_t>& out, const LLColor4U& c)
    {
        out.insert(out.end(), c.mV, c.mV + 4);
    }

    void putClip(std::vector<uint8_t>& out, const Clip& c)
    {
        put(out, c.x);
        put(out, c.y);
        put(out, c.w);
        put(out, c.h);
    }

    Clip currentClip()
    {
        Recorder& r = rec();
        return r.scissorOn ? r.scissor : Clip();
    }

    void closeCommand()
    {
        Recorder& r = rec();
        if (r.openType)
        {
            memcpy(r.commands.data() + r.openCountAt, &r.openCount, sizeof(S32));
            r.openType = 0;
        }
    }

    void meshVertex(const UiVertex& v)
    {
        Recorder& r = rec();
        const Clip clip = currentClip();
        if (r.openType != CMD_MESH || r.openTexture != r.texture || r.openSolid != r.solid || !(r.openClip == clip))
        {
            closeCommand();
            r.commands.push_back(CMD_MESH);
            put(r.commands, r.texture);
            r.commands.push_back(r.solid ? 1 : 0);
            putClip(r.commands, clip);
            r.openCountAt = r.commands.size();
            put(r.commands, S32(0));
            r.openType = CMD_MESH;
            r.openCount = 0;
            r.openTexture = r.texture;
            r.openSolid = r.solid;
            r.openClip = clip;
            ++r.commandCount;
        }
        put(r.commands, v.x);
        put(r.commands, v.y);
        put(r.commands, v.u);
        put(r.commands, v.v);
        putColor(r.commands, v.color);
        ++r.openCount;
    }

    void triangle(const UiVertex& a, const UiVertex& b, const UiVertex& c)
    {
        meshVertex(a);
        meshVertex(b);
        meshVertex(c);
    }

    // A GL line as the quad of pixels it covers: a line at coordinate c covers [c, c + width) across it (the
    // convention gl_rect_2d()'s outline offsets assume), and its end pixels along it.
    void lineQuad(const UiVertex& a, const UiVertex& b, F32 width)
    {
        UiVertex q[4] = { a, a, b, b };
        if (a.y == b.y)
        {
            const F32 x0 = llmin(a.x, b.x), x1 = llmax(a.x, b.x) + width;
            q[0].x = x0; q[0].y = a.y;
            q[1].x = x0; q[1].y = a.y + width;
            q[2].x = x1; q[2].y = a.y + width;
            q[3].x = x1; q[3].y = a.y;
            if (a.x > b.x)
            {
                std::swap(q[0].color, q[3].color);
                std::swap(q[1].color, q[2].color);
            }
        }
        else if (a.x == b.x)
        {
            const F32 y0 = llmin(a.y, b.y), y1 = llmax(a.y, b.y) + width;
            q[0].x = a.x;         q[0].y = y0;
            q[1].x = a.x + width; q[1].y = y0;
            q[2].x = a.x + width; q[2].y = y1;
            q[3].x = a.x;         q[3].y = y1;
            if (a.y > b.y)
            {
                std::swap(q[0].color, q[3].color);
                std::swap(q[1].color, q[2].color);
            }
        }
        else
        {
            F32 dx = b.x - a.x, dy = b.y - a.y;
            const F32 len = sqrtf(dx * dx + dy * dy);
            const F32 nx = -dy / len * width * 0.5f, ny = dx / len * width * 0.5f;
            const F32 cx = 0.5f, cy = 0.5f;     // pixel centres
            q[0].x = a.x + cx + nx; q[0].y = a.y + cy + ny;
            q[1].x = a.x + cx - nx; q[1].y = a.y + cy - ny;
            q[2].x = b.x + cx - nx; q[2].y = b.y + cy - ny;
            q[3].x = b.x + cx + nx; q[3].y = b.y + cy + ny;
        }
        triangle(q[0], q[1], q[2]);
        triangle(q[0], q[2], q[3]);
    }

    void pointQuad(const UiVertex& p, F32 size)
    {
        UiVertex q[4] = { p, p, p, p };
        q[1].x += size;
        q[2].x += size; q[2].y += size;
        q[3].y += size;
        triangle(q[0], q[1], q[2]);
        triangle(q[0], q[2], q[3]);
    }

    // GL's vertex transform by the modelview (the projection maps window pixels, so it is left out). The UI
    // draws with an identity modelview, which is skipped.
    void applyModelview(const glm::mat4& mv, UiVertex& v, F32 z)
    {
        if (mv == glm::identity<glm::mat4>())
        {
            return;
        }
        const glm::vec4 p = mv * glm::vec4(v.x, v.y, z, 1.f);
        v.x = p.x;
        v.y = p.y;
    }

    // The primitive begun with LLRender::begin(), as triangles.
    void emitPrimitive()
    {
        Recorder& r = rec();
        std::vector<UiVertex>& p = r.primitive;
        const size_t n = p.size();
        if (recording() && r.texture != TEXTURE_UNKNOWN)
        {
            switch (r.mode)
            {
            case LLRender::TRIANGLES:
                for (size_t i = 0; i + 2 < n; i += 3)
                {
                    triangle(p[i], p[i + 1], p[i + 2]);
                }
                break;
            case LLRender::TRIANGLE_STRIP:
                for (size_t i = 2; i < n; ++i)
                {
                    triangle(p[i - 2], p[i - 1], p[i]);
                }
                break;
            case LLRender::TRIANGLE_FAN:
                for (size_t i = 2; i < n; ++i)
                {
                    triangle(p[0], p[i - 1], p[i]);
                }
                break;
            case LLRender::POINTS:
                for (const UiVertex& v : p)
                {
                    pointQuad(v, r.lineWidth);
                }
                break;
            case LLRender::LINES:
                for (size_t i = 0; i + 1 < n; i += 2)
                {
                    lineQuad(p[i], p[i + 1], r.lineWidth);
                }
                break;
            case LLRender::LINE_STRIP:
            case LLRender::LINE_LOOP:
                for (size_t i = 1; i < n; ++i)
                {
                    lineQuad(p[i - 1], p[i], r.lineWidth);
                }
                if (r.mode == LLRender::LINE_LOOP && n > 2)
                {
                    lineQuad(p[n - 1], p[0], r.lineWidth);
                }
                break;
            default:
                break;
            }
        }
        p.clear();
    }

    S32 defineTexture(const std::string& key)
    {
        Recorder& r = rec();
        auto it = r.textureIds.find(key);
        if (it != r.textureIds.end())
        {
            return it->second;
        }
        const S32 id = (S32)r.textureIds.size();
        r.textureIds[key] = id;
        r.pendingDefs.push_back(CMD_TEXTURE);
        put(r.pendingDefs, id);
        putString(r.pendingDefs, key);
        ++r.pendingDefCount;
        return id;
    }
}

namespace cf
{
    namespace ui
    {
        namespace drawlist
        {
            bool hasFont(const LLFontGL* font)
            {
                return rec().fontIds.count(font) != 0;
            }

            void addFont(const LLFontGL* font, const FontInfo& info)
            {
                Recorder& r = rec();
                if (r.fontIds.count(font))
                {
                    return;
                }
                const S32 id = (S32)r.fontIds.size();
                r.fontIds[font] = id;
                r.pendingDefs.push_back(CMD_FONT);
                put(r.pendingDefs, id);
                putString(r.pendingDefs, info.file);
                put(r.pendingDefs, info.pixels_per_em);
                put(r.pendingDefs, info.weight);
                r.pendingDefs.push_back(info.style);
                put(r.pendingDefs, info.ascender);
                put(r.pendingDefs, info.descender);
                put(r.pendingDefs, (U16)info.fallbacks.size());
                for (const std::string& file : info.fallbacks)
                {
                    putString(r.pendingDefs, file);
                }
                ++r.pendingDefCount;
            }

            void glyph(const LLFontGL* font, U32 ch, F32 pen_x, F32 pen_y, const LLRectf& quad, const LLColor4U& color,
                       U8 style, S32 shadow, const LLColor4U& shadow_color, bool color_glyph)
            {
                if (!recording())
                {
                    return;
                }
                Recorder& r = rec();
                auto it = r.fontIds.find(font);
                if (it == r.fontIds.end())
                {
                    return;
                }
                const Clip clip = currentClip();
                if (r.openType != CMD_TEXT || r.openFont != font || r.openColor != color || r.openStyle != style
                    || r.openShadow != (U8)shadow || r.openShadowColor != shadow_color || !(r.openClip == clip))
                {
                    closeCommand();
                    r.commands.push_back(CMD_TEXT);
                    put(r.commands, it->second);
                    putClip(r.commands, clip);
                    putColor(r.commands, color);
                    r.commands.push_back(style);
                    r.commands.push_back((U8)shadow);
                    putColor(r.commands, shadow_color);
                    r.openCountAt = r.commands.size();
                    put(r.commands, S32(0));
                    r.openType = CMD_TEXT;
                    r.openCount = 0;
                    r.openFont = font;
                    r.openColor = color;
                    r.openStyle = style;
                    r.openShadow = (U8)shadow;
                    r.openShadowColor = shadow_color;
                    r.openClip = clip;
                    ++r.commandCount;
                }
                put(r.commands, ch);
                put(r.commands, pen_x);
                put(r.commands, pen_y);
                put(r.commands, quad.mLeft);
                put(r.commands, quad.mTop);
                put(r.commands, quad.mRight);
                put(r.commands, quad.mBottom);
                r.commands.push_back(color_glyph ? 1 : 0);
                ++r.openCount;
            }

            void setTextureNamer(texture_namer_t namer)
            {
                rec().namer = std::move(namer);
            }

            void setTexturePixels(texture_pixels_t pixels)
            {
                rec().pixels = std::move(pixels);
            }

            Mute::Mute()
            {
                ++rec().mute;
            }

            Mute::~Mute()
            {
                --rec().mute;
            }

            Unmute::Unmute(bool active) : mActive(active)
            {
                if (mActive)
                {
                    Recorder& r = rec();
                    mSaved = r.mute;
                    r.mute = 0;
                }
            }

            Unmute::~Unmute()
            {
                if (mActive)
                {
                    rec().mute = mSaved;
                }
            }

            void beginFrame()
            {
                Recorder& r = rec();
                r.recording = true;
                r.thread = std::this_thread::get_id();
                r.commands.clear();
                r.commandCount = 0;
                r.openType = 0;
                r.primitive.clear();
                r.inPrimitive = false;
                r.texture = TEXTURE_NONE;
                r.solid = false;
                r.scissorOn = false;
                r.color = LLColor4U(255, 255, 255, 255);
                r.lineWidth = 1.f;
            }

            void endFrame(F32 width, F32 height)
            {
                Recorder& r = rec();
                if (r.inPrimitive)
                {
                    emitPrimitive();
                    r.inPrimitive = false;
                }
                closeCommand();
                r.recording = false;

                size_t pixel_bytes = 0;
                for (const auto& [id, pixels] : r.pendingPixels)
                {
                    pixel_bytes += 17 + pixels.rgba.size();
                }
                r.frame.clear();
                r.frame.reserve(24 + r.pendingDefs.size() + pixel_bytes + r.commands.size());
                put(r.frame, U32('DUSF'));     // "FSUD" in memory
                put(r.frame, U32(1));
                put(r.frame, width);
                put(r.frame, height);
                put(r.frame, S32(r.pendingDefCount + (S32)r.pendingPixels.size() + r.commandCount));
                r.frame.insert(r.frame.end(), r.pendingDefs.begin(), r.pendingDefs.end());
                for (const auto& [id, pixels] : r.pendingPixels)
                {
                    r.frame.push_back(CMD_PIXELS);
                    put(r.frame, id);
                    put(r.frame, pixels.version);
                    put(r.frame, pixels.width);
                    put(r.frame, pixels.height);
                    r.frame.insert(r.frame.end(), pixels.rgba.begin(), pixels.rgba.end());
                }
                r.frame.insert(r.frame.end(), r.commands.begin(), r.commands.end());
                r.hash = std::hash<std::string_view>()(std::string_view((const char*)r.frame.data(), r.frame.size()));
            }

            const std::vector<uint8_t>& frameData()
            {
                return rec().frame;
            }

            size_t frameHash()
            {
                return rec().hash;
            }

            void markPublished()
            {
                Recorder& r = rec();
                r.pendingDefs.clear();
                r.pendingDefCount = 0;
                for (const auto& [id, pixels] : r.pendingPixels)
                {
                    r.sentPixels[id] = pixels.version;
                }
                r.pendingPixels.clear();
            }
        }
    }
}

//----------------------------------------------------------------------------
// llrender.cpp: LLRender's immediate mode and UI matrix
//----------------------------------------------------------------------------
LLTexUnit* LLRender::getTexUnit(U32 index)
{
    // libcrystalfrost: the sky pass (cf_sky_draw.cpp) binds textures to numbered units: one per index
    if (cf::sky_draw::recording() && index < 4)
    {
        static LLTexUnit sSkyUnits[4] = { LLTexUnit(0), LLTexUnit(1), LLTexUnit(2), LLTexUnit(3) };
        return &sSkyUnits[index];
    }
    return &mDummyTexUnit;      // libcrystalfrost: one unit; only unit 0 is used by the UI
}

void LLRender::begin(const GLuint& mode)
{
    if (cf::bake_raster::active())
    {
        cf::bake_raster::beginPrimitive();  // the agent's avatar compositing (cf_bake_raster.h)
        return;
    }
    Recorder& r = rec();
    if (r.inPrimitive)
    {
        emitPrimitive();
    }
    r.mode = (U8)mode;
    r.inPrimitive = true;
}

void LLRender::end()
{
    if (cf::bake_raster::active())
    {
        cf::bake_raster::endPrimitive();
        return;
    }
    Recorder& r = rec();
    if (r.inPrimitive)
    {
        emitPrimitive();
        r.inPrimitive = false;
    }
}

void LLRender::flush()
{
}

// llrender.cpp's matrix stack, verbatim (flush() records nothing). The UI draws in the UI matrix with an
// identity modelview (LLViewerWindow::draw() loads it); a few views move the UI matrix into the modelview and
// transform there (LLNetMap: scale, translate, rotate). vertex3f() applies the modelview as GL's vertex shader
// would; the projection is the window's (pixels), so it is not applied.
void LLRender::translatef(const GLfloat& x, const GLfloat& y, const GLfloat& z)
{
    flush();

    {
        mMatrix[mMatrixMode][mMatIdx[mMatrixMode]] = glm::translate(mMatrix[mMatrixMode][mMatIdx[mMatrixMode]], glm::vec3(x, y, z));
        mMatHash[mMatrixMode]++;
    }
}

void LLRender::scalef(const GLfloat& x, const GLfloat& y, const GLfloat& z)
{
    flush();

    {
        mMatrix[mMatrixMode][mMatIdx[mMatrixMode]] = glm::scale(mMatrix[mMatrixMode][mMatIdx[mMatrixMode]], glm::vec3(x, y, z));
        mMatHash[mMatrixMode]++;
    }
}

void LLRender::rotatef(const GLfloat& a, const GLfloat& x, const GLfloat& y, const GLfloat& z)
{
    flush();

    {
        mMatrix[mMatrixMode][mMatIdx[mMatrixMode]] = glm::rotate(mMatrix[mMatrixMode][mMatIdx[mMatrixMode]], glm::radians(a), glm::vec3(x,y,z));
        mMatHash[mMatrixMode]++;
    }
}

void LLRender::pushMatrix()
{
    flush();

    {
        if (mMatIdx[mMatrixMode] < LL_MATRIX_STACK_DEPTH-1)
        {
            mMatrix[mMatrixMode][mMatIdx[mMatrixMode]+1] = mMatrix[mMatrixMode][mMatIdx[mMatrixMode]];
            ++mMatIdx[mMatrixMode];
        }
        else
        {
            LL_WARNS() << "Matrix stack overflow." << LL_ENDL;
        }
    }
}

void LLRender::popMatrix()
{
    flush();
    {
        if (mMatIdx[mMatrixMode] > 0)
        {
            --mMatIdx[mMatrixMode];
            mMatHash[mMatrixMode]++;
        }
        else
        {
            LL_WARNS() << "Matrix stack underflow." << LL_ENDL;
        }
    }
}

void LLRender::loadMatrix(const GLfloat* m)
{
    flush();
    {
        mMatrix[mMatrixMode][mMatIdx[mMatrixMode]] = glm::make_mat4((GLfloat*) m);
        mMatHash[mMatrixMode]++;
    }
}

void LLRender::multMatrix(const GLfloat* m)
{
    flush();
    {
        mMatrix[mMatrixMode][mMatIdx[mMatrixMode]] *= glm::make_mat4(m);
        mMatHash[mMatrixMode]++;
    }
}

void LLRender::matrixMode(eMatrixMode mode)
{
    if (mode == MM_TEXTURE)
    {
        // libcrystalfrost: one texture unit (getTexUnit()), so the texture matrix is unit 0's
        mode = MM_TEXTURE0;
    }

    mMatrixMode = mode;
}

LLRender::eMatrixMode LLRender::getMatrixMode()
{
    if (mMatrixMode >= MM_TEXTURE0 && mMatrixMode <= MM_TEXTURE3)
    { //always return MM_TEXTURE if current matrix mode points at any texture matrix
        return MM_TEXTURE;
    }

    return mMatrixMode;
}

void LLRender::loadIdentity()
{
    flush();

    {
        llassert_always(mMatrixMode < NUM_MATRIX_MODES) ;

        mMatrix[mMatrixMode][mMatIdx[mMatrixMode]] = glm::identity<glm::mat4>();
        mMatHash[mMatrixMode]++;
    }
}

const glm::mat4& LLRender::getModelviewMatrix()
{
    return mMatrix[MM_MODELVIEW][mMatIdx[MM_MODELVIEW]];
}

const glm::mat4& LLRender::getProjectionMatrix()
{
    return mMatrix[MM_PROJECTION][mMatIdx[MM_PROJECTION]];
}

void LLRender::beginList(std::list<LLVertexBufferData>* list)
{
}

void LLRender::endList()
{
}

// verbatim (the strider buffer is the recorder's primitive)
void LLRender::vertex3f(const GLfloat& x, const GLfloat& y, const GLfloat& z)
{
    if (cf::bake_raster::active())
    {
        cf::bake_raster::vertex(x, y);      // pixels of the composite (LLTexLayerSetBuffer::pushProjection())
        return;
    }
    Recorder& r = rec();
    UiVertex v;
    F32 vz = z;
    if (mUIOffset.empty())
    {
        v.x = x;
        v.y = y;
    }
    else
    {
        LLVector4a vert(x, y, z);
        vert.add(mUIOffset.back());
        vert.mul(mUIScale.back());
        v.x = vert.getF32ptr()[0];
        v.y = vert.getF32ptr()[1];
        vz = vert.getF32ptr()[2];
    }
    applyModelview(getModelviewMatrix(), v, vz);   // libcrystalfrost: GL's vertex shader
    v.u = r.u;
    v.v = r.v;
    v.color = r.color;
    r.primitive.push_back(v);
}

// Pre-transformed by the UI matrix; the modelview still applies (GL's vertex shader).
void LLRender::vertexBatchPreTransformed(LLVector4a* verts, S32 vert_count)
{
    Recorder& r = rec();
    const glm::mat4& mv = getModelviewMatrix();
    for (S32 i = 0; i < vert_count; i++)
    {
        UiVertex v{ verts[i].getF32ptr()[0], verts[i].getF32ptr()[1], r.u, r.v, r.color };
        applyModelview(mv, v, verts[i].getF32ptr()[2]);
        r.primitive.push_back(v);
    }
}

void LLRender::vertexBatchPreTransformed(LLVector4a* verts, LLVector2* uvs, S32 vert_count)
{
    Recorder& r = rec();
    const glm::mat4& mv = getModelviewMatrix();
    for (S32 i = 0; i < vert_count; i++)
    {
        UiVertex v{ verts[i].getF32ptr()[0], verts[i].getF32ptr()[1], uvs[i].mV[0], uvs[i].mV[1], r.color };
        applyModelview(mv, v, verts[i].getF32ptr()[2]);
        r.primitive.push_back(v);
    }
}

void LLRender::vertexBatchPreTransformed(LLVector4a* verts, LLVector2* uvs, LLColor4U* colors, S32 vert_count)
{
    Recorder& r = rec();
    const glm::mat4& mv = getModelviewMatrix();
    for (S32 i = 0; i < vert_count; i++)
    {
        UiVertex v{ verts[i].getF32ptr()[0], verts[i].getF32ptr()[1], uvs[i].mV[0], uvs[i].mV[1], colors[i] };
        applyModelview(mv, v, verts[i].getF32ptr()[2]);
        r.primitive.push_back(v);
    }
}

void LLRender::vertex2i(const GLint& x, const GLint& y)
{
    vertex3f((GLfloat) x, (GLfloat) y, 0);
}

void LLRender::vertex2f(const GLfloat& x, const GLfloat& y)
{
    vertex3f(x,y,0);
}

void LLRender::vertex2fv(const GLfloat* v)
{
    vertex3f(v[0], v[1], 0);
}

void LLRender::vertex3fv(const GLfloat* v)
{
    vertex3f(v[0], v[1], v[2]);
}

void LLRender::texCoord2f(const GLfloat& x, const GLfloat& y)
{
    if (cf::bake_raster::active())
    {
        cf::bake_raster::texCoord(x, y);
        return;
    }
    Recorder& r = rec();
    r.u = x;
    r.v = y;
}

void LLRender::texCoord2i(const GLint& x, const GLint& y)
{
    texCoord2f((GLfloat) x, (GLfloat) y);
}

void LLRender::texCoord2fv(const GLfloat* tc)
{
    texCoord2f(tc[0], tc[1]);
}

void LLRender::color4ub(const GLubyte& r, const GLubyte& g, const GLubyte& b, const GLubyte& a)
{
    if (cf::bake_raster::active())
    {
        cf::bake_raster::color(r / 255.f, g / 255.f, b / 255.f, a / 255.f);
        return;
    }
    rec().color = LLColor4U(r, g, b, a);
}

void LLRender::color4ubv(const GLubyte* c)
{
    color4ub(c[0], c[1], c[2], c[3]);
}

void LLRender::color4f(const GLfloat& r, const GLfloat& g, const GLfloat& b, const GLfloat& a)
{
    if (cf::bake_raster::active())
    {
        cf::bake_raster::color(r, g, b, a);     // GL's float vertex colour
        return;
    }
    color4ub((GLubyte) (llclamp(r, 0.f, 1.f)*255),
        (GLubyte) (llclamp(g, 0.f, 1.f)*255),
        (GLubyte) (llclamp(b, 0.f, 1.f)*255),
        (GLubyte) (llclamp(a, 0.f, 1.f)*255));
}

void LLRender::color4fv(const GLfloat* c)
{
    color4f(c[0],c[1],c[2],c[3]);
}

void LLRender::color3f(const GLfloat& r, const GLfloat& g, const GLfloat& b)
{
    color4f(r,g,b,1);
}

void LLRender::color3fv(const GLfloat* c)
{
    color4f(c[0],c[1],c[2],1);
}

// The UI shader reads the vertex colour; the diffuse colour uniform is unused by the UI.
void LLRender::diffuseColor4fv(const F32* c)
{
}

void LLRender::setLineWidth(F32 width)
{
    rec().lineWidth = llmax(width, 1.f);
}

// verbatim
void LLRender::translateUI(F32 x, F32 y, F32 z)
{
    if (mUIOffset.empty())
    {
        LL_ERRS() << "Need to push a UI translation frame before offsetting" << LL_ENDL;
    }

    mUIOffset.back().add(LLVector4a(x, y, z));
}

// verbatim
void LLRender::scaleUI(F32 x, F32 y, F32 z)
{
    if (mUIScale.empty())
    {
        LL_ERRS() << "Need to push a UI transformation frame before scaling." << LL_ENDL;
    }

    mUIScale.back().mul(LLVector4a(x, y, z));
}

// verbatim
void LLRender::pushUIMatrix()
{
    if (mUIOffset.empty())
    {
        mUIOffset.emplace_back(0.f);
    }
    else
    {
        mUIOffset.push_back(mUIOffset.back());
    }

    if (mUIScale.empty())
    {
        mUIScale.emplace_back(1.f);
    }
    else
    {
        mUIScale.push_back(mUIScale.back());
    }
}

// verbatim
void LLRender::popUIMatrix()
{
    if (mUIOffset.empty())
    {
        LL_ERRS() << "UI offset stack blown." << LL_ENDL;
    }
    mUIOffset.pop_back();
    mUIScale.pop_back();
}

// verbatim
LLVector3 LLRender::getUITranslation()
{
    if (mUIOffset.empty())
    {
        return LLVector3::zero;
    }

    return LLVector3(mUIOffset.back().getF32ptr());
}

// verbatim
LLVector3 LLRender::getUIScale()
{
    if (mUIScale.empty())
    {
        return LLVector3::all_one;
    }

    return LLVector3(mUIScale.back().getF32ptr());
}

// verbatim
void LLRender::loadUIIdentity()
{
    if (mUIOffset.empty())
    {
        LL_ERRS() << "Need to push UI translation frame before clearing offset." << LL_ENDL;
    }

    mUIOffset.back().clear();
    mUIScale.back().splat(1);
}

//----------------------------------------------------------------------------
// LLTexUnit: unit 0's bound texture
//----------------------------------------------------------------------------
LLTexUnit::LLTexUnit(S32 index)
{
    mIndex = index;
}

void LLTexUnit::enable(eTextureType type)
{
}

void LLTexUnit::disable(void)
{
}

bool LLTexUnit::bind(LLTexture* texture, bool for_rendering, bool forceBind)
{
    if (cf::bake_raster::active())
    {
        cf::bake_raster::bind(texture);
        return texture != nullptr;
    }
    if (cf::sky_draw::recording())
    {
        cf::sky_draw::onUnitBind(mIndex, texture);   // the sky pass (cf_sky_draw.cpp)
        return texture != nullptr;
    }
    Recorder& r = rec();
    if (!texture)
    {
        r.texture = TEXTURE_NONE;
        return false;
    }
    const std::string key = r.namer ? r.namer(texture) : std::string();
    r.texture = key.empty() ? TEXTURE_UNKNOWN : defineTexture(key);
    // libcrystalfrost: a texture whose pixels the library owns brings them along when they changed
    if (r.pixels && recording() && key.compare(0, 7, "pixels:") == 0)
    {
        auto pending = r.pendingPixels.find(r.texture);
        const U32 have = pending != r.pendingPixels.end() ? pending->second.version : r.sentPixels[r.texture];
        Recorder::Pixels pixels;
        if (r.pixels(texture, have, pixels.version, pixels.width, pixels.height, pixels.rgba)
            && pixels.rgba.size() == (size_t)pixels.width * pixels.height * 4)
        {
            r.pendingPixels[r.texture] = std::move(pixels);
        }
    }
    return !key.empty();
}

// CF-CUT(GL): GL images (the font glyph atlases, which the library does not draw)
bool LLTexUnit::bind(LLImageGL* texture, bool for_rendering, bool forceBind, S32 usename)
{
    rec().texture = texture ? TEXTURE_UNKNOWN : TEXTURE_NONE;
    return false;
}

bool LLTexUnit::bind(LLRenderTarget* renderTarget, bool bindDepth)
{
    rec().texture = TEXTURE_UNKNOWN;
    return false;
}

bool LLTexUnit::bindManual(eTextureType type, U32 texture, bool hasMips)
{
    rec().texture = TEXTURE_UNKNOWN;
    return false;
}

void LLTexUnit::unbind(eTextureType type)
{
    if (cf::bake_raster::active())
    {
        cf::bake_raster::unbind();
        return;
    }
    if (cf::sky_draw::recording())
    {
        cf::sky_draw::onUnitUnbind(mIndex);
        return;
    }
    rec().texture = TEXTURE_NONE;
}

void LLTexUnit::setTextureAddressMode(eTextureAddressMode mode)
{
}

void LLTexUnit::setTextureFilteringOption(LLTexUnit::eTextureFilterOptions option)
{
}

U32 LLTexUnit::getInternalType(eTextureType type)
{
    return 0;
}

//----------------------------------------------------------------------------
// The solid-colour shader (gl_draw_scaled_image_with_border(solid_color)): the texture's alpha, the vertex colour
//----------------------------------------------------------------------------
void LLGLSLShader::bind()
{
    if (cf::bake_raster::active())
    {
        return;     // gAlphaMaskProgram: the raster shades as alphamaskF.glsl does
    }
    if (cf::sky_draw::recording())
    {
        cf::sky_draw::onBind(this);   // the sky pass (cf_sky_draw.cpp)
        return;
    }
    rec().solid = (this == &gSolidColorProgram);
}

void LLGLSLShader::unbind()
{
    if (cf::bake_raster::active())
    {
        return;
    }
    if (cf::sky_draw::recording())
    {
        cf::sky_draw::onUnbind(nullptr);   // static: the bound program
        return;
    }
    rec().solid = false;
}

//----------------------------------------------------------------------------
// llgl.cpp LLGLState: the scissor test's state (LLScreenClipRect)
//----------------------------------------------------------------------------
LLGLState::LLGLState(LLGLenum state, S32 enabled) :
    mState(state), mWasEnabled(false), mIsEnabled(false)
{
    if (mState == GL_SCISSOR_TEST)
    {
        mWasEnabled = mIsEnabled = rec().scissorOn;
        setEnabled(enabled);
    }
}

LLGLState::~LLGLState()
{
    if (mState == GL_SCISSOR_TEST && mIsEnabled != mWasEnabled)
    {
        rec().scissorOn = mWasEnabled;
    }
}

void LLGLState::setEnabled(S32 enabled)
{
    if (enabled == CURRENT_STATE || mState != GL_SCISSOR_TEST)
    {
        return;
    }
    mIsEnabled = enabled != 0;
    rec().scissorOn = mIsEnabled;
}

// glScissor (LLScreenClipRect::updateScissorRegion())
static void APIENTRY cf_ui_scissor(GLint x, GLint y, GLsizei w, GLsizei h)
{
    Recorder& r = rec();
    r.scissor.x = x;
    r.scissor.y = y;
    r.scissor.w = w;
    r.scissor.h = h;
}
PFNGLSCISSORPROC glScissor = cf_ui_scissor;
