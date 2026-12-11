/*
 * libcrystalfrost - particles for the renderer (CF_EVENT_PARTICLE_SOURCES, CF_EVENT_PARTICLE_SOURCES_REMOVED,
 * CF_EVENT_PARTICLE_WIND; see "Particles" in libcrystalfrost.h).
 *
 * Firestorm's particle sources run in the library (port/llviewerpartsource.cpp, port/llviewerpartsim.cpp); the
 * renderer emits and simulates the particles on the GPU every rendered frame. Once per display frame, flush() hands
 * it every source that changed: its LLPartSysData, whether it runs, where it and its target are (the frames the
 * renderer moves things in, plus the library's own positions), and the image it draws with, which this keeps
 * acquired from the texture fetcher while a source uses it. Wind arrives with the regions' LayerData.
 *
 * Network thread only.
 *
 * This library is derived from the Firestorm viewer and is licensed under
 * the GNU Lesser General Public License, version 2.1.
 */
#pragma once

#include <map>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <vector>

#include "libcrystalfrost.h"

#include "lluuid.h"
#include "v3math.h"

class LLViewerObject;
class LLViewerPartSource;
class LLViewerTexture;

namespace cf
{
    class RenderEmitter;
    namespace textures
    {
        class Fetcher;
    }

    class ParticleEmitter
    {
    public:
        void init(textures::Fetcher* fetcher, const RenderEmitter* objects, const std::string& data_dir);

        // End of each display frame, after the render emitter's flush (the frame keys it sent are the renderer's).
        void flush();

        // A LayerData wind layer ('7', or Aurora's '9') for the region with this handle.
        void onWindLayer(U64 handle, const U8* data, S32 size);

        // Logout, after the sources are gone (LLViewerPartSim::destroyClass()): forget everything.
        void reset();

    private:
        struct Sent
        {
            cf_particle_source record{};
            F32  lastUpdateTime = 0.f;
            std::string texture;            // the key held from the fetcher (empty: none)
        };

        void fillFrame(cf_particle_frame& frame, LLViewerObject* object, const LLVector3& position_agent,
                       S32 joint) const;
        std::string textureKey(LLViewerTexture* image);
        void holdTexture(Sent& sent, const std::string& key, const LLUUID& id, bool local);
        void dropTexture(Sent& sent);

        textures::Fetcher*                      mFetcher = nullptr;
        const RenderEmitter*                    mObjects = nullptr;
        std::string                             mDataDir;
        std::unordered_map<U32, Sent>           mSent;              // by source id
        std::map<std::string, S32>              mTextureRefs;       // fetched textures held, by key
        std::map<std::string, LLUUID>           mTextureIds;
        std::unordered_set<std::string>         mLocalSent;         // local-file images decoded and sent (kept)
        S32                                     mMaxParticlesSent = -1;
        U32                                     mRenderFlagsSent = ~0u;
        F32                                     mWindWidthSent = -1.f;
        S32                                     mWristJoint = -2;   // cf::skeleton::find("mWristLeft"), once
    };
}
