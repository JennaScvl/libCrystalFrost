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
    using Callback = std::function<void(const LLUUID&, LLPointer<LLImageRaw>)>;

    constexpr S32 TEXTURE_ALPHA_CHANNEL = 1 << 16;

    constexpr S32 TEXTURE_BUMP_SHIFT = 20;
    constexpr S32 TEXTURE_BUMP_MASK = 31 << TEXTURE_BUMP_SHIFT;

    std::vector<U8> bumpNormalMap(const LLImageRaw& raw, const std::vector<U8>& rgba, S32 code, F32 norm_scale);

    using ReadyFn = std::function<void(const LLUUID&, S32 alpha_flags, bool alpha_changed)>;

    S32 buildMipChainRGBA8(const U8* rgba, S32 width, S32 height, std::vector<U8>& out);

    std::vector<U8> toRGBA8(const LLImageRaw& raw);

    S32 analyzeAlpha(const U8* rgba, S32 width, S32 height);

    size_t emitTexture(const std::string& key, const LLUUID& source, const U8* rgba,
                     S32 width, S32 height, S32 components, S32 flags);

    struct Options
    {
        bool compress = true;
        S32  maxSize = 1024;
        bool diskCache = false;
    };

    class Fetcher
    {
    public:
        Fetcher();
        ~Fetcher();
        Fetcher(const Fetcher&) = delete;
        Fetcher& operator=(const Fetcher&) = delete;

        void init(S32 decode_threads, const Options& options);
        void shutdown();

        const std::shared_ptr<LL::WorkQueue>& workQueue() const { return mDecodeQueue; }

        void setAssetCapability(const std::string& url);

        void setReadyListener(ReadyFn listener) { mReady = std::move(listener); }

        void request(const LLUUID& id, bool emit, Callback callback = {}, bool quiet = false,
                     const std::string& url = std::string(), bool cache = true);

        using PriorityFn = std::function<F32(const LLUUID&)>;
        void setPriorityFunction(PriorityFn fn) { mPriority = std::move(fn); }

        void acquire(const LLUUID& id);
        void acquire(const LLUUID& id, const std::string& url);
        void release(const LLUUID& id);

        void acquireLinear(const LLUUID& id);
        void releaseLinear(const LLUUID& id);
        static std::string linearKey(const LLUUID& id) { return id.asString() + ":linear"; }

        LLUUID bumpMap(const LLUUID& source, U8 code, F32 norm_scale);
        LLUUID bumpSourceOf(const LLUUID& id) const;

        bool alphaFlags(const LLUUID& id, S32& alpha_flags) const;

        S32 debugState(const LLUUID& id, S32& callbacks, std::string& url, F64& age) const;
        std::string debugSummary() const;
        std::string emittedSummary() const;

        void tick();

        static F64 now();

        static constexpr F64 DECODE_STUCK_SECONDS = 45.0;
        static constexpr F64 FETCH_STUCK_SECONDS = 200.0;

        void reset();

        void setBudget(U64 bytes) { mBudgetBytes = bytes; }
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
            F64                   stateSince = now();
            U32                   attempt = 0;
            bool                  fromCache = false;
            bool                  emit = false;
            bool                  emitted = false;
            bool                  reemit = false;
            S32                   fullEdge = 0;
            S32                   decodeEdge = 0;
            bool                  decodeCompress = false;
            S32                   emittedEdge = 0;
            bool                  emittedCompress = false;
            U64                   emittedBytes = 0;
            bool                  emittedBlocks = false;
            S32                   emittedSize = 0;
            bool                  pinned = false;
            bool                  quiet = true;
            bool                  decoded = false;
            S32                   alphaFlags = 0;
            S32                   refs = 0;
            std::string           url;
            LLUUID                source;
            LLUUID                keyId;
            U8                    bump = 0;
            bool                  skipCache = false;
            bool                  noCache = false;
            S8                    cacheProbe = -1;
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
            bool blocks = false;
            S32  width = 0;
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

        static constexpr S32 MAX_IN_FLIGHT = 8;
        static constexpr S32 MAX_CACHE_IN_FLIGHT = 8;
        static constexpr S32 MAX_SCAN_PER_TICK = 256;
        static constexpr F64 STUCK_CHECK_SECONDS = 1.0;
        static constexpr F64 BUDGET_SECONDS = 1.0;
        static constexpr S32 MAX_BIAS = 5;
        static constexpr S32 MIN_EDGE = 32;
        static constexpr S32 MAX_RESIZE_PER_PASS = 64;

        std::map<LLUUID, Entry>   mEntries;
        std::map<LLUUID, std::pair<LLUUID, U8>> mBumps;
        std::atomic<F32>          mNormalMapScale{ 64.f };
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
        cf::MpscList<std::function<void()>> mCompleted;
        std::atomic<U32>          mGeneration{ 1 };
        Options                   mOptions;
        ReadyFn                   mReady;
        PriorityFn                mPriority;
        std::shared_ptr<LL::WorkQueue> mDecodeQueue;
        std::unique_ptr<class DecodePool> mPool;
    };
}
