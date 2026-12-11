/*
 * libcrystalfrost - texture pipeline: fetch J2C assets over the region's
 * ViewerAsset capability, decode with OpenJPEG on worker threads (at a
 * reduced resolution when larger than the configured cap), compress to
 * BC1/BC3 or keep RGBA8 with a full mip chain, and hand them to the
 * renderer.
 *
 * Follows lltexturefetch.cpp (URL, Accept header, policy),
 * LLImageJ2C/LLImageRaw (decode) and LLImageGL::analyzeAlpha (alpha mask
 * detection), reduced to whole-file fetches.
 *
 * Object faces hold references (acquire/release); when the last one goes
 * the renderer is told with CF_EVENT_TEXTURE_RELEASED. Textures requested
 * with `emit` (terrain) stay for the whole session.
 *
 * This library is derived from the Firestorm viewer and is licensed under
 * the GNU Lesser General Public License, version 2.1.
 */
#pragma once

#include <atomic>
#include <deque>
#include <functional>
#include <map>
#include <memory>
#include <string>
#include <vector>

#include "cf_mpsc.h"

#include "llimage.h"
#include "llpointer.h"
#include "lluuid.h"

namespace LL
{
    class WorkQueue;
}

namespace cf::textures
{
    // Called on the network thread with the decoded image, or null on failure.
    using Callback = std::function<void(const LLUUID&, LLPointer<LLImageRaw>)>;

    // Internal alpha flag (never sent to the renderer): the image has an
    // alpha channel (2 or 4 components), whatever its values. Firestorm
    // decides blending by channel count (LLPipeline::getPoolTypeFromTE).
    constexpr S32 TEXTURE_ALPHA_CHANNEL = 1 << 16;

    // Internal decode flag (never sent to the renderer): the entry is a legacy bump (Firestorm's EBumpEffect,
    // 1..17) made from its source image; the bits hold the bump code.
    constexpr S32 TEXTURE_BUMP_SHIFT = 20;
    constexpr S32 TEXTURE_BUMP_MASK = 31 << TEXTURE_BUMP_SHIFT;

    // A legacy bump's normal map (LLBumpImageList), RGBA8, from a decoded source image: BE_BRIGHTNESS (1) and
    // BE_DARKNESS (2) from its luminance (normgenF.glsl, run by onSourceUpdated), the standard bumps (3..17) from
    // its last channel as a height field (generateNormalMapFromAlpha, run by onSourceStandardLoaded). norm_scale is
    // RenderNormalMapScale.
    std::vector<U8> bumpNormalMap(const LLImageRaw& raw, const std::vector<U8>& rgba, S32 code, F32 norm_scale);

    // Network thread: a texture finished decoding; `alpha_flags` is
    // CF_TEXTURE_HAS_ALPHA / CF_TEXTURE_ALPHA_MASK / TEXTURE_ALPHA_CHANNEL.
    // alpha_changed: the decode changed what Firestorm's pool rules read (LLGLTexture::getComponents /
    // getIsAlphaMask, cf_pick_mask.h): first decoded with 4 components, or components / alpha mask differ from before.
    using ReadyFn = std::function<void(const LLUUID&, S32 alpha_flags, bool alpha_changed)>;

    // Full mip chain for an RGBA8 image (box filter). Returns the number of
    // levels and appends all levels, largest first, to `out`.
    S32 buildMipChainRGBA8(const U8* rgba, S32 width, S32 height, std::vector<U8>& out);

    // Expands 1-4 channel pixels to RGBA8 (L -> LLL1, LA -> LLLA, RGB -> RGB1).
    std::vector<U8> toRGBA8(const LLImageRaw& raw);

    // CF_TEXTURE_HAS_ALPHA (some texel below 255) / CF_TEXTURE_ALPHA_MASK
    // (LLImageGL::analyzeAlphaData: usable as a 1-bit mask) for RGBA8 pixels.
    S32 analyzeAlpha(const U8* rgba, S32 width, S32 height);

    // Pushes CF_EVENT_TEXTURE for an RGBA8 image (builds the mip chain).
    // Thread-safe. `flags` is cf_texture_flags. Returns the pixel bytes sent.
    size_t emitTexture(const std::string& key, const LLUUID& source, const U8* rgba,
                     S32 width, S32 height, S32 components, S32 flags);

    struct Options
    {
        bool compress = true;   // BC1/BC3 instead of RGBA8 (setCompress changes it live)
        S32  maxSize = 1024;    // largest edge
        bool diskCache = false; // keep downloads in the asset cache (LLDiskCache, AT_TEXTURE)
    };

    class Fetcher
    {
    public:
        Fetcher();
        ~Fetcher();
        Fetcher(const Fetcher&) = delete;
        Fetcher& operator=(const Fetcher&) = delete;

        // Network thread, once. Starts the decode thread pool.
        void init(S32 decode_threads, const Options& options);
        void shutdown();

        // The decode pool's queue, shared with other CPU-heavy decoders.
        const std::shared_ptr<LL::WorkQueue>& workQueue() const { return mDecodeQueue; }

        // Base URL of the ViewerAsset (or GetTexture) capability to fetch from.
        void setAssetCapability(const std::string& url);

        void setReadyListener(ReadyFn listener) { mReady = std::move(listener); }

        // Queue a texture. `emit` sends CF_EVENT_TEXTURE to the renderer and
        // keeps it for the session; `callback` receives the decoded image on
        // the network thread. `quiet` logs fetch failures at info level (for
        // probes where failure is expected, e.g. an ID that may be a
        // material). Duplicate requests are merged.
        // `url` (if not empty) is where a new request is fetched from (server-side avatar bakes, map tiles).
        // `cache` false: never read from or written to the disk cache (Firestorm's NOT_WRITE map tiles).
        void request(const LLUUID& id, bool emit, Callback callback = {}, bool quiet = false,
                     const std::string& url = std::string(), bool cache = true);

        // Download order: higher first (Firestorm's texture fetch priority). Read each tick for the
        // queued entries; ties keep request order.
        using PriorityFn = std::function<F32(const LLUUID&)>;
        void setPriorityFunction(PriorityFn fn) { mPriority = std::move(fn); }

        // Reference-counted textures for object faces (emitted to the renderer).
        void acquire(const LLUUID& id);
        // Same, fetched from a specific URL (server-side avatar bakes).
        void acquire(const LLUUID& id, const std::string& url);
        void release(const LLUUID& id);

        // Same image as raw data (CF_TEXTURE_LINEAR, no sRGB decode), for
        // normal maps: emitted under linearKey(id), a separate entry from
        // the colour texture of the same UUID.
        void acquireLinear(const LLUUID& id);
        void releaseLinear(const LLUUID& id);
        static std::string linearKey(const LLUUID& id) { return id.asString() + ":linear"; }

        // A legacy bump (LLDrawPoolBump::bindBumpMap): the ID a face names as its normal map for `code` (1..17)
        // made from `source` (the face's diffuse texture for BE_BRIGHTNESS / BE_DARKNESS, the standard bump's image
        // otherwise). acquireLinear / releaseLinear on that ID hold it; it is emitted under linearKey(that ID).
        // norm_scale: RenderNormalMapScale, read when the map is made (as Firestorm does).
        LLUUID bumpMap(const LLUUID& source, U8 code, F32 norm_scale);
        // The image a bumpMap() ID is made from; any other ID as it is.
        LLUUID bumpSourceOf(const LLUUID& id) const;

        // True once decoded; `alpha_flags` as for ReadyFn.
        bool alphaFlags(const LLUUID& id, S32& alpha_flags) const;

        // Diagnostics (F9 dump): the entry's state (-1: no entry, else State), its waiting callbacks and URL, and
        // the seconds since it entered that state.
        S32 debugState(const LLUUID& id, S32& callbacks, std::string& url, F64& age) const;
        // Diagnostics (F9 dump): entries and oldest age per state, in-flight counts, queues.
        std::string debugSummary() const;
        // What the renderer has: counts and MB by format and by size (log, F9 dump).
        std::string emittedSummary() const;

        // Network thread, every frame: runs finished decodes, starts downloads and cache reads within the limits,
        // and re-queues entries stuck fetching or decoding.
        void tick();

        // Seconds on a monotonic clock (the stuck-entry ages).
        static F64 now();

        // A decode that has not finished after this long is taken as lost and started again from the network; a
        // download after FETCH_STUCK_SECONDS (beyond llcorehttp's own timeout and retries).
        static constexpr F64 DECODE_STUCK_SECONDS = 45.0;
        static constexpr F64 FETCH_STUCK_SECONDS = 200.0;

        // Session ended: forget all requests (in-flight work is discarded).
        void reset();

        // Texture memory budget (Firestorm's RenderMaxVRAMBudget and LLViewerTexture's discard bias), network thread.
        // 0: no budget. Textures the renderer has are sent again at a smaller (or, with room again, larger) size.
        void setBudget(U64 bytes) { mBudgetBytes = bytes; }
        // RenderCompressTextures: block-compress what is sent from now on; what the renderer has is sent again.
        void setCompress(bool compress);
        U64  emittedBytes() const { return mEmittedBytes; }
        S32  entryCount() const { return (S32)mEntries.size(); }
        S32  discardBias() const { return mBias; }

    private:
        enum class State { Queued, Fetching, Decoding, Done, Failed };
        static constexpr S32 STATE_COUNT = 5;
        struct Entry
        {
            State                 state = State::Queued;
            F64                   stateSince = now(); // when it entered `state`
            U32                   attempt = 0;        // the fetch / cache read in progress (0: none)
            bool                  fromCache = false;  // that attempt reads the disk cache (holds a cache slot)
            bool                  emit = false;
            bool                  emitted = false;
            bool                  reemit = false;   // emitted, being decoded again at another size / format
            S32                   fullEdge = 0;     // largest edge of the asset (0: not decoded yet)
            S32                   decodeEdge = 0;   // largest edge asked of the decode in progress
            bool                  decodeCompress = false;
            S32                   emittedEdge = 0;  // largest edge the renderer has
            bool                  emittedCompress = false;
            U64                   emittedBytes = 0; // its pixel bytes
            bool                  emittedBlocks = false;
            S32                   emittedSize = 0;  // largest edge actually sent
            bool                  pinned = false;  // requested with emit: never released
            bool                  quiet = true;
            bool                  decoded = false;
            S32                   alphaFlags = 0;
            S32                   refs = 0;
            std::string           url;      // empty: the asset capability
            LLUUID                source;   // linear variant: the texture fetched (else the entry's id)
            LLUUID                keyId;    // legacy bump: the ID the faces name (its emit key's UUID)
            U8                    bump = 0; // legacy bump code (0: none)
            bool                  skipCache = false; // cached copy was unreadable: download
            bool                  noCache = false;   // never cached (map tiles)
            S8                    cacheProbe = -1;   // in the disk cache: -1 not looked up yet (each time it is queued)
            std::vector<Callback> callbacks;
        };

        static LLUUID linearEntryId(const LLUUID& id);
        static std::string emitKey(const LLUUID& id, const Entry& entry);
        static S32 extraFlags(const Entry& entry);

        static void setState(Entry& entry, State state);
        void fetch(LLUUID id, U32 generation, U32 attempt, std::string url);
        void postDecode(const LLUUID& id, U32 generation, U32 attempt, bool from_cache, std::function<void()> work);
        struct Emitted
        {
            bool emitted = false;
            S32  fullEdge = 0;
            S32  edge = 0;
            bool compress = false;
            bool blocks = false;   // actually sent block-compressed (an odd size goes as RGBA8)
            S32  width = 0;        // as sent
            S32  height = 0;
            U64  bytes = 0;
        };
        void decode(LLUUID id, U32 generation, U32 attempt, bool emit, std::shared_ptr<std::vector<U8>> data,
                    std::string key, LLUUID source, S32 extra_flags, bool from_cache, bool store, S32 max_edge,
                    bool compress);
        void retryFromNetwork(const LLUUID& id, U32 generation, U32 attempt);
        void finish(const LLUUID& id, const std::string& key, U32 generation, U32 attempt, LLPointer<LLImageRaw> raw,
                    const Emitted& emitted, S32 alpha_flags);
        void setEmitted(Entry& entry, const Emitted& emitted);
        void clearEmitted(Entry& entry);
        void startDecode(const LLUUID& id, Entry& entry);
        S32  targetEdge(const LLUUID& id, const Entry& entry) const;
        void budgetPass();
        void cacheReadDone(U32 generation, bool from_cache);
        void recoverStuck();
        void requeueForEmit(Entry& entry, const LLUUID& id);
        static void pushReleased(const std::string& key);

        static constexpr S32 MAX_IN_FLIGHT = 8;        // downloads
        static constexpr S32 MAX_CACHE_IN_FLIGHT = 8;  // disk cache reads + decodes
        static constexpr S32 MAX_SCAN_PER_TICK = 256;  // queued entries looked at per tick once a limit is reached
        static constexpr F64 STUCK_CHECK_SECONDS = 1.0;
        static constexpr F64 BUDGET_SECONDS = 1.0;
        static constexpr S32 MAX_BIAS = 5;             // MAX_DISCARD_LEVEL
        static constexpr S32 MIN_EDGE = 32;
        static constexpr S32 MAX_RESIZE_PER_PASS = 64; // textures sent again per budget pass

        std::map<LLUUID, Entry>   mEntries;
        std::map<LLUUID, std::pair<LLUUID, U8>> mBumps;  // bumpMap() IDs: source and bump code
        std::atomic<F32>          mNormalMapScale{ 64.f }; // RenderNormalMapScale (read by the decode workers)
        std::deque<LLUUID>        mQueue;
        std::string               mCapUrl;
        S32                       mInFlight = 0;
        S32                       mCacheInFlight = 0;
        U32                       mNextAttempt = 1;
        F64                       mNextStuckCheck = 0.0;
        F64                       mNextBudget = 0.0;
        F64                       mNextReport = 0.0;
        U64                       mBudgetBytes = 0;
        U64                       mEmittedBytes = 0;
        S32                       mBias = 0;
        // Finished decodes (and cache-read retries), pushed by the decode workers and run by tick() on the network
        // thread. Unbounded, so a result is never dropped (the "mainloop" WorkQueue's tryPost drops when full).
        cf::MpscList<std::function<void()>> mCompleted;
        std::atomic<U32>          mGeneration{ 1 };
        Options                   mOptions;
        ReadyFn                   mReady;
        PriorityFn                mPriority;
        std::shared_ptr<LL::WorkQueue> mDecodeQueue;
        std::unique_ptr<class DecodePool> mPool;
    };
}
