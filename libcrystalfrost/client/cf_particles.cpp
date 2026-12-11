/*
 * libcrystalfrost - particles for the renderer (see cf_particles.h).
 *
 * This library is derived from the Firestorm viewer and is licensed under
 * the GNU Lesser General Public License, version 2.1.
 */
#include "linden_common.h"

#include "cf_particles.h"

#include <cstring>

#include "cf_event_queue.h"
#include "cf_render_emit.h"
#include "cf_skeleton.h"
#include "cf_textures.h"

#include "llagent.h"
#include "llbitpack.h"
#include "lldrawable.h"
#include "llimage.h"
#include "llimagej2c.h"
#include "llviewerobject.h"
#include "llviewerpartsim.h"
#include "llviewerpartsource.h"
#include "llviewerregion.h"
#include "llviewertexture.h"
#include "llvoavatar.h"
#include "llworld.h"
#include "patch_code.h"
#include "patch_dct.h"
#include "pipeline.h"

static_assert(sizeof(cf_particle_frame) == 72, "cf_particle_frame layout");
static_assert(sizeof(cf_particle_source) == 384, "cf_particle_source layout");
static_assert(sizeof(cf_particle_sources) == 32, "cf_particle_sources layout");
static_assert(sizeof(cf_particle_source_removed) == 8, "cf_particle_source_removed layout");
static_assert(sizeof(cf_particle_cleared_region) == 16, "cf_particle_cleared_region layout");
static_assert(sizeof(cf_particle_wind) == 2072, "cf_particle_wind layout");

namespace cf
{
    namespace
    {
        void put3(float* out, const LLVector3& v)
        {
            out[0] = v.mV[VX];
            out[1] = v.mV[VY];
            out[2] = v.mV[VZ];
        }

        void put4(float* out, const LLQuaternion& q)
        {
            out[0] = q.mQ[VX];
            out[1] = q.mQ[VY];
            out[2] = q.mQ[VZ];
            out[3] = q.mQ[VW];
        }

        void putColor(float* out, const LLColor4& c)
        {
            for (S32 k = 0; k < 4; ++k)
            {
                out[k] = c.mV[k];
            }
        }

        bool usable(LLViewerObject* object)
        {
            return object && !object->isDead() && object->mDrawable.notNull() && !object->mDrawable->isDead();
        }
    }

    void ParticleEmitter::init(textures::Fetcher* fetcher, const RenderEmitter* objects, const std::string& data_dir)
    {
        mFetcher = fetcher;
        mObjects = objects;
        mDataDir = data_dir;
    }

    // Where the renderer finds the object every frame (cf_particle_frame_kind). position_agent is what the library has
    // now (the source's mPosAgent, its mTargetPosAgent): the renderer's fallback.
    void ParticleEmitter::fillFrame(cf_particle_frame& frame, LLViewerObject* object, const LLVector3& position_agent,
                                    S32 joint) const
    {
        frame = cf_particle_frame{};
        frame.joint = -1;
        put3(frame.position, position_agent);
        frame.rotation[3] = 1.f;
        frame.offset_rotation[3] = 1.f;
        if (!usable(object))
        {
            return;
        }
        put4(frame.rotation, object->getRenderRotation());
        if (object->isHUDAttachment())
        {
            return;     // HUD space: the library's positions (HUD attachments move with the HUD, not the world)
        }
        if (object->isAvatar())
        {
            const U64 avatar = mObjects ? mObjects->motionKey(object) : 0;
            if (!avatar)
            {
                return;
            }
            frame.key = avatar;
            if (joint >= 0)
            {
                frame.kind = CF_PARTICLE_FRAME_JOINT;
                frame.joint = joint;
                return;
            }
            frame.kind = CF_PARTICLE_FRAME_AVATAR;
            put3(frame.offset_position, object->getRenderPosition() - object->mDrawable->getPositionAgent());
            return;
        }

        // A prim: its pose in its linkset root's frame (identity for the root itself)
        if (!object->isRootEdit())
        {
            put3(frame.offset_position, object->getPosition());
            put4(frame.offset_rotation, object->getRotation());
        }
        if (object->isAttachment())
        {
            // cf_attachment.frame_key: an active drawable's render matrix (the root's world matrix for the linkset)
            frame.key = static_cast<U64>(reinterpret_cast<uintptr_t>(&object->mDrawable->getRenderMatrix()));
            frame.kind = CF_PARTICLE_FRAME_ATTACHMENT;
            return;
        }
        const U64 linkset = mObjects ? mObjects->motionKey(object) : 0;
        if (linkset)
        {
            frame.key = linkset;
            frame.kind = CF_PARTICLE_FRAME_LINKSET;
        }
    }

    // The key the renderer gets the image under (CF_EVENT_TEXTURE). Images from the viewer's own files
    // (LLViewerTextureManager::getFetchedTextureFromFile(): pixiesmall.j2c, cloud-particle.j2c) are decoded here once
    // and kept; the rest come through the fetcher.
    std::string ParticleEmitter::textureKey(LLViewerTexture* image)
    {
        if (!image)
        {
            image = LLViewerFetchedTexture::sDefaultParticleImagep;
        }
        if (!image)
        {
            return std::string();
        }
        return image->getID().asString();
    }

    void ParticleEmitter::holdTexture(Sent& sent, const std::string& key, const LLUUID& id, bool local)
    {
        if (sent.texture == key)
        {
            return;
        }
        dropTexture(sent);
        if (key.empty())
        {
            return;
        }
        sent.texture = key;
        if (local)
        {
            if (mLocalSent.insert(key).second)
            {
                LLViewerFetchedTexture* image = LLViewerTextureManager::getFetchedTexture(id);
                std::string path = image ? image->getUrl() : std::string();
                const std::string scheme = "file://";
                if (path.compare(0, scheme.size(), scheme) == 0)
                {
                    path = path.substr(scheme.size());
                }
                LLPointer<LLImageJ2C> j2c = new LLImageJ2C;
                LLPointer<LLImageRaw> raw = new LLImageRaw;
                if (!path.empty() && j2c->load(path) && j2c->decode(raw, 0.f) && raw->getWidth() > 0)
                {
                    std::vector<U8> rgba = textures::toRGBA8(*raw);
                    const S32 w = raw->getWidth();
                    const S32 h = raw->getHeight();
                    textures::emitTexture(key, id, rgba.data(), w, h, raw->getComponents(),
                                          textures::analyzeAlpha(rgba.data(), w, h));
                }
                else
                {
                    LL_WARNS("libcrystalfrost") << "Particle image " << path << " could not be decoded" << LL_ENDL;
                }
            }
            return;
        }
        if (mFetcher && ++mTextureRefs[key] == 1)
        {
            mTextureIds[key] = id;
            mFetcher->acquire(id);
        }
    }

    void ParticleEmitter::dropTexture(Sent& sent)
    {
        if (sent.texture.empty())
        {
            return;
        }
        auto it = mTextureRefs.find(sent.texture);
        if (it != mTextureRefs.end() && --it->second <= 0)
        {
            if (mFetcher)
            {
                mFetcher->release(mTextureIds[sent.texture]);
            }
            mTextureIds.erase(sent.texture);
            mTextureRefs.erase(it);
        }
        sent.texture.clear();
    }

    void ParticleEmitter::flush()
    {
        LLViewerPartSim* sim = LLViewerPartSim::getInstance();
        LLViewerPartSim::RendererChanges changes = sim->takeRendererChanges();
        std::unordered_set<U32> killed(changes.killedSources.begin(), changes.killedSources.end());

        if (mWristJoint == -2)
        {
            mWristJoint = skeleton::find("mWristLeft");
        }

        std::vector<cf_particle_source> records;
        std::unordered_set<U32> live;
        for (const LLPointer<LLViewerPartSource>& source : *sim->getParticleSystemList())
        {
            if (source.isNull() || source->isDead() || killed.count(source->getID()))
            {
                continue;
            }
            LLViewerPartSource* src = source.get();
            const U32 id = src->getID();
            live.insert(id);

            cf_particle_source record{};
            record.id = id;
            record.data_serial = src->mDataSerial;
            LLViewerObject* source_object = src->mSourceObjectp.get();
            LLViewerObject* target_object = nullptr;
            bool has_target = false;
            S32 joint = -1;

            auto* script = dynamic_cast<LLViewerPartSourceScript*>(src);
            auto* beam = dynamic_cast<LLViewerPartSourceBeam*>(src);
            auto* spiral = dynamic_cast<LLViewerPartSourceSpiral*>(src);
            auto* chat = dynamic_cast<LLViewerPartSourceChat*>(src);
            if (script)
            {
                record.kind = CF_PARTICLE_SOURCE_SCRIPT;
                target_object = script->getTargetObject();
                has_target = usable(target_object);
                const LLPartSysData& data = script->mPartSysData;
                record.sys_flags = data.mFlags;
                record.pattern = data.mPattern;
                record.inner_angle = data.mInnerAngle;
                record.outer_angle = data.mOuterAngle;
                put3(record.angular_velocity, data.mAngularVelocity);
                record.burst_rate = data.mBurstRate;
                record.burst_part_count = data.mBurstPartCount;
                record.burst_radius = data.mBurstRadius;
                record.burst_speed_min = data.mBurstSpeedMin;
                record.burst_speed_max = data.mBurstSpeedMax;
                record.max_age = data.mMaxAge;
                record.start_age = data.mStartAge;
                put3(record.part_accel, data.mPartAccel);
                const LLPartData& part = data.mPartData;
                record.part_flags = part.mFlags;
                record.part_max_age = part.mMaxAge;
                putColor(record.start_color, part.mStartColor);
                putColor(record.end_color, part.mEndColor);
                record.start_scale[0] = part.mStartScale.mV[0];
                record.start_scale[1] = part.mStartScale.mV[1];
                record.end_scale[0] = part.mEndScale.mV[0];
                record.end_scale[1] = part.mEndScale.mV[1];
                record.start_glow = part.mStartGlow;
                record.end_glow = part.mEndGlow;
                record.blend_func_source = part.mBlendFuncSource;
                record.blend_func_dest = part.mBlendFuncDest;
            }
            else if (beam)
            {
                record.kind = CF_PARTICLE_SOURCE_BEAM;
                putColor(record.color, beam->mColor);
                target_object = beam->mTargetObjectp.get();
                has_target = usable(target_object) || !beam->mLKGTargetPosGlobal.isExactlyZero();
                if (!usable(target_object))
                {
                    target_object = nullptr;
                }
                if (usable(source_object) && source_object->isAvatar())
                {
                    joint = mWristJoint;    // LLViewerPartSourceBeam::update(): avp->mWristLeftp->getWorldPosition()
                }
            }
            else if (spiral)
            {
                record.kind = CF_PARTICLE_SOURCE_SPIRAL;
                putColor(record.color, spiral->mColor);
            }
            else if (chat)
            {
                record.kind = CF_PARTICLE_SOURCE_CHAT;
                putColor(record.color, chat->mColor);
            }
            else
            {
                continue;
            }

            if (src->mUpdated)
            {
                record.flags |= CF_PARTICLE_SOURCE_RUNS;
            }
            if (usable(source_object))
            {
                record.flags |= CF_PARTICLE_SOURCE_HAS_OBJECT;
                if (source_object->isHUDAttachment())
                {
                    record.flags |= CF_PARTICLE_SOURCE_HUD;
                }
            }
            if (has_target)
            {
                record.flags |= CF_PARTICLE_SOURCE_HAS_TARGET;
                if (target_object)
                {
                    record.flags |= CF_PARTICLE_SOURCE_TARGET_OBJECT;
                }
            }
            fillFrame(record.source, source_object, src->mPosAgent, joint);
            if (joint >= 0 && record.source.kind != CF_PARTICLE_FRAME_JOINT)
            {
                record.source.joint = -1;
            }
            fillFrame(record.target, target_object, src->mTargetPosAgent, -1);

            LLViewerTexture* image = src->getSourceImage();
            if (!image)
            {
                image = LLViewerFetchedTexture::sDefaultParticleImagep;
            }
            const std::string key = textureKey(image);
            std::strncpy(record.texture, key.c_str(), sizeof(record.texture) - 1);

            bool fresh = false;
            auto it = mSent.find(id);
            if (it == mSent.end())
            {
                it = mSent.emplace(id, Sent()).first;
                fresh = true;
            }
            Sent& sent = it->second;
            const F32 update_time = src->getLastUpdateTime();
            const bool restart = fresh || update_time < sent.lastUpdateTime;
            sent.lastUpdateTime = update_time;

            auto* fetched = dynamic_cast<LLViewerFetchedTexture*>(image);
            holdTexture(sent, key, image ? image->getID() : LLUUID::null,
                        fetched && fetched->getFTType() == FTT_LOCAL_FILE);

            if (restart || std::memcmp(&record, &sent.record, sizeof(record)) != 0)
            {
                sent.record = record;
                if (restart)
                {
                    record.flags |= CF_PARTICLE_SOURCE_RESTART;
                }
                records.push_back(record);
            }
        }

        std::vector<cf_particle_source_removed> removed;
        for (auto it = mSent.begin(); it != mSent.end();)
        {
            if (live.count(it->first))
            {
                ++it;
                continue;
            }
            removed.push_back({ it->first, killed.count(it->first) ? 1u : 0u });
            dropTexture(it->second);
            it = mSent.erase(it);
        }

        const S32 max_particles = LLViewerPartSim::getMaxPartCount();
        const U32 render_flags = (gPipeline.hasRenderType(LLPipeline::RENDER_TYPE_PARTICLES) ? CF_PARTICLE_RENDER_WORLD : 0u)
                               | (gPipeline.hasRenderType(LLPipeline::RENDER_TYPE_HUD_PARTICLES) ? CF_PARTICLE_RENDER_HUD : 0u);
        // LLWind::getVelocity(): gAgent.getRegion()->getWidth()
        LLViewerRegion* agent_region = gAgent.getRegion();
        const F32 wind_width = agent_region ? agent_region->getWidth() : 256.f;
        const bool shifted = !changes.shift.isExactlyZero();
        if (!records.empty() || !changes.clearedRegionBounds.empty() || shifted || max_particles != mMaxParticlesSent
            || render_flags != mRenderFlagsSent || wind_width != mWindWidthSent)
        {
            mMaxParticlesSent = max_particles;
            mRenderFlagsSent = render_flags;
            mWindWidthSent = wind_width;
            cf_particle_sources header{};
            header.count = static_cast<int32_t>(records.size());
            header.cleared_count = static_cast<int32_t>(changes.clearedRegionBounds.size());
            header.max_particles = max_particles;
            header.render_flags = render_flags;
            put3(header.shift, changes.shift);
            header.wind_region_width = wind_width;
            Event event;
            event.type = CF_EVENT_PARTICLE_SOURCES;
            event.data.resize(sizeof(header) + records.size() * sizeof(cf_particle_source)
                              + changes.clearedRegionBounds.size() * sizeof(cf_particle_cleared_region));
            U8* out = event.data.data();
            std::memcpy(out, &header, sizeof(header));
            out += sizeof(header);
            if (!records.empty())
            {
                std::memcpy(out, records.data(), records.size() * sizeof(cf_particle_source));
                out += records.size() * sizeof(cf_particle_source);
            }
            for (const auto& bounds : changes.clearedRegionBounds)
            {
                cf_particle_cleared_region cleared{};
                cleared.min[0] = bounds.first.mV[VX];
                cleared.min[1] = bounds.first.mV[VY];
                cleared.max[0] = bounds.second.mV[VX];
                cleared.max[1] = bounds.second.mV[VY];
                std::memcpy(out, &cleared, sizeof(cleared));
                out += sizeof(cleared);
            }
            events().push(std::move(event));
        }

        if (!removed.empty())
        {
            Event event;
            event.type = CF_EVENT_PARTICLE_SOURCES_REMOVED;
            const int32_t count = static_cast<int32_t>(removed.size());
            event.data.resize(sizeof(count) + removed.size() * sizeof(cf_particle_source_removed));
            std::memcpy(event.data.data(), &count, sizeof(count));
            std::memcpy(event.data.data() + sizeof(count), removed.data(), removed.size() * sizeof(cf_particle_source_removed));
            events().push(std::move(event));
        }
    }

    // llvlmanager.cpp LLVLManager::unpackData() for a wind layer -> llwind.cpp LLWind::decompress(), verbatim but for
    // where the grid goes (the event, instead of the region's mWind; the edge copies of decompress() copy each value
    // onto itself and are left out).
    void ParticleEmitter::onWindLayer(U64 handle, const U8* data, S32 size)
    {
        if (!data || size <= 0)
        {
            return;
        }
        cf_particle_wind wind{};
        wind.handle = handle;

        LLBitPack bitpack(const_cast<U8*>(data), size);
        LLGroupHeader goph;
        decode_patch_group_header(bitpack, &goph);
        if (goph.patch_size != 16)
        {
            return;     // LLWind's grid is 16 x 16 (llassert(mSize == 16))
        }

        LLPatchHeader  patch_header;
        S32 buffer[16*16];

        init_patch_decompressor(goph.patch_size);

        // Don't use the packed group_header stride because the strides used on
        // simulator and viewer are not equal.
        goph.stride = goph.patch_size;
        set_group_of_patch_header(&goph);

        // X component
        decode_patch_header(bitpack, &patch_header, false);
        decode_patch(bitpack, buffer);
        decompress_patch(wind.velocity_x, buffer, &patch_header);

        // Y component
        decode_patch_header(bitpack, &patch_header, false);
        decode_patch(bitpack, buffer);
        decompress_patch(wind.velocity_y, buffer, &patch_header);

        LLViewerRegion* region = LLWorld::getInstance()->getRegionFromHandle(handle);
        if (region)
        {
            put3(wind.origin, region->getOriginAgent());
            wind.width = region->getWidth();
        }
        else
        {
            wind.width = 256.f;
        }

        Event event;
        event.type = CF_EVENT_PARTICLE_WIND;
        event.data.resize(sizeof(wind));
        std::memcpy(event.data.data(), &wind, sizeof(wind));
        events().push(std::move(event));
    }

    void ParticleEmitter::reset()
    {
        std::vector<cf_particle_source_removed> removed;
        for (auto& entry : mSent)
        {
            removed.push_back({ entry.first, 1u });
            dropTexture(entry.second);
        }
        mSent.clear();
        if (!removed.empty())
        {
            Event event;
            event.type = CF_EVENT_PARTICLE_SOURCES_REMOVED;
            const int32_t count = static_cast<int32_t>(removed.size());
            event.data.resize(sizeof(count) + removed.size() * sizeof(cf_particle_source_removed));
            std::memcpy(event.data.data(), &count, sizeof(count));
            std::memcpy(event.data.data() + sizeof(count), removed.data(), removed.size() * sizeof(cf_particle_source_removed));
            events().push(std::move(event));
        }
        mTextureRefs.clear();
        mTextureIds.clear();
        mLocalSent.clear();
        mMaxParticlesSent = -1;
        mRenderFlagsSent = ~0u;
        mWindWidthSent = -1.f;
    }
}
