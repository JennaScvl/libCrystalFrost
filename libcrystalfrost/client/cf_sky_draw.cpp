/*
 * libcrystalfrost - the WindLight/EEP sky as a recorded draw list (see cf_sky_draw.h).
 *
 * This library is derived from the Firestorm viewer and is licensed under
 * the GNU Lesser General Public License, version 2.1.
 */
#include "linden_common.h"

#include "cf_sky_draw.h"

#include "libcrystalfrost.h"
#include "cf_latest.h"
#include "cf_textures.h"

#include "lldrawpoolwlsky.h"
#include "llrand.h"
#include "v3color.h"
#include "llviewercontrol.h"
#include "lldrawpoolalpha.h"
#include "llagent.h"
#include "llenvironment.h"
#include "llface.h"
#include "llglslshader.h"
#include "llrender.h"
#include "llshadermgr.h"
#include "llsky.h"
#include "llstaticstringtable.h"
#include "llvertexbuffer.h"
#include "llviewershadermgr.h"
#include "llviewertexture.h"
#include "llviewercamera.h"
#include "llvosky.h"
#include "llvovolume.h"
#include "lltracerecording.h"
#include "llframetimer.h"
#include "llregionhandle.h"
#include "llsettingswater.h"
#include "llviewerregion.h"
#include "llworld.h"
#include "pipeline.h"

#include "glm/gtc/type_ptr.hpp"

#include <array>
#include <cstring>
#include <map>
#include <set>
#include <string>

LLGLSLShader gDeferredWLSkyProgram;
LLGLSLShader gDeferredWLCloudProgram;
LLGLSLShader gDeferredWLSunProgram;
LLGLSLShader gDeferredWLMoonProgram;
LLGLSLShader gDeferredStarProgram;
LLGLSLShader gEnvironmentMapProgram;
static LLGLSLShader sDeferredSoftenProgram;
static LLGLSLShader sWaterProgram;
static LLGLSLShader sUnderWaterProgram;
static LLGLSLShader sHazeProgram;
static LLGLSLShader sLuminanceProgram;
static LLGLSLShader sExposureProgram;
static LLGLSLShader sTonemapProgram;
static LLGLSLShader sHazeWaterProgram;

namespace
{
    const char* const kReservedUniforms[] =
    {
#include "cf_reserved_uniforms.inc"
    };
    constexpr S32 kReservedCount = (S32)(sizeof(kReservedUniforms) / sizeof(kReservedUniforms[0]));
    static_assert(sizeof(kReservedUniforms) / sizeof(kReservedUniforms[0]) == LLShaderMgr::END_RESERVED_UNIFORMS,
                  "cf_reserved_uniforms.inc is out of step with llshadermgr.h");

    struct Value
    {
        std::array<F32, 16> v{};
        S32 count = 0;
    };

    struct Program
    {
        std::map<std::string, Value> uniforms;
        std::map<std::string, LLUUID> samplers;
    };

    struct Draw
    {
        std::string program;
        S32 kind = CF_SKY_DRAW_DOME;
        std::array<F32, 16> modelview{};
        std::vector<std::pair<std::string, Value> > values;
        std::vector<std::pair<std::string, LLUUID> > textures;
        std::array<F32, 12> quad{};
        U32 vertexCount = 0;
    };

    struct Mesh
    {
        U32 version = 0;
        std::vector<F32> positions;
        std::vector<F32> texcoords;
        std::vector<U8> colors;
        std::vector<U16> indices;
    };

    struct LocalLight
    {
        LLVector3 center;
        F32 size = 0.f;
        LLColor3 color;
        F32 falloff = 0.f;
        bool spot = false;
        LLVector3 origin;
        LLVector3 forward;
        LLVector3 up;
        F32 fov = 0.f;
        F32 aspect = 1.f;
        F32 nearClip = 0.f;
        F32 farClip = 0.f;
        F32 focus = 0.f;
        F32 ambiance = 0.f;
        LLUUID texture;
        S32 shadowIndex = -1;
        F32 shadowFade = 1.f;
    };

    struct HwLight
    {
        LLVector3 position;
        LLVector3 direction;
        LLColor3 diffuse;
        LLVector4 attenuation;
        F32 size = 0.f;
        F32 falloff = 0.f;
    };

    struct WaterPatch
    {
        LLVector3 center;
        F32 sizeX = 0.f;
        F32 sizeY = 0.f;
        bool edge = false;
        bool region = false;
        U32 firstVertex = 0;
        U32 vertexCount = 0;
        U32 firstIndex = 0;
        U32 indexCount = 0;
    };

    struct Frame
    {
        U32 serial = 0;
        std::vector<LocalLight> lights;
        S32 classicMode = 0;
        S32 forwardClassicMode = 0;
        std::array<HwLight, 8> hwLights;
        LLVector3 lightDir;
        LLColor3 lightColor;
        LLVector3 cameraOrigin;
        LLVector3 sunDir;
        LLVector3 moonDir;
        bool sunUp = false;
        bool moonUp = false;
        std::vector<Draw> draws;
        std::vector<Mesh> dome;
        Mesh stars;
        std::vector<WaterPatch> waterPatches;
        Mesh water;
        F32 waterHeight = 0.f;
        bool cameraUnderWater = false;
        bool transparentWater = true;
        cf_eep_water eepWater{};
    };

    bool sRecording = false;
    std::map<LLGLSLShader*, Program> sPrograms;
    LLGLSLShader* sBound = nullptr;
    std::array<LLUUID, 4> sUnits;
    Frame sFrame;
    LLDrawPoolWLSky* sPool = nullptr;
    std::vector<LLVertexBuffer*> sDomeSource;
    LLVertexBuffer* sStarsSource = nullptr;
    U32 sDomeVersion = 0;
    U32 sStarsVersion = 0;
    std::vector<U8> sStarsColorsSeen;
    U32 sWaterVersion = 0;

    LLPointer<LLViewerFetchedTexture> sWaterNormp[2];

    struct WaterInputs
    {
        struct Region
        {
            U64 handle = 0;
            F32 width = 0.f;
            F32 waterHeight = 0.f;
            bool operator==(const Region& o) const
            {
                return handle == o.handle && width == o.width && waterHeight == o.waterHeight;
            }
        };
        U64 agentHandle = 0;
        LLVector3 agentOrigin;
        bool farBeyond256 = false;
        bool transparentWater = true;
        bool renderWater = true;
        std::vector<Region> regions;
        bool operator==(const WaterInputs& o) const
        {
            return agentHandle == o.agentHandle && agentOrigin == o.agentOrigin && farBeyond256 == o.farBeyond256
                && transparentWater == o.transparentWater && renderWater == o.renderWater && regions == o.regions;
        }
    };
    WaterInputs sWaterInputs;
    bool sWaterBuilt = false;

    cf::textures::Fetcher* sFetcher = nullptr;
    std::set<LLUUID> sHeldTextures;
    std::set<LLUUID> sHeldLightTextures;

    void holdTextures()
    {
        if (!sFetcher)
        {
            return;
        }
        std::set<LLUUID> used;
        for (const Draw& draw : sFrame.draws)
        {
            for (const auto& texture : draw.textures)
            {
                used.insert(texture.second);
            }
        }
        for (const LLUUID& id : used)
        {
            if (!sHeldTextures.count(id))
            {
                sFetcher->acquireLinear(id);
            }
        }
        for (const LLUUID& id : sHeldTextures)
        {
            if (!used.count(id))
            {
                sFetcher->releaseLinear(id);
            }
        }
        sHeldTextures.swap(used);

        std::set<LLUUID> light_used;
        for (const LocalLight& light : sFrame.lights)
        {
            if (light.spot && light.texture.notNull())
            {
                light_used.insert(light.texture);
            }
        }
        for (const LLUUID& id : light_used)
        {
            if (!sHeldLightTextures.count(id))
            {
                sFetcher->acquire(id);
            }
        }
        for (const LLUUID& id : sHeldLightTextures)
        {
            if (!light_used.count(id))
            {
                sFetcher->release(id);
            }
        }
        sHeldLightTextures.swap(light_used);
    }

    void addProjector(LLDrawable* drawablep, F32 light_scale, bool gen_shadow)
    {
        const F32 DEFERRED_LIGHT_FALLOFF = 0.5f;

        //construct frustum
        LLVOVolume* volume = drawablep->getVOVolume();
        LLVector3 params = volume->getSpotLightParams();

        F32 fov = params.mV[0];
        F32 focus = params.mV[1];

        LLVector3 pos = drawablep->getPositionAgent();
        LLQuaternion quat = volume->getRenderRotation();
        LLVector3 scale = volume->getScale();

        //get near clip plane
        LLVector3 at_axis(0,0,-scale.mV[2]*0.5f);
        at_axis *= quat;

        LLVector3 np = pos+at_axis;
        at_axis.normVec();

        //get origin that has given fov for plane np, at_axis, and given scale
        F32 dist = (scale.mV[1]*0.5f)/tanf(fov*0.5f);

        LLVector3 origin = np - at_axis*dist;

        F32 s = volume->getLightRadius()*1.5f;
        F32 near_clip = dist;
        F32 width = scale.mV[VX];
        F32 height = scale.mV[VY];
        F32 far_clip = s+dist-scale.mV[VZ];

        F32 fovy = fov; // radians
        F32 aspect = width/height;

        LocalLight light;
        light.center = pos;
        light.size = s;
        // send light color to shader in linear space
        light.color = volume->getLightLinearColor() * light_scale;
        light.falloff = volume->getLightFalloff(DEFERRED_LIGHT_FALLOFF);
        light.spot = true;
        light.origin = origin;
        light.forward = at_axis;
        light.up = LLVector3(0.f, 1.f, 0.f) * quat;
        light.fov = fovy;
        light.aspect = aspect;
        light.nearClip = near_clip;
        light.farClip = far_clip;
        light.focus = focus;
        light.ambiance = params.mV[2];

        S32 s_idx = -1;

        for (U32 i = 0; i < 2; i++)
        {
            if (gPipeline.mShadowSpotLight[i] == drawablep)
            {
                s_idx = i;
            }
        }

        if (gen_shadow && s_idx >= 0)
        {
            light.shadowIndex = s_idx;
            light.shadowFade = gPipeline.mSpotLightFade[s_idx];
        }

        if (!gCubeSnapshot)
        {
            LLDrawable* potential = drawablep;
            //determine if this light is higher priority than one of the existing spot shadows
            F32 m_pri = volume->getSpotLightPriority();

            for (U32 i = 0; i < 2; i++)
            {
                F32 pri = 0.f;

                if (gPipeline.mTargetShadowSpotLight[i].notNull())
                {
                    pri = gPipeline.mTargetShadowSpotLight[i]->getVOVolume()->getSpotLightPriority();
                }

                if (m_pri > pri)
                {
                    LLDrawable* temp = gPipeline.mTargetShadowSpotLight[i];
                    gPipeline.mTargetShadowSpotLight[i] = potential;
                    potential = temp;
                    m_pri = pri;
                }
            }
        }

        LLViewerTexture* img = volume->getLightTexture();
        light.texture = img ? img->getID() : LLUUID::null;

        sFrame.lights.push_back(light);
    }

    cf::LatestValue<Frame> sPublished;
    U32 sSerial = 0;

    std::vector<cf_sky_draw> sReaderDraws;
    std::vector<std::vector<cf_sky_value> > sReaderValues;
    std::vector<std::vector<cf_sky_texture_bind> > sReaderTextures;
    std::vector<cf_sky_mesh> sReaderDome;
    std::vector<cf_local_light> sReaderLights;
    std::vector<cf_water_patch> sReaderWaterPatches;

    void initPrograms()
    {
        static bool done = false;
        if (done)
        {
            return;
        }
        done = true;
        gEnvironmentMapProgram.mName = "Environment Map Program";
        gEnvironmentMapProgram.mShaderGroup = LLGLSLShader::SG_SKY;
        gDeferredWLSkyProgram.mName = "Deferred Windlight Sky Shader";
        gDeferredWLSkyProgram.mShaderGroup = LLGLSLShader::SG_SKY;
        gDeferredWLCloudProgram.mName = "Deferred Windlight Cloud Program";
        gDeferredWLCloudProgram.mShaderGroup = LLGLSLShader::SG_SKY;
        gDeferredWLSunProgram.mName = "Deferred Windlight Sun Program";
        gDeferredWLSunProgram.mShaderGroup = LLGLSLShader::SG_SKY;
        gDeferredWLMoonProgram.mName = "Deferred Windlight Moon Program";
        gDeferredWLMoonProgram.mShaderGroup = LLGLSLShader::SG_SKY;
        gDeferredStarProgram.mName = "Deferred Star Program";
        gDeferredStarProgram.mShaderGroup = LLGLSLShader::SG_SKY;
        sDeferredSoftenProgram.mName = "Deferred Soften Shader";
        sDeferredSoftenProgram.mShaderGroup = LLGLSLShader::SG_DEFAULT;
        sWaterProgram.mName = "Water Shader";
        sWaterProgram.mShaderGroup = LLGLSLShader::SG_WATER;
        sUnderWaterProgram.mName = "Underwater Shader";
        sUnderWaterProgram.mShaderGroup = LLGLSLShader::SG_WATER;
        sHazeProgram.mName = "Haze Shader";
        sLuminanceProgram.mName = "Luminance";
        sExposureProgram.mName = "Exposure";
        sTonemapProgram.mName = "Deferred Tonemap Post Process";
        sHazeWaterProgram.mName = "Water Haze Shader";
        sHazeWaterProgram.mShaderGroup = LLGLSLShader::SG_WATER;
    }

    const char* reservedName(U32 index)
    {
        return (S32)index < kReservedCount ? kReservedUniforms[index] : nullptr;
    }

    void set(LLGLSLShader* shader, const char* name, const F32* v, S32 count)
    {
        if (!sRecording || !name || !shader)
        {
            return;
        }
        Value& value = sPrograms[shader].uniforms[name];
        value.count = llclamp(count, 0, 16);
        std::memcpy(value.v.data(), v, sizeof(F32) * value.count);
    }

    void setTexture(LLGLSLShader* shader, const char* name, LLTexture* texture)
    {
        if (!sRecording || !name || !shader)
        {
            return;
        }
        LLViewerTexture* viewer_texture = dynamic_cast<LLViewerTexture*>(texture);
        Program& program = sPrograms[shader];
        if (viewer_texture && viewer_texture->getID().notNull())
        {
            program.samplers[name] = viewer_texture->getID();
        }
        else
        {
            program.samplers.erase(name);
        }
    }

    Draw& addDraw(S32 kind)
    {
        sFrame.draws.emplace_back();
        Draw& draw = sFrame.draws.back();
        draw.kind = kind;
        const glm::mat4& modelview = gGL.getModelviewMatrix();
        std::memcpy(draw.modelview.data(), glm::value_ptr(modelview), sizeof(F32) * 16);
        if (sBound)
        {
            draw.program = sBound->mName;
            const Program& program = sPrograms[sBound];
            draw.values.assign(program.uniforms.begin(), program.uniforms.end());
            draw.textures.assign(program.samplers.begin(), program.samplers.end());
        }
        for (S32 unit = 0; unit < (S32)sUnits.size(); ++unit)
        {
            if (sUnits[unit].notNull())
            {
                draw.textures.emplace_back("unit" + std::to_string(unit), sUnits[unit]);
            }
        }
        return draw;
    }

    void copyMesh(LLVertexBuffer* buffer, U32 vertex_count, Mesh& mesh)
    {
        mesh.positions.clear();
        mesh.texcoords.clear();
        mesh.colors.clear();
        mesh.indices.clear();
        const U8* data = buffer ? buffer->getMappedData() : nullptr;
        if (!data)
        {
            return;
        }
        vertex_count = llmin(vertex_count, buffer->getNumVerts());
        if (buffer->hasDataType(LLVertexBuffer::TYPE_VERTEX))
        {
            const F32* p = reinterpret_cast<const F32*>(data + buffer->getOffset(LLVertexBuffer::TYPE_VERTEX));
            mesh.positions.assign(p, p + 4 * vertex_count);
        }
        if (buffer->hasDataType(LLVertexBuffer::TYPE_TEXCOORD0))
        {
            const F32* t = reinterpret_cast<const F32*>(data + buffer->getOffset(LLVertexBuffer::TYPE_TEXCOORD0));
            mesh.texcoords.assign(t, t + 2 * vertex_count);
        }
        if (buffer->hasDataType(LLVertexBuffer::TYPE_COLOR))
        {
            const U8* c = data + buffer->getOffset(LLVertexBuffer::TYPE_COLOR);
            mesh.colors.assign(c, c + 4 * vertex_count);
        }
        if (buffer->getMappedIndices() && buffer->getNumIndices())
        {
            const U16* i = reinterpret_cast<const U16*>(buffer->getMappedIndices());
            mesh.indices.assign(i, i + buffer->getNumIndices());
        }
    }

    void fillMesh(const Mesh& mesh, cf_sky_mesh& out)
    {
        out.version = mesh.version;
        out.positions = mesh.positions.empty() ? nullptr : mesh.positions.data();
        out.texcoords = mesh.texcoords.empty() ? nullptr : mesh.texcoords.data();
        out.colors = mesh.colors.empty() ? nullptr : mesh.colors.data();
        out.vertex_count = (int32_t)(mesh.positions.size() / 4);
        out.indices = mesh.indices.empty() ? nullptr : mesh.indices.data();
        out.index_count = (int32_t)mesh.indices.size();
    }
}

//----------------------------------------------------------------------------
//----------------------------------------------------------------------------
namespace
{
    void addWaterPatch(Frame& frame, const LLVector3& object_position_agent, const LLVector3& scale, bool edge,
                       bool region)
    {
        Mesh& mesh = frame.water;

        // A quad is 4 vertices and 6 indices (making 2 triangles)
        static const unsigned int vertices_per_quad = 4;
        static const unsigned int indices_per_quad = 6;

        S32 size_x = LLPipeline::sRenderTransparentWater ? 8 : 1;
        S32 size_y = LLPipeline::sRenderTransparentWater ? 8 : 1;

        size_x *= (S32)llmin(llround(scale.mV[0] / 256.f), 8);
        size_y *= (S32)llmin(llround(scale.mV[1] / 256.f), 8);

        const S32 num_quads = size_x * size_y;
        if (num_quads <= 0)
        {
            return;
        }

        WaterPatch patch;
        patch.center = object_position_agent;
        patch.center.mV[VZ] -= scale.mV[VZ] * 0.5f;
        patch.sizeX = scale.mV[VX];
        patch.sizeY = scale.mV[VY];
        patch.edge = edge;
        patch.region = region;
        patch.firstVertex = (U32)(mesh.positions.size() / 4);
        patch.vertexCount = vertices_per_quad * num_quads;
        patch.firstIndex = (U32)mesh.indices.size();
        patch.indexCount = indices_per_quad * num_quads;

        LLVector3 position_agent;

        S32 x, y;
        F32 step_x = scale.mV[0] / size_x;
        F32 step_y = scale.mV[1] / size_y;

        const LLVector3 up(0.f, step_y * 0.5f, 0.f);
        const LLVector3 right(step_x * 0.5f, 0.f, 0.f);

        F32 size_inv_x = 1.f / size_x;
        F32 size_inv_y = 1.f / size_y;

        auto vertex = [&mesh](const LLVector3& v)
        {
            mesh.positions.insert(mesh.positions.end(), { v.mV[VX], v.mV[VY], v.mV[VZ], 1.f });
        };
        auto texcoord = [&mesh](const LLVector2& t)
        {
            mesh.texcoords.insert(mesh.texcoords.end(), { t.mV[VX], t.mV[VY] });
        };

        for (y = 0; y < size_y; y++)
        {
            for (x = 0; x < size_x; x++)
            {
                S32 toffset = 4*(y*size_x + x);
                position_agent = object_position_agent - scale * 0.5f;
                position_agent.mV[VX] += (x + 0.5f) * step_x;
                position_agent.mV[VY] += (y + 0.5f) * step_y;

                position_agent.mV[VX] = (F32)llround(position_agent.mV[VX]);
                position_agent.mV[VY] = (F32)llround(position_agent.mV[VY]);

                vertex(position_agent - right + up);
                vertex(position_agent - right - up);
                vertex(position_agent + right + up);
                vertex(position_agent + right - up);

                texcoord(LLVector2(x*size_inv_x, (y+1)*size_inv_y));
                texcoord(LLVector2(x*size_inv_x, y*size_inv_y));
                texcoord(LLVector2((x+1)*size_inv_x, (y+1)*size_inv_y));
                texcoord(LLVector2((x+1)*size_inv_x, y*size_inv_y));


                mesh.indices.push_back((U16)(toffset + 0));
                mesh.indices.push_back((U16)(toffset + 1));
                mesh.indices.push_back((U16)(toffset + 2));

                mesh.indices.push_back((U16)(toffset + 1));
                mesh.indices.push_back((U16)(toffset + 3));
                mesh.indices.push_back((U16)(toffset + 2));
            }
        }
        frame.waterPatches.push_back(patch);
    }

    LLVector3 waterPositionAgent(const LLVector3d& pos_global)
    {
        LLViewerRegion* regionp = gAgent.getRegion();
        LLVector3 pos_region(pos_global - regionp->getOriginGlobal());
        return regionp->getPosAgentFromRegion(pos_region);
    }

    void updateWaterPatches(Frame& frame)
    {
        LLViewerRegion* agent_region = gAgent.getRegion();
        LLWorld* world = LLWorld::getInstance();
        static LLCachedControl<bool> render_water(gSavedSettings, "RenderWater", true);
        WaterInputs inputs;
        inputs.agentHandle = agent_region->getHandle();
        inputs.agentOrigin = agent_region->getOriginAgent();
        inputs.farBeyond256 = LLViewerCamera::getInstance()->getFar() > 256.f;
        inputs.transparentWater = LLPipeline::sRenderTransparentWater;
        inputs.renderWater = render_water && world->getAllowRenderWater();
        for (LLViewerRegion* regionp : world->getRegionList())
        {
            WaterInputs::Region region;
            region.handle = regionp->getHandle();
            region.width = regionp->getWidth();
            region.waterHeight = regionp->getWaterHeight();
            inputs.regions.push_back(region);
        }
        if (sWaterBuilt && inputs == sWaterInputs)
        {
            return;
        }
        sWaterBuilt = true;
        sWaterInputs = inputs;

        frame.waterPatches.clear();
        frame.water.positions.clear();
        frame.water.texcoords.clear();
        frame.water.colors.clear();
        frame.water.indices.clear();
        frame.water.version = ++sWaterVersion;

        if (inputs.renderWater)
        {
            for (LLViewerRegion* regionp : world->getRegionList())
            {
                const F32 width = regionp->getWidth();
                LLVector3 water_pos_region(width / 2, width / 2, regionp->getWaterHeight());
                addWaterPatch(frame, regionp->getPosAgentFromRegion(water_pos_region), LLVector3(width, width, 0.f),
                              false, true);
            }
        }


        // First, determine the min and max "box" of water objects
        S32 min_x = 0;
        S32 min_y = 0;
        S32 max_x = 0;
        S32 max_y = 0;
        U32 region_x, region_y;

        // We only want to fill in water for stuff that's near us, say, within 256 or 512m
        S32 range = LLViewerCamera::getInstance()->getFar() > 256.f ? 512 : 256;

        LLViewerRegion* regionp = gAgent.getRegion();
        from_region_handle(regionp->getHandle(), &region_x, &region_y);
// <FS:CR> Aurora Sim
        S32 rwidth = (S32)regionp->getWidth();
// </FS:CR> Aurora Sim

        min_x = (S32)region_x - range;
        min_y = (S32)region_y - range;
// <FS:CR> Aurora Sim
        max_x = (S32)region_x + (rwidth-256) + range;
        max_y = (S32)region_y + (rwidth-256) + range;
// </FS:CR> Aurora Sim


        // Use the water height of the region we're on for areas where there is no region
        F32 water_height = gAgent.getRegion()->getWaterHeight();
        // Now, get a list of the holes
        S32 x, y;
// <FS:CR> Fix water height on regions larger than 2048x2048
        S32 step = 256;
        for (x = min_x; x <= max_x; x += step)
        {
            for (y = min_y; y <= max_y; y += step)
// </FS:CR> Fix water height on regions larger than 2048x2048
            {
                U64 region_handle = to_region_handle(x, y);
                if (!world->getRegionFromHandle(region_handle))
                {   // No region at that area, so make water
// <FS:CR> Fix water height on regions larger than 2048x2048
                    addWaterPatch(frame, waterPositionAgent(LLVector3d(x + step/2,
                                                                       y + step/2,
                                                                       256.f + water_height)),
                                  LLVector3((F32)step, (F32)step, 512.f), false, false);
// </FS:CR> Fix water height on regions larger than 2048x2048
                }
            }
        }

        // Update edge water objects
        S32 wx, wy;
        S32 center_x, center_y;
// <FS:CR>Fix water height on regions larger than 2048x2048
        wx = (max_x - min_x) + step;
        wy = (max_y - min_y) + step;
// </FS:CR> Fix water height on regions larger than 2048x2048
        center_x = min_x + (wx >> 1);
        center_y = min_y + (wy >> 1);

        S32 add_boundary[4] = {
// <FS:CR> Fix water height on regions larger than 2048x2048
            (S32)(512 - (max_x - (rwidth - 256) - region_x)),
            (S32)(512 - (max_y - (rwidth - 256) - region_y)),
            (S32)(512 - (region_x - min_x)),
            (S32)(512 - (region_y - min_y)) };
// </FS:CR> Fix water height on regions larger than 2048x2048

        S32 dir;
        const S32 EDGE_WATER_OBJECTS_COUNT = 8;
        for (dir = 0; dir < EDGE_WATER_OBJECTS_COUNT; dir++)
        {
            S32 dim[2] = { 0 };
            switch (gDirAxes[dir][0])
            {
            case -1: dim[0] = add_boundary[2]; break;
            case  0: dim[0] = wx; break;
            default: dim[0] = add_boundary[0]; break;
            }
            switch (gDirAxes[dir][1])
            {
            case -1: dim[1] = add_boundary[3]; break;
            case  0: dim[1] = wy; break;
            default: dim[1] = add_boundary[1]; break;
            }

            // Resize and reshape the water objects
            const S32 water_center_x = center_x + ll_round((wx + dim[0]) * 0.5f * gDirAxes[dir][0]);
            const S32 water_center_y = center_y + ll_round((wy + dim[1]) * 0.5f * gDirAxes[dir][1]);

            LLVector3d water_pos(water_center_x, water_center_y, 256.f + water_height) ;
            LLVector3 water_scale((F32) dim[0], (F32) dim[1], 512.f);

            //stretch out to horizon
            water_scale.mV[0] += fabsf(2048.f * gDirAxes[dir][0]);
            water_scale.mV[1] += fabsf(2048.f * gDirAxes[dir][1]);

            water_pos.mdV[0] += 1024.f * gDirAxes[dir][0];
            water_pos.mdV[1] += 1024.f * gDirAxes[dir][1];

            addWaterPatch(frame, waterPositionAgent(water_pos), water_scale, true, false);
        }
    }
}

namespace
{
    F32 uniformValue(LLGLSLShader* program, const char* name, S32 index = 0, F32 fallback = 0.f)
    {
        auto it = sPrograms[program].uniforms.find(name);
        return (it != sPrograms[program].uniforms.end() && index < it->second.count) ? it->second.v[index] : fallback;
    }

    LLColor3 uniformColor(LLGLSLShader* program, const char* name)
    {
        return LLColor3(uniformValue(program, name, 0), uniformValue(program, name, 1), uniformValue(program, name, 2));
    }

    F32 srgbToLinear(F32 cs)
    {
        return cs <= 0.04045f ? cs / 12.92f : powf((cs + 0.055f) / 1.055f, 2.4f);
    }

    LLColor3 deferredSunlit(LLGLSLShader* soften)
    {
        const bool sun_up = uniformValue(soften, "sun_up_factor") == 1.f;
        LLColor3 sunlight = sun_up ? uniformColor(soften, "sunlight_color") : uniformColor(soften, "moonlight_color");
        const LLColor3 blue_density = uniformColor(soften, "blue_density");
        const F32 haze_density = uniformValue(soften, "haze_density");
        const F32 density_multiplier = uniformValue(soften, "density_multiplier");
        const F32 max_y = uniformValue(soften, "max_y");
        const F32 lightnorm_y = uniformValue(soften, "lightnorm", 1);
        const S32 classic_mode = (S32)uniformValue(soften, "classic_mode");

        // sunlight attenuation effect (hue and brightness) due to atmosphere
        LLColor3 sunlit;
        const F32 above_horizon_factor = 1.f / llmax(1e-6f, lightnorm_y);
        for (S32 i = 0; i < 3; ++i)
        {
            const F32 light_atten = (blue_density.mV[i] + haze_density * 0.25f) * (density_multiplier * max_y);
            sunlit.mV[i] = sunlight.mV[i] * expf(-light_atten * above_horizon_factor);
        }
        if (classic_mode < 1)
        {
            for (S32 i = 0; i < 3; ++i)
            {
                sunlit.mV[i] = srgbToLinear(sunlit.mV[i]);
            }
        }
        sunlit *= uniformValue(soften, "sky_sunlight_scale", 0, 1.f);
        if (classic_mode > 0)
        {
            sunlit *= 1.35f;
        }
        return sunlit;
    }
}

namespace cf::sky_draw
{
    bool recording()
    {
        return sRecording;
    }

    void onBind(LLGLSLShader* shader)
    {
        sBound = shader;
        LLEnvironment::instance().updateShaderUniforms(shader);
    }

    void onUnbind(LLGLSLShader* shader)
    {
        sBound = nullptr;
    }

    void onUnitBind(S32 unit, LLTexture* texture)
    {
        if (unit < 0 || unit >= (S32)sUnits.size())
        {
            return;
        }
        LLViewerTexture* viewer_texture = dynamic_cast<LLViewerTexture*>(texture);
        sUnits[unit] = viewer_texture ? viewer_texture->getID() : LLUUID::null;
    }

    void onUnitUnbind(S32 unit)
    {
        if (unit >= 0 && unit < (S32)sUnits.size())
        {
            sUnits[unit].setNull();
        }
    }

    void onDrawDome(const std::vector<LLPointer<LLVertexBuffer> >& segments)
    {
        if (!sRecording)
        {
            return;
        }
        addDraw(CF_SKY_DRAW_DOME);
        bool changed = segments.size() != sDomeSource.size();
        for (size_t i = 0; !changed && i < segments.size(); ++i)
        {
            changed = segments[i].get() != sDomeSource[i];
        }
        if (changed)
        {
            ++sDomeVersion;
            sDomeSource.clear();
            sFrame.dome.assign(segments.size(), Mesh());
            for (size_t i = 0; i < segments.size(); ++i)
            {
                sDomeSource.push_back(segments[i].get());
                copyMesh(segments[i].get(), segments[i].notNull() ? segments[i]->getNumVerts() : 0, sFrame.dome[i]);
                sFrame.dome[i].version = sDomeVersion;
            }
        }
    }

    void onDrawStars(LLVertexBuffer* stars, U32 vertex_count)
    {
        if (!sRecording)
        {
            return;
        }
        Draw& draw = addDraw(CF_SKY_DRAW_STARS);
        draw.vertexCount = vertex_count;
        const U8* data = stars ? stars->getMappedData() : nullptr;
        bool changed = stars != sStarsSource;
        if (data && stars->hasDataType(LLVertexBuffer::TYPE_COLOR))
        {
            const U8* colors = data + stars->getOffset(LLVertexBuffer::TYPE_COLOR);
            const size_t bytes = (size_t)stars->getNumVerts() * 4;
            if (sStarsColorsSeen.size() != bytes || std::memcmp(sStarsColorsSeen.data(), colors, bytes) != 0)
            {
                sStarsColorsSeen.assign(colors, colors + bytes);
                changed = true;
            }
        }
        if (changed)
        {
            sStarsSource = stars;
            copyMesh(stars, stars ? stars->getNumVerts() : 0, sFrame.stars);
            sFrame.stars.version = ++sStarsVersion;
        }
    }

    void onDrawFace(LLFace* face)
    {
        if (!sRecording || !gSky.mVOSkyp)
        {
            return;
        }
        const LLHeavenBody* body = nullptr;
        S32 kind = CF_SKY_DRAW_SUN;
        if (face == gSky.mVOSkyp->mFace[LLVOSky::FACE_SUN])
        {
            body = &gSky.mVOSkyp->getSun();
        }
        else if (face == gSky.mVOSkyp->mFace[LLVOSky::FACE_MOON])
        {
            body = &gSky.mVOSkyp->getMoon();
            kind = CF_SKY_DRAW_MOON;
        }
        if (!body)
        {
            return;
        }
        Draw& draw = addDraw(kind);
        const LLVector3& camera = gSky.mVOSkyp->getCameraPosAgent();
        for (S32 i = 0; i < 4; ++i)
        {
            const LLVector3 p = body->corner(i) + camera;
            draw.quad[i * 3 + 0] = p.mV[VX];
            draw.quad[i * 3 + 1] = p.mV[VY];
            draw.quad[i * 3 + 2] = p.mV[VZ];
        }
        draw.vertexCount = 4;
    }

    template <typename BindDeferred>
    void renderWaterPostDeferred(BindDeferred& bind_deferred)
    {

        LLColor3 light_diffuse(0, 0, 0);

        LLEnvironment& environment = LLEnvironment::instance();
        LLSettingsWater::ptr_t pwater = environment.getCurrentWater();
        LLSettingsSky::ptr_t   psky   = environment.getCurrentSky();
        // <FS:Beq> FIRE-34590 - Bugsplat Crash typically in startup state, due to null water.
        if (!pwater || !psky)
        {
            LL_WARNS() << "LLDrawPoolWater::renderPostDeferred: water or sky settings not available" << LL_ENDL;
            return;
        }
        // </FS:Beq>
        LLVector3              light_dir       = environment.getLightDirection();
        bool                   sun_up          = environment.getIsSunUp();
        bool                   moon_up         = environment.getIsMoonUp();
        // <FS:Zi> Render speedup for water parameters
        static LLCachedControl<bool> render_water_mip_normal(gSavedSettings, "RenderWaterMipNormal", true);
        bool                   has_normal_mips = render_water_mip_normal;
        bool                   underwater      = LLViewerCamera::getInstance()->cameraUnderWater();

        if (sun_up)
        {
            light_diffuse += psky->getSunlightColor();
        }
        // moonlight is several orders of magnitude less bright than sunlight,
        // so only use this color when the moon alone is showing
        else if (moon_up)
        {
            light_diffuse += psky->getMoonlightColor();
        }

        // Apply magic numbers translating light direction into intensities
        light_dir.normalize();
        F32 ground_proj_sq = light_dir.mV[0] * light_dir.mV[0] + light_dir.mV[1] * light_dir.mV[1];
        if (0.f < light_diffuse.normalize())  // Normalizing a color? Puzzling...
        {
            light_diffuse *= (1.5f + (6.f * ground_proj_sq));
        }


        F32           phase_time = (F32) LLFrameTimer::getElapsedSeconds() * 0.5f;
        LLGLSLShader *shader     = nullptr;

        // One pass, one of two shaders.  Void water and region water share state.
        // select shader
        if (underwater)
        {
            shader = &sUnderWaterProgram;
        }
        else
        {
            shader = &sWaterProgram;
        }

        bind_deferred(*shader);
        {
            static LLCachedControl<S32> RenderScreenSpaceReflectionIterations(gSavedSettings, "RenderScreenSpaceReflectionIterations", 25);
            static LLCachedControl<F32> RenderScreenSpaceReflectionRayStep(gSavedSettings, "RenderScreenSpaceReflectionRayStep", 0.1f);
            static LLCachedControl<F32> RenderScreenSpaceReflectionDistanceBias(gSavedSettings, "RenderScreenSpaceReflectionDistanceBias", 0.01f);
            static LLCachedControl<F32> RenderScreenSpaceReflectionDepthRejectBias(gSavedSettings, "RenderScreenSpaceReflectionDepthRejectBias", 0.001f);
            static LLCachedControl<F32> RenderScreenSpaceReflectionAdaptiveStepMultiplier(gSavedSettings, "RenderScreenSpaceReflectionAdaptiveStepMultiplier", 1.6f);
            static LLCachedControl<S32> RenderScreenSpaceReflectionGlossySamples(gSavedSettings, "RenderScreenSpaceReflectionGlossySamples", 4);
            static S32 mPoissonOffset = 0;
            shader->uniform1f(LLShaderMgr::DEFERRED_SSR_ITR_COUNT, (GLfloat)RenderScreenSpaceReflectionIterations);
            shader->uniform1f(LLShaderMgr::DEFERRED_SSR_DIST_BIAS, RenderScreenSpaceReflectionDistanceBias);
            shader->uniform1f(LLShaderMgr::DEFERRED_SSR_RAY_STEP, RenderScreenSpaceReflectionRayStep);
            shader->uniform1f(LLShaderMgr::DEFERRED_SSR_GLOSSY_SAMPLES, (GLfloat)RenderScreenSpaceReflectionGlossySamples);
            shader->uniform1f(LLShaderMgr::DEFERRED_SSR_REJECT_BIAS, RenderScreenSpaceReflectionDepthRejectBias);
            mPoissonOffset++;

            if (mPoissonOffset > 128 - RenderScreenSpaceReflectionGlossySamples)
                mPoissonOffset = 0;

            shader->uniform1f(LLShaderMgr::DEFERRED_SSR_NOISE_SINE, (GLfloat)mPoissonOffset);
            shader->uniform1f(LLShaderMgr::DEFERRED_SSR_ADAPTIVE_STEP_MULT, RenderScreenSpaceReflectionAdaptiveStepMultiplier);
        }

        LLViewerTexture* tex_a = sWaterNormp[0];
        LLViewerTexture* tex_b = sWaterNormp[1];

        F32 blend_factor = (F32)pwater->getBlendFactor();

        if (tex_a && (!tex_b || (tex_a == tex_b)))
        {
            shader->bindTexture(LLViewerShaderMgr::BUMP_MAP, tex_a);
            shader->bindTexture(LLViewerShaderMgr::BUMP_MAP2, tex_a);
            blend_factor = 0; // only one tex provided, no blending
        }
        else if (tex_b && !tex_a)
        {
            shader->bindTexture(LLViewerShaderMgr::BUMP_MAP, tex_b);
            shader->bindTexture(LLViewerShaderMgr::BUMP_MAP2, tex_b);
            blend_factor = 0; // only one tex provided, no blending
        }
        else if (tex_b != tex_a)
        {
            shader->bindTexture(LLViewerShaderMgr::BUMP_MAP, tex_a);
            shader->bindTexture(LLViewerShaderMgr::BUMP_MAP2, tex_b);
        }


        shader->uniform1f(LLShaderMgr::BLEND_FACTOR, blend_factor);



        F32 water_height = environment.getWaterHeight();
        F32 camera_height = LLViewerCamera::getInstance()->getOrigin().mV[2];
        shader->uniform1f(LLShaderMgr::WATER_WATERHEIGHT, camera_height - water_height);
        shader->uniform1f(LLShaderMgr::WATER_TIME, phase_time);
        shader->uniform3fv(LLShaderMgr::WATER_EYEVEC, 1, LLViewerCamera::getInstance()->getOrigin().mV);

        shader->uniform3fv(LLShaderMgr::WATER_SPECULAR, 1, light_diffuse.mV);

        shader->uniform2fv(LLShaderMgr::WATER_WAVE_DIR1, 1, pwater->getWave1Dir().mV);
        shader->uniform2fv(LLShaderMgr::WATER_WAVE_DIR2, 1, pwater->getWave2Dir().mV);

        shader->uniform3fv(LLShaderMgr::WATER_LIGHT_DIR, 1, light_dir.mV);

        shader->uniform3fv(LLShaderMgr::WATER_NORM_SCALE, 1, pwater->getNormalScale().mV);
        shader->uniform1f(LLShaderMgr::WATER_FRESNEL_SCALE, pwater->getFresnelScale());
        shader->uniform1f(LLShaderMgr::WATER_FRESNEL_OFFSET, pwater->getFresnelOffset());
        shader->uniform1f(LLShaderMgr::WATER_BLUR_MULTIPLIER, fmaxf(0, pwater->getBlurMultiplier()) * 2);

        static LLStaticHashedString s_exposure("exposure");
        static LLStaticHashedString tonemap_mix("tonemap_mix");
        static LLStaticHashedString tonemap_type("tonemap_type");

        static LLCachedControl<F32> exposure(gSavedSettings, "RenderExposure", 1.f);

        F32 e = llclamp(exposure(), 0.5f, 4.f);

        static LLCachedControl<bool> should_auto_adjust(gSavedSettings, "RenderSkyAutoAdjustLegacy", false);

        shader->uniform1f(s_exposure, e);
        static LLCachedControl<U32> tonemap_type_setting(gSavedSettings, "RenderTonemapType", 0U);
        shader->uniform1i(tonemap_type, tonemap_type_setting);
        shader->uniform1f(tonemap_mix, psky->getTonemapMix(should_auto_adjust()));


        shader->uniform1i(LLShaderMgr::SUN_UP_FACTOR, sun_up ? 1 : 0);

        // SL-15861 This was changed from getRotatedLightNorm() as it was causing
        // lightnorm in shaders\class1\windlight\atmosphericsFuncs.glsl in have inconsistent additive lighting for 180 degrees of the FOV.
        LLVector4 rotated_light_direction = LLEnvironment::instance().getClampedLightNorm();
        shader->uniform3fv(LLViewerShaderMgr::LIGHTNORM, 1, rotated_light_direction.mV);

        shader->uniform3fv(LLShaderMgr::WL_CAMPOSLOCAL, 1, LLViewerCamera::getInstance()->getOrigin().mV);

        if (LLViewerCamera::getInstance()->cameraUnderWater())
        {
            shader->uniform1f(LLShaderMgr::WATER_REFSCALE, pwater->getScaleBelow());
        }
        else
        {
            shader->uniform1f(LLShaderMgr::WATER_REFSCALE, pwater->getScaleAbove());
        }

        static LLStaticHashedString cf_water_normal_mips("cf_water_normal_mips");
        shader->uniform1i(cf_water_normal_mips, has_normal_mips ? 1 : 0);


        addDraw(CF_SKY_DRAW_WATER);

        // clean up
        shader->unbind();

    }

    void setWaterNormalMaps(const LLUUID& normalMapId, const LLUUID& nextNormalMapId)
    {
        sWaterNormp[0] = LLViewerTextureManager::getFetchedTexture(!normalMapId.isNull() ? normalMapId : LLSettingsWater::GetDefaultWaterNormalAssetId());
        sWaterNormp[1] = LLViewerTextureManager::getFetchedTexture(!nextNormalMapId.isNull() ? nextNormalMapId : (!normalMapId.isNull() ? normalMapId : LLSettingsWater::GetDefaultWaterNormalAssetId()));
        sWaterNormp[0]->addTextureStats(1024.f*1024.f);
        sWaterNormp[1]->addTextureStats(1024.f*1024.f);
    }

    void recordFrame()
    {
        initPrograms();
        if (gSky.mVOSkyp.isNull() || gSky.mVOWLSkyp.isNull() || !gAgent.getRegion())
        {
            return;
        }
        if (!sPool)
        {
            sPool = new LLDrawPoolWLSky();
        }
        sFrame.draws.clear();
        sUnits.fill(LLUUID::null);
        sBound = nullptr;
        sRecording = true;

        gGL.matrixMode(LLRender::MM_MODELVIEW);
        gGL.pushMatrix();
        gGL.loadIdentity();
        const LLVector3& origin = LLViewerCamera::getInstance()->getOrigin();
        gGL.translatef(-origin.mV[VX], -origin.mV[VY], -origin.mV[VZ]);
        for (S32 pass = 0; pass < sPool->getNumDeferredPasses(); ++pass)
        {
            sPool->beginDeferredPass(pass);
            sPool->renderDeferred(pass);
            sPool->endDeferredPass(pass);
        }
        LLEnvironment& environment = LLEnvironment::instance();
        LLSettingsSky::ptr_t psky = environment.getCurrentSky();

        bool sun_up  = environment.getIsSunUp();
        bool moon_up = environment.getIsMoonUp();
        LLVector4 sun_dir(environment.getSunDirection(), 0.0f);
        LLVector4 moon_dir(environment.getMoonDirection(), 0.0f);
        LLColor4 sun_diffuse;
        LLColor4 moon_diffuse;
        {
            sun_diffuse.setVec(psky->getSunlightColor());
            moon_diffuse.setVec(psky->getMoonlightColor());

            F32 max_color = llmax(sun_diffuse.mV[0], sun_diffuse.mV[1], sun_diffuse.mV[2]);
            if (max_color > 1.f)
            {
                sun_diffuse *= 1.f/max_color;
            }
            sun_diffuse.clamp();

            max_color = llmax(moon_diffuse.mV[0], moon_diffuse.mV[1], moon_diffuse.mV[2]);
            if (max_color > 1.f)
            {
                moon_diffuse *= 1.f/max_color;
            }
            moon_diffuse.clamp();

            // prevent underlighting from having neither lightsource facing us
            if (!sun_up && !moon_up)
            {
                sun_diffuse.setVec(LLColor4(0.0, 0.0, 0.0, 1.0));
                moon_diffuse.setVec(LLColor4(0.0, 0.0, 0.0, 1.0));
                sun_dir.setVec(LLVector4(0.0, 1.0, 0.0, 0.0));
                moon_dir.setVec(LLVector4(0.0, 1.0, 0.0, 0.0));
            }
        }

        auto bind_deferred = [&](LLGLSLShader& shader)
        {
            shader.bind();
            shader.uniform3fv(LLShaderMgr::DEFERRED_SUN_DIR, 1, sun_dir.mV);
            shader.uniform3fv(LLShaderMgr::DEFERRED_MOON_DIR, 1, moon_dir.mV);
            LLColor3 sun_diffuse3(sun_diffuse.mV);
            shader.uniform3fv(LLShaderMgr::SUNLIGHT_COLOR, 1, sun_diffuse3.mV);
            shader.uniform3fv(LLShaderMgr::MOONLIGHT_COLOR, 1, moon_diffuse.mV);
        };

        bind_deferred(sDeferredSoftenProgram);
        addDraw(CF_SKY_DRAW_GLOBALS);
        sDeferredSoftenProgram.unbind();
        for (LLGLSLShader* program : { &sWaterProgram, &sUnderWaterProgram })
        {
            program->bind();
            addDraw(CF_SKY_DRAW_GLOBALS);
            program->unbind();
        }

        {
            LLGLSLShader& haze_shader = sHazeProgram;
            bind_deferred(haze_shader);
            haze_shader.uniform1i(LLShaderMgr::SUN_UP_FACTOR, environment.getIsSunUp() ? 1 : 0);
            haze_shader.uniform3fv(LLShaderMgr::LIGHTNORM, 1, environment.getClampedLightNorm().mV);
            haze_shader.uniform4fv(LLShaderMgr::WATER_WATERPLANE, 1, LLDrawPoolAlpha::sWaterPlane.mV);
            addDraw(CF_SKY_DRAW_GLOBALS);
            haze_shader.unbind();
        }

        {
            LLGLSLShader& haze_shader = sHazeWaterProgram;
            bind_deferred(haze_shader);

            haze_shader.uniform4fv(LLShaderMgr::WATER_WATERPLANE, 1, LLDrawPoolAlpha::sWaterPlane.mV);

            static LLStaticHashedString above_water_str("above_water");
            haze_shader.uniform1i(above_water_str, LLViewerCamera::getInstance()->cameraUnderWater() ? -1 : 1);

            addDraw(CF_SKY_DRAW_GLOBALS);
            haze_shader.unbind();
        }

        if (LLViewerCamera::getInstance()->getOrigin().mV[2] < 1024.f)
        {
            renderWaterPostDeferred(bind_deferred);
        }

        {
            sLuminanceProgram.bind();
            static LLCachedControl<F32> diffuse_luminance_scale(gSavedSettings, "RenderDiffuseLuminanceScale", 1.0f);
            static LLStaticHashedString diffuse_luminance_scale_s("diffuse_luminance_scale");
            sLuminanceProgram.uniform1f(diffuse_luminance_scale_s, diffuse_luminance_scale);
            addDraw(CF_SKY_DRAW_GLOBALS);
            sLuminanceProgram.unbind();
        }

        {
            LLGLSLShader* shader = &sExposureProgram;
            shader->bind();

            static LLStaticHashedString dt("dt");
            static LLStaticHashedString noiseVec("noiseVec");
            static LLStaticHashedString dynamic_exposure_params("dynamic_exposure_params");
            static LLStaticHashedString dynamic_exposure_params2("dynamic_exposure_params2");
            static LLCachedControl<bool> should_auto_adjust(gSavedSettings, "RenderSkyAutoAdjustLegacy", false);
            static LLCachedControl<bool> dynamic_exposure_enabled(gSavedSettings, "RenderDynamicExposureEnabled", true);
            static LLCachedControl<F32> dynamic_exposure_coefficient(gSavedSettings, "RenderDynamicExposureCoefficient", 0.175f);
            static LLCachedControl<F32> dynamic_exposure_speed_error(gSavedSettings, "RenderDynamicExposureSpeedError", 0.1f);
            static LLCachedControl<F32> dynamic_exposure_speed_target(gSavedSettings, "RenderDynamicExposureSpeedTarget", 2.f);

            LLSettingsSky::ptr_t sky = LLEnvironment::instance().getCurrentSky();

            F32 probe_ambiance = LLEnvironment::instance().getCurrentSky()->getReflectionProbeAmbiance(should_auto_adjust());

            F32 exp_min = 1.f;
            F32 exp_max = 1.f;

            static LLCachedControl<bool> use_exposure_sky_settings(gSavedSettings, "RenderUseExposureSkySettings", false);

            if (use_exposure_sky_settings)
            {
                if (dynamic_exposure_enabled)
                {
                    exp_min = sky->getHDROffset(should_auto_adjust()) - sky->getHDRMin(should_auto_adjust());
                    exp_max = sky->getHDROffset(should_auto_adjust()) + sky->getHDRMax(should_auto_adjust());
                }
                else
                {
                    exp_min = sky->getHDROffset(should_auto_adjust());
                    exp_max = sky->getHDROffset(should_auto_adjust());
                }
            }
            else if (dynamic_exposure_enabled)
            {
                if (probe_ambiance > 0.f)
                {
                    F32 hdr_scale = sqrtf(LLEnvironment::instance().getCurrentSky()->getGamma()) * 2.f;

                    if (hdr_scale > 1.f)
                    {
                        exp_min = 1.f / hdr_scale;
                        exp_max = hdr_scale;
                    }
                }
            }

            shader->uniform1f(dt, gFrameIntervalSeconds);
            shader->uniform2f(noiseVec, ll_frand() * 2.0f - 1.0f, ll_frand() * 2.0f - 1.0f);
            shader->uniform4f(dynamic_exposure_params, dynamic_exposure_coefficient, exp_min, exp_max, dynamic_exposure_speed_error);
            shader->uniform4f(dynamic_exposure_params2, sky->getHDROffset(should_auto_adjust()), exp_min, exp_max, dynamic_exposure_speed_target);
            addDraw(CF_SKY_DRAW_GLOBALS);
            shader->unbind();
        }

        {
            static LLCachedControl<bool> should_auto_adjust(gSavedSettings, "RenderSkyAutoAdjustLegacy", false);

            LLSettingsSky::ptr_t psky = LLEnvironment::instance().getCurrentSky();

            bool no_post = psky->getReflectionProbeAmbiance(should_auto_adjust) == 0.f;
            bool legacy_gamma = psky->getReflectionProbeAmbiance(should_auto_adjust) == 0.f;
            LLGLSLShader* shader = &sTonemapProgram;

            shader->bind();

            static LLCachedControl<F32> exposure(gSavedSettings, "RenderExposure", 1.f);

            F32 e = llclamp(exposure(), 0.5f, 4.f);

            static LLStaticHashedString s_exposure("exposure");
            static LLStaticHashedString tonemap_mix("tonemap_mix");
            static LLStaticHashedString tonemap_type("tonemap_type");
            static LLStaticHashedString cf_no_post("cf_no_post");
            static LLStaticHashedString cf_legacy_gamma("cf_legacy_gamma");

            shader->uniform1f(s_exposure, e);

            static LLCachedControl<U32> tonemap_type_setting(gSavedSettings, "RenderTonemapType", 0U);
            shader->uniform1i(tonemap_type, tonemap_type_setting);
            shader->uniform1f(tonemap_mix, psky->getTonemapMix(should_auto_adjust()));
            shader->uniform1i(cf_no_post, no_post ? 1 : 0);
            shader->uniform1i(cf_legacy_gamma, legacy_gamma ? 1 : 0);
            addDraw(CF_SKY_DRAW_GLOBALS);
            shader->unbind();
        }

        sFrame.hwLights.fill(HwLight());
        {
            const F32 LIGHT_FADE_TIME = 0.2f;
            const F32 DEFERRED_LIGHT_FALLOFF = 0.5f;
            static LLCachedControl<bool> RenderSpotLightsInNondeferred(gSavedSettings, "RenderSpotLightsInNondeferred", false);
            F32 light_scale = 1.f;

            S32 cur_light = 2;

            static LLCachedControl<S32> local_light_count(gSavedSettings, "RenderLocalLightCount", 256);

            if (local_light_count >= 1)
            {
                for (LLPipeline::light_set_t::iterator iter = gPipeline.mNearbyLights.begin();
                     iter != gPipeline.mNearbyLights.end(); ++iter)
                {
                    LLDrawable* drawable = iter->drawable;
                    LLVOVolume* light = drawable->getVOVolume();
                    if (!light)
                    {
                        continue;
                    }

                    if (light->isAttachment())
                    {
                        if (!LLPipeline::sRenderAttachedLights)
                        {
                            continue;
                        }
                    }

                    LLColor4  light_color = light->getLightLinearColor() * light_scale;
                    light_color.mV[3] = 0.0f;

                    F32 fade = iter->fade;
                    if (fade < LIGHT_FADE_TIME)
                    {
                        // fade in/out light
                        if (fade >= 0.f)
                        {
                            fade = fade / LIGHT_FADE_TIME;
                            ((LLPipeline::Light*) (&(*iter)))->fade += gFrameIntervalSeconds.value();
                        }
                        else
                        {
                            fade = 1.f + fade / LIGHT_FADE_TIME;
                            ((LLPipeline::Light*) (&(*iter)))->fade -= gFrameIntervalSeconds.value();
                        }
                        fade = llclamp(fade,0.f,1.f);
                        light_color *= fade;
                    }

                    if (light_color.magVecSquared() < 0.001f)
                    {
                        continue;
                    }

                    LLVector3 light_pos(light->getRenderPosition());

                    F32 adjusted_radius = light->getLightRadius() * (LLPipeline::sRenderDeferred ? 1.5f : 1.0f);
                    if (adjusted_radius <= 0.001f)
                    {
                        continue;
                    }

                    F32 x = (3.f * (1.f + (light->getLightFalloff() * 2.0f)));  // why this magic?  probably trying to match a historic behavior.
                    F32 linatten = x / adjusted_radius;                         // % of brightness at radius

                    HwLight& light_state = sFrame.hwLights[cur_light];
                    light_state.position = light_pos;
                    light_state.diffuse = LLColor3(light_color.mV);
                    light_state.size = light->getLightRadius() * 1.5f;
                    light_state.falloff = light->getLightFalloff(DEFERRED_LIGHT_FALLOFF);
                    light_state.attenuation.mV[0] = linatten;
                    if (LLPipeline::sRenderDeferred)
                    {
                        light_state.attenuation.mV[1] = light->getLightFalloff(DEFERRED_LIGHT_FALLOFF) + 1.f; // get falloff to match for forward deferred rendering lights
                    }
                    else
                    {
                        light_state.attenuation.mV[1] = 0.f;
                    }

                    if (light->isLightSpotlight() // directional (spot-)light
                        && (LLPipeline::sRenderDeferred || RenderSpotLightsInNondeferred)) // these are only rendered as GL spotlights if we're in deferred rendering mode *or* the setting forces them on
                    {
                        LLQuaternion quat = light->getRenderRotation();
                        LLVector3 at_axis(0,0,-1); // this matches deferred rendering's object light direction
                        at_axis *= quat;

                        light_state.direction = at_axis;

                        LLVector3 spotParams = light->getSpotLightParams();

                        light_state.attenuation.mV[2] = 0.f;
                        light_state.attenuation.mV[3] = spotParams[2];
                    }
                    else // omnidirectional (point) light
                    {
                        // we use specular.z = 1.0 as a cheap hack for the shaders to know that this is omnidirectional rather than a spotlight
                        light_state.attenuation.mV[2] = 1.f;
                        light_state.attenuation.mV[3] = 0.f;
                    }
                    cur_light++;
                    if (cur_light >= 8)
                    {
                        break; // safety
                    }
                }
            }
        }

        sFrame.classicMode = LLEnvironment::instance().getCurrentSky()->canAutoAdjust() ? 1 : 0;
        sFrame.forwardClassicMode = LLRender::sClassicMode ? 1 : 0;

        sFrame.lights.clear();
        {
            static LLCachedControl<S32> local_light_count(gSavedSettings, "RenderLocalLightCount", 256);
            const F32 DEFERRED_LIGHT_FALLOFF = 0.5f;
            F32 light_scale = 1.f;
            LLViewerCamera* camera = LLViewerCamera::getInstance();

            static LLCachedControl<S32> shadow_detail(gSavedSettings, "RenderShadowDetail", 2);
            bool gen_shadow = shadow_detail > 1;

            if (gen_shadow)
            {
                if (!gCubeSnapshot) //skip updating spot shadow maps during cubemap updates
                {
                    LLTrace::CountStatHandle<>* velocity_stat = LLViewerCamera::getVelocityStat();
                    F32 fade_amt = gFrameIntervalSeconds.value()
                        * (F32)llmax(LLTrace::get_frame_recording().getLastRecording().getSum(*velocity_stat) / LLTrace::get_frame_recording().getLastRecording().getDuration().value(), 1.0);

                    //update shadow targets
                    for (U32 i = 0; i < 2; i++)
                    { //for each current shadow
                        if (gPipeline.mShadowSpotLight[i].notNull() &&
                            (gPipeline.mShadowSpotLight[i] == gPipeline.mTargetShadowSpotLight[0] ||
                                gPipeline.mShadowSpotLight[i] == gPipeline.mTargetShadowSpotLight[1]))
                        { //keep this spotlight
                            gPipeline.mSpotLightFade[i] = llmin(gPipeline.mSpotLightFade[i] + fade_amt, 1.f);
                        }
                        else
                        { //fade out this light
                            gPipeline.mSpotLightFade[i] = llmax(gPipeline.mSpotLightFade[i] - fade_amt, 0.f);

                            if (gPipeline.mSpotLightFade[i] == 0.f || gPipeline.mShadowSpotLight[i].isNull())
                            { //faded out, grab one of the pending spots (whichever one isn't already taken)
                                if (gPipeline.mTargetShadowSpotLight[0] != gPipeline.mShadowSpotLight[(i + 1) % 2])
                                {
                                    gPipeline.mShadowSpotLight[i] = gPipeline.mTargetShadowSpotLight[0];
                                }
                                else
                                {
                                    gPipeline.mShadowSpotLight[i] = gPipeline.mTargetShadowSpotLight[1];
                                }
                            }
                        }
                    }
                }
            }

            if (!gCubeSnapshot)
            {
                for (U32 i = 0; i < 2; i++)
                {
                    gPipeline.mTargetShadowSpotLight[i] = NULL;
                }
            }
            LLDrawable::drawable_list_t spot_lights;
            LLDrawable::drawable_list_t fullscreen_spot_lights;

            if (local_light_count > 0)
            {
                S32 count = 0;
                for (LLPipeline::light_set_t::iterator iter = gPipeline.mNearbyLights.begin(); iter != gPipeline.mNearbyLights.end(); ++iter)
                {
                    count++;
                    if (count > local_light_count)
                    { //stop collecting lights once we hit the limit
                        break;
                    }

                    LLDrawable * drawablep = iter->drawable;
                    LLVOVolume * volume = drawablep->getVOVolume();
                    if (!volume)
                    {
                        continue;
                    }

                    if (volume->isAttachment())
                    {
                        if (!LLPipeline::sRenderAttachedLights)
                        {
                            continue;
                        }
                    }

                    LLVector4a center;
                    center.load3(drawablep->getPositionAgent().mV);
                    const F32 *c = center.getF32ptr();
                    F32        s = volume->getLightRadius() * 1.5f;

                    // <FS:Beq> relocated above colour calc for early exit on small lights
                    if (s <= 0.001f)
                    {
                        continue;
                    }
                    // </FS:Beq>
                    // send light color to shader in linear space
                    LLColor3 col = volume->getLightLinearColor() * light_scale;

                    if (col.magVecSquared() < 0.001f)
                    {
                        continue;
                    }
                    LLVector4a sa;
                    sa.splat(s);
                    if (camera->AABBInFrustumNoFarClip(center, sa) == 0)
                    {
                        continue;
                    }

                    if (camera->getOrigin().mV[0] > c[0] + s + 0.2f || camera->getOrigin().mV[0] < c[0] - s - 0.2f ||
                        camera->getOrigin().mV[1] > c[1] + s + 0.2f || camera->getOrigin().mV[1] < c[1] - s - 0.2f ||
                        camera->getOrigin().mV[2] > c[2] + s + 0.2f || camera->getOrigin().mV[2] < c[2] - s - 0.2f)
                    {  // draw box if camera is outside box
                        if (volume->isLightSpotlight())
                        {
                            drawablep->getVOVolume()->updateSpotLightPriority();
                            spot_lights.push_back(drawablep);
                            continue;
                        }
                    }
                    else
                    {
                        if (volume->isLightSpotlight())
                        {
                            drawablep->getVOVolume()->updateSpotLightPriority();
                            fullscreen_spot_lights.push_back(drawablep);
                            continue;
                        }
                    }

                    LocalLight light;
                    light.center.set(c[0], c[1], c[2]);
                    light.size = s;
                    light.color = col;
                    light.falloff = volume->getLightFalloff(DEFERRED_LIGHT_FALLOFF);
                    sFrame.lights.push_back(light);
                }
            }

            for (LLDrawable* drawablep : spot_lights)
            {
                addProjector(drawablep, light_scale, gen_shadow);
            }
            for (LLDrawable* drawablep : fullscreen_spot_lights)
            {
                addProjector(drawablep, light_scale, gen_shadow);
            }
        }

        sFrame.lightDir = LLVector3(sun_up ? sun_dir.mV : moon_dir.mV);
        sFrame.lightColor = deferredSunlit(&sDeferredSoftenProgram) * 3.0f;
        sFrame.cameraOrigin = LLViewerCamera::getInstance()->getOrigin();

        gGL.matrixMode(LLRender::MM_MODELVIEW);
        gGL.popMatrix();

        sRecording = false;
        sBound = nullptr;
        holdTextures();

        sFrame.sunDir = environment.getSunDirection();
        sFrame.moonDir = environment.getMoonDirection();
        sFrame.sunUp = environment.getIsSunUp();
        sFrame.moonUp = environment.getIsMoonUp();

        updateWaterPatches(sFrame);
        sFrame.waterHeight = environment.getWaterHeight();
        sFrame.cameraUnderWater = LLViewerCamera::getInstance()->cameraUnderWater();
        sFrame.transparentWater = LLPipeline::sRenderTransparentWater;
        sFrame.eepWater = cf_eep_water{};
        if (LLSettingsWater::ptr_t water = environment.getCurrentWater())
        {
            cf_eep_water& e = sFrame.eepWater;
            const LLColor3 fog_color = water->getWaterFogColor();
            const LLVector3 normal_scale = water->getNormalScale();
            const LLVector2 wave1 = water->getWave1Dir();
            const LLVector2 wave2 = water->getWave2Dir();
            for (S32 k = 0; k < 3; ++k)
            {
                e.fog_color[k] = fog_color.mV[k];
                e.normal_scale[k] = normal_scale.mV[k];
            }
            e.fog_density = water->getWaterFogDensity();
            e.fog_mod = water->getFogMod();
            e.wave1_dir[0] = wave1.mV[VX];
            e.wave1_dir[1] = wave1.mV[VY];
            e.wave2_dir[0] = wave2.mV[VX];
            e.wave2_dir[1] = wave2.mV[VY];
            e.fresnel_scale = water->getFresnelScale();
            e.fresnel_offset = water->getFresnelOffset();
            e.scale_above = water->getScaleAbove();
            e.scale_below = water->getScaleBelow();
            e.blur_multiplier = water->getBlurMultiplier();
            e.valid = 1;
        }

        Frame& published = sPublished.back();
        sFrame.serial = ++sSerial;
        published.serial = sFrame.serial;
        published.lights = sFrame.lights;
        published.lightDir = sFrame.lightDir;
        published.lightColor = sFrame.lightColor;
        published.cameraOrigin = sFrame.cameraOrigin;
        published.sunDir = sFrame.sunDir;
        published.moonDir = sFrame.moonDir;
        published.sunUp = sFrame.sunUp;
        published.moonUp = sFrame.moonUp;
        published.draws = sFrame.draws;
        if (published.dome.size() != sFrame.dome.size()
            || (!sFrame.dome.empty() && published.dome.front().version != sFrame.dome.front().version))
        {
            published.dome = sFrame.dome;
        }
        if (published.stars.version != sFrame.stars.version)
        {
            published.stars = sFrame.stars;
        }
        if (published.water.version != sFrame.water.version)
        {
            published.water = sFrame.water;
            published.waterPatches = sFrame.waterPatches;
        }
        published.waterHeight = sFrame.waterHeight;
        published.cameraUnderWater = sFrame.cameraUnderWater;
        published.transparentWater = sFrame.transparentWater;
        published.eepWater = sFrame.eepWater;
        sPublished.publish();
    }

    void setFetcher(cf::textures::Fetcher* fetcher)
    {
        sFetcher = fetcher;
    }

    void reset()
    {
        if (sFetcher)
        {
            for (const LLUUID& id : sHeldTextures)
            {
                sFetcher->releaseLinear(id);
            }
            for (const LLUUID& id : sHeldLightTextures)
            {
                sFetcher->release(id);
            }
        }
        sHeldTextures.clear();
        sHeldLightTextures.clear();
        for (U32 i = 0; i < 2; ++i)
        {
            gPipeline.mShadowSpotLight[i] = NULL;
            gPipeline.mTargetShadowSpotLight[i] = NULL;
            gPipeline.mSpotLightFade[i] = 1.f;
        }
        delete sPool;
        sPool = nullptr;
        sPrograms.clear();
        sFrame = Frame();
        sDomeSource.clear();
        sStarsSource = nullptr;
        sStarsColorsSeen.clear();
        sWaterBuilt = false;
        sWaterInputs = WaterInputs();
        sWaterNormp[0] = nullptr;
        sWaterNormp[1] = nullptr;
        Frame& published = sPublished.back();
        published = Frame();
        published.serial = ++sSerial;
        sPublished.publish();
    }
}

//----------------------------------------------------------------------------
//----------------------------------------------------------------------------
void LLShaderUniforms::apply(LLGLSLShader* shader)
{
    for (auto& uniform : mIntegers)
    {
        shader->uniform1i(uniform.mUniform, uniform.mValue);
    }

    for (auto& uniform : mFloats)
    {
        shader->uniform1f(uniform.mUniform, uniform.mValue);
    }

    for (auto& uniform : mVectors)
    {
        shader->uniform4fv(uniform.mUniform, 1, uniform.mValue.mV);
    }

    for (auto& uniform : mVector3s)
    {
        shader->uniform3fv(uniform.mUniform, 1, uniform.mValue.mV);
    }
}

void LLGLSLShader::uniform1i(U32 index, GLint i)
{
    const F32 v = (F32)i;
    set(this, reservedName(index), &v, 1);
}

void LLGLSLShader::uniform1f(U32 index, GLfloat x)
{
    set(this, reservedName(index), &x, 1);
}

void LLGLSLShader::uniform2f(U32 index, GLfloat x, GLfloat y)
{
    const F32 v[2] = { x, y };
    set(this, reservedName(index), v, 2);
}

void LLGLSLShader::uniform3f(U32 index, GLfloat x, GLfloat y, GLfloat z)
{
    const F32 v[3] = { x, y, z };
    set(this, reservedName(index), v, 3);
}

void LLGLSLShader::uniform4f(U32 index, GLfloat x, GLfloat y, GLfloat z, GLfloat w)
{
    const F32 v[4] = { x, y, z, w };
    set(this, reservedName(index), v, 4);
}

void LLGLSLShader::uniform1fv(U32 index, U32 count, const GLfloat* v)
{
    set(this, reservedName(index), v, (S32)count);
}

void LLGLSLShader::uniform2fv(U32 index, U32 count, const GLfloat* v)
{
    set(this, reservedName(index), v, (S32)(2 * count));
}

void LLGLSLShader::uniform3fv(U32 index, U32 count, const GLfloat* v)
{
    set(this, reservedName(index), v, (S32)(3 * count));
}

void LLGLSLShader::uniform4fv(U32 index, U32 count, const GLfloat* v)
{
    set(this, reservedName(index), v, (S32)(4 * count));
}

void LLGLSLShader::uniformMatrix3fv(U32 index, U32 count, GLboolean transpose, const GLfloat* v)
{
    set(this, reservedName(index), v, 9);
}

void LLGLSLShader::uniformMatrix4fv(U32 index, U32 count, GLboolean transpose, const GLfloat* v)
{
    set(this, reservedName(index), v, 16);
}

void LLGLSLShader::uniform1f(const LLStaticHashedString& uniform, GLfloat x)
{
    set(this, uniform.String().c_str(), &x, 1);
}

void LLGLSLShader::uniform1i(const LLStaticHashedString& uniform, GLint i)
{
    const F32 v = (F32)i;
    set(this, uniform.String().c_str(), &v, 1);
}

void LLGLSLShader::uniform2f(const LLStaticHashedString& uniform, GLfloat x, GLfloat y)
{
    const F32 v[2] = { x, y };
    set(this, uniform.String().c_str(), v, 2);
}

void LLGLSLShader::uniform4f(const LLStaticHashedString& uniform, GLfloat x, GLfloat y, GLfloat z, GLfloat w)
{
    const F32 v[4] = { x, y, z, w };
    set(this, uniform.String().c_str(), v, 4);
}

void LLGLSLShader::uniform3f(const LLStaticHashedString& uniform, GLfloat x, GLfloat y, GLfloat z)
{
    const F32 v[3] = { x, y, z };
    set(this, uniform.String().c_str(), v, 3);
}

S32 LLGLSLShader::bindTexture(S32 uniform, LLTexture* texture, LLTexUnit::eTextureType mode)
{
    setTexture(this, reservedName((U32)uniform), texture);
    return uniform;
}

S32 LLGLSLShader::unbindTexture(S32 uniform, LLTexUnit::eTextureType mode)
{
    setTexture(this, reservedName((U32)uniform), nullptr);
    return uniform;
}

S32 LLGLSLShader::enableTexture(S32 uniform, LLTexUnit::eTextureType mode)
{
    return -1;
}

//----------------------------------------------------------------------------
//----------------------------------------------------------------------------
int32_t cf::sky_draw::lightFuncTable(float* out, int32_t capacity, int32_t* width, int32_t* height)
{
    U32 lightResX = gSavedSettings.getU32("RenderSpecularResX");
    U32 lightResY = gSavedSettings.getU32("RenderSpecularResY");
    if (width)
    {
        *width = (int32_t)lightResX;
    }
    if (height)
    {
        *height = (int32_t)lightResY;
    }
    if (!out || capacity < (int32_t)(lightResX * lightResY))
    {
        return 1;
    }
    F32* ls = out;
    F32 specExp = gSavedSettings.getF32("RenderSpecularExponent");
    // Calculate the (normalized) blinn-phong specular lookup texture. (with a few tweaks)
    for (U32 y = 0; y < lightResY; ++y)
    {
        for (U32 x = 0; x < lightResX; ++x)
        {
            ls[y*lightResX+x] = 0;
            F32 sa = (F32) x/(lightResX-1);
            F32 spec = (F32) y/(lightResY-1);
            F32 n = spec * spec * specExp;

            // Nothing special here.  Just your typical blinn-phong term.
            spec = powf(sa, n);

            // Apply our normalization function.
            // Note: This is the full equation that applies the full normalization curve, not an approximation.
            // This is fine, given we only need to create our LUT once per buffer initialization.
            spec *= (((n + 2) * (n + 4)) / (8 * F_PI * (powf(2, -n/2) + n)));

            // Since we use R16F, we no longer have a dynamic range issue we need to work around here.
            // Though some older drivers may not like this, newer drivers shouldn't have this problem.
            ls[y*lightResX+x] = spec;
        }
    }
    return 1;
}

int32_t cf::sky_draw::getFrame(cf_sky_frame* out, uint32_t have_serial)
{
    if (!out)
    {
        return 0;
    }
    const Frame* fresh = sPublished.acquire();
    const Frame& reader = fresh ? *fresh : *sPublished.current();
    if (reader.serial == have_serial)
    {
        return 0;
    }

    sReaderDraws.assign(reader.draws.size(), cf_sky_draw{});
    sReaderValues.resize(reader.draws.size());
    sReaderTextures.resize(reader.draws.size());
    for (size_t i = 0; i < reader.draws.size(); ++i)
    {
        const Draw& draw = reader.draws[i];
        std::vector<cf_sky_value>& values = sReaderValues[i];
        values.assign(draw.values.size(), cf_sky_value{});
        for (size_t v = 0; v < draw.values.size(); ++v)
        {
            values[v].name = draw.values[v].first.c_str();
            values[v].count = draw.values[v].second.count;
            std::memcpy(values[v].v, draw.values[v].second.v.data(), sizeof(values[v].v));
        }
        std::vector<cf_sky_texture_bind>& textures = sReaderTextures[i];
        textures.assign(draw.textures.size(), cf_sky_texture_bind{});
        for (size_t t = 0; t < draw.textures.size(); ++t)
        {
            textures[t].name = draw.textures[t].first.c_str();
            std::memcpy(textures[t].texture_id, draw.textures[t].second.mData, 16);
        }
        cf_sky_draw& c = sReaderDraws[i];
        c.program = draw.program.c_str();
        c.kind = draw.kind;
        std::memcpy(c.modelview, draw.modelview.data(), sizeof(c.modelview));
        c.values = values.empty() ? nullptr : values.data();
        c.value_count = (int32_t)values.size();
        c.textures = textures.empty() ? nullptr : textures.data();
        c.texture_count = (int32_t)textures.size();
        std::memcpy(c.quad, draw.quad.data(), sizeof(c.quad));
        c.vertex_count = (int32_t)draw.vertexCount;
    }
    sReaderDome.assign(reader.dome.size(), cf_sky_mesh{});
    for (size_t i = 0; i < reader.dome.size(); ++i)
    {
        fillMesh(reader.dome[i], sReaderDome[i]);
    }

    *out = cf_sky_frame{};
    out->serial = reader.serial;
    out->draws = sReaderDraws.empty() ? nullptr : sReaderDraws.data();
    out->draw_count = (int32_t)sReaderDraws.size();
    out->dome = sReaderDome.empty() ? nullptr : sReaderDome.data();
    out->dome_count = (int32_t)sReaderDome.size();
    fillMesh(reader.stars, out->stars);
    for (S32 i = 0; i < 3; ++i)
    {
        out->light_dir[i] = reader.lightDir.mV[i];
        out->light_color[i] = reader.lightColor.mV[i];
        out->camera_origin[i] = reader.cameraOrigin.mV[i];
        out->sun_dir[i] = reader.sunDir.mV[i];
        out->moon_dir[i] = reader.moonDir.mV[i];
    }
    sReaderLights.assign(reader.lights.size(), cf_local_light{});
    for (size_t i = 0; i < reader.lights.size(); ++i)
    {
        const LocalLight& light = reader.lights[i];
        cf_local_light& c = sReaderLights[i];
        for (S32 k = 0; k < 3; ++k)
        {
            c.center[k] = light.center.mV[k];
            c.color[k] = light.color.mV[k];
        }
        c.size = light.size;
        c.falloff = light.falloff;
        c.spot = light.spot ? 1 : 0;
        if (light.spot)
        {
            for (S32 k = 0; k < 3; ++k)
            {
                c.origin[k] = light.origin.mV[k];
                c.forward[k] = light.forward.mV[k];
                c.up[k] = light.up.mV[k];
            }
            c.fov = light.fov;
            c.aspect = light.aspect;
            c.near_clip = light.nearClip;
            c.far_clip = light.farClip;
            c.focus = light.focus;
            c.ambiance = light.ambiance;
            std::memcpy(c.texture_id, light.texture.mData, sizeof(c.texture_id));
            c.shadow_index = light.shadowIndex;
            c.shadow_fade = light.shadowFade;
        }
        else
        {
            c.shadow_index = -1;
        }
    }
    out->lights = sReaderLights.empty() ? nullptr : sReaderLights.data();
    out->light_count = (int32_t)sReaderLights.size();
    out->classic_mode = reader.classicMode;
    out->forward_classic_mode = reader.forwardClassicMode;
    for (size_t i = 0; i < reader.hwLights.size(); ++i)
    {
        const HwLight& light = reader.hwLights[i];
        cf_hw_light& c = out->hw_lights[i];
        for (S32 k = 0; k < 3; ++k)
        {
            c.position[k] = light.position.mV[k];
            c.direction[k] = light.direction.mV[k];
            c.diffuse[k] = light.diffuse.mV[k];
        }
        for (S32 k = 0; k < 4; ++k)
        {
            c.attenuation[k] = light.attenuation.mV[k];
        }
        c.size = light.size;
        c.falloff = light.falloff;
    }
    out->sun_up = reader.sunUp ? 1 : 0;
    out->moon_up = reader.moonUp ? 1 : 0;
    fillMesh(reader.water, out->water);
    sReaderWaterPatches.assign(reader.waterPatches.size(), cf_water_patch{});
    for (size_t i = 0; i < reader.waterPatches.size(); ++i)
    {
        const WaterPatch& patch = reader.waterPatches[i];
        cf_water_patch& c = sReaderWaterPatches[i];
        for (S32 k = 0; k < 3; ++k)
        {
            c.center[k] = patch.center.mV[k];
        }
        c.size[0] = patch.sizeX;
        c.size[1] = patch.sizeY;
        c.edge = patch.edge ? 1 : 0;
        c.region = patch.region ? 1 : 0;
        c.first_vertex = (int32_t)patch.firstVertex;
        c.vertex_count = (int32_t)patch.vertexCount;
        c.first_index = (int32_t)patch.firstIndex;
        c.index_count = (int32_t)patch.indexCount;
    }
    out->water_patches = sReaderWaterPatches.empty() ? nullptr : sReaderWaterPatches.data();
    out->water_patch_count = (int32_t)sReaderWaterPatches.size();
    out->water_height = reader.waterHeight;
    out->camera_under_water = reader.cameraUnderWater ? 1 : 0;
    out->transparent_water = reader.transparentWater ? 1 : 0;
    out->eep_water = reader.eepWater;
    return 1;
}
