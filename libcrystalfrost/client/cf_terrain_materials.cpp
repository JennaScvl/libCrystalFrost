/*
 * libcrystalfrost - terrain mode detection, PBR terrain materials and layer
 * texture composition.
 *
 * This library is derived from the Firestorm viewer and is licensed under
 * the GNU Lesser General Public License, version 2.1.
 */
#include "linden_common.h"

#include "cf_terrain_materials.h"
#include "cf_coro.h"

#include <cmath>
#include <sstream>

#include "cf_composition.h"
#include "cf_event_queue.h"
#include "cf_http.h"
#include "cf_json.h"
#include "cf_textures.h"
#include "libcrystalfrost.h"

#include "httpoptions.h"
#include "llcorehttputil.h"
#include "llcoros.h"
#include "llgltfmaterial.h"
#include "llsdserialize.h"
#include "llviewercontrol.h"
#include "tinygltf/tiny_gltf.h"
#include "workqueue.h"

namespace cf
{
    namespace
    {
        // RenderTerrainPBRScale default: PBR terrain textures span 8 m.
        constexpr F32 PBR_TERRAIN_SCALE_METERS = 8.f;

        std::string handle_string(U64 handle)
        {
            return llformat("%llu", static_cast<unsigned long long>(handle));
        }

        LLSD vec4(F32 a, F32 b, F32 c, F32 d)
        {
            LLSD v = LLSD::emptyArray();
            v.append(a);
            v.append(b);
            v.append(c);
            v.append(d);
            return v;
        }

        struct Image
        {
            S32             width = 0;
            S32             height = 0;
            S32             components = 0;
            std::vector<U8> rgba;
            bool valid() const { return width > 0 && height > 0; }
        };

        Image copyImage(const LLPointer<LLImageRaw>& raw)
        {
            Image image;
            if (raw.notNull() && !raw->isBufferInvalid())
            {
                image.width = raw->getWidth();
                image.height = raw->getHeight();
                image.components = raw->getComponents();
                image.rgba = textures::toRGBA8(*raw);
            }
            return image;
        }
    }

    struct TerrainMaterials::Asset
    {
        enum class Kind { Probing, Texture, Material, Missing };
        Kind                       kind = Kind::Probing;
        LLPointer<LLGLTFMaterial>  material;
    };

    struct TerrainMaterials::RegionInfo
    {
        U32                         width = 256;
        std::array<LLUUID, 4>       ids;
        Mode                        mode = Mode::Unknown;
        std::string                 overrideCap;
        enum class Overrides { None, Pending, Done } overridesState = Overrides::None;
        std::array<LLPointer<LLGLTFMaterial>, 4> overrides;
    };

    // One PBR layer's textures being gathered for composition.
    struct TerrainMaterials::Compose
    {
        std::string             key;          // texture key prefix
        LLUUID                  source;       // material asset
        LLPointer<LLGLTFMaterial> material;   // with region overrides applied
        std::array<LLUUID, 3>   textureIds;   // base, normal, metallic-roughness
        std::array<Image, 3>    images;
        S32                     pending = 0;
        U32                     generation = 0;
    };

    TerrainMaterials::TerrainMaterials() = default;
    TerrainMaterials::~TerrainMaterials() = default;

    void TerrainMaterials::init(textures::Fetcher* fetcher, std::function<void(U64)> on_mode_decided)
    {
        mFetcher = fetcher;
        mOnModeDecided = std::move(on_mode_decided);
    }

    void TerrainMaterials::setAssetCapability(const std::string& url)
    {
        mAssetCap = url;
    }

    void TerrainMaterials::reset()
    {
        ++mGeneration;
        mAssets.clear();
        mRegions.clear();
        mComposedKeys.clear();
        mAssetCap.clear();
    }

    void TerrainMaterials::addRegion(U64 handle, U32 width, const std::array<LLUUID, 4>& detail_ids,
                                     const std::string& modify_region_cap)
    {
        auto& region = mRegions[handle];
        region = std::make_unique<RegionInfo>();
        region->width = width;
        region->ids = detail_ids;
        region->overrideCap = modify_region_cap;
        for (const LLUUID& id : detail_ids)
        {
            probe(id);
        }
    }

    void TerrainMaterials::setModifyRegionCapability(U64 handle, const std::string& url)
    {
        auto it = mRegions.find(handle);
        if (it != mRegions.end())
        {
            it->second->overrideCap = url;
        }
    }

    void TerrainMaterials::removeRegion(U64 handle)
    {
        mRegions.erase(handle);
    }

    TerrainMaterials::Mode TerrainMaterials::mode(U64 handle) const
    {
        auto it = mRegions.find(handle);
        return it == mRegions.end() ? Mode::Unknown : it->second->mode;
    }

    void TerrainMaterials::tick()
    {
        // lldrawpoolterrain.cpp: <FS:PP> sDetailScale = 1.f/RenderTerrainScale (Firestorm reads it every terrain
        // pool; handleTerrainScaleChanged() sets it). libcrystalfrost: legacy terrain tiling changed, send it again.
        static LLCachedControl<F32> RenderTerrainScale(gSavedSettings, "RenderTerrainScale");
        const bool scale_changed = mLegacyTileMeters != 0.f && RenderTerrainScale() > 0.f
                                   && RenderTerrainScale() != mLegacyTileMeters;
        for (auto& entry : mRegions)
        {
            if (entry.second->mode == Mode::Unknown)
            {
                decide(entry.first, *entry.second);
            }
            else if (scale_changed && entry.second->mode == Mode::Legacy)
            {
                emitLegacy(entry.first, *entry.second);
            }
        }
    }

    // ---- asset probing ------------------------------------------------------

    void TerrainMaterials::probe(const LLUUID& id)
    {
        if (id.isNull() || mAssets.count(id))
        {
            return;
        }
        mAssets[id] = std::make_unique<Asset>();
        const U32 generation = mGeneration;
        // Emit if it is a texture: legacy terrain will want it on the GPU.
        mFetcher->request(id, true, [this, generation](const LLUUID& asset_id, LLPointer<LLImageRaw> raw)
        {
            if (generation != mGeneration)
            {
                return;
            }
            auto it = mAssets.find(asset_id);
            if (it == mAssets.end())
            {
                return;
            }
            if (raw.notNull())
            {
                it->second->kind = Asset::Kind::Texture;
                return;
            }
            cf::launchCoro("fsTerrainMaterial",
                [this, asset_id, generation]() { fetchMaterial(asset_id, generation, true); });
        }, true /* quiet: may be a material */);
    }

    void TerrainMaterials::fetchMaterial(LLUUID id, U32 generation, bool texture_failed)
    {
        auto finish = [&](LLPointer<LLGLTFMaterial> material)
        {
            if (generation != mGeneration)
            {
                return;
            }
            auto it = mAssets.find(id);
            if (it == mAssets.end())
            {
                return;
            }
            if (material.notNull())
            {
                it->second->kind = Asset::Kind::Material;
                it->second->material = material;
            }
            else
            {
                it->second->kind = Asset::Kind::Missing;
                if (texture_failed)
                {
                    LL_WARNS("libcrystalfrost") << "Terrain detail " << id << " is neither a texture nor a material" << LL_ENDL;
                }
            }
        };

        if (mAssetCap.empty())
        {
            finish(LLPointer<LLGLTFMaterial>());
            return;
        }

        // Same URL scheme as LLViewerAssetStorage::getAssetURL.
        const std::string url = mAssetCap + "/?material_id=" + id.asString();
        auto request = std::make_shared<LLCore::HttpRequest>();
        auto options = std::make_shared<LLCore::HttpOptions>();
        options->setTimeout(60);
        options->setRetries(2);
        LLCoreHttpUtil::HttpCoroutineAdapter adapter("fsMaterialFetch", http::policy(http::POLICY_DEFAULT));
        LLSD result = adapter.getRawAndSuspend(request, url, options, http::newHeaders());
        if (generation != mGeneration)
        {
            return;
        }

        LLCore::HttpStatus status = LLCoreHttpUtil::HttpCoroutineAdapter::getStatusFromLLSD(
            result[LLCoreHttpUtil::HttpCoroutineAdapter::HTTP_RESULTS]);
        if (!status)
        {
            finish(LLPointer<LLGLTFMaterial>());
            return;
        }

        // Asset format as in LLGLTFMaterialList::onAssetLoadComplete.
        const LLSD::Binary& raw = result[LLCoreHttpUtil::HttpCoroutineAdapter::HTTP_RESULTS_RAW].asBinary();
        std::string text(raw.begin(), raw.end());
        std::istringstream stream(text);
        LLSD asset;
        LLPointer<LLGLTFMaterial> material;
        if (LLSDSerialize::deserialize(asset, stream, static_cast<llssize>(text.size()))
            && asset.has("version") && LLGLTFMaterial::isAcceptedVersion(asset["version"].asString())
            && asset["type"].asString() == LLGLTFMaterial::ASSET_TYPE
            && asset["data"].isString())
        {
            const std::string data = asset["data"].asString();
            tinygltf::TinyGLTF gltf;
            tinygltf::Model model;
            std::string error;
            std::string warning;
            if (gltf.LoadASCIIFromString(&model, &error, &warning, data.c_str(),
                                         static_cast<unsigned int>(data.length()), ""))
            {
                material = new LLGLTFMaterial();
                material->setFromModel(model, 0);
            }
            else
            {
                LL_WARNS("libcrystalfrost") << "Material " << id << " glTF parse failed: " << error << LL_ENDL;
            }
        }
        else
        {
            LL_WARNS("libcrystalfrost") << "Material " << id << " is not a valid material asset" << LL_ENDL;
        }
        finish(material);
    }

    void TerrainMaterials::queryOverrides(U64 handle, U32 generation, std::string url)
    {
        // LLPBRTerrainFeatures::queryRegionCoro.
        auto request = std::make_shared<LLCore::HttpRequest>();
        auto options = std::make_shared<LLCore::HttpOptions>();
        options->setFollowRedirects(true);
        LLCoreHttpUtil::HttpCoroutineAdapter adapter("fsTerrainOverrides", http::policy(http::POLICY_DEFAULT));
        LLSD result = adapter.getAndSuspend(request, url, options, http::newHeaders());
        if (generation != mGeneration)
        {
            return;
        }
        auto it = mRegions.find(handle);
        if (it == mRegions.end())
        {
            return;
        }
        RegionInfo& region = *it->second;
        region.overridesState = RegionInfo::Overrides::Done;

        LLCore::HttpStatus status = LLCoreHttpUtil::HttpCoroutineAdapter::getStatusFromLLSD(
            result[LLCoreHttpUtil::HttpCoroutineAdapter::HTTP_RESULTS]);
        const LLSD& overrides = result["overrides"];
        if (!status || !result["success"].asBoolean() || !overrides.isArray() || overrides.size() < 4)
        {
            LL_INFOS("libcrystalfrost") << "No PBR terrain overrides for region " << handle << LL_ENDL;
            return;
        }
        for (S32 i = 0; i < 4; ++i)
        {
            LLPointer<LLGLTFMaterial> override_mat = new LLGLTFMaterial();
            override_mat->applyOverrideLLSD(overrides[i]);
            region.overrides[i] = (*override_mat == LLGLTFMaterial::sDefault) ? LLPointer<LLGLTFMaterial>() : override_mat;
        }
    }

    // ---- decision -------------------------------------------------------------

    void TerrainMaterials::decide(U64 handle, RegionInfo& region)
    {
        bool any_texture = false;
        bool any_material = false;
        for (const LLUUID& id : region.ids)
        {
            auto it = mAssets.find(id);
            if (it == mAssets.end())
            {
                continue; // null id
            }
            switch (it->second->kind)
            {
            case Asset::Kind::Probing:  return; // not resolved yet
            case Asset::Kind::Texture:  any_texture = true; break;
            case Asset::Kind::Material: any_material = true; break;
            case Asset::Kind::Missing:  break;
            }
        }

        // LLTerrainMaterials::getMaterialType: textures win; PBR only when
        // materials exist and no texture does.
        if (any_texture || !any_material)
        {
            region.mode = Mode::Legacy;
            emitLegacy(handle, region);
        }
        else
        {
            if (!region.overrideCap.empty() && region.overridesState == RegionInfo::Overrides::None)
            {
                region.overridesState = RegionInfo::Overrides::Pending;
                const U32 generation = mGeneration;
                const std::string url = region.overrideCap;
                cf::launchCoro("fsTerrainOverrides",
                    [this, handle, generation, url]() { queryOverrides(handle, generation, url); });
                return;
            }
            if (region.overridesState == RegionInfo::Overrides::Pending)
            {
                return;
            }
            region.mode = Mode::Pbr;
            buildPbr(handle, region);
        }
        if (mOnModeDecided)
        {
            mOnModeDecided(handle);
        }
    }

    void TerrainMaterials::emitLegacy(U64 handle, RegionInfo& region)
    {
        // Legacy textures tile every RenderTerrainScale metres (default 12; lldrawpoolterrain.cpp sDetailScale =
        // 1.f/RenderTerrainScale) anchored to global coordinates so neighbours line up. st maps the region's 0..1
        // UV to tile space.
        static LLCachedControl<F32> RenderTerrainScale(gSavedSettings, "RenderTerrainScale");
        const F32 tile = RenderTerrainScale() > 0.f ? RenderTerrainScale() : composition::LEGACY_TILE_METERS;
        mLegacyTileMeters = tile;
        const F32 repeats = static_cast<F32>(region.width) / tile;
        const U32 origin_x = static_cast<U32>(handle >> 32);
        const U32 origin_y = static_cast<U32>(handle & 0xFFFFFFFFu);
        const F32 offset_u = static_cast<F32>(std::fmod(static_cast<F64>(origin_x), tile) / tile);
        const F32 offset_v = static_cast<F32>(std::fmod(static_cast<F64>(origin_y), tile) / tile);

        LLSD layers = LLSD::emptyArray();
        for (S32 i = 0; i < 4; ++i)
        {
            LLUUID id = region.ids[i];
            auto it = mAssets.find(id);
            if (id.isNull() || it == mAssets.end() || it->second->kind != Asset::Kind::Texture)
            {
                id = composition::DEFAULT_DETAIL_TEXTURES[i];
                mFetcher->request(id, true);
            }
            LLSD layer = LLSD::emptyMap();
            layer["base"] = id.asString();
            layer["normal"] = "";
            layer["mask"] = "";
            layer["base_color"] = vec4(1.f, 1.f, 1.f, 1.f);
            layer["st"] = vec4(repeats, repeats, offset_u, offset_v);
            layers.append(layer);
        }

        LLSD info = LLSD::emptyMap();
        info["handle"] = handle_string(handle);
        info["mode"] = "legacy";
        info["layers"] = layers;
        events().push(CF_EVENT_TERRAIN_MATERIALS, 0, "legacy", to_json(info));
    }

    void TerrainMaterials::buildPbr(U64 handle, RegionInfo& region)
    {
        LLSD layers = LLSD::emptyArray();
        bool warned_rotation = false;
        for (S32 i = 0; i < 4; ++i)
        {
            const LLUUID& id = region.ids[i];
            auto it = mAssets.find(id);
            LLPointer<LLGLTFMaterial> material = new LLGLTFMaterial();
            if (it != mAssets.end() && it->second->kind == Asset::Kind::Material && it->second->material.notNull())
            {
                *material = *it->second->material;
            }
            if (region.overrides[i].notNull())
            {
                material->applyOverride(*region.overrides[i]);
            }

            // Overrides make a layer region-specific; key it accordingly.
            const std::string key = region.overrides[i].notNull()
                ? id.asString() + "@" + handle_string(handle)
                : id.asString();

            auto compose = std::make_shared<Compose>();
            compose->key = key;
            compose->source = id;
            compose->material = material;
            compose->generation = mGeneration;
            compose->textureIds =
            {
                material->mTextureId[LLGLTFMaterial::GLTF_TEXTURE_INFO_BASE_COLOR],
                material->mTextureId[LLGLTFMaterial::GLTF_TEXTURE_INFO_NORMAL],
                material->mTextureId[LLGLTFMaterial::GLTF_TEXTURE_INFO_METALLIC_ROUGHNESS],
            };
            if (mComposedKeys.insert(key).second)
            {
                composeWhenReady(compose);
            }

            // One transform per terrain material, from the base colour
            // (lldrawpoolterrain.cpp), scaled by RenderTerrainPBRScale. With
            // terrain_texture_transform's y flips and no rotation:
            //   uv = (sx * x + ox, sy * y - oy), x/y in region metres.
            const LLGLTFMaterial::TextureTransform& transform =
                material->mTextureTransform[LLGLTFMaterial::GLTF_TEXTURE_INFO_BASE_COLOR];
            if (transform.mRotation != 0.f && !warned_rotation)
            {
                warned_rotation = true;
                LL_INFOS("libcrystalfrost") << "PBR terrain texture rotation is not supported; ignoring it" << LL_ENDL;
            }
            const F32 width = static_cast<F32>(region.width);
            const F32 sx = transform.mScale.mV[VX] / PBR_TERRAIN_SCALE_METERS;
            const F32 sy = transform.mScale.mV[VY] / PBR_TERRAIN_SCALE_METERS;

            LLSD layer = LLSD::emptyMap();
            layer["base"] = key + ":base";
            layer["normal"] = key + ":normal";
            layer["mask"] = key + ":mask";
            layer["base_color"] = vec4(material->mBaseColor.mV[VRED], material->mBaseColor.mV[VGREEN],
                                       material->mBaseColor.mV[VBLUE], material->mBaseColor.mV[VALPHA]);
            layer["st"] = vec4(width * sx, width * sy, transform.mOffset.mV[VX], -transform.mOffset.mV[VY]);
            layers.append(layer);
        }

        LLSD info = LLSD::emptyMap();
        info["handle"] = handle_string(handle);
        info["mode"] = "pbr";
        info["layers"] = layers;
        events().push(CF_EVENT_TERRAIN_MATERIALS, 0, "pbr", to_json(info));
    }

    // ---- PBR layer textures -------------------------------------------------

    void TerrainMaterials::composeWhenReady(const std::shared_ptr<Compose>& compose)
    {
        for (S32 slot = 0; slot < 3; ++slot)
        {
            const LLUUID& texture_id = compose->textureIds[slot];
            if (texture_id.isNull())
            {
                continue;
            }
            ++compose->pending;
            mFetcher->request(texture_id, false, [this, compose, slot](const LLUUID&, LLPointer<LLImageRaw> raw)
            {
                if (compose->generation != mGeneration)
                {
                    return;
                }
                compose->images[slot] = copyImage(raw);
                if (--compose->pending == 0)
                {
                    composeNow(compose);
                }
            });
        }
        if (compose->pending == 0)
        {
            composeNow(compose); // no textures to wait for
        }
    }

    void TerrainMaterials::composeNow(const std::shared_ptr<Compose>& compose)
    {
        // All inputs gathered: build the three LayeredLit textures off-thread.
        auto general = LL::WorkQueue::getInstance("General");
        const F32 metallic = compose->material->mMetallicFactor;
        const F32 roughness = compose->material->mRoughnessFactor;
        auto work = [compose, metallic, roughness]()
        {
            const std::string& key = compose->key;

            // Base colour: sRGB as authored; the factor tints via _BaseColor.
            const Image& base = compose->images[0];
            if (base.valid())
            {
                textures::emitTexture(key + ":base", compose->source, base.rgba.data(),
                                      base.width, base.height, base.components, 0);
            }
            else
            {
                const U8 white[4] = { 255, 255, 255, 255 };
                textures::emitTexture(key + ":base", compose->source, white, 1, 1, 4, 0);
            }

            // Normal: tangent-space, OpenGL convention like Unity; linear.
            const Image& normal = compose->images[1];
            if (normal.valid())
            {
                textures::emitTexture(key + ":normal", compose->source, normal.rgba.data(),
                                      normal.width, normal.height, normal.components, CF_TEXTURE_LINEAR);
            }
            else
            {
                const U8 flat[4] = { 128, 128, 255, 255 };
                textures::emitTexture(key + ":normal", compose->source, flat, 1, 1, 4, CF_TEXTURE_LINEAR);
            }

            // Mask map from glTF ORM (R occlusion, G roughness, B metallic):
            // HDRP wants R metallic, G occlusion, B detail mask, A smoothness.
            const Image& orm = compose->images[2];
            if (orm.valid())
            {
                std::vector<U8> mask(orm.rgba.size());
                for (size_t p = 0; p < orm.rgba.size(); p += 4)
                {
                    const F32 occlusion = orm.rgba[p + 0] / 255.f;
                    const F32 rough = (orm.rgba[p + 1] / 255.f) * roughness;
                    const F32 metal = (orm.rgba[p + 2] / 255.f) * metallic;
                    mask[p + 0] = static_cast<U8>(llclamp(metal, 0.f, 1.f) * 255.f + 0.5f);
                    mask[p + 1] = static_cast<U8>(llclamp(occlusion, 0.f, 1.f) * 255.f + 0.5f);
                    mask[p + 2] = 0;
                    mask[p + 3] = static_cast<U8>(llclamp(1.f - rough, 0.f, 1.f) * 255.f + 0.5f);
                }
                textures::emitTexture(key + ":mask", compose->source, mask.data(),
                                      orm.width, orm.height, orm.components, CF_TEXTURE_LINEAR);
            }
            else
            {
                const U8 mask[4] =
                {
                    static_cast<U8>(llclamp(metallic, 0.f, 1.f) * 255.f + 0.5f),
                    255,
                    0,
                    static_cast<U8>(llclamp(1.f - roughness, 0.f, 1.f) * 255.f + 0.5f),
                };
                textures::emitTexture(key + ":mask", compose->source, mask, 1, 1, 4, CF_TEXTURE_LINEAR);
            }
        };
        if (general)
        {
            general->post(work);
        }
        else
        {
            work();
        }
    }
}
