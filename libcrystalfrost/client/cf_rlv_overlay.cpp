/**
 * libcrystalfrost: RLVa's @setoverlay for the renderer (see cf_rlv_overlay.h).
 *
 * This library is derived from the Firestorm viewer and is licensed under
 * the GNU Lesser General Public License, version 2.1.
 */
#include "llviewerprecompiledheaders.h"

#include "cf_rlv_overlay.h"

#include <atomic>
#include <cstring>
#include <list>
#include <set>
#include <vector>

#include "cf_latest.h"
#include "cf_textures.h"

#include "llvisualeffect.h"
#include "rlvactions.h"
#include "rlveffects.h"

namespace
{
    struct Published
    {
        U32 serial = 0;
        std::vector<cf_rlv_overlay> overlays;
    };

    // The network thread writes (publish(), reset()), getFrame() reads (Unity's main thread), through a wait-free
    // triple buffer so the reader never waits on the network thread.
    cf::LatestValue<Published> sPublished;
    U32 sSerial = 0;
    std::vector<cf_rlv_overlay> sLast;           // what was published last (a new frame only when it changes)
    bool sPublishedOnce = false;

    cf::textures::Fetcher* sFetcher = nullptr;
    std::set<LLUUID> sAcquired;                  // the overlay images the renderer holds through the fetcher

    bool same(const std::vector<cf_rlv_overlay>& a, const std::vector<cf_rlv_overlay>& b)
    {
        return a.size() == b.size() && (a.empty() || std::memcmp(a.data(), b.data(), a.size() * sizeof(cf_rlv_overlay)) == 0);
    }

    void acquireImages(const std::set<LLUUID>& wanted)
    {
        if (!sFetcher)
        {
            return;
        }
        for (const LLUUID& id : wanted)
        {
            if (!sAcquired.count(id))
            {
                sFetcher->acquire(id);
            }
        }
        for (const LLUUID& id : sAcquired)
        {
            if (!wanted.count(id))
            {
                sFetcher->release(id);
            }
        }
        sAcquired = wanted;
    }

    void publishOverlays(const std::vector<cf_rlv_overlay>& overlays)
    {
        if (sPublishedOnce && same(overlays, sLast))
        {
            return;
        }
        sLast = overlays;
        sPublishedOnce = true;
        Published& frame = sPublished.back();
        frame.overlays = overlays;
        frame.serial = ++sSerial;
        sPublished.publish();
    }
}

void cf::rlv_overlay::setFetcher(cf::textures::Fetcher* fetcher)
{
    sFetcher = fetcher;
}

void cf::rlv_overlay::publish()
{
    std::vector<cf_rlv_overlay> overlays;
    std::set<LLUUID> images;
    // llviewerdisplay.cpp render_ui(): runEffect(EVisualEffect::RlvOverlay) while the agent has @setoverlay;
    // LLVfxManager::runEffect() runs the enabled effects in its order (priority), each drawing its image if it has one
    if (RlvActions::hasBehaviour(RLV_BHVR_SETOVERLAY))
    {
        std::list<LLVisualEffect*> effects;
        LLVfxManager::instance().getEffects(effects, [](const LLVisualEffect* pEffect)
        {
            return pEffect->getCode() == EVisualEffect::RlvOverlay && pEffect->getEnabled();
        });
        for (LLVisualEffect* pEffect : effects)
        {
            RlvOverlayEffect* pOverlay = static_cast<RlvOverlayEffect*>(pEffect);
            const LLUUID image = pOverlay->getImageId();
            if (image.isNull())
            {
                continue;
            }
            cf_rlv_overlay o{};
            std::memcpy(o.texture, image.mData, sizeof(o.texture));
            const LLColor3 color = pOverlay->getColor();
            o.color[0] = color.mV[0];
            o.color[1] = color.mV[1];
            o.color[2] = color.mV[2];
            o.alpha = pOverlay->getAlpha();
            overlays.push_back(o);
            images.insert(image);
        }
    }
    acquireImages(images);
    publishOverlays(overlays);
}

void cf::rlv_overlay::reset()
{
    setLoginHold(false);
    acquireImages({});
    sPublishedOnce = false;
    publishOverlays({});
}

int32_t cf::rlv_overlay::getFrame(cf_rlv_overlay_frame* out, uint32_t have_serial)
{
    if (!out)
    {
        return 0;
    }
    const Published* fresh = sPublished.acquire();
    const Published& reader = fresh ? *fresh : *sPublished.current();
    if (reader.serial == have_serial || reader.serial == 0)
    {
        return 0;
    }
    *out = cf_rlv_overlay_frame{};
    out->serial = reader.serial;
    out->overlays = reader.overlays.empty() ? nullptr : reader.overlays.data();
    out->overlay_count = (int32_t)reader.overlays.size();
    return 1;
}

namespace cf::rlv_overlay
{
    namespace
    {
        std::atomic<bool> g_loginHold{false};
    }

    void setLoginHold(bool on)
    {
        g_loginHold.store(on, std::memory_order_release);
    }

    bool isLoginHold()
    {
        return g_loginHold.load(std::memory_order_acquire);
    }
}
