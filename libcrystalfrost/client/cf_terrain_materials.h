/*
 * libcrystalfrost - which kind of terrain a region uses, and what to render it
 * with.
 *
 * A region's four TerrainDetail IDs may be textures (legacy terrain) or
 * glTF material assets (PBR terrain); nothing says which. Like
 * LLTerrainMaterials (indra/newview/llvlcomposition.cpp) we try each ID as a
 * texture, then as a material, and pick legacy if any texture exists.
 * For PBR, region material overrides come from the ModifyRegion capability
 * (LLPBRTerrainFeatures), and each layer's textures are composed into
 * HDRP LayeredLit inputs (base colour, normal, mask map).
 *
 * This library is derived from the Firestorm viewer and is licensed under
 * the GNU Lesser General Public License, version 2.1.
 */
#pragma once

#include <array>
#include <functional>
#include <map>
#include <memory>
#include <set>
#include <string>

#include "llpointer.h"
#include "lluuid.h"

class LLGLTFMaterial;

namespace cf
{
    namespace textures
    {
        class Fetcher;
    }

    class TerrainMaterials
    {
    public:
        enum class Mode { Unknown, Legacy, Pbr };

        TerrainMaterials();
        ~TerrainMaterials();

        // Called on the network thread when a region's mode is decided.
        void init(textures::Fetcher* fetcher, std::function<void(U64)> on_mode_decided);

        void setAssetCapability(const std::string& url);
        void addRegion(U64 handle, U32 width, const std::array<LLUUID, 4>& detail_ids,
                       const std::string& modify_region_cap);
        void setModifyRegionCapability(U64 handle, const std::string& url);
        void removeRegion(U64 handle);
        Mode mode(U64 handle) const;

        // Network thread, every frame: decides regions whose assets resolved.
        void tick();

        // Session ended.
        void reset();

    private:
        struct Asset;
        struct RegionInfo;
        struct Compose;

        void probe(const LLUUID& id);
        void fetchMaterial(LLUUID id, U32 generation, bool texture_failed);
        void queryOverrides(U64 handle, U32 generation, std::string url);
        void decide(U64 handle, RegionInfo& region);
        void emitLegacy(U64 handle, RegionInfo& region);
        void buildPbr(U64 handle, RegionInfo& region);
        void composeWhenReady(const std::shared_ptr<Compose>& compose);
        void composeNow(const std::shared_ptr<Compose>& compose);

        textures::Fetcher*                     mFetcher = nullptr;
        std::function<void(U64)>               mOnModeDecided;
        std::string                            mAssetCap;
        std::map<LLUUID, std::unique_ptr<Asset>> mAssets;
        std::map<U64, std::unique_ptr<RegionInfo>> mRegions;
        std::set<std::string>                  mComposedKeys;   // layers already sent
        U32                                    mGeneration = 1;
        F32                                    mLegacyTileMeters = 0.f;   // RenderTerrainScale last emitted with
    };
}
