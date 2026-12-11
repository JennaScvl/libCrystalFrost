/*
 * libcrystalfrost - LLManipScale's selection side for the renderer's scale manipulator (port/cf_manip_model.h).
 *
 * The C# LLManipScale (unity/Runtime/Manip/LLManipScale.cs) does the camera, mouse and drawing: picking the
 * handles, the mouse -> box geometry of dragCorner / dragFace (snapping included), the snap guides. What touches
 * the selection is here, verbatim from llmanipscale.cpp. The cut in each drag is where the geometry is complete:
 *   dragCorner: C# computes scale_factor up to (not including) "find max and min scale factors that will make
 *               biggest object hit max absolute scale ..."; that per-object clamp and the root / child loops are here.
 *   dragFace:   C# computes stretchFace()'s arguments; stretchFace() runs here.
 *   drag():     its "store changes to override updates" loop, updateSelectionCenter and clearFocusObject run here
 *               after either, followed by handleHover's adjustTexturesByScale(false, ...).
 * LLManipScale::getUniform() is ScaleUniform ^ mInvertUniform; the middle-mouse invert (<FS:Zi>) lives in C#, so
 * every action that depends on it carries "uniform" (the library's own LLManipScale::mInvertUniform is unused).
 *
 * Actions ({"tool":"scale", "action": ...}):
 *   "begin"  {part, uniform}  handleMouseDownOnPart: enableSilhouette(false), saveSelectedObjectTransform(SCALE)
 *   "corner" {scale_factor, uniform, drag_center (agent: mDragStartCenterGlobal), drag_far (agent:
 *            mDragFarHitGlobal)}  dragCorner's per-object clamp and object loops, then drag()'s tail
 *   "face"   {drag_start (agent), drag_delta (agent), drag_start_center (agent: mDragStartCenterGlobal), uniform}
 *            stretchFace(), then drag()'s tail
 *   "end"    {part}  handleMouseUp: sendUpdates(true, true, corner), adjustTexturesByScale(true, stretch),
 *            enableSilhouette(true), sendMultipleUpdate(mLastUpdateFlags), saveSelectedObjectTransform(PICK)
 *
 * "scale" in "state":
 *   can_scale       LLManipScale::canAffectSelection(), verbatim
 *   max_prim_scale  get_default_max_prim_scale() (what partToMaxScale / partToMinScale use)
 *   min_prim_scale  LLWorld::getRegionMinPrimScale()
 *
 * Everything here runs on the library's thread.
 *
 * This library is derived from the Firestorm viewer and is licensed under
 * the GNU Lesser General Public License, version 2.1.
 */
#include "llviewerprecompiledheaders.h"

#include "cf_manip_model.h"

#include "llagent.h"
#include "llagentcamera.h"
#include "llbbox.h"
#include "lldrawable.h"
#include "llmanip.h"
#include "llmanipscale.h"
#include "llselectmgr.h"
#include "llviewercontrol.h"
#include "llviewerobject.h"
#include "llviewerwindow.h"
#include "llworld.h"
#include "xform.h"

namespace cf
{
namespace manip
{
namespace
{
    bool sUniform = false;          // LLManipScale::getUniform() as the C# side had it for the current action
    U32 sLastUpdateFlags = 0;       // LLManipScale::mLastUpdateFlags
    bool sSendUpdateOnMouseUp = false;

    LLVector3 vec3(const LLSD& sd)
    {
        return LLVector3((F32)sd[0].asReal(), (F32)sd[1].asReal(), (F32)sd[2].asReal());
    }

    bool getUniform()
    {
        return sUniform;
    }

    void rebuild(LLViewerObject* vobj)
    {
        LLManip::rebuild(vobj);
    }

    // llmanipscale.cpp LLManipScale::canAffectSelection(), verbatim
    bool canScale(LLObjectSelection* mObjectSelection)
    {
        // An selection is scalable if you are allowed to both edit and move
        // everything in it, and it does not have any sitting agents
        bool can_scale = mObjectSelection->getObjectCount() != 0;
        if (can_scale)
        {
            struct f : public LLSelectedObjectFunctor
            {
                virtual bool apply(LLViewerObject* objectp)
                {
                    LLViewerObject *root_object = (objectp == NULL) ? NULL : objectp->getRootEdit();
                    return objectp->permModify() && objectp->permMove() && !objectp->isPermanentEnforced() &&
                        (root_object == NULL || (!root_object->isPermanentEnforced() && !root_object->isSeat())) &&
                        !objectp->isSeat();
                }
            } func;
            can_scale = mObjectSelection->applyToObjects(&func);
        }
        return can_scale;
    }

    // LLManipScale::nearestAxis(), verbatim
    LLVector3 nearestAxis( const LLVector3& v )
    {
        // Note: yes, this is a slow but easy implementation
        // assumes v is normalized

        F32 coords[][3] =
            {
                { 1.f, 0.f, 0.f },
                { 0.f, 1.f, 0.f },
                { 0.f, 0.f, 1.f },
                {-1.f, 0.f, 0.f },
                { 0.f,-1.f, 0.f },
                { 0.f, 0.f,-1.f }
            };

        F32 cosine[6];
        cosine[0] = v * LLVector3( coords[0] );
        cosine[1] = v * LLVector3( coords[1] );
        cosine[2] = v * LLVector3( coords[2] );
        cosine[3] = -cosine[0];
        cosine[4] = -cosine[1];
        cosine[5] = -cosine[2];

        F32 greatest_cos = cosine[0];
        S32 greatest_index = 0;
        for( S32 i=1; i<6; i++ )
        {
            if( greatest_cos < cosine[i] )
            {
                greatest_cos = cosine[i];
                greatest_index = i;
            }
        }

// <FS:Ansariel> [AVX Optimization]
        //return LLVector3( coords[greatest_index] );
        return LLVector3(coords[greatest_index][0], coords[greatest_index][1], coords[greatest_index][2]);
// </FS:Ansariel> [AVX Optimization]
    }

    // LLManipScale::handleMouseDownOnPart(): what it does to the selection
    void beginScale()
    {
        LLSelectMgr::getInstance()->enableSilhouette(false);

        // we just started a drag, so save initial object positions, orientations, and scales
        LLSelectMgr::getInstance()->saveSelectedObjectTransform(SELECT_ACTION_TYPE_SCALE);
    }

    // LLManipScale::dragCorner(), from "find max and min scale factors" to the end, verbatim. scale_factor is the
    // C# side's (snapped or not); drag_center / drag_far are mDragStartCenterGlobal / mDragFarHitGlobal (agent).
    void dragCorner(F32 scale_factor, const LLVector3& drag_center_agent, const LLVector3& drag_far_agent)
    {
        LLObjectSelectionHandle mObjectSelection = LLSelectMgr::getInstance()->getEditSelection();
        LLVector3d mDragStartCenterGlobal = gAgent.getPosGlobalFromAgent(drag_center_agent);
        LLVector3d mDragFarHitGlobal = gAgent.getPosGlobalFromAgent(drag_far_agent);
        bool uniform = getUniform();

// <AW: opensim-limits>
//  F32 max_scale_factor = get_default_max_prim_scale() / MIN_PRIM_SCALE;
//  F32 min_scale_factor = MIN_PRIM_SCALE / get_default_max_prim_scale();
        F32 max_scale_factor = LLWorld::getInstance()->getRegionMaxPrimScale() / LLWorld::getInstance()->getRegionMinPrimScale();
        F32 min_scale_factor = LLWorld::getInstance()->getRegionMinPrimScale() / LLWorld::getInstance()->getRegionMaxPrimScale();
// </AW: opensim-limits>

        // find max and min scale factors that will make biggest object hit max absolute scale and smallest object hit min absolute scale
        for (LLObjectSelection::iterator iter = mObjectSelection->begin();
             iter != mObjectSelection->end(); iter++)
        {
            LLSelectNode* selectNode = *iter;
            LLViewerObject* cur = selectNode->getObject();
            LLViewerObject *root_object = (cur == NULL) ? NULL : cur->getRootEdit();
            if(  cur->permModify() && cur->permMove() && !cur->isPermanentEnforced() &&
                ((root_object == NULL) || !root_object->isPermanentEnforced()) &&
                !cur->isAvatar() )
            {
                const LLVector3& scale = selectNode->mSavedScale;

                F32 cur_max_scale_factor = llmin( get_default_max_prim_scale(LLPickInfo::isFlora(cur)) / scale.mV[VX], get_default_max_prim_scale(LLPickInfo::isFlora(cur)) / scale.mV[VY], get_default_max_prim_scale(LLPickInfo::isFlora(cur)) / scale.mV[VZ] );
                max_scale_factor = llmin( max_scale_factor, cur_max_scale_factor );
// <AW: opensim-limits>
//          F32 cur_min_scale_factor = llmax( MIN_PRIM_SCALE / scale.mV[VX], MIN_PRIM_SCALE / scale.mV[VY], MIN_PRIM_SCALE / scale.mV[VZ] );
                F32 cur_min_scale_factor = llmax( LLWorld::getInstance()->getRegionMinPrimScale() / scale.mV[VX], LLWorld::getInstance()->getRegionMinPrimScale() / scale.mV[VY], LLWorld::getInstance()->getRegionMinPrimScale() / scale.mV[VZ] );
// </AW: opensim-limits>
                min_scale_factor = llmax( min_scale_factor, cur_min_scale_factor );
            }
        }

        scale_factor = llclamp( scale_factor, min_scale_factor, max_scale_factor );

        LLVector3d drag_global = uniform ? mDragStartCenterGlobal : mDragFarHitGlobal;

        // do the root objects i.e. (true == cur->isRootEdit())
        for (LLObjectSelection::iterator iter = mObjectSelection->begin();
             iter != mObjectSelection->end(); iter++)
        {
            LLSelectNode* selectNode = *iter;
            LLViewerObject* cur = selectNode->getObject();
            LLViewerObject *root_object = (cur == NULL) ? NULL : cur->getRootEdit();
            if( cur->permModify() && cur->permMove() && !cur->isPermanentEnforced() &&
                ((root_object == NULL) || !root_object->isPermanentEnforced()) &&
                !cur->isAvatar() && cur->isRootEdit() )
            {
                const LLVector3& scale = selectNode->mSavedScale;
                cur->setScale( scale_factor * scale );

                LLVector3 delta_pos;
                LLVector3 original_pos = cur->getPositionEdit();
                LLVector3d new_pos_global = drag_global + (selectNode->mSavedPositionGlobal - drag_global) * scale_factor;
                if (!cur->isAttachment())
                {
                    new_pos_global = LLWorld::getInstance()->clipToVisibleRegions(selectNode->mSavedPositionGlobal, new_pos_global);
                }
                cur->setPositionAbsoluteGlobal( new_pos_global );
                rebuild(cur);

                delta_pos = cur->getPositionEdit() - original_pos;

                if (selectNode->mIndividualSelection)
                {
                    // counter-translate child objects if we are moving the root as an individual
                    LLViewerObject::const_child_list_t& child_list = cur->getChildren();
                    for (LLViewerObject::child_list_t::const_iterator iter = child_list.begin();
                         iter != child_list.end(); iter++)
                    {
                        LLViewerObject* childp = *iter;

                        if (cur->isAttachment())
                        {
                            LLVector3 child_pos = childp->getPosition() - (delta_pos * ~cur->getRotationEdit());
                            childp->setPosition(child_pos);
                        }
                        else
                        {
                            LLVector3d child_pos_delta(delta_pos);
                            // RN: this updates drawable position instantly
                            childp->setPositionAbsoluteGlobal(childp->getPositionGlobal() - child_pos_delta);
                        }
                        rebuild(childp);
                    }
                }
            }
        }
        // do the child objects i.e. (false == cur->isRootEdit())
        for (LLObjectSelection::iterator iter = mObjectSelection->begin();
             iter != mObjectSelection->end(); iter++)
        {
            LLSelectNode* selectNode = *iter;
            LLViewerObject*cur = selectNode->getObject();
            LLViewerObject *root_object = (cur == NULL) ? NULL : cur->getRootEdit();
            if( cur->permModify() && cur->permMove() && !cur->isPermanentEnforced() &&
                ((root_object == NULL) || !root_object->isPermanentEnforced()) &&
                !cur->isAvatar() && !cur->isRootEdit() )
            {
                const LLVector3& scale = selectNode->mSavedScale;
                cur->setScale( scale_factor * scale, false );

                if (!selectNode->mIndividualSelection)
                {
                    cur->setPosition(selectNode->mSavedPositionLocal * scale_factor);
                }

                rebuild(cur);
            }
        }
    }

    // LLManipScale::stretchFace(), verbatim (mDragStartCenterGlobal arrives as drag_start_center_agent)
    // Rescales in a single dimension.  Either uniform (standard) or one-sided (scale plus translation)
    // depending on mUniform.  Handles multiple selection and objects that are not aligned to the bounding box.
    void stretchFace( const LLVector3& drag_start_agent, const LLVector3& drag_delta_agent, const LLVector3& drag_start_center_agent )
    {
        LLObjectSelectionHandle mObjectSelection = LLSelectMgr::getInstance()->getEditSelection();

        for (LLObjectSelection::iterator iter = mObjectSelection->begin();
             iter != mObjectSelection->end(); iter++)
        {
            LLSelectNode* selectNode = *iter;
            LLViewerObject*cur = selectNode->getObject();
            LLViewerObject *root_object = (cur == NULL) ? NULL : cur->getRootEdit();
            if( cur->permModify() && cur->permMove() && !cur->isPermanentEnforced() &&
                ((root_object == NULL) || !root_object->isPermanentEnforced()) &&
                !cur->isAvatar() )
            {
                LLBBox cur_bbox         = cur->getBoundingBoxAgent();
                LLVector3 start_local   = cur_bbox.agentToLocal( drag_start_agent );
                LLVector3 end_local     = cur_bbox.agentToLocal( drag_start_agent + drag_delta_agent);
                LLVector3 start_center_local = cur_bbox.agentToLocal( drag_start_center_agent );
                LLVector3 axis          = nearestAxis( start_local - start_center_local );
                S32 axis_index          = axis.mV[0] ? 0 : (axis.mV[1] ? 1 : 2 );

                LLVector3 delta_local   = end_local - start_local;
                F32 delta_local_mag     = delta_local.length();
                LLVector3 dir_local;
                if (delta_local_mag == 0.f)
                {
                    dir_local = axis;
                }
                else
                {
                    dir_local = delta_local / delta_local_mag; // normalized delta_local
                }

                F32 denom = axis * dir_local;
                F32 desired_delta_size  = is_approx_zero(denom) ? 0.f : (delta_local_mag / denom);  // in meters
// <AW: opensim-limits>
//          F32 desired_scale       = llclamp(selectNode->mSavedScale.mV[axis_index] + desired_delta_size, MIN_PRIM_SCALE, get_default_max_prim_scale(LLPickInfo::isFlora(cur)));
                F32 desired_scale       = llclamp(selectNode->mSavedScale.mV[axis_index] + desired_delta_size, LLWorld::getInstance()->getRegionMinPrimScale(), get_default_max_prim_scale(LLPickInfo::isFlora(cur)));
// </AW: opensim-limits>
                // propagate scale constraint back to position offset
                desired_delta_size      = desired_scale - selectNode->mSavedScale.mV[axis_index]; // propagate constraint back to position

                LLVector3 scale         = cur->getScale();
                scale.mV[axis_index]    = desired_scale;
                cur->setScale(scale, false);
                rebuild(cur);
                LLVector3 delta_pos;
                if( !getUniform() )
                {
                    LLVector3 delta_pos_local = axis * (0.5f * desired_delta_size);
                    LLVector3d delta_pos_global;
                    delta_pos_global.set(cur_bbox.localToAgent( delta_pos_local ) - cur_bbox.getCenterAgent());
                    LLVector3 cur_pos = cur->getPositionEdit();

                    if (cur->isRootEdit() && !cur->isAttachment())
                    {
                        LLVector3d new_pos_global = LLWorld::getInstance()->clipToVisibleRegions(selectNode->mSavedPositionGlobal, selectNode->mSavedPositionGlobal + delta_pos_global);
                        cur->setPositionGlobal( new_pos_global );
                    }
                    else
                    {
                        LLXform* parent_xform = cur->mDrawable->getXform()->getParent();
                        LLVector3 new_pos_local;
                        // this works in attachment point space using world space delta
                        if (parent_xform)
                        {
                            new_pos_local = selectNode->mSavedPositionLocal + (LLVector3(delta_pos_global) * ~parent_xform->getWorldRotation());
                        }
                        else
                        {
                            new_pos_local = selectNode->mSavedPositionLocal + LLVector3(delta_pos_global);
                        }
                        cur->setPosition(new_pos_local);
                    }
                    delta_pos = cur->getPositionEdit() - cur_pos;
                }
                if (cur->isRootEdit() && selectNode->mIndividualSelection)
                {
                    // counter-translate child objects if we are moving the root as an individual
                    LLViewerObject::const_child_list_t& child_list = cur->getChildren();
                    for (LLViewerObject::child_list_t::const_iterator iter = child_list.begin();
                         iter != child_list.end(); iter++)
                    {
                        LLViewerObject* childp = *iter;
                        if (!getUniform())
                        {
                            LLVector3 child_pos = childp->getPosition() - (delta_pos * ~cur->getRotationEdit());
                            childp->setPosition(child_pos);
                            rebuild(childp);
                        }
                    }
                }
            }
        }
    }

    // LLManipScale::drag(): after dragFace / dragCorner, verbatim; then handleHover's texture patch-up
    void afterDrag()
    {
        // store changes to override updates
        for (LLObjectSelection::iterator iter = LLSelectMgr::getInstance()->getSelection()->begin();
             iter != LLSelectMgr::getInstance()->getSelection()->end(); iter++)
        {
            LLSelectNode* selectNode = *iter;
            LLViewerObject*cur = selectNode->getObject();
            LLViewerObject *root_object = (cur == NULL) ? NULL : cur->getRootEdit();
            if( cur->permModify() && cur->permMove() && !cur->isPermanentEnforced() &&
                ((root_object == NULL) || !root_object->isPermanentEnforced()) &&
                !cur->isAvatar())
            {
                selectNode->mLastScale = cur->getScale();
                selectNode->mLastPositionLocal = cur->getPosition();
            }
        }

        LLSelectMgr::getInstance()->updateSelectionCenter();
        gAgentCamera.clearFocusObject();

        // LLManipScale::handleHover(): Patch up textures, if possible.
        LLSelectMgr::getInstance()->adjustTexturesByScale(false, LLManipScale::getStretchTextures());
    }

    // LLManipScale::sendUpdates(), verbatim
    void sendUpdates( bool send_position_update, bool send_scale_update, bool corner )
    {
        // Throttle updates to 10 per second.
        static LLTimer  update_timer;
        F32 elapsed_time = update_timer.getElapsedTimeF32();
        const F32 UPDATE_DELAY = 0.1f;                      //  min time between transmitted updates

        if( send_scale_update || send_position_update )
        {
            U32 update_flags = UPD_NONE;
            if (send_position_update)   update_flags |= UPD_POSITION;
            if (send_scale_update)      update_flags |= UPD_SCALE;

//      bool send_type = SEND_INDIVIDUALS;
            if (corner)
            {
                update_flags |= UPD_UNIFORM;
            }
            // keep this up to date for sendonmouseup
            sLastUpdateFlags = update_flags;

            // enforce minimum update delay and don't stream updates on sub-object selections
            if( elapsed_time > UPDATE_DELAY && !gSavedSettings.getBOOL("EditLinkedParts") )
            {
                LLSelectMgr::getInstance()->sendMultipleUpdate( update_flags );
                update_timer.reset();
                sSendUpdateOnMouseUp = false;
            }
            else
            {
                sSendUpdateOnMouseUp = true;
            }
            dialog_refresh_all();
        }
    }

    // LLManipScale::handleMouseUp(): inside "if( hasMouseCapture() )", verbatim (mManipPart = the drag's part)
    void endScale(S32 mManipPart)
    {
        if( (LLManip::LL_FACE_MIN <= (S32)mManipPart)
            && ((S32)mManipPart <= LLManip::LL_FACE_MAX) )
        {
            sendUpdates(true,true,false);
        }
        else
        if( (LLManip::LL_CORNER_MIN <= (S32)mManipPart)
            && ((S32)mManipPart <= LLManip::LL_CORNER_MAX) )
        {
            sendUpdates(true,true,true);
        }

        //send texture update
        LLSelectMgr::getInstance()->adjustTexturesByScale(true, LLManipScale::getStretchTextures());

        LLSelectMgr::getInstance()->enableSilhouette(true);

        // Might have missed last update due to UPDATE_DELAY timing
        LLSelectMgr::getInstance()->sendMultipleUpdate( sLastUpdateFlags );

        //gAgent.setObjectTracking(gSavedSettings.getBOOL("TrackFocusObject"));
        LLSelectMgr::getInstance()->saveSelectedObjectTransform(SELECT_ACTION_TYPE_PICK);
    }
}

LLSD scaleState()
{
    LLSD s = LLSD::emptyMap();
    LLObjectSelectionHandle selection = LLSelectMgr::getInstance()->getEditSelection();
    s["can_scale"] = canScale(selection);
    s["max_prim_scale"] = get_default_max_prim_scale();
    s["min_prim_scale"] = LLWorld::getInstance()->getRegionMinPrimScale();
    return s;
}

void scaleAction(const LLSD& in)
{
    const std::string action = in["action"].asString();
    if (in.has("uniform"))
    {
        sUniform = in["uniform"].asBoolean();
    }
    if (action == "begin")
    {
        beginScale();
    }
    else if (action == "corner")
    {
        dragCorner((F32)in["scale_factor"].asReal(), vec3(in["drag_center"]), vec3(in["drag_far"]));
        afterDrag();
    }
    else if (action == "face")
    {
        stretchFace(vec3(in["drag_start"]), vec3(in["drag_delta"]), vec3(in["drag_start_center"]));
        afterDrag();
    }
    else if (action == "end")
    {
        endScale(in["part"].asInteger());
    }
}
}
}
