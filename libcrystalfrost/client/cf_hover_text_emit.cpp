/*
 * libcrystalfrost - llSetText hover text for the renderer (see cf_hover_text_emit.h). Not Firestorm code, apart from
 * the PrimTextMaxDrawDistance clamp (llhudtext.cpp LLHUDText::updateVisibility).
 *
 * Licensed under the GNU Lesser General Public License, version 2.1 (the library's licence).
 */
#include "linden_common.h"

#include "cf_hover_text_emit.h"

#include <cstring>
#include <set>
#include <string>
#include <vector>

#include "cf_event_queue.h"
#include "cf_hover_text.h"
#include "cf_object_keys.h"
#include "cf_render_emit.h"
#include "libcrystalfrost.h"

#include "lldrawable.h"
#include "llviewercontrol.h"
#include "llviewerobject.h"
#include "llvolume.h"

namespace cf::hover_text_emit
{
    namespace
    {
        std::vector<U8> sSent;
        bool sAnySent = false;
        std::vector<const cf::hover_text::Text*> sTexts;

        const F32 MAX_DRAW_DISTANCE = 300.f;   // llhudtext.cpp

        // SL (x east, y north, z up) -> Unity (x east, y up, z north)
        void unity(const LLVector3& v, float* out)
        {
            out[0] = v.mV[VX];
            out[1] = v.mV[VZ];
            out[2] = v.mV[VY];
        }

        // The same swap for rotations: a reflection, so the angle flips sign.
        void unity(const LLQuaternion& q, float* out)
        {
            out[0] = -q.mQ[VX];
            out[1] = -q.mQ[VZ];
            out[2] = -q.mQ[VY];
            out[3] = q.mQ[VW];
        }

        LLViewerObject* linksetRoot(LLViewerObject* object)
        {
            LLViewerObject* root = object;
            while (root && root->getParent() && !root->isAvatar())
            {
                LLViewerObject* parent = static_cast<LLViewerObject*>(root->getParent());
                if (parent->isAvatar())
                {
                    break;
                }
                root = parent;
            }
            return root;
        }

        // llhudtext.cpp LLHUDText::updateVisibility(): PrimTextMaxDrawDistance, clamped to 0..MAX_DRAW_DISTANCE
        F32 maxDrawDistance()
        {
            static LLCachedControl<F32> prim_text_max_dist(gSavedSettings, "PrimTextMaxDrawDistance");
            F32 max_draw_distance = prim_text_max_dist;

            if(max_draw_distance < 0)
            {
                max_draw_distance = 0;
                gSavedSettings.setF32("PrimTextMaxDrawDistance", max_draw_distance);
            }
            else if(max_draw_distance > MAX_DRAW_DISTANCE)
            {
                max_draw_distance = MAX_DRAW_DISTANCE;
                gSavedSettings.setF32("PrimTextMaxDrawDistance", MAX_DRAW_DISTANCE);
            }
            return max_draw_distance;
        }
    }

    void flush(const RenderEmitter& emitter)
    {
        cf::hover_text::collect(sTexts);

        std::vector<U8> payload(sizeof(cf_hover_text_header));
        cf_hover_text_header header{};
        header.count = 0;
        // LLHUDText's mFadeDistance / mFadeRange (FIRE-17393: from the options)
        header.fade_distance = gSavedSettings.getF32("FSHudTextFadeDistance");
        header.fade_range = gSavedSettings.getF32("FSHudTextFadeRange");
        header.max_draw_distance = maxDrawDistance();

        for (const cf::hover_text::Text* text : sTexts)
        {
            LLViewerObject* object = text->object.get();
            cf_hover_text record{};
            record.id = text->id;

            LLVector3 position;
            bool hidden = false;
            cf::hover_text::placement(*text, position, hidden);
            const bool hud = object->isHUDAttachment();
            record.flags = (hud ? (U32)CF_HOVER_TEXT_HUD : 0u) | (hidden ? (U32)CF_HOVER_TEXT_HIDDEN : 0u);
            unity(position, record.position);

            // in-world linksets that move: in their root's render-clock frame (as the water prims)
            if (!hud && !object->getAvatar())
            {
                record.motion_key = emitter.motionKey(object);
            }
            // the object itself (API 60), its scale and prim shape (API 62)
            record.object_key = cf::objectKey(object);
            unity(object->getScale(), record.object_scale);
            if (const LLVolume* volume = object->getVolume())
            {
                const LLVolumeParams& params = volume->getParams();
                const LLProfileParams& profile = params.getProfileParams();
                const LLPathParams& path = params.getPathParams();
                record.shape_flags = CF_HOVER_TEXT_SHAPE_VOLUME
                                   | ((object->isSculpted() || object->isMesh()) ? (U32)CF_HOVER_TEXT_SHAPE_SCULPT : 0u);
                record.profile_curve = profile.getCurveType();
                record.path_curve = path.getCurveType();
                record.profile_begin = profile.getBegin();
                record.profile_end = profile.getEnd();
                record.profile_hollow = profile.getHollow();
                record.path_begin = path.getBegin();
                record.path_end = path.getEnd();
                record.path_scale[0] = path.getScaleX();
                record.path_scale[1] = path.getScaleY();
                record.path_shear[0] = path.getShearX();
                record.path_shear[1] = path.getShearY();
                record.path_twist_begin = path.getTwistBegin();
                record.path_twist_end = path.getTwistEnd();
                record.path_radius_offset = path.getRadiusOffset();
                record.path_taper[0] = path.getTaperX();
                record.path_taper[1] = path.getTaperY();
                record.path_revolutions = path.getRevolutions();
                record.path_skew = path.getSkew();
            }
            const LLVector3 object_position = object->mDrawable.notNull() ? object->getRenderPosition() : object->getPositionAgent();
            const LLQuaternion object_rotation = object->mDrawable.notNull() ? object->getRenderRotation() : object->getRotation();
            unity(object_position, record.object_position);
            unity(object_rotation, record.object_rotation);
            record.object_local_rotation[3] = 1.f;
            if (record.motion_key != 0)
            {
                LLViewerObject* root = linksetRoot(object);
                const LLVector3 root_position = root->getRenderPosition();
                const LLQuaternion root_rotation = root->getRenderRotation();
                const LLVector3 local_position = (position - root_position) * ~root_rotation;
                unity(local_position, record.local_position);
                unity((object_position - root_position) * ~root_rotation, record.object_local_position);
                unity(object_rotation * ~root_rotation, record.object_local_rotation);
            }
            record.color[0] = text->color.mV[VRED];
            record.color[1] = text->color.mV[VGREEN];
            record.color[2] = text->color.mV[VBLUE];
            record.color[3] = text->color.mV[VALPHA];
            record.radius = object->getVObjRadius();
            record.text_bytes = static_cast<int32_t>(text->shown.size());

            const size_t at = payload.size();
            const size_t padded = (text->shown.size() + 3) & ~size_t(3);
            payload.resize(at + sizeof(record) + padded, 0);
            std::memcpy(payload.data() + at, &record, sizeof(record));
            if (!text->shown.empty())
            {
                std::memcpy(payload.data() + at + sizeof(record), text->shown.data(), text->shown.size());
            }
            ++header.count;
        }
        std::memcpy(payload.data(), &header, sizeof(header));
        sTexts.clear();

        if (sAnySent && payload == sSent)
        {
            return;
        }
        sAnySent = true;
        sSent = payload;

        Event event;
        event.type = CF_EVENT_HOVER_TEXT;
        event.data = std::move(payload);
        events().push(std::move(event));
    }

    void reset()
    {
        cf::hover_text::reset();
        sSent.clear();
        sAnySent = false;
        cf_hover_text_header header{};
        Event event;
        event.type = CF_EVENT_HOVER_TEXT;
        event.data.resize(sizeof(header));
        std::memcpy(event.data.data(), &header, sizeof(header));
        events().push(std::move(event));
    }
}
