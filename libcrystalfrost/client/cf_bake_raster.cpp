/*
 * libcrystalfrost - the CPU raster for the agent's avatar compositing (see cf_bake_raster.h).
 *
 * This library is derived from the Firestorm viewer and is licensed under
 * the GNU Lesser General Public License, version 2.1.
 */
#include "linden_common.h"

#include "cf_bake_raster.h"

#include "llgltexture.h"
#include "llglheaders.h"
#include "llimage.h"
#include "llviewertexture.h"    // port/seams: LLViewerFetchedTexture, cf::textureSource()

#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstring>
#include <map>
#include <thread>
#include <unordered_map>
#include <vector>

namespace cf::bake_raster
{
    namespace
    {
        struct TexRef
        {
            LLPointer<LLImageRaw> raw;      // released on the library thread (the job is destroyed there)
            bool                  alpha = false;
        };

        // One recorded draw (a rectangle with the state it was drawn with) or readback.
        struct Op
        {
            bool  readback = false;
            S32   x0 = 0, y0 = 0, x1 = 0, y1 = 0;   // the rectangle, or the readback's x, y, width, height
            F32   u0 = 0.f, v0 = 0.f, u1 = 0.f, v1 = 0.f;
            F32   color[4] = { 1.f, 1.f, 1.f, 1.f };
            bool  writeColor = true, writeAlpha = true;
            LLRender::eBlendFactor src = LLRender::BF_SOURCE_ALPHA, dst = LLRender::BF_ONE_MINUS_SOURCE_ALPHA;
            F32   minAlpha = 0.f;
            S32   texture = -1;                       // index into Job::textures
            bool  alphaFormat = false;               // readback: GL_ALPHA (else GL_RGBA)
        };
    }

    struct Job
    {
        S32                           width = 0, height = 0;
        std::vector<Op>               ops;
        std::vector<TexRef>           textures;
        std::vector<std::vector<U8>>  results;      // each readback's pixels, as glReadPixels() writes them
        std::vector<U8>               target;       // API 71: the finished composite (RGBA8, GL's row order)
        std::atomic<bool>             done{ false };
        std::thread                   worker;

        ~Job()
        {
            if (worker.joinable())
            {
                worker.join();      // only when a session ends mid-bake: the job finishes on its own
            }
        }
    };

    namespace
    {
        struct Vertex
        {
            F32 x, y, u, v;
        };

        enum class Mode { OFF, RECORD, REPLAY };

        struct State
        {
            Mode                 mode = Mode::OFF;
            bool                 missing = false;
            JobPtr               job;
            size_t               nextReadback = 0;
            bool                 mismatch = false;

            bool                 writeColor = true, writeAlpha = true;
            LLRender::eBlendFactor src = LLRender::BF_SOURCE_ALPHA, dst = LLRender::BF_ONE_MINUS_SOURCE_ALPHA;
            F32                  minAlpha = 0.f;
            F32                  color[4] = { 1.f, 1.f, 1.f, 1.f };
            F32                  u = 0.f, v = 0.f;
            LLTexture*           texture = nullptr;
            std::vector<Vertex>  primitive;
            std::map<const LLImageRaw*, S32> textureIndex;
        };

        thread_local State sState;

        struct Stored
        {
            LLPointer<LLImageRaw> raw;
            bool                  alpha = false;
        };
        std::unordered_map<const LLGLTexture*, Stored> sStored;     // the library thread only

        // The pixels behind a bound texture: stored from a raw image, or a fetched texture's decoded image.
        LLImageRaw* pixelsOf(LLTexture* texture, bool& alpha_format)
        {
            alpha_format = false;
            LLGLTexture* gl = dynamic_cast<LLGLTexture*>(texture);
            if (!gl)
            {
                return nullptr;
            }
            auto stored = sStored.find(gl);
            if (stored != sStored.end())
            {
                alpha_format = stored->second.alpha;
                return stored->second.raw;
            }
            if (LLViewerFetchedTexture* fetched = dynamic_cast<LLViewerFetchedTexture*>(gl))
            {
                if (LLImageRaw* raw = fetched->getSavedRawImage())
                {
                    return raw;
                }
                return fetched->getRawImage();
            }
            return nullptr;
        }

        //------------------------------------------------------------------
        // The worker: rasterizes a recorded job
        //------------------------------------------------------------------
        struct ByteToFloat
        {
            F32 v[256];
            ByteToFloat() { for (S32 i = 0; i < 256; ++i) v[i] = i * (1.f / 255.f); }
        };
        const ByteToFloat sB2F;

        inline F32 factor(LLRender::eBlendFactor f, const F32 src[4], const F32 dst[4], S32 ch)
        {
            switch (f)
            {
            case LLRender::BF_ONE:                    return 1.f;
            case LLRender::BF_ZERO:                   return 0.f;
            case LLRender::BF_DEST_COLOR:             return dst[ch];
            case LLRender::BF_SOURCE_COLOR:           return src[ch];
            case LLRender::BF_ONE_MINUS_DEST_COLOR:   return 1.f - dst[ch];
            case LLRender::BF_ONE_MINUS_SOURCE_COLOR: return 1.f - src[ch];
            case LLRender::BF_DEST_ALPHA:             return dst[3];
            case LLRender::BF_SOURCE_ALPHA:           return src[3];
            case LLRender::BF_ONE_MINUS_DEST_ALPHA:   return 1.f - dst[3];
            case LLRender::BF_ONE_MINUS_SOURCE_ALPHA: return 1.f - src[3];
            default:                                  return 1.f;
            }
        }

        // The RGBA GL samples from a raw image: GL_ALPHA8 images are (0, 0, 0, a); one channel otherwise is
        // luminance, two luminance + alpha (LLImageGL's formats for 1 and 2 components).
        void toRGBA(const LLImageRaw* raw, bool alpha_format, std::vector<U8>& out)
        {
            const S32 w = raw->getWidth(), h = raw->getHeight(), c = raw->getComponents();
            const U8* src = raw->getData();
            out.resize((size_t)w * h * 4);
            for (S32 i = 0; i < w * h; ++i)
            {
                const U8* p = src + (size_t)i * c;
                U8* o = &out[(size_t)i * 4];
                switch (c)
                {
                case 1:
                    if (alpha_format) { o[0] = o[1] = o[2] = 0; o[3] = p[0]; }
                    else              { o[0] = o[1] = o[2] = p[0]; o[3] = 255; }
                    break;
                case 2:  o[0] = o[1] = o[2] = p[0]; o[3] = p[1]; break;
                case 3:  o[0] = p[0]; o[1] = p[1]; o[2] = p[2]; o[3] = 255; break;
                default: o[0] = p[0]; o[1] = p[1]; o[2] = p[2]; o[3] = p[3]; break;
                }
            }
        }

        // Bilinear resample of an RGBA8 image (GL's filtered lookup of a texture stretched over a rectangle).
        void resample(const std::vector<U8>& src, S32 sw, S32 sh, std::vector<U8>& out, S32 w, S32 h)
        {
            out.resize((size_t)w * h * 4);
            for (S32 y = 0; y < h; ++y)
            {
                const F32 fy = std::clamp(((F32)y + 0.5f) * sh / h - 0.5f, 0.f, (F32)(sh - 1));
                const S32 y0 = (S32)fy, y1 = std::min(y0 + 1, sh - 1);
                const F32 ty = fy - y0;
                for (S32 x = 0; x < w; ++x)
                {
                    const F32 fx = std::clamp(((F32)x + 0.5f) * sw / w - 0.5f, 0.f, (F32)(sw - 1));
                    const S32 x0 = (S32)fx, x1 = std::min(x0 + 1, sw - 1);
                    const F32 tx = fx - x0;
                    const U8* a = &src[((size_t)y0 * sw + x0) * 4];
                    const U8* b = &src[((size_t)y0 * sw + x1) * 4];
                    const U8* c = &src[((size_t)y1 * sw + x0) * 4];
                    const U8* d = &src[((size_t)y1 * sw + x1) * 4];
                    U8* o = &out[((size_t)y * w + x) * 4];
                    for (S32 k = 0; k < 4; ++k)
                    {
                        const F32 top = a[k] + (b[k] - a[k]) * tx;
                        const F32 bot = c[k] + (d[k] - c[k]) * tx;
                        o[k] = (U8)(top + (bot - top) * ty + 0.5f);
                    }
                }
            }
        }

        void execute(Job& job)
        {
            const S32 W = job.width, H = job.height;
            std::vector<U8> target((size_t)W * H * 4, 0);
            std::vector<std::vector<U8>> rgba(job.textures.size());
            std::map<std::tuple<S32, S32, S32>, std::vector<U8>> sampled;
            const F32* b2f = sB2F.v;

            for (const Op& op : job.ops)
            {
                if (op.readback)
                {
                    const bool alpha = op.alphaFormat;
                    const S32 w = op.x1, h = op.y1;
                    const size_t stride = alpha ? (size_t)((w + 3) & ~3) : (size_t)w * 4;
                    std::vector<U8> out(stride * h, 0);
                    for (S32 row = 0; row < h; ++row)
                    {
                        for (S32 col = 0; col < w; ++col)
                        {
                            const S32 sx = op.x0 + col, sy = op.y0 + row;
                            if (sx < 0 || sy < 0 || sx >= W || sy >= H) continue;
                            const U8* p = &target[((size_t)sy * W + sx) * 4];
                            if (alpha) out[row * stride + col] = p[3];
                            else std::memcpy(&out[row * stride + col * 4], p, 4);
                        }
                    }
                    job.results.push_back(std::move(out));
                    continue;
                }

                const S32 x0 = op.x0, y0 = op.y0, x1 = op.x1, y1 = op.y1;
                const S32 cx0 = std::max(x0, 0), cy0 = std::max(y0, 0);
                const S32 cx1 = std::min(x1, W), cy1 = std::min(y1, H);
                if (cx0 >= cx1 || cy0 >= cy1) continue;
                const S32 rw = x1 - x0, rh = y1 - y0;

                const std::vector<U8>* tex = nullptr;
                if (op.texture >= 0)
                {
                    auto key = std::make_tuple(op.texture, rw, rh);
                    auto it = sampled.find(key);
                    if (it == sampled.end())
                    {
                        const TexRef& ref = job.textures[op.texture];
                        std::vector<U8>& full = rgba[op.texture];
                        if (full.empty())
                        {
                            toRGBA(ref.raw.get(), ref.alpha, full);
                        }
                        std::vector<U8> scaled;
                        if (ref.raw->getWidth() == rw && ref.raw->getHeight() == rh)
                        {
                            scaled = full;
                        }
                        else
                        {
                            resample(full, ref.raw->getWidth(), ref.raw->getHeight(), scaled, rw, rh);
                        }
                        it = sampled.emplace(key, std::move(scaled)).first;
                    }
                    tex = &it->second;
                }

                const bool write[4] = { op.writeColor, op.writeColor, op.writeColor, op.writeAlpha };
                std::vector<S32> tex_x(cx1 - cx0);
                for (S32 px = cx0; px < cx1; ++px)
                {
                    const F32 fx = ((F32)(px - x0) + 0.5f) / (F32)rw;
                    tex_x[px - cx0] = std::clamp((S32)std::floor((op.u0 + fx * (op.u1 - op.u0)) * rw), 0, rw - 1);
                }
                for (S32 py = cy0; py < cy1; ++py)
                {
                    const F32 fy = ((F32)(py - y0) + 0.5f) / (F32)rh;
                    const S32 ty = std::clamp((S32)std::floor((op.v0 + fy * (op.v1 - op.v0)) * rh), 0, rh - 1);
                    U8* row = &target[(size_t)py * W * 4];
                    for (S32 px = cx0; px < cx1; ++px)
                    {
                        F32 src[4] = { op.color[0], op.color[1], op.color[2], op.color[3] };
                        if (tex)
                        {
                            const U8* t = &(*tex)[((size_t)ty * rw + tex_x[px - cx0]) * 4];
                            src[0] *= b2f[t[0]]; src[1] *= b2f[t[1]]; src[2] *= b2f[t[2]]; src[3] *= b2f[t[3]];
                        }
                        // alphamaskF.glsl: discard below minimum_alpha, then max(col, 0)
                        if (src[3] < op.minAlpha) continue;
                        U8* d = row + (size_t)px * 4;
                        const F32 dst[4] = { b2f[d[0]], b2f[d[1]], b2f[d[2]], b2f[d[3]] };
                        for (S32 c = 0; c < 4; ++c)
                        {
                            if (!write[c]) continue;
                            const F32 out = std::max(src[c], 0.f) * factor(op.src, src, dst, c) + dst[c] * factor(op.dst, src, dst, c);
                            d[c] = (U8)(std::clamp(out, 0.f, 1.f) * 255.f + 0.5f);
                        }
                    }
                }
            }
            job.target = std::move(target);     // API 71: the appearance editor's local composite (finalPixels())
        }
    }

    //----------------------------------------------------------------------
    // The passes
    //----------------------------------------------------------------------
    void beginRecord(S32 width, S32 height)
    {
        State& s = sState;
        s = State();
        s.mode = Mode::RECORD;
        s.job = std::make_shared<Job>();
        s.job->width = width;
        s.job->height = height;
    }

    JobPtr endRecord()
    {
        State& s = sState;
        JobPtr job = s.missing ? nullptr : s.job;
        sState = State();
        if (job)
        {
            Job* raw = job.get();
            job->worker = std::thread([raw]()
            {
                execute(*raw);
                raw->done = true;
            });
        }
        return job;
    }

    bool jobReady(const JobPtr& job)
    {
        if (job && job->done && job->worker.joinable())
        {
            job->worker.join();
        }
        return job && job->done;
    }

    const std::vector<U8>* finalPixels(const JobPtr& job, S32& width, S32& height)
    {
        if (!job || !job->done || job->target.empty())
        {
            return nullptr;
        }
        width = job->width;
        height = job->height;
        return &job->target;
    }

    void beginReplay(const JobPtr& job)
    {
        State& s = sState;
        s = State();
        s.mode = Mode::REPLAY;
        s.job = job;
    }

    bool endReplay()
    {
        State& s = sState;
        const bool ok = !s.mismatch && s.job && s.nextReadback == s.job->results.size();
        sState = State();
        return ok;
    }

    bool active()    { return sState.mode != Mode::OFF; }
    bool recording() { return sState.mode == Mode::RECORD; }
    bool replaying() { return sState.mode == Mode::REPLAY; }

    //----------------------------------------------------------------------
    // llrender state
    //----------------------------------------------------------------------
    void setColorMask(bool write_color, bool write_alpha)
    {
        sState.writeColor = write_color;
        sState.writeAlpha = write_alpha;
    }

    // llrender.cpp LLRender::setSceneBlendType(), verbatim
    void setSceneBlendType(LLRender::eBlendType type)
    {
        switch (type)
        {
        case LLRender::BT_ALPHA:          blendFunc(LLRender::BF_SOURCE_ALPHA, LLRender::BF_ONE_MINUS_SOURCE_ALPHA); break;
        case LLRender::BT_ADD:            blendFunc(LLRender::BF_ONE, LLRender::BF_ONE); break;
        case LLRender::BT_ADD_WITH_ALPHA: blendFunc(LLRender::BF_SOURCE_ALPHA, LLRender::BF_ONE); break;
        case LLRender::BT_MULT:           blendFunc(LLRender::BF_DEST_COLOR, LLRender::BF_ZERO); break;
        case LLRender::BT_MULT_ALPHA:     blendFunc(LLRender::BF_DEST_ALPHA, LLRender::BF_ZERO); break;
        case LLRender::BT_MULT_X2:        blendFunc(LLRender::BF_DEST_COLOR, LLRender::BF_SOURCE_COLOR); break;
        case LLRender::BT_REPLACE:        blendFunc(LLRender::BF_ONE, LLRender::BF_ZERO); break;
        default:
            LL_ERRS() << "Unknown Scene Blend Type: " << type << LL_ENDL;
            break;
        }
    }

    void blendFunc(LLRender::eBlendFactor sfactor, LLRender::eBlendFactor dfactor)
    {
        sState.src = sfactor;
        sState.dst = dfactor;
    }

    void setMinimumAlpha(F32 minimum)
    {
        sState.minAlpha = minimum;
    }

    void bind(LLTexture* texture)
    {
        sState.texture = texture;
    }

    void unbind()
    {
        sState.texture = nullptr;   // LLTexUnit::unbind() binds the white texture: the vertex colour alone
    }

    void color(F32 r, F32 g, F32 b, F32 a)
    {
        State& s = sState;
        s.color[0] = r; s.color[1] = g; s.color[2] = b; s.color[3] = a;
    }

    void texCoord(F32 u, F32 v)
    {
        sState.u = u;
        sState.v = v;
    }

    void beginPrimitive()
    {
        sState.primitive.clear();
    }

    void vertex(F32 x, F32 y)
    {
        State& s = sState;
        if (s.mode == Mode::RECORD)
        {
            s.primitive.push_back({ x, y, s.u, s.v });
        }
    }

    // The compositor's primitives are rectangles (two triangles): recorded once, UVs from the corner vertices.
    void endPrimitive()
    {
        State& s = sState;
        if (s.mode != Mode::RECORD || s.primitive.size() < 3)
        {
            s.primitive.clear();
            return;
        }
        const Vertex* lo = &s.primitive[0];
        const Vertex* hi = &s.primitive[0];
        for (const Vertex& v : s.primitive)
        {
            if (v.x <= lo->x && v.y <= lo->y) lo = &v;
            if (v.x >= hi->x && v.y >= hi->y) hi = &v;
        }
        Op op;
        op.x0 = (S32)std::lround(lo->x); op.y0 = (S32)std::lround(lo->y);
        op.x1 = (S32)std::lround(hi->x); op.y1 = (S32)std::lround(hi->y);
        op.u0 = lo->u; op.v0 = lo->v; op.u1 = hi->u; op.v1 = hi->v;
        std::memcpy(op.color, s.color, sizeof(op.color));
        op.writeColor = s.writeColor; op.writeAlpha = s.writeAlpha;
        op.src = s.src; op.dst = s.dst;
        op.minAlpha = s.minAlpha;
        s.primitive.clear();
        if (op.x1 <= op.x0 || op.y1 <= op.y0)
        {
            return;
        }
        if (s.texture)
        {
            bool alpha_format = false;
            LLImageRaw* raw = pixelsOf(s.texture, alpha_format);
            if (!raw || raw->isBufferInvalid() || raw->getWidth() <= 0 || raw->getHeight() <= 0)
            {
                // A fetched texture's pixels are asked for (the render is incomplete); any other texture would
                // never get them, so it draws nothing rather than holding the bake back forever.
                if (!ensurePixels(dynamic_cast<LLGLTexture*>(s.texture)))
                {
                    s.missing = true;
                }
                return;
            }
            auto [it, inserted] = s.textureIndex.try_emplace(raw, (S32)s.job->textures.size());
            if (inserted)
            {
                s.job->textures.push_back({ raw, alpha_format });
            }
            op.texture = it->second;
        }
        s.job->ops.push_back(op);
    }

    void readPixels(S32 x, S32 y, S32 width, S32 height, U32 format, U32 type, void* data)
    {
        State& s = sState;
        if (!data || type != GL_UNSIGNED_BYTE || s.mode == Mode::OFF)
        {
            return;
        }
        const bool alpha = format == GL_ALPHA;
        const size_t bytes = (alpha ? (size_t)((width + 3) & ~3) : (size_t)width * 4) * height;
        if (s.mode == Mode::RECORD)
        {
            Op op;
            op.readback = true;
            op.x0 = x; op.y0 = y; op.x1 = width; op.y1 = height;
            op.alphaFormat = alpha;
            s.job->ops.push_back(op);
            std::memset(data, 0, bytes);    // the worker's pixels come in the replay
            return;
        }
        // replay: the worker's pixels for this readback
        if (s.nextReadback < s.job->results.size() && s.job->results[s.nextReadback].size() == bytes)
        {
            std::memcpy(data, s.job->results[s.nextReadback].data(), bytes);
        }
        else
        {
            s.mismatch = true;
            std::memset(data, 0, bytes);
        }
        ++s.nextReadback;
    }

    void storePixels(const LLGLTexture* texture, const LLImageRaw* raw)
    {
        if (texture && raw)
        {
            sStored[texture].raw = const_cast<LLImageRaw*>(raw);
        }
    }

    void setAlphaFormat(const LLGLTexture* texture, bool alpha)
    {
        if (texture)
        {
            sStored[texture].alpha = alpha;
        }
    }

    void forget(const LLGLTexture* texture)
    {
        sStored.erase(texture);
    }

    bool ensurePixels(LLGLTexture* texture)
    {
        LLViewerFetchedTexture* fetched = dynamic_cast<LLViewerFetchedTexture*>(texture);
        if (!fetched)
        {
            return true;    // a local texture: its pixels are stored when it is created
        }
        if (fetched->getSavedRawImage() || fetched->getRawImage())
        {
            return true;
        }
        // Firestorm composites from the GL texture; here the decoded image is kept (saveRawImage) and asked for.
        fetched->forceToSaveRawImage(0, F32_MAX);
        if (!fetched->isMissingAsset())
        {
            if (cf::TextureSource* source = cf::textureSource())
            {
                source->requestImage(fetched);
            }
        }
        return false;
    }
}
