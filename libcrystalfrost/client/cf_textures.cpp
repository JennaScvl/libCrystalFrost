/*
 * libcrystalfrost - texture pipeline.
 *
 * This library is derived from the Firestorm viewer and is licensed under
 * the GNU Lesser General Public License, version 2.1.
 */
#include "linden_common.h"

#include "cf_textures.h"
#include "cf_coro.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstring>
#include <mutex>
#include <sstream>

#include "cf_event_queue.h"
#include "cf_pick_mask.h"
#include "cf_http.h"
#include "libcrystalfrost.h"
#include "rgbcx.h"

#include "httpoptions.h"
#include "llassettype.h"
#include "llcorehttputil.h"
#include "llcoros.h"
#include "llfilesystem.h"
#include "llhttpconstants.h"
#include "llimagej2c.h"
#include "llimagejpeg.h"
#include "llmemory.h"
#include "v3math.h"
#include "threadpool.h"
#include "workqueue.h"

namespace cf::textures
{
    namespace
    {
        // rgbcx quality levels (0 fastest .. 18 best): low latency first.
        constexpr U32 BC1_LEVEL = 3;
        constexpr U32 BC3_LEVEL = 3;
        constexpr S32 MAX_DISCARD = 5; // MAX_DISCARD_LEVEL

        void ensureRgbcx()
        {
            static std::once_flag once;
            std::call_once(once, []() { rgbcx::init(); });
        }

        // BC1/BC3 blocks for every level of an RGBA8 mip chain (edge texels
        // are repeated into partial blocks of the small levels).
        void encodeBlocks(const U8* chain, S32 width, S32 height, S32 mips, bool bc3, std::vector<U8>& out)
        {
            const size_t block_bytes = bc3 ? 16 : 8;
            const U8* level = chain;
            S32 w = width;
            S32 h = height;
            U8 pixels[16 * 4];
            for (S32 m = 0; m < mips; ++m)
            {
                const S32 bx = std::max(1, (w + 3) / 4);
                const S32 by = std::max(1, (h + 3) / 4);
                const size_t base = out.size();
                out.resize(base + block_bytes * bx * by);
                U8* dst = out.data() + base;
                for (S32 y = 0; y < by; ++y)
                {
                    for (S32 x = 0; x < bx; ++x)
                    {
                        for (S32 j = 0; j < 4; ++j)
                        {
                            const S32 sy = std::min(y * 4 + j, h - 1);
                            for (S32 i = 0; i < 4; ++i)
                            {
                                const S32 sx = std::min(x * 4 + i, w - 1);
                                std::memcpy(pixels + (j * 4 + i) * 4, level + (static_cast<size_t>(sy) * w + sx) * 4, 4);
                            }
                        }
                        if (bc3)
                        {
                            rgbcx::encode_bc3(BC3_LEVEL, dst, pixels);
                        }
                        else
                        {
                            rgbcx::encode_bc1(BC1_LEVEL, dst, pixels, false, false);
                        }
                        dst += block_bytes;
                    }
                }
                level += static_cast<size_t>(w) * h * 4;
                w = std::max(1, w >> 1);
                h = std::max(1, h >> 1);
            }
        }

        size_t emitCompressed(const std::string& key, const LLUUID& source, const U8* rgba,
                              S32 width, S32 height, S32 components, S32 flags)
        {
            std::vector<U8> chain;
            const S32 mips = buildMipChainRGBA8(rgba, width, height, chain);
            const bool bc3 = (flags & CF_TEXTURE_HAS_ALPHA) != 0;

            Event event;
            event.type = CF_EVENT_TEXTURE;
            event.text = key;
            event.data.resize(sizeof(cf_texture));
            encodeBlocks(chain.data(), width, height, mips, bc3, event.data);
            auto* header = reinterpret_cast<cf_texture*>(event.data.data());
            std::memcpy(header->uuid, source.mData, sizeof(header->uuid));
            header->width = width;
            header->height = height;
            header->mip_count = mips;
            header->format = bc3 ? CF_PIXEL_BC3 : CF_PIXEL_BC1;
            header->components = components;
            header->flags = flags;
            const size_t bytes = event.data.size() - sizeof(cf_texture);
            events().push(std::move(event));
            return bytes;
        }
    }

    // Owns the decode threads; a named ThreadPool so its WorkQueue can be found.
    class DecodePool : public LL::ThreadPool
    {
    public:
        explicit DecodePool(S32 threads) : LL::ThreadPool("fsTextureDecode", threads) {}
    };

    std::vector<U8> toRGBA8(const LLImageRaw& raw)
    {
        const S32 w = raw.getWidth();
        const S32 h = raw.getHeight();
        const S32 c = raw.getComponents();
        const U8* src = raw.getData();
        std::vector<U8> out(static_cast<size_t>(w) * h * 4);
        for (S32 i = 0; i < w * h; ++i)
        {
            const U8* s = src + static_cast<size_t>(i) * c;
            U8* d = out.data() + static_cast<size_t>(i) * 4;
            switch (c)
            {
            case 1:  d[0] = d[1] = d[2] = s[0]; d[3] = 255; break;
            case 2:  d[0] = d[1] = d[2] = s[0]; d[3] = s[1]; break;
            case 3:  d[0] = s[0]; d[1] = s[1]; d[2] = s[2]; d[3] = 255; break;
            default: d[0] = s[0]; d[1] = s[1]; d[2] = s[2]; d[3] = s[3]; break;
            }
        }
        return out;
    }

    S32 analyzeAlpha(const U8* rgba, S32 width, S32 height)
    {
        // LLImageGL::analyzeAlphaData: a 16-bin histogram of alpha plus a
        // 2x2 box-filtered copy (which skews high-frequency alpha toward
        // mid-range, so it is less likely to be treated as a mask).
        const U32 w = static_cast<U32>(std::max(0, width));
        const U32 h = static_cast<U32>(std::max(0, height));
        U32 length = w * h;
        U32 sample[16] = {};
        U64 alphatotal = 0;
        bool translucent = false;
        const U8* alpha = rgba + 3;
        if (w >= 2 && h >= 2 && w % 2 == 0 && h % 2 == 0)
        {
            for (U32 y = 0; y < h; y += 2)
            {
                for (U32 x = 0; x < w; x += 2)
                {
                    const size_t i = static_cast<size_t>(y) * w + x;
                    const U32 s1 = alpha[i * 4];
                    const U32 s2 = alpha[(i + w) * 4];
                    const U32 s3 = alpha[(i + 1) * 4];
                    const U32 s4 = alpha[(i + w + 1) * 4];
                    ++sample[s1 / 16];
                    ++sample[s2 / 16];
                    ++sample[s3 / 16];
                    ++sample[s4 / 16];
                    const U32 asum = s1 + s2 + s3 + s4;
                    alphatotal += 2 * asum;
                    sample[asum / (16 * 4)] += 4;
                    translucent = translucent || asum != 4 * 255;
                }
            }
            length *= 2; // everything was sampled twice
        }
        else
        {
            for (U32 i = 0; i < length; ++i)
            {
                const U32 s1 = alpha[static_cast<size_t>(i) * 4];
                alphatotal += s1;
                ++sample[s1 / 16];
                translucent = translucent || s1 != 255;
            }
        }

        U32 midrange = 0;
        for (U32 i = 2; i < 13; ++i)
        {
            midrange += sample[i];
        }
        U32 lower = 0;
        for (U32 i = 0; i < 8; ++i)
        {
            lower += sample[i];
        }
        U32 upper = 0;
        for (U32 i = 8; i < 16; ++i)
        {
            upper += sample[i];
        }
        // Not a mask: too much mid-range alpha, or everything clumped in one
        // half of the range without being fully clear / fully opaque.
        const bool mask = !(midrange > length / 48
                            || (lower == length && alphatotal != 0)
                            || (upper == length && alphatotal != static_cast<U64>(255) * length));
        return (translucent ? static_cast<S32>(CF_TEXTURE_HAS_ALPHA) : 0)
             | (mask ? static_cast<S32>(CF_TEXTURE_ALPHA_MASK) : 0);
    }

    size_t emitTexture(const std::string& key, const LLUUID& source, const U8* rgba,
                       S32 width, S32 height, S32 components, S32 flags)
    {
        Event event;
        event.type = CF_EVENT_TEXTURE;
        event.text = key;
        event.data.resize(sizeof(cf_texture));
        const S32 mips = buildMipChainRGBA8(rgba, width, height, event.data);
        auto* header = reinterpret_cast<cf_texture*>(event.data.data());
        std::memcpy(header->uuid, source.mData, sizeof(header->uuid));
        header->width = width;
        header->height = height;
        header->mip_count = mips;
        header->format = CF_PIXEL_RGBA8;
        header->components = components;
        header->flags = flags;
        const size_t bytes = event.data.size() - sizeof(cf_texture);
        events().push(std::move(event));
        return bytes;
    }

    S32 buildMipChainRGBA8(const U8* rgba, S32 width, S32 height, std::vector<U8>& out)
    {
        S32 levels = 1;
        const size_t base = out.size();
        out.insert(out.end(), rgba, rgba + static_cast<size_t>(width) * height * 4);
        size_t prev_offset = base;
        S32 w = width;
        S32 h = height;
        while (w > 1 || h > 1)
        {
            const S32 nw = std::max(1, w >> 1);
            const S32 nh = std::max(1, h >> 1);
            const size_t offset = out.size();
            out.resize(offset + static_cast<size_t>(nw) * nh * 4);
            const U8* src = out.data() + prev_offset;
            U8* dst = out.data() + offset;
            for (S32 y = 0; y < nh; ++y)
            {
                const S32 y0 = std::min(y * 2, h - 1);
                const S32 y1 = std::min(y * 2 + 1, h - 1);
                for (S32 x = 0; x < nw; ++x)
                {
                    const S32 x0 = std::min(x * 2, w - 1);
                    const S32 x1 = std::min(x * 2 + 1, w - 1);
                    for (S32 ch = 0; ch < 4; ++ch)
                    {
                        const U32 sum = src[(static_cast<size_t>(y0) * w + x0) * 4 + ch]
                                      + src[(static_cast<size_t>(y0) * w + x1) * 4 + ch]
                                      + src[(static_cast<size_t>(y1) * w + x0) * 4 + ch]
                                      + src[(static_cast<size_t>(y1) * w + x1) * 4 + ch];
                        dst[(static_cast<size_t>(y) * nw + x) * 4 + ch] = static_cast<U8>((sum + 2) / 4);
                    }
                }
            }
            prev_offset = offset;
            w = nw;
            h = nh;
            ++levels;
        }
        return levels;
    }

    std::vector<U8> bumpNormalMap(const LLImageRaw& raw, const std::vector<U8>& rgba, S32 code, F32 norm_scale)
    {
        const S32 w = raw.getWidth();
        const S32 h = raw.getHeight();
        const S32 components = raw.getComponents();
        const U8* src = raw.getData();
        std::vector<U8> out(static_cast<size_t>(w) * h * 4);
        if (w <= 0 || h <= 0 || !src)
        {
            return out;
        }
        const bool luminance = code == 1 || code == 2;   // BE_BRIGHTNESS, BE_DARKNESS
        // The height field in the units of each source's z: normgenF scales its luminance (0..1) by 512,
        // generateNormalMapFromAlpha uses the last channel's byte values.
        std::vector<F32> height(static_cast<size_t>(w) * h);
        for (size_t i = 0; i < height.size(); ++i)
        {
            if (luminance)
            {
                // normgenF getBumpValue: dot(rgb, (0.2995, 0.5875, 0.1145)), inverted for BE_DARKNESS
                const U8* c = &rgba[i * 4];
                F32 l = (c[0] * 0.2995f + c[1] * 0.5875f + c[2] * 0.1145f) / 255.f;
                if (code == 2)
                {
                    l = 1.f - l;
                }
                height[i] = l * 512.f;   // normgenF's scaler
            }
            else
            {
                height[i] = static_cast<F32>(src[i * components + components - 1]);
            }
        }
        // Both: each texel's neighbours, wrapping (generateNormalMapFromAlpha's modulo; normgenF samples the source
        // one texel away with its repeat addressing), and the sum of the four cross products.
        for (S32 j = 0; j < h; ++j)
        {
            const S32 up_row = (j + h - 1) % h;
            const S32 down_row = (j + 1) % h;
            for (S32 i = 0; i < w; ++i)
            {
                const S32 left_col = (i + w - 1) % w;
                const S32 right_col = (i + 1) % w;
                const F32 c = height[static_cast<size_t>(j) * w + i];
                const LLVector3 right(norm_scale, 0.f, height[static_cast<size_t>(j) * w + right_col] - c);
                const LLVector3 left(-norm_scale, 0.f, height[static_cast<size_t>(j) * w + left_col] - c);
                const LLVector3 up(0.f, -norm_scale, height[static_cast<size_t>(up_row) * w + i] - c);
                const LLVector3 down(0.f, norm_scale, height[static_cast<size_t>(down_row) * w + i] - c);
                LLVector3 norm = right % down + down % left + left % up + up % right;
                norm.normVec();
                norm *= 0.5f;
                norm += LLVector3(0.5f, 0.5f, 0.5f);
                U8* o = &out[(static_cast<size_t>(j) * w + i) * 4];
                for (S32 k = 0; k < 3; ++k)
                {
                    // generateNormalMapFromAlpha truncates; normgenF's render target rounds.
                    o[k] = luminance ? static_cast<U8>(llclamp(std::lround(norm.mV[k] * 255.f), 0L, 255L))
                                     : static_cast<U8>(norm.mV[k] * 255.f);
                }
                // CF-DEVIATION (renderer): Firestorm keeps the height in alpha, which its bump shader (bumpF) never
                // reads. The renderer reads a normal map's alpha as a glossiness scale (materialF), so it is 1 here.
                o[3] = 255;
            }
        }
        return out;
    }

    Fetcher::Fetcher() = default;
    Fetcher::~Fetcher() = default;

    F64 Fetcher::now()
    {
        return std::chrono::duration<F64>(std::chrono::steady_clock::now().time_since_epoch()).count();
    }

    void Fetcher::setState(Entry& entry, State state)
    {
        entry.state = state;
        entry.stateSince = now();
        if (state == State::Queued)
        {
            entry.cacheProbe = -1; // looked up again when it starts
        }
    }

    void Fetcher::init(S32 decode_threads, const Options& options)
    {
        mOptions = options;
        mOptions.maxSize = std::clamp(mOptions.maxSize, 32, 4096);
        LLImage::initClass();
        ensureRgbcx();
        mPool = std::make_unique<DecodePool>(std::max(1, decode_threads));
        mPool->start();
        mDecodeQueue = LL::WorkQueue::getInstance("fsTextureDecode");
    }

    void Fetcher::shutdown()
    {
        reset();
        if (mPool)
        {
            mPool->close();
            mPool.reset();
        }
        mDecodeQueue.reset();
        // Results of the last decodes (a past generation: discarded), freed before LLImage goes.
        mCompleted.drain([](std::function<void()>&) {});
        LLImage::cleanupClass();
    }

    void Fetcher::setAssetCapability(const std::string& url)
    {
        mCapUrl = url;
    }

    void Fetcher::requeueForEmit(Entry& entry, const LLUUID& id)
    {
        // Decoded earlier only for a callback: decode again, this time emitting.
        if (entry.state == State::Done && !entry.emitted)
        {
            setState(entry, State::Queued);
            mQueue.push_back(id);
        }
    }

    void Fetcher::request(const LLUUID& id, bool emit, Callback callback, bool quiet, const std::string& url,
                          bool cache)
    {
        if (id.isNull())
        {
            if (callback)
            {
                callback(id, LLPointer<LLImageRaw>());
            }
            return;
        }
        auto [it, inserted] = mEntries.try_emplace(id);
        Entry& entry = it->second;
        if (inserted)
        {
            mQueue.push_back(id);
        }
        if (!url.empty() && entry.url.empty() && entry.state == State::Queued)
        {
            entry.url = url; // not started yet: fetch from here
        }
        if (!cache)
        {
            entry.noCache = true;
        }
        entry.emit = entry.emit || emit;
        entry.pinned = entry.pinned || emit;
        entry.quiet = inserted ? quiet : (entry.quiet && quiet);
        if (callback)
        {
            if (entry.state == State::Done || entry.state == State::Failed)
            {
                // Already finished; internal consumers that need pixels again
                // must re-fetch, so queue it once more.
                setState(entry, State::Queued);
                mQueue.push_back(id);
            }
            entry.callbacks.push_back(std::move(callback));
        }
        else if (emit)
        {
            requeueForEmit(entry, id);
        }
    }

    void Fetcher::acquire(const LLUUID& id)
    {
        if (id.isNull())
        {
            return;
        }
        auto [it, inserted] = mEntries.try_emplace(id);
        Entry& entry = it->second;
        ++entry.refs;
        entry.emit = true;
        if (inserted)
        {
            mQueue.push_back(id);
        }
        else
        {
            requeueForEmit(entry, id);
        }
    }

    void Fetcher::acquire(const LLUUID& id, const std::string& url)
    {
        if (id.isNull())
        {
            return;
        }
        acquire(id); // creates and queues it if new
        Entry& entry = mEntries[id];
        if (url.empty() || !entry.url.empty())
        {
            return;
        }
        entry.url = url;
        entry.quiet = false; // a missing bake is worth a warning
        // libcrystalfrost: a server bake is not on the asset capability. An entry first asked for without its URL
        // (another avatar's bake seen on a worn prim, or its TE, before its appearance) went there and failed or
        // is still waiting on it: fetch it again from the appearance service (as recoverStuck, the old attempt's
        // result is dropped).
        if (entry.state == State::Fetching || entry.state == State::Failed)
        {
            entry.skipCache = true;
            entry.attempt = 0;
            entry.fromCache = false;
            setState(entry, State::Queued);
            mQueue.push_front(id);
        }
    }

    LLUUID Fetcher::linearEntryId(const LLUUID& id)
    {
        // A stable second key for the same image (never a real asset ID).
        static const LLUUID salt("6c696e65-6172-2d6e-6f72-6d616c6d6170");
        LLUUID out;
        id.combine(salt, out);
        return out;
    }

    std::string Fetcher::emitKey(const LLUUID& id, const Entry& entry)
    {
        if (entry.keyId.notNull())
        {
            return linearKey(entry.keyId);
        }
        return entry.source.notNull() ? linearKey(entry.source) : id.asString();
    }

    LLUUID Fetcher::bumpSourceOf(const LLUUID& id) const
    {
        auto bump = mBumps.find(id);
        return bump != mBumps.end() ? bump->second.first : id;
    }

    S32 Fetcher::extraFlags(const Entry& entry)
    {
        return (entry.source.notNull() ? static_cast<S32>(CF_TEXTURE_LINEAR) : 0)
             | (static_cast<S32>(entry.bump) << TEXTURE_BUMP_SHIFT);
    }

    LLUUID Fetcher::bumpMap(const LLUUID& source, U8 code, F32 norm_scale)
    {
        if (source.isNull() || code == 0 || code >= 18)
        {
            return LLUUID::null;
        }
        mNormalMapScale.store(norm_scale);
        // A stable ID per source and bump code (never a real asset ID).
        LLUUID salt("6c656761-6379-2d62-756d-700000000000");
        salt.mData[15] = code;
        LLUUID out;
        source.combine(salt, out);
        mBumps.emplace(out, std::make_pair(source, code));
        return out;
    }

    void Fetcher::acquireLinear(const LLUUID& id)
    {
        if (id.isNull())
        {
            return;
        }
        const LLUUID key = linearEntryId(id);
        acquire(key); // creates and queues it if new
        Entry& entry = mEntries[key];
        auto bump = mBumps.find(id);
        if (bump != mBumps.end())
        {
            // A legacy bump: made from its source image, sent under the ID the faces name.
            entry.source = bump->second.first;
            entry.keyId = id;
            entry.bump = bump->second.second;
        }
        else
        {
            entry.source = id;
        }
    }

    void Fetcher::releaseLinear(const LLUUID& id)
    {
        if (id.notNull())
        {
            release(linearEntryId(id));
        }
    }

    void Fetcher::release(const LLUUID& id)
    {
        auto it = mEntries.find(id);
        if (it == mEntries.end())
        {
            return;
        }
        Entry& entry = it->second;
        if (entry.refs > 0)
        {
            --entry.refs;
        }
        if (entry.refs > 0 || entry.pinned)
        {
            return;
        }
        if (entry.emitted)
        {
            pushReleased(emitKey(id, entry));
            clearEmitted(entry);
        }
        if (entry.callbacks.empty())
        {
            // In-flight work for it finds no entry and is dropped (see finish).
            mEntries.erase(it);
            cf::pickmask::forget(id);
        }
        else
        {
            entry.emit = false;
        }
    }

    S32 Fetcher::debugState(const LLUUID& id, S32& callbacks, std::string& url, F64& age) const
    {
        auto it = mEntries.find(id);
        if (it == mEntries.end())
        {
            callbacks = 0;
            age = 0.0;
            return -1;
        }
        callbacks = static_cast<S32>(it->second.callbacks.size());
        url = it->second.url;
        age = now() - it->second.stateSince;
        return static_cast<S32>(it->second.state);
    }

    std::string Fetcher::debugSummary() const
    {
        static const char* const STATE_NAMES[STATE_COUNT] = { "queued", "fetching", "decoding", "done", "failed" };
        S32 counts[STATE_COUNT] = {};
        F64 oldest[STATE_COUNT] = {};
        const F64 time = now();
        for (const auto& [id, entry] : mEntries)
        {
            const S32 state = static_cast<S32>(entry.state);
            ++counts[state];
            oldest[state] = std::max(oldest[state], time - entry.stateSince);
        }
        std::ostringstream out;
        out << emittedSummary() << " | " << mEntries.size() << " entries:";
        for (S32 i = 0; i < STATE_COUNT; ++i)
        {
            out << " " << STATE_NAMES[i] << " " << counts[i] << " (oldest " << llformat("%.1f", oldest[i]) << " s)";
        }
        out << " | queue " << mQueue.size() << " downloads " << mInFlight << "/" << MAX_IN_FLIGHT
            << " cache-reads " << mCacheInFlight << "/" << MAX_CACHE_IN_FLIGHT
            << " completions " << mCompleted.sizeApprox()
            << " decode-pool-queue " << (mDecodeQueue ? static_cast<S64>(mDecodeQueue->size()) : -1);
        return out.str();
    }

    bool Fetcher::alphaFlags(const LLUUID& id, S32& alpha_flags) const
    {
        auto it = mEntries.find(id);
        if (it == mEntries.end() || !it->second.decoded)
        {
            return false;
        }
        alpha_flags = it->second.alphaFlags;
        return true;
    }

    void Fetcher::pushReleased(const std::string& key)
    {
        Event event;
        event.type = CF_EVENT_TEXTURE_RELEASED;
        event.text = key;
        events().push(std::move(event));
    }

    void Fetcher::tick()
    {
        // libcrystalfrost: every decode finished since the last tick, all of them (results come back through
        // mCompleted, which never refuses one, not through the "mainloop" WorkQueue).
        mCompleted.drain([](std::function<void()>& work) { work(); });
        if (mCapUrl.empty() || !mDecodeQueue)
        {
            return;
        }
        const F64 time = now();
        if (time >= mNextStuckCheck)
        {
            mNextStuckCheck = time + STUCK_CHECK_SECONDS;
            recoverStuck();
        }
        if (time >= mNextBudget)
        {
            mNextBudget = time + BUDGET_SECONDS;
            budgetPass();
        }
        const auto next_attempt = [this]()
        {
            const U32 attempt = mNextAttempt++;
            if (mNextAttempt == 0)
            {
                mNextAttempt = 1; // 0 is "none"
            }
            return attempt;
        };
        const auto network_room = [this]() { return mInFlight < MAX_IN_FLIGHT; };
        const auto cache_room = [this]() { return mCacheInFlight < MAX_CACHE_IN_FLIGHT; };
        if (mPriority && (network_room() || cache_room()) && mQueue.size() > 1)
        {
            // Highest priority first (LLTextureFetch works its queue by priority).
            std::vector<std::pair<F32, LLUUID>> ordered;
            ordered.reserve(mQueue.size());
            for (const LLUUID& queued : mQueue)
            {
                ordered.emplace_back(mPriority(queued), queued);
            }
            std::stable_sort(ordered.begin(), ordered.end(),
                             [](const auto& a, const auto& b) { return a.first > b.first; });
            mQueue.clear();
            for (const auto& entry : ordered)
            {
                mQueue.push_back(entry.second);
            }
        }
        // libcrystalfrost: downloads and disk cache reads have their own limits (a login's cache hits no longer go
        // to the decode pool all at once). An entry whose kind is at its limit keeps its place in the queue; once
        // either limit is reached, only MAX_SCAN_PER_TICK more entries are looked at.
        std::vector<LLUUID> deferred;
        S32 scanned = 0;
        while ((network_room() || cache_room()) && !mQueue.empty())
        {
            if ((!network_room() || !cache_room()) && ++scanned > MAX_SCAN_PER_TICK)
            {
                break;
            }
            const LLUUID id = mQueue.front();
            mQueue.pop_front();
            auto it = mEntries.find(id);
            if (it == mEntries.end() || it->second.state != State::Queued)
            {
                continue;
            }
            Entry& entry = it->second;
            const LLUUID cached = entry.source.notNull() ? entry.source : id;
            const bool may_cache = mOptions.diskCache && !entry.skipCache && !entry.noCache;
            if (may_cache && entry.cacheProbe < 0)
            {
                entry.cacheProbe = LLFileSystem::getExists(cached, LLAssetType::AT_TEXTURE) ? 1 : 0;
            }
            if (may_cache && entry.cacheProbe > 0)
            {
                if (!cache_room())
                {
                    deferred.push_back(id);
                    continue;
                }
                // Firestorm's asset cache: read and decode on a worker, no download.
                setState(entry, State::Decoding);
                const U32 attempt = next_attempt();
                entry.attempt = attempt;
                entry.fromCache = true;
                ++mCacheInFlight;
                const U32 generation = mGeneration.load();
                const bool emit = entry.emit && (!entry.emitted || entry.reemit);
                const std::string key = emitKey(id, entry);
                const S32 extra_flags = extraFlags(entry);
                startDecode(id, entry);
                const S32 max_edge = entry.decodeEdge;
                const bool compress = entry.decodeCompress;
                postDecode(id, generation, attempt, true,
                           [this, id, generation, attempt, emit, key, cached, extra_flags, max_edge, compress]()
                {
                    auto data = std::make_shared<std::vector<U8>>();
                    LLFileSystem file(cached, LLAssetType::AT_TEXTURE);
                    const S32 size = file.getSize();
                    if (size > 0)
                    {
                        data->resize(static_cast<size_t>(size));
                        if (!file.read(data->data(), size))
                        {
                            data->clear();
                        }
                    }
                    decode(id, generation, attempt, emit, data, key, cached, extra_flags, true, false, max_edge,
                           compress);
                });
                continue;
            }
            if (!network_room())
            {
                deferred.push_back(id);
                continue;
            }
            setState(entry, State::Fetching);
            const U32 attempt = next_attempt();
            entry.attempt = attempt;
            entry.fromCache = false;
            ++mInFlight;
            const U32 generation = mGeneration.load();
            const LLUUID& asset = entry.source.notNull() ? entry.source : id;
            const std::string url = entry.url.empty() ? mCapUrl + "/?texture_id=" + asset.asString() : entry.url;
            cf::launchCoro("fsTextureFetch",
                [this, id, generation, attempt, url]() { fetch(id, generation, attempt, url); });
        }
        mQueue.insert(mQueue.begin(), deferred.begin(), deferred.end());
    }

    void Fetcher::recoverStuck()
    {
        // libcrystalfrost: LLTextureFetch's whole-file reduction never re-tried an entry whose result did not come
        // back. A decode is only taken as lost while the decode pool has nothing waiting (else it may be waiting
        // its turn); a download only after llcorehttp's own timeout and retries.
        const size_t pool_waiting = mDecodeQueue ? mDecodeQueue->size() : 0;
        const F64 time = now();
        for (auto& [id, entry] : mEntries)
        {
            F64 limit = 0.0;
            if (entry.state == State::Decoding)
            {
                if (pool_waiting > 0)
                {
                    continue;
                }
                limit = DECODE_STUCK_SECONDS;
            }
            else if (entry.state == State::Fetching)
            {
                limit = FETCH_STUCK_SECONDS;
            }
            else
            {
                continue;
            }
            const F64 age = time - entry.stateSince;
            if (age < limit)
            {
                continue;
            }
            LL_WARNS("libcrystalfrost") << "Texture " << id << " stuck "
                                     << (entry.state == State::Decoding ? "decoding" : "fetching")
                                     << (entry.fromCache ? " (disk cache)" : "") << " for " << llformat("%.1f", age)
                                     << " s (callbacks " << entry.callbacks.size() << "): fetching it again" << LL_ENDL;
            // As the network retry: skip the cache. A late result of the replaced attempt is still taken if it is
            // an image and the new one has not finished (finish()).
            entry.skipCache = true;
            entry.attempt = 0;
            entry.fromCache = false;
            setState(entry, State::Queued);
            mQueue.push_front(id);
        }
    }

    void Fetcher::postDecode(const LLUUID& id, U32 generation, U32 attempt, bool from_cache, std::function<void()> work)
    {
        // The decode pool's queue is Firestorm's ThreadPool default (1024*1024); post() waits (network thread)
        // rather than drop when it is full, and only fails once the pool is closed (shutdown).
        if (!mDecodeQueue->post(std::move(work)))
        {
            LL_WARNS("libcrystalfrost") << "Texture " << id << " not decoded: the decode pool is closed" << LL_ENDL;
            cacheReadDone(generation, from_cache);
            finish(id, std::string(), generation, attempt, LLPointer<LLImageRaw>(), Emitted(), 0);
        }
    }

    void Fetcher::cacheReadDone(U32 generation, bool from_cache)
    {
        if (from_cache && generation == mGeneration.load() && mCacheInFlight > 0)
        {
            --mCacheInFlight;
        }
    }

    void Fetcher::reset()
    {
        ++mGeneration;
        mEntries.clear();
        cf::pickmask::clear();
        mQueue.clear();
        mBumps.clear();
        mInFlight = 0;
        mCacheInFlight = 0;
        mNextStuckCheck = 0.0;
        mNextBudget = 0.0;
        mNextReport = 0.0;
        mEmittedBytes = 0;
        mBias = 0;
        mCapUrl.clear();
        // Finished decodes of the session that ended (their generation is past: discarded).
        mCompleted.drain([](std::function<void()>&) {});
    }

    void Fetcher::fetch(LLUUID id, U32 generation, U32 attempt, std::string url)
    {
        auto options = std::make_shared<LLCore::HttpOptions>();
        options->setTimeout(60);
        options->setRetries(2);
        auto headers = http::newHeaders();
        headers->append(HTTP_OUT_HEADER_ACCEPT, HTTP_CONTENT_IMAGE_X_J2C);
        auto request = std::make_shared<LLCore::HttpRequest>();
        LLCoreHttpUtil::HttpCoroutineAdapter adapter("fsTextureFetch", http::policy(http::POLICY_TEXTURE));
        LLSD result = adapter.getRawAndSuspend(request, url, options, headers);

        if (generation != mGeneration.load())
        {
            return; // session ended; counters were reset
        }
        --mInFlight;

        LLCore::HttpStatus status = LLCoreHttpUtil::HttpCoroutineAdapter::getStatusFromLLSD(
            result[LLCoreHttpUtil::HttpCoroutineAdapter::HTTP_RESULTS]);
        auto it = mEntries.find(id);
        if (it == mEntries.end())
        {
            return; // released while downloading
        }
        if (it->second.attempt != attempt)
        {
            return; // libcrystalfrost: replaced by the stuck-entry recovery (recoverStuck), which fetches it again
        }
        if (!status)
        {
            if (it->second.quiet)
            {
                LL_INFOS("libcrystalfrost") << "Texture " << id << " not available as a texture: " << status.toString() << LL_ENDL;
            }
            else
            {
                LL_WARNS("libcrystalfrost") << "Texture " << id << " fetch failed: " << status.toString() << LL_ENDL;
            }
            finish(id, emitKey(id, it->second), generation, attempt, LLPointer<LLImageRaw>(), Emitted(), 0);
            return;
        }

        const LLSD::Binary& raw = result[LLCoreHttpUtil::HttpCoroutineAdapter::HTTP_RESULTS_RAW].asBinary();
        auto data = std::make_shared<std::vector<U8>>(raw.begin(), raw.end());
        setState(it->second, State::Decoding);
        const bool emit = it->second.emit && (!it->second.emitted || it->second.reemit);
        const std::string key = emitKey(id, it->second);
        const LLUUID source = it->second.source.notNull() ? it->second.source : id;
        const S32 extra_flags = extraFlags(it->second);
        const bool store = mOptions.diskCache && !it->second.noCache;
        startDecode(id, it->second);
        const S32 max_edge = it->second.decodeEdge;
        const bool compress = it->second.decodeCompress;
        postDecode(id, generation, attempt, false,
                   [this, id, generation, attempt, emit, data, key, source, extra_flags, store, max_edge, compress]()
        {
            decode(id, generation, attempt, emit, data, key, source, extra_flags, false, store, max_edge, compress);
        });
    }

    void Fetcher::retryFromNetwork(const LLUUID& id, U32 generation, U32 attempt)
    {
        auto it = mEntries.find(id);
        if (generation != mGeneration.load() || it == mEntries.end() || it->second.attempt != attempt)
        {
            return;
        }
        it->second.skipCache = true;
        it->second.attempt = 0;
        it->second.fromCache = false;
        setState(it->second, State::Queued);
        mQueue.push_back(id);
    }

    void Fetcher::decode(LLUUID id, U32 generation, U32 attempt, bool emit, std::shared_ptr<std::vector<U8>> data,
                         std::string key, LLUUID source, S32 extra_flags, bool from_cache, bool store, S32 max_edge,
                         bool compress)
    {
        // Worker thread: touch nothing but the arguments, the event queue
        // and mCompleted (its items run on the network thread).
        LLPointer<LLImageRaw> raw;
        S32 full_edge = 0;
        // lltexturefetch.cpp picks the codec from the URL's extension (J2C by default): a map tile
        // (map-1-x-y-objects.jpg) is a JPEG. Here the stream's own signature tells (JPEG: FF D8 FF).
        const bool jpeg = data->size() >= 3 && (*data)[0] == 0xFF && (*data)[1] == 0xD8 && (*data)[2] == 0xFF;
        if (jpeg)
        {
            LLPointer<LLImageJPEG> image = new LLImageJPEG();
            const S32 size = static_cast<S32>(data->size());
            U8* buffer = static_cast<U8*>(ll_aligned_malloc_16(size));
            std::memcpy(buffer, data->data(), size);
            image->setData(buffer, size);   // takes ownership of buffer
            if (image->updateData())        // reads the header
            {
                full_edge = std::max(image->getWidth(), image->getHeight());
                raw = new LLImageRaw();
                if (!image->decode(raw, 0.f) || raw->isBufferInvalid() || raw->getComponents() < 1)
                {
                    LL_WARNS("libcrystalfrost") << "Texture " << id << " JPEG decode failed" << LL_ENDL;
                    raw = nullptr;
                }
                else if (raw->getWidth() > max_edge || raw->getHeight() > max_edge)
                {
                    const F32 s = static_cast<F32>(max_edge) / std::max(raw->getWidth(), raw->getHeight());
                    raw->scale(std::max(1, static_cast<S32>(raw->getWidth() * s)),
                               std::max(1, static_cast<S32>(raw->getHeight() * s)));
                }
            }
            else
            {
                LL_WARNS("libcrystalfrost") << "Texture " << id << " is not a valid JPEG stream" << LL_ENDL;
            }
        }
        else if (!data->empty())
        {
            LLPointer<LLImageJ2C> j2c = new LLImageJ2C();
            const S32 size = static_cast<S32>(data->size());
            U8* buffer = static_cast<U8*>(ll_aligned_malloc_16(size));
            std::memcpy(buffer, data->data(), size);
            if (j2c->validate(buffer, size)) // takes ownership of buffer
            {
                // Decode only the resolution we keep (J2C discard levels halve it).
                full_edge = std::max(j2c->getWidth(), j2c->getHeight());
                S32 discard = 0;
                while (discard < MAX_DISCARD && ((j2c->getWidth() >> discard) > max_edge
                                                 || (j2c->getHeight() >> discard) > max_edge))
                {
                    ++discard;
                }
                raw = new LLImageRaw();
                j2c->setDiscardLevel(discard);
                bool decoded = j2c->decode(raw, 0.f) && !raw->isBufferInvalid() && raw->getComponents() >= 1;
                if (!decoded && discard > 0)
                {
                    // libcrystalfrost: a stream with fewer resolution levels than the discard asks for (some
                    // viewers' legacy avatar bakes) decodes to 0x0 when reduced: decode it whole and scale it below.
                    raw = new LLImageRaw();
                    j2c->setDiscardLevel(0);
                    decoded = j2c->decode(raw, 0.f) && !raw->isBufferInvalid() && raw->getComponents() >= 1;
                }
                if (!decoded)
                {
                    LL_WARNS("libcrystalfrost") << "Texture " << id << " decode failed" << LL_ENDL;
                    raw = nullptr;
                }
                else if (raw->getWidth() > max_edge || raw->getHeight() > max_edge)
                {
                    const F32 s = static_cast<F32>(max_edge) / std::max(raw->getWidth(), raw->getHeight());
                    raw->scale(std::max(1, static_cast<S32>(raw->getWidth() * s)),
                               std::max(1, static_cast<S32>(raw->getHeight() * s)));
                }
            }
            else
            {
                LL_WARNS("libcrystalfrost") << "Texture " << id << " is not a valid J2C stream" << LL_ENDL;
            }
        }

        if (from_cache && raw.isNull())
        {
            // A damaged cache file: drop it and download the texture.
            LLFileSystem::removeFile(source, LLAssetType::AT_TEXTURE);
            mCompleted.push([this, id, generation, attempt]()
            {
                cacheReadDone(generation, true);
                retryFromNetwork(id, generation, attempt);
            });
            return;
        }
        if (store && raw.notNull())
        {
            // Only good downloads are kept (the decode just proved it).
            LLFileSystem file(source, LLAssetType::AT_TEXTURE, LLFileSystem::WRITE);
            file.write(data->data(), static_cast<S32>(data->size()));
        }

        Emitted emitted;
        emitted.fullEdge = full_edge;
        S32 alpha_flags = 0;
        std::shared_ptr<const cf::pickmask::Mask> pick_mask;
        if (raw.notNull() && generation == mGeneration.load())
        {
            const S32 w = raw->getWidth();
            const S32 h = raw->getHeight();
            S32 components = raw->getComponents();
            std::vector<U8> rgba = toRGBA8(*raw);
            const S32 bump = (extra_flags & TEXTURE_BUMP_MASK) >> TEXTURE_BUMP_SHIFT;
            if (bump)
            {
                // A legacy bump: the normal map Firestorm makes from this image (no alpha, no pick mask).
                rgba = bumpNormalMap(*raw, rgba, bump, mNormalMapScale.load());
                components = 4;
            }
            else
            {
                // LLImageGL::updatePickMask() at upload, here at decode
                pick_mask = cf::pickmask::build(w, h, components, rgba.data());
                if (components == 2 || components == 4)
                {
                    alpha_flags = TEXTURE_ALPHA_CHANNEL | analyzeAlpha(rgba.data(), w, h);
                }
            }
            if (emit)
            {
                const S32 texture_flags = (alpha_flags & (CF_TEXTURE_HAS_ALPHA | CF_TEXTURE_ALPHA_MASK))
                                        | (extra_flags & ~TEXTURE_BUMP_MASK);
                // Block formats need whole 4x4 blocks at the top level.
                if (compress && w % 4 == 0 && h % 4 == 0)
                {
                    emitted.bytes = emitCompressed(key, source, rgba.data(), w, h, components, texture_flags);
                    emitted.blocks = true;
                }
                else
                {
                    emitted.bytes = emitTexture(key, source, rgba.data(), w, h, components, texture_flags);
                }
                emitted.emitted = true;
                emitted.width = w;
                emitted.height = h;
                // what was asked, not what came out (a decode level of an odd size): the budget compares targets
                emitted.edge = std::min(max_edge, std::max(full_edge, 1));
                emitted.compress = compress;
            }
        }

        // Callbacks and bookkeeping happen back on the network thread (tick() drains mCompleted).
        mCompleted.push([this, id, key, generation, attempt, raw, emitted, alpha_flags, pick_mask, from_cache]()
        {
            cacheReadDone(generation, from_cache);
            if (raw.notNull() && pick_mask && generation == mGeneration.load() && mEntries.count(id))
            {
                cf::pickmask::store(id, pick_mask);
            }
            finish(id, key, generation, attempt, raw, emitted, alpha_flags);
        });
    }

    void Fetcher::finish(const LLUUID& id, const std::string& key, U32 generation, U32 attempt,
                         LLPointer<LLImageRaw> raw, const Emitted& emitted, S32 alpha_flags)
    {
        if (generation != mGeneration.load())
        {
            return;
        }
        auto it = mEntries.find(id);
        if (it == mEntries.end())
        {
            if (emitted.emitted)
            {
                pushReleased(key); // released while decoding
            }
            return;
        }
        Entry& entry = it->second;
        if (attempt != entry.attempt && (raw.isNull() || entry.state == State::Done))
        {
            // libcrystalfrost: an attempt the stuck-entry recovery replaced, with nothing new (the newer attempt
            // decides): only keep track of what it sent to the renderer.
            if (emitted.emitted)
            {
                setEmitted(entry, emitted);
                if (entry.refs == 0 && !entry.pinned && !entry.emit)
                {
                    pushReleased(key);
                    clearEmitted(entry);
                }
            }
            return;
        }
        entry.attempt = 0; // a late result of a replaced attempt is "nothing new" from here on
        entry.fromCache = false;
        setState(entry, raw.notNull() ? State::Done : State::Failed);
        bool alpha_changed = false;
        if (raw.notNull())
        {
            entry.decoded = true;
            entry.alphaFlags = alpha_flags;
            // LLImageGL's components / alpha mask for Firestorm's pool rules (see cf_pick_mask.h). Unknown reads as
            // no alpha (0 components, no mask), as an RGB texture does: only a change from that rebuilds batches.
            S32 old_components = 0;
            bool old_mask = false;
            const bool known = cf::pickmask::alphaInfo(id, old_components, old_mask);
            const S32 components = raw->getComponents();
            const bool mask = (alpha_flags & CF_TEXTURE_ALPHA_MASK) != 0;
            alpha_changed = known ? (components != old_components || mask != old_mask)
                                  : (components == 4 || mask);
            cf::pickmask::storeAlphaInfo(id, components, mask);
        }
        entry.reemit = false;
        if (raw.notNull() && emitted.fullEdge > 0)
        {
            entry.fullEdge = emitted.fullEdge;
        }
        if (emitted.emitted)
        {
            setEmitted(entry, emitted);
        }
        if (entry.emitted && entry.refs == 0 && !entry.pinned && !entry.emit)
        {
            pushReleased(key); // released while decoding (kept for a callback)
            clearEmitted(entry);
        }
        std::vector<Callback> callbacks;
        callbacks.swap(entry.callbacks);
        for (Callback& callback : callbacks)
        {
            callback(id, raw);
        }
        if (raw.notNull() && mReady)
        {
            mReady(id, alpha_flags, alpha_changed);
        }
    }

    void Fetcher::setEmitted(Entry& entry, const Emitted& emitted)
    {
        mEmittedBytes -= std::min(mEmittedBytes, entry.emittedBytes);
        entry.emitted = true;
        entry.emittedEdge = emitted.edge;
        entry.emittedCompress = emitted.compress;
        entry.emittedBytes = emitted.bytes;
        entry.emittedBlocks = emitted.blocks;
        entry.emittedSize = std::max(emitted.width, emitted.height);
        mEmittedBytes += emitted.bytes;
    }

    void Fetcher::clearEmitted(Entry& entry)
    {
        mEmittedBytes -= std::min(mEmittedBytes, entry.emittedBytes);
        entry.emitted = false;
        entry.reemit = false;
        entry.emittedEdge = 0;
        entry.emittedBytes = 0;
        entry.emittedBlocks = false;
        entry.emittedSize = 0;
    }

    void Fetcher::startDecode(const LLUUID& id, Entry& entry)
    {
        entry.decodeEdge = targetEdge(id, entry);
        entry.decodeCompress = mOptions.compress;
    }

    void Fetcher::setCompress(bool compress)
    {
        // What the renderer has is sent again by the budget pass (its emittedCompress differs).
        mOptions.compress = compress;
    }

    // libcrystalfrost: LLViewerFetchedTexture's desired discard, reduced. Firestorm sizes each texture by its on-screen
    // area (mMaxVirtualSize) and adds LLViewerTexture::sDesiredDiscardBias while texture memory is over
    // RenderMaxVRAMBudget. Here, under budget everything is kept at the size cap; over it, the first step sizes
    // textures by their on-screen area and each further step halves them all.
    S32 Fetcher::targetEdge(const LLUUID& id, const Entry& entry) const
    {
        S32 edge = mOptions.maxSize;
        if (mBias > 0 && !entry.pinned)
        {
            const F32 area = mPriority ? mPriority(entry.source.notNull() ? entry.source : id) : 0.f;
            if (area < 1.0e8f) // boosted (texture_priority): kept whole
            {
                if (area > 0.f)
                {
                    // two texels per screen pixel along an edge leaves room for repeats
                    const S32 by_area = static_cast<S32>(2.f * std::sqrt(area));
                    S32 pow2 = 128;
                    while (pow2 < by_area && pow2 < edge)
                    {
                        pow2 <<= 1;
                    }
                    edge = std::min(edge, pow2);
                }
                else
                {
                    edge >>= 1;
                }
                edge = std::max(MIN_EDGE, edge >> (mBias - 1));
            }
        }
        if (entry.fullEdge > 0)
        {
            edge = std::min(edge, entry.fullEdge);
        }
        return edge;
    }

    std::string Fetcher::emittedSummary() const
    {
        // sizes: <=128, 256, 512, 1024, larger
        S32 count[2] = {};
        U64 bytes[2] = {};
        S32 sizes[5] = {};
        for (const auto& [id, entry] : mEntries)
        {
            if (!entry.emitted)
            {
                continue;
            }
            const S32 f = entry.emittedBlocks ? 0 : 1;
            ++count[f];
            bytes[f] += entry.emittedBytes;
            const S32 e = entry.emittedSize;
            ++sizes[e <= 128 ? 0 : e <= 256 ? 1 : e <= 512 ? 2 : e <= 1024 ? 3 : 4];
        }
        std::ostringstream out;
        out << "renderer has " << (count[0] + count[1]) << " textures, " << (mEmittedBytes >> 20) << " MB: BC1/BC3 "
            << count[0] << " (" << (bytes[0] >> 20) << " MB), RGBA8 " << count[1] << " (" << (bytes[1] >> 20)
            << " MB); largest edge <=128 " << sizes[0] << ", 256 " << sizes[1] << ", 512 " << sizes[2] << ", 1024 "
            << sizes[3] << ", larger " << sizes[4] << "; compress " << (mOptions.compress ? "on" : "off")
            << ", budget " << (mBudgetBytes >> 20) << " MB, discard bias " << mBias;
        return out.str();
    }

    void Fetcher::budgetPass()
    {
        const F64 time = now();
        if (time >= mNextReport)
        {
            mNextReport = time + 30.0;
            if (mEmittedBytes > 0)
            {
                LL_INFOS("libcrystalfrost") << "Textures: " << emittedSummary() << LL_ENDL;
            }
        }

        S32 pending = 0;
        for (const auto& [id, entry] : mEntries)
        {
            pending += entry.reemit ? 1 : 0;
        }
        // The bias moves one step at a time, once the textures sent again for the last step are in. A step down
        // can quadruple what is used, so it waits for room for that.
        if (mBudgetBytes == 0)
        {
            mBias = 0;
        }
        else if (pending == 0)
        {
            if (mEmittedBytes > mBudgetBytes && mBias < MAX_BIAS)
            {
                ++mBias;
                LL_INFOS("libcrystalfrost") << "Textures over budget (" << (mEmittedBytes >> 20) << " of "
                                         << (mBudgetBytes >> 20) << " MB): discard bias " << mBias << LL_ENDL;
            }
            else if (mBias > 0 && mEmittedBytes * 4 < mBudgetBytes * 9 / 10)
            {
                --mBias;
                LL_INFOS("libcrystalfrost") << "Textures under budget (" << (mEmittedBytes >> 20) << " of "
                                         << (mBudgetBytes >> 20) << " MB): discard bias " << mBias << LL_ENDL;
            }
        }

        // Send again what the renderer has at another size or format: smaller first.
        struct Resize
        {
            S32    grow;   // new edge minus the old one
            LLUUID id;
        };
        std::vector<Resize> resizes;
        for (auto& [id, entry] : mEntries)
        {
            if (entry.state != State::Done || !entry.emitted || entry.reemit || entry.pinned || entry.refs <= 0 ||
                entry.fullEdge <= 0)
            {
                continue;
            }
            const S32 want = targetEdge(id, entry);
            if (want != entry.emittedEdge || entry.emittedCompress != mOptions.compress)
            {
                resizes.push_back({ want - entry.emittedEdge, id });
            }
        }
        if (resizes.empty())
        {
            return;
        }
        std::stable_sort(resizes.begin(), resizes.end(), [](const Resize& a, const Resize& b) { return a.grow < b.grow; });
        const size_t count = std::min(resizes.size(), static_cast<size_t>(MAX_RESIZE_PER_PASS));
        for (size_t i = 0; i < count; ++i)
        {
            Entry& entry = mEntries[resizes[i].id];
            entry.reemit = true;
            setState(entry, State::Queued);
            mQueue.push_back(resizes[i].id);
        }
    }
}
