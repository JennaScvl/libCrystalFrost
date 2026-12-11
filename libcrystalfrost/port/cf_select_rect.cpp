/*
 * libcrystalfrost - the build tools' rectangle selection as the renderer's (port/cf_select_rect.h).
 *
 * Everything here runs on the library's thread.
 *
 * This library is derived from the Firestorm viewer and is licensed under
 * the GNU Lesser General Public License, version 2.1.
 */
#include "llviewerprecompiledheaders.h"

#include "cf_select_rect.h"

#include "../client/cf_event_queue.h"
#include "../client/cf_object_keys.h"
#include "cf_ui_model.h"
#include "../include/libcrystalfrost.h"

#include "llagent.h"
#include "llagentcamera.h"
#include "lldrawable.h"
#include "llselectmgr.h"
#include "lltoolselectrect.h"
#include "llviewercamera.h"
#include "llviewercontrol.h"
#include "llviewerobject.h"
#include "llviewerobjectlist.h"
#include "llvolume.h"
#include "llvovolume.h"
// [RLVa:KB] - @edit*, @interact and @fartouch (llglsandbox.cpp handleRectangleSelection)
#include "rlvactions.h"
#include "rlvhandler.h"
#include "rlvmodifiers.h"
// [/RLVa:KB]

#include <cmath>
#include <cstdlib>
#include <cstring>
#include <unordered_map>
#include <vector>

namespace cf
{
namespace select_rect
{
namespace
{
    const std::string CHANNEL = "manip";

    U32 sSerial = 0;                            // the last drag's
    LLToolSelectRect* sTool = nullptr;          // the tool whose drag is running (nullptr: none)
    bool sEnded = false;                        // the renderer sent "end" for it

    // The drag's snapshot: key -> object, for the renderer's highlight actions
    std::unordered_map<U64, LLPointer<LLViewerObject>> sObjects;

    U64 parseKey(const LLSD& sd)
    {
        return std::strtoull(sd.asString().c_str(), nullptr, 16);
    }

    bool current(const LLSD& in)
    {
        return sTool != nullptr && static_cast<U32>(in["serial"].asInteger()) == sSerial;
    }

    void put(std::vector<U8>& out, const void* data, size_t size)
    {
        const U8* p = static_cast<const U8*>(data);
        out.insert(out.end(), p, p + size);
    }

    // CF_EVENT_RECT_SELECT: what handleRectangleSelection() reads, as of now. Objects outside a generous cone
    // around the library camera's view and beyond the farthest the selection frustum can reach are left out (the
    // drag can't select them: the frustum is narrowed from this view), so the vertices sent stay few.
    void sendSnapshot()
    {
        sObjects.clear();

        LLViewerCamera& camera = LLViewerCamera::instance();
        const LLVector3 origin = camera.getOrigin();
        const LLVector3 at = camera.getAtAxis();
        const F32 half_y = camera.getView() * 0.5f;
        const F32 half_x = atanf(tanf(half_y) * camera.getAspect());
        const F32 half_diagonal = atanf(sqrtf(tanf(half_x) * tanf(half_x) + tanf(half_y) * tanf(half_y)));
        const F32 cone = llmin(half_diagonal + 0.35f, F_PI);   // ~20 degrees of margin for the camera's own lag

        static LLCachedControl<F32> maxSelectDistance(gSavedSettings, "MaxSelectDistance");
        static LLCachedControl<bool> limitSelectDistance(gSavedSettings, "LimitSelectDistance");
        static LLCachedControl<bool> selectOwnedOnly(gSavedSettings, "SelectOwnedOnly");
        static LLCachedControl<bool> selectMovableOnly(gSavedSettings, "SelectMovableOnly");
        static LLCachedControl<bool> selectCopyableOnly(gSavedSettings, "FSSelectCopyableOnly");
        static LLCachedControl<bool> selectIncludeGroupOwned(gSavedSettings, "FSSelectIncludeGroupOwned");

        cf_rect_select_header header{};
        header.serial = sSerial;
        const LLVector3 av_pos = gAgent.getPositionAgent();
        header.agent_position[0] = av_pos.mV[VX];
        header.agent_position[1] = av_pos.mV[VY];
        header.agent_position[2] = av_pos.mV[VZ];
        header.max_select_distance = maxSelectDistance;
        header.draw_distance = gAgentCamera.mDrawDistance;
        header.camera_near = camera.getNear();
        if (limitSelectDistance) header.flags |= CF_RECT_SELECT_LIMIT_DISTANCE;
        if (LLSelectMgr::sRectSelectInclusive) header.flags |= CF_RECT_SELECT_INCLUSIVE;
        if (selectOwnedOnly) header.flags |= CF_RECT_SELECT_OWNED_ONLY;
        if (selectMovableOnly) header.flags |= CF_RECT_SELECT_MOVABLE_ONLY;
        if (selectCopyableOnly) header.flags |= CF_RECT_SELECT_COPYABLE_ONLY;
        if (selectIncludeGroupOwned) header.flags |= CF_RECT_SELECT_INCLUDE_GROUP;
// [RLVa:KB] - @edit* and @interact
        const bool rlv = RlvActions::isRlvEnabled();
        if (rlv) header.flags |= CF_RECT_SELECT_RLV_ENABLED;
        if (rlv && (RlvActions::canEdit(ERlvCheckType::Nothing) || RlvActions::hasBehaviour(RLV_BHVR_INTERACT)))
        {
            header.flags |= CF_RECT_SELECT_RLV_BLOCKED;
        }
        if (gRlvHandler.hasBehaviour(RLV_BHVR_FARTOUCH))
        {
            static RlvCachedBehaviourModifier<float> s_nFartouchDist(RLV_MODIFIER_FARTOUCHDIST);
            header.flags |= CF_RECT_SELECT_FARTOUCH;
            header.fartouch_distance = s_nFartouchDist;
        }
// [/RLVa:KB]

        // the farthest any selection frustum reaches from the camera (setPerspective(FOR_SELECTION)'s z_far)
        F32 reach = (header.flags & CF_RECT_SELECT_LIMIT_DISTANCE) ? header.max_select_distance : header.draw_distance;
        if (header.flags & CF_RECT_SELECT_FARTOUCH)
        {
            reach = header.fartouch_distance;
        }
        reach = llmax(reach, 1.f);

        std::vector<cf_rect_select_object> objects;
        std::vector<U8> volumes;
        std::unordered_map<const LLVolume*, S32> volume_index;
        U32 volume_count = 0;
        LLObjectSelectionHandle highlighted = LLSelectMgr::getInstance()->getHighlightedObjects();

        if (!(header.flags & CF_RECT_SELECT_RLV_BLOCKED))
        {
            for (S32 i = 0; i < gObjectList.getNumObjects(); ++i)
            {
                LLViewerObject* object = gObjectList.getObject(i);
                if (!object || object->isDead() || object->mDrawable.isNull() || object->mDrawable->isDead())
                {
                    continue;
                }
                LLDrawable* drawable = object->mDrawable;
                const LLVector3 center = drawable->getPositionAgent();
                const F32 radius = drawable->getRadius();
                const LLVector3 to = center - origin;
                const F32 distance = to.length();
                if (distance - radius > reach)
                {
                    continue;
                }
                if (distance > radius)
                {
                    const F32 angle = acosf(llclamp((to * at) / distance, -1.f, 1.f));
                    if (angle - asinf(llmin(radius / distance, 1.f)) > cone)
                    {
                        continue;
                    }
                }

                cf_rect_select_object record{};
                record.key = cf::objectKey(object);
                record.volume = -1;
                if (object->getPCode() == LL_PCODE_VOLUME) record.flags |= CF_RECT_OBJECT_VOLUME;
                if (object->isAttachment()) record.flags |= CF_RECT_OBJECT_ATTACHMENT;
                if (object->isSelected()) record.flags |= CF_RECT_OBJECT_SELECTED;
                if (highlighted->findNode(object)) record.flags |= CF_RECT_OBJECT_HIGHLIGHTED;
                if (object->permYouOwner()) record.flags |= CF_RECT_OBJECT_YOU_OWNER;
                if (object->permMove()) record.flags |= CF_RECT_OBJECT_MOVE;
                if (object->isPermanentEnforced()) record.flags |= CF_RECT_OBJECT_PERMANENT_ENFORCED;
                if (object->permCopy()) record.flags |= CF_RECT_OBJECT_COPY;
                if (object->permGroupOwner()) record.flags |= CF_RECT_OBJECT_GROUP_OWNER;
// [RLVa:KB] - Checked: 2010-11-29 (RLVa-1.3.0c) | Added: RLVa-1.3.0c
                if (!rlv || RlvActions::canEdit(object)) record.flags |= CF_RECT_OBJECT_RLV_CAN_EDIT;
// [/RLVa:KB]
                record.position_agent[0] = center.mV[VX];
                record.position_agent[1] = center.mV[VY];
                record.position_agent[2] = center.mV[VZ];
                record.radius = radius;
                const LLVector3& world = drawable->getWorldPosition();
                record.world_position[0] = world.mV[VX];
                record.world_position[1] = world.mV[VY];
                record.world_position[2] = world.mV[VZ];

                // LLViewerCamera::areVertsVisible(): the relative transform, then the render matrix when active
                LLVolume* volume = (record.flags & CF_RECT_OBJECT_VOLUME) ? object->getVolume() : nullptr;
                if (volume)
                {
                    LLVOVolume* vo_volume = static_cast<LLVOVolume*>(object);
                    vo_volume->updateRelativeXform();
                    LLMatrix4 mat = vo_volume->getRelativeXform();
                    if (drawable->isActive())
                    {
                        LLMatrix4 render_mat(vo_volume->getRenderRotation(), LLVector4(vo_volume->getRenderPosition()));
                        mat *= render_mat;  // row vectors: v * mat * render_mat
                    }
                    for (int row = 0; row < 4; ++row)
                    {
                        for (int col = 0; col < 3; ++col)
                        {
                            record.transform[row * 3 + col] = mat.mMatrix[row][col];
                        }
                    }

                    auto found = volume_index.find(volume);
                    if (found == volume_index.end())
                    {
                        U32 count = 0;
                        for (S32 f = 0; f < volume->getNumVolumeFaces(); ++f)
                        {
                            count += static_cast<U32>(llmax(volume->getVolumeFace(f).mNumVertices, 0));
                        }
                        put(volumes, &count, sizeof(count));
                        for (S32 f = 0; f < volume->getNumVolumeFaces(); ++f)
                        {
                            const LLVolumeFace& face = volume->getVolumeFace(f);
                            for (S32 v = 0; v < face.mNumVertices; ++v)
                            {
                                put(volumes, face.mPositions[v].getF32ptr(), sizeof(F32) * 3);
                            }
                        }
                        found = volume_index.emplace(volume, static_cast<S32>(volume_count++)).first;
                    }
                    record.volume = found->second;
                }

                objects.push_back(record);
                sObjects[record.key] = object;
            }
        }

        header.object_count = static_cast<U32>(objects.size());
        header.volume_count = volume_count;

        Event event;
        event.type = CF_EVENT_RECT_SELECT;
        event.data.reserve(sizeof(header) + objects.size() * sizeof(cf_rect_select_object) + volumes.size());
        put(event.data, &header, sizeof(header));
        if (!objects.empty())
        {
            put(event.data, objects.data(), objects.size() * sizeof(cf_rect_select_object));
        }
        if (!volumes.empty())
        {
            put(event.data, volumes.data(), volumes.size());
        }
        events().push(std::move(event));
    }

    LLViewerObject* objectOf(const LLSD& key)
    {
        auto found = sObjects.find(parseKey(key));
        if (found == sObjects.end() || found->second.isNull() || found->second->isDead())
        {
            return nullptr;
        }
        return found->second;
    }
}

U32 begin(LLToolSelectRect* tool, S32 x, S32 y)
{
    sTool = tool;
    sEnded = false;
    sObjects.clear();
    ++sSerial;
    LLSD message;
    message["kind"] = "rect_begin";
    message["serial"] = static_cast<LLSD::Integer>(sSerial);
    message["x"] = x;
    message["y"] = y;
    cf::uimodel::publish(CHANNEL, message);
    return sSerial;
}

void finish(LLToolSelectRect* tool)
{
    if (tool != sTool)
    {
        return;
    }
    if (!sEnded)
    {
        LLSD message;
        message["kind"] = "rect_cancel";
        message["serial"] = static_cast<LLSD::Integer>(sSerial);
        cf::uimodel::publish(CHANNEL, message);
    }
    sTool = nullptr;
    sEnded = false;
    sObjects.clear();
}

bool endedByRenderer(LLToolSelectRect* tool)
{
    return tool != nullptr && tool == sTool && sEnded;
}

void action(const LLSD& in)
{
    const std::string action = in["action"].asString();
    if (!current(in) || sEnded)
    {
        return;     // a drag the library already ended (rect_cancel is on its way)
    }
    if (action == "snapshot")
    {
        sendSnapshot();
    }
    else if (action == "deselect_all")
    {
        // LLToolSelectRect::handleHover(): just started rect select, and not adding to current selection
        LLSelectMgr::getInstance()->deselectAll();
    }
    else if (action == "highlight")
    {
        // handleRectangleSelection(): the shrink loop's unhighlights, then the grow loop's highlights
        const LLSD& remove = in["remove"];
        for (LLSD::array_const_iterator it = remove.beginArray(); it != remove.endArray(); ++it)
        {
            LLSelectMgr::getInstance()->unhighlightObjectOnly(objectOf(*it));
        }
        const LLSD& add = in["add"];
        for (LLSD::array_const_iterator it = add.beginArray(); it != add.endArray(); ++it)
        {
            LLSelectMgr::getInstance()->highlightObjectOnly(objectOf(*it));
        }
    }
    else if (action == "end")
    {
        sEnded = true;
        sTool->rendererEnd(in["outside_slop"].asBoolean(), static_cast<MASK>(in["mask"].asInteger()));
    }
}
}
}
