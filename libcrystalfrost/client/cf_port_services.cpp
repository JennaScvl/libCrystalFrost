/*
 * libcrystalfrost - services for the ported object layer (see cf_port_services.h).
 *
 * Bodies follow Firestorm's llmaterialmgr.cpp, llgltfmateriallist.cpp and
 * llfetchedgltfmaterial.cpp where they keep Firestorm state; the fetching
 * itself is libcrystalfrost's.
 *
 * This library is derived from the Firestorm viewer and is licensed under
 * the GNU Lesser General Public License, version 2.1.
 */
#include "llviewerprecompiledheaders.h"

#include "cf_port_services.h"

#include <map>
#include <sstream>

#include "cf_textures.h"

#include "llflexibleobject.h"
#include "llviewertexture.h"

namespace
{
    cf::textures::Fetcher*     sFetcher = nullptr;
    std::map<LLUUID, S32>      sUiRefs;     // useUiTexture(): the renderer's windows' references per texture
    // cf::TextureSource: decoded images for the LLViewerFetchedTexture stand-ins.
    class FetcherTextureSource : public cf::TextureSource
    {
    public:
        void requestImage(LLViewerFetchedTexture* tex) override
        {
            // UI images (FTT_LOCAL_FILE, LLUIImageList) are skin files Unity draws: never fetched.
            if (!sFetcher || !tex || tex->getID().isNull() || tex->getFTType() == FTT_LOCAL_FILE)
            {
                return;
            }
            // libcrystalfrost: a request still pending after the fetcher's stuck time is made again when the fetcher
            // no longer works on it (no entry, or finished: its callback can't come; the fetcher re-queues a
            // finished entry for a new callback). While it does, the fetcher's own stuck-entry recovery covers it.
            // The first callback to arrive takes it.
            const F64 now = cf::textures::Fetcher::now();
            auto [pending, inserted] = mPending.try_emplace(tex->getID(), now);
            if (!inserted)
            {
                const F64 age = now - pending->second;
                if (age < cf::textures::Fetcher::DECODE_STUCK_SECONDS)
                {
                    return;
                }
                pending->second = now;
                S32 callbacks = 0;
                std::string url;
                F64 state_age = 0.0;
                const S32 state = sFetcher->debugState(tex->getID(), callbacks, url, state_age);
                if (state >= 0 && state <= 2) // queued, fetching, decoding
                {
                    return;
                }
                LL_WARNS("libcrystalfrost") << "Texture " << tex->getID() << " still pending after " << llformat("%.1f", age)
                                         << " s with fetcher state " << state << ": requesting it again" << LL_ENDL;
            }
            const U32 generation = mGeneration;
            sFetcher->request(tex->getID(), false, [this, generation](const LLUUID& id, LLPointer<LLImageRaw> raw)
            {
                if (generation != mGeneration || mPending.erase(id) == 0)
                {
                    return; // a new session, or an earlier callback of a repeated request took it
                }
                LLViewerFetchedTexture* tex = LLViewerTextureManager::findFetchedTexture(id);
                if (!tex)
                {
                    return;
                }
                if (raw.isNull())
                {
                    tex->setIsMissingAsset(true);
                    return;
                }
                // The fetcher decodes the whole image (up to the configured max size): discard 0.
                tex->setRawImage(raw, 0, MAX_DISCARD_LEVEL);
                if (!tex->forSculpt() && !tex->hasCallbacks())
                {
                    tex->destroyRawImage();   // only the size and level are needed from here on
                }
            }, false, tex->getUrl(),
            // lltexturefetch.cpp: map tiles are fetched from the map server and never cached (NOT_WRITE)
            tex->getFTType() != FTT_MAP_TILE);
        }

        void reset()
        {
            ++mGeneration;
            mPending.clear();
        }

    private:
        std::map<LLUUID, F64> mPending; // requested at (Fetcher::now())
        U32                   mGeneration = 1;
    };

    FetcherTextureSource sTextureSource;

    // LLTextureFetch's priority: boosted textures first, then by on-screen size.
    F32 texture_priority(const LLUUID& id)
    {
        LLViewerFetchedTexture* tex = LLViewerTextureManager::findFetchedTexture(id);
        if (!tex)
        {
            return 0.f;
        }
        F32 priority = tex->getMaxVirtualSize();
        if (tex->getBoostLevel() > LLGLTexture::BOOST_NONE)
        {
            priority += 1.0e8f * (F32)tex->getBoostLevel();
        }
        return priority;
    }
}

//----------------------------------------------------------------------------------------------
// LLVolumeImplFlexible (llflexibleobject.cpp)
//----------------------------------------------------------------------------------------------

// static
void LLVolumeImplFlexible::updateClass()
{
    // Flexi prims are simulated by the renderer (CF_BATCH_BUFFER_FLEXI): nothing to step here.
}

//----------------------------------------------------------------------------------------------
// Setup
//----------------------------------------------------------------------------------------------

namespace cf::port_services
{
    void init(textures::Fetcher* fetcher)
    {
        sFetcher = fetcher;
        cf::setTextureSource(&sTextureSource);
        if (sFetcher)
        {
            sFetcher->setPriorityFunction(&texture_priority);
        }
    }

    void useUiTexture(const LLUUID& id, bool use)
    {
        if (!sFetcher || id.isNull())
        {
            return;
        }
        // the UI's references are counted per id, so a release never takes a reference the UI does not hold
        if (use)
        {
            ++sUiRefs[id];
            // a map tile (LLWorldMipmap::loadObjectsTile: its id is generated from its URL) is fetched from the map
            // server, never cached (lltexturefetch's NOT_WRITE), as the library's own request for it
            LLViewerFetchedTexture* tex = LLViewerTextureManager::findFetchedTexture(id);
            if (tex && tex->getFTType() == FTT_MAP_TILE && !tex->getUrl().empty())
            {
                sFetcher->request(id, false, {}, true, tex->getUrl(), false);
            }
            sFetcher->acquire(id);
        }
        else
        {
            auto found = sUiRefs.find(id);
            if (found == sUiRefs.end())
            {
                return;
            }
            if (--found->second <= 0)
            {
                sUiRefs.erase(found);
            }
            sFetcher->release(id);
        }
    }

    void reset()
    {
        // LLMaterialMgr and LLGLTFMaterialList are Firestorm's (port/): their state outlives a login as it does in
        // Firestorm's process (materials are keyed by asset / material ID; region state goes with the regions).
        sTextureSource.reset();
        sUiRefs.clear();    // the fetcher forgets its entries at logout (Fetcher::reset); so does the renderer
    }

    void shutdown()
    {
        reset();
        cf::setTextureSource(nullptr);
        if (sFetcher)
        {
            sFetcher->setPriorityFunction({});
        }
        sFetcher = nullptr;
    }
}
