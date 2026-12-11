/**
 * libcrystalfrost: the reflection probes for the renderer (see cf_probes.h).
 *
 * This library is derived from the Firestorm viewer and is licensed under
 * the GNU Lesser General Public License, version 2.1.
 */
#include "llviewerprecompiledheaders.h"

#include "cf_probes.h"

#include <cstring>
#include <vector>

#include "cf_latest.h"

#include "glm/glm.hpp"
#include "glm/gtc/type_ptr.hpp"
#include "llrender.h"           // OGL_TO_CFR_ROTATION
#include "llreflectionmap.h"
#include "llreflectionmapmanager.h"
#include "llstartup.h"
#include "llviewercamera.h"
#include "llviewerregion.h"
#include "llvovolume.h"
#include "llworld.h"
#include "pipeline.h"

extern F32 gGLModelView[16];

namespace
{
    struct Published
    {
        U32 serial = 0;
        bool enabled = false;
        S32 resolution = 0;
        S32 cubeCount = 0;
        std::vector<cf_reflection_probe> probes;
        cf_reflection_probe_data data{};
    };

    // The network thread writes (publish(), reset()), getFrame() reads (Unity's main thread), through a wait-free
    // triple buffer so the reader never waits on the network thread. The reader's slot is what getFrame()'s
    // pointers point into, unchanged until its next acquire().
    cf::LatestValue<Published> sPublished;
    U32 sSerial = 0;

    // llviewercamera.cpp setPerspective(): the world camera's modelview (OGL_TO_CFR_ROTATION * the camera's GL view)
    void world_modelview(F32 out[16])
    {
        glm::mat4 modelview(glm::make_mat4((GLfloat*) OGL_TO_CFR_ROTATION));
        GLfloat ogl_matrix[16];
        LLViewerCamera::getInstance()->getOpenGLTransform(ogl_matrix);
        modelview *= glm::make_mat4(ogl_matrix);
        std::memcpy(out, glm::value_ptr(modelview), sizeof(F32) * 16);
    }
}

void cf::probes::update(bool terrain_changed_any)
{
    (void)terrain_changed_any;
    if (LLStartUp::getStartupState() != STATE_STARTED)
    {
        return;
    }
    // the manager reads gGLModelView only in updateUniforms(); keep the frame's camera there anyway
    F32 saved[16];
    std::memcpy(saved, gGLModelView, sizeof(saved));
    world_modelview(gGLModelView);
    gPipeline.mReflectionMapManager.update();
    std::memcpy(gGLModelView, saved, sizeof(saved));
}

void cf::probes::publish()
{
    LLReflectionMapManager& manager = gPipeline.mReflectionMapManager;
    // The writer's slot holds an older frame: every field is rewritten (the probe list keeps its capacity).
    Published& frame = sPublished.back();
    frame.probes.clear();
    frame.enabled = LLPipeline::sReflectionProbesEnabled;
    frame.resolution = (S32)manager.getProbeResolution();
    frame.cubeCount = (S32)manager.getReflectionProbeCount();

    if (frame.enabled)
    {
        F32 saved[16];
        std::memcpy(saved, gGLModelView, sizeof(saved));
        F32 modelview[16];
        world_modelview(modelview);
        std::memcpy(gGLModelView, modelview, sizeof(modelview));

        // pipeline.cpp renderDeferredLighting(): "update reflection probe uniform"
        manager.updateUniformsForRenderer();

        std::memcpy(gGLModelView, saved, sizeof(saved));

        const LLReflectionMapManager::ReflectionProbeData& data = manager.getProbeData();
        cf_reflection_probe_data& out = frame.data;
        std::memcpy(out.modelview, modelview, sizeof(out.modelview));
        static_assert(sizeof(data.refBox) == sizeof(out.ref_box), "refBox layout");
        static_assert(sizeof(data.refSphere) == sizeof(out.ref_sphere), "refSphere layout");
        static_assert(sizeof(data.refParams) == sizeof(out.ref_params), "refParams layout");
        static_assert(sizeof(data.refIndex) == sizeof(out.ref_index), "refIndex layout");
        static_assert(sizeof(data.refNeighbor) == sizeof(out.ref_neighbor), "refNeighbor layout");
        static_assert(sizeof(data.refBucket) == sizeof(out.ref_bucket), "refBucket layout");
        std::memcpy(out.ref_box, data.refBox, sizeof(out.ref_box));
        std::memcpy(out.ref_sphere, data.refSphere, sizeof(out.ref_sphere));
        std::memcpy(out.ref_params, data.refParams, sizeof(out.ref_params));
        std::memcpy(out.ref_index, data.refIndex, sizeof(out.ref_index));
        std::memcpy(out.ref_neighbor, data.refNeighbor, sizeof(out.ref_neighbor));
        std::memcpy(out.ref_bucket, data.refBucket, sizeof(out.ref_bucket));
        out.refmap_count = data.refmapCount;
        out.max_probe_lod = manager.getMaxProbeLOD();

        for (const LLPointer<LLReflectionMap>& probe : manager.getProbes())
        {
            if (probe.isNull() || probe->mCubeIndex < 0 || probe->mCubeArray.isNull())
            {
                continue;
            }
            cf_reflection_probe p{};
            p.id = probe->mId;
            p.cube_index = probe->mCubeIndex;
            p.is_default = probe.get() == manager.getDefaultProbe() ? 1 : 0;
            const F32* origin = probe->mOrigin.getF32ptr();
            p.origin[0] = origin[0];
            p.origin[1] = origin[1];
            p.origin[2] = origin[2];
            p.radius = probe->mRadius;
            p.near_clip = probe->getNearClip();
            LLViewerObject* vobj = probe->mViewerObject;
            if (vobj && !vobj->isDead() && vobj->getVolume() && vobj->getReflectionProbeIsBox())
            {
                // LLReflectionMap::getBox(): the object's box (render rotation, half its scale)
                p.is_box = 1;
                const LLVector3 center = vobj->getPositionAgent();
                const LLQuaternion rotation = vobj->getRenderRotation();
                const LLVector3 half = vobj->getScale().scaledVec(LLVector3(0.5f, 0.5f, 0.5f));
                for (S32 k = 0; k < 3; ++k)
                {
                    p.box_center[k] = center.mV[k];
                    p.box_half_size[k] = half.mV[k];
                }
                for (S32 k = 0; k < 4; ++k)
                {
                    p.box_rotation[k] = rotation.mQ[k];
                }
            }
            else
            {
                p.box_rotation[3] = 1.f;
            }
            p.priority = (int32_t)probe->mPriority;
            p.dynamic = probe->getIsDynamic() ? 1 : 0;
            p.realtime = probe.get() == manager.getRealtimeProbe() ? 1 : 0;
            p.render_serial = probe->mRenderSerial;
            p.complete = probe->mComplete ? 1 : 0;
            frame.probes.push_back(p);
        }
    }
    else
    {
        frame.data = cf_reflection_probe_data{};
    }

    frame.serial = ++sSerial;
    sPublished.publish();
}

void cf::probes::reset()
{
    Published& frame = sPublished.back();
    frame = Published();
    frame.serial = ++sSerial;
    sPublished.publish();
}

int32_t cf::probes::getFrame(cf_probe_frame* out, uint32_t have_serial)
{
    if (!out)
    {
        return 0;
    }
    // The newest published frame (or the last one taken): no copy, the reader's slot is its own until the next
    // acquire(), which only this function makes, so the pointers stay valid until the next call.
    const Published* fresh = sPublished.acquire();
    const Published& reader = fresh ? *fresh : *sPublished.current();
    if (reader.serial == have_serial || reader.serial == 0)
    {
        return 0;
    }
    *out = cf_probe_frame{};
    out->serial = reader.serial;
    out->enabled = reader.enabled ? 1 : 0;
    out->probe_resolution = reader.resolution;
    out->cube_count = reader.cubeCount;
    out->probes = reader.probes.empty() ? nullptr : reader.probes.data();
    out->probe_count = (int32_t)reader.probes.size();
    out->data = &reader.data;
    return 1;
}
