/*
 * libcrystalfrost - LLManipRotate's selection side for the renderer's rotate manipulator (port/cf_manip_model.h).
 *
 * The rings, the mouse maths (dragUnconstrained / dragConstrained, snapping) and the drawing are the renderer's
 * (libcrystalfrost/unity/Runtime/Manip/LLManipRotate.cs). What touches the selection is here, verbatim from
 * newview/llmaniprotate.cpp.
 *
 * "state" -> "rotate" (rotateState()):
 *   can_rotate             LLManipRotate::canAffectSelection() (verbatim, on the edit selection)
 *   has_first_object       mObjectSelection->getFirstMoveableObject(true) != NULL
 *   first_rotation_edit    that object's getRotationEdit() (render(): the euler angles readout)
 *   has_first_node         mObjectSelection->getFirstMoveableNode(true) != NULL
 *   first_saved_rotation   that node's mSavedRotation (getObjectAxisClosestToMouse, dragConstrained)
 *   first_render_rotation  that node's object's getRenderRotation() (renderSnapGuides)
 *   rotation_step          gSavedSettings "RotationStep" (dragConstrained)
 *   agent_up_axis          gAgent.getUpAxis() (render(): the "sphere"'s basis)
 *
 * Actions (tool "rotate"):
 *   "begin"  {part, center}  LLManipRotate::handleMouseDownOnPart(): saveSelectedObjectTransform(SELECT_ACTION_TYPE_ROTATE),
 *            mAgentSelfAtAxis = gAgent.getAtAxis(), enableSilhouette(false). center: mRotationCenter (agent).
 *   "rotate" {rotation, center, damped}  LLManipRotate::drag()'s object loops with mRotation = rotation,
 *            mRotationCenter = center (agent) and damped = the old mSmoothRotate.
 *   "end"    {}  LLManipRotate::handleMouseUp()'s hasMouseCapture() branch.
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
#include "lldrawable.h"
#include "llmanip.h"
#include "llsdutil_math.h"
#include "llselectmgr.h"
#include "llviewercontrol.h"
#include "llviewerobject.h"
#include "llvoavatar.h"
#include "llworld.h"
#include "xform.h"

namespace cf
{
namespace manip
{
namespace
{
    LLVector3 sAgentSelfAtAxis; // mAgentSelfAtAxis: own agent uses separate rotation method

    LLVector3 vec3(const LLSD& sd)
    {
        return LLVector3((F32)sd[0].asReal(), (F32)sd[1].asReal(), (F32)sd[2].asReal());
    }

    LLQuaternion quat(const LLSD& sd)
    {
        return LLQuaternion((F32)sd[0].asReal(), (F32)sd[1].asReal(), (F32)sd[2].asReal(), (F32)sd[3].asReal());
    }

    // llmaniprotate.cpp LLManipRotate::canAffectSelection(), verbatim
    bool canRotate(LLObjectSelection* mObjectSelection)
    {
        bool can_rotate = mObjectSelection->getObjectCount() != 0;
        if (can_rotate)
        {
            struct f : public LLSelectedObjectFunctor
            {
                virtual bool apply(LLViewerObject* objectp)
                {
                    LLViewerObject *root_object = (objectp == NULL) ? NULL : objectp->getRootEdit();
                    return objectp->permMove() && !objectp->isPermanentEnforced() &&
                        ((root_object == NULL) || !root_object->isPermanentEnforced()) &&
                        (objectp->permModify() || !gSavedSettings.getBOOL("EditLinkedParts"));
                }
            } func;
            can_rotate = mObjectSelection->applyToObjects(&func);
        }
        return can_rotate;
    }

    // LLManipRotate::handleMouseDownOnPart(): what it does to the selection
    void beginRotate()
    {
        // we just started a drag, so save initial object positions
        LLSelectMgr::getInstance()->saveSelectedObjectTransform(SELECT_ACTION_TYPE_ROTATE);

        sAgentSelfAtAxis = gAgent.getAtAxis(); // no point checking if avatar was selected, just save the value

        LLSelectMgr::getInstance()->enableSilhouette(false);
    }

    // LLManipRotate::drag(): from "bool damped" to dialog_refresh_all(), verbatim. mRotation and mRotationCenter are
    // the C# manipulator's (mRotationCenter sent in the agent frame).
    void rotate(const LLQuaternion& mRotation, const LLVector3& rotation_center_agent, bool damped)
    {
        LLObjectSelectionHandle mObjectSelection = LLSelectMgr::getInstance()->getEditSelection();
        const LLVector3d mRotationCenter = gAgent.getPosGlobalFromAgent(rotation_center_agent);
        const LLVector3 mAgentSelfAtAxis = sAgentSelfAtAxis;

        bool gltf_mode = false;

        for (LLObjectSelection::iterator iter = mObjectSelection->begin();
             iter != mObjectSelection->end(); iter++)
        {
            LLSelectNode* selectNode = *iter;
            LLViewerObject* object = selectNode->getObject();
            LLViewerObject* root_object = (object == NULL) ? NULL : object->getRootEdit();

            // have permission to move and object is root of selection or individually selected
            if (object->permMove() && !object->isPermanentEnforced() &&
                ((root_object == NULL) || !root_object->isPermanentEnforced()) &&
                (object->isRootEdit() || selectNode->mIndividualSelection))
            {

                if (selectNode->mSelectedGLTFNode != -1)
                {
                    // CF-PORT-NEXT(GLTF-SCENE): LLQuaternion new_rot = selectNode->mSavedRotation * mRotation;
                    // CF-PORT-NEXT(GLTF-SCENE): object->setGLTFNodeRotationAgent(selectNode->mSelectedGLTFNode, new_rot);

                    gltf_mode = true;
                }
                else if (!gltf_mode)
                {
                    if (!object->isRootEdit())
                    {
                        // child objects should not update if parent is selected
                        LLViewerObject* editable_root = (LLViewerObject*)object->getParent();
                        if (editable_root->isSelected())
                        {
                            // we will be moved properly by our parent, so skip
                            continue;
                        }
                    }

                    LLQuaternion new_rot = selectNode->mSavedRotation * mRotation;
                    std::vector<LLVector3>& child_positions = object->mUnselectedChildrenPositions;
                    std::vector<LLQuaternion> child_rotations;
                    if (object->isRootEdit() && selectNode->mIndividualSelection)
                    {
                        object->saveUnselectedChildrenRotation(child_rotations);
                        object->saveUnselectedChildrenPosition(child_positions);
                    }

                    if (object->getParent() && object->mDrawable.notNull())
                    {
                        LLQuaternion invParentRotation = object->mDrawable->mXform.getParent()->getWorldRotation();
                        invParentRotation.transQuat();

                        object->setRotation(new_rot * invParentRotation, damped);
                        LLManip::rebuild(object);
                    }
                    else
                    {
                        object->setRotation(new_rot, damped);
                        LLVOAvatar* avatar = object->asAvatar();
                        if (avatar && avatar->isSelf()
                            && LLSelectMgr::getInstance()->mAllowSelectAvatar
                            && !object->getParent())
                        {
                            // Normal avatars use object's orienttion, but self uses
                            // separate LLCoordFrame
                            // See LVOAvatar::updateOrientation()
                            if (gAgentCamera.getFocusOnAvatar())
                            {
                                //Don't rotate camera with avatar
                                gAgentCamera.setFocusOnAvatar(false, false, false);
                            }

                            LLVector3 at_axis = mAgentSelfAtAxis;
                            at_axis *= mRotation;
                            at_axis.mV[VZ] = 0.f;
                            at_axis.normalize();
                            gAgent.resetAxes(at_axis);
                        }
                        LLManip::rebuild(object);
                    }

                    // for individually selected roots, we need to counterrotate all the children
                    if (object->isRootEdit() && selectNode->mIndividualSelection)
                    {
                        //RN: must do non-damped updates on these objects so relative rotation appears constant
                        // instead of having two competing slerps making the child objects appear to "wobble"
                        object->resetChildrenRotationAndPosition(child_rotations, child_positions);
                    }
                }
            }
        }

        // update positions
        if (!gltf_mode)
        {
            for (LLObjectSelection::iterator iter = mObjectSelection->begin();
                iter != mObjectSelection->end(); iter++)
            {
                LLSelectNode* selectNode = *iter;
                LLViewerObject* object = selectNode->getObject();
                LLViewerObject* root_object = (object == NULL) ? NULL : object->getRootEdit();


                // to avoid cumulative position changes we calculate the objects new position using its saved position
                if (object && object->permMove() && !object->isPermanentEnforced() &&
                    ((root_object == NULL) || !root_object->isPermanentEnforced()))
                {
                    LLVector3 center = gAgent.getPosAgentFromGlobal(mRotationCenter);

                    LLVector3 old_position;
                    LLVector3 new_position;

                    if (selectNode->mSelectedGLTFNode != -1)
                    {

                    }
                    else
                    {
                        if (object->isAttachment() && object->mDrawable.notNull())
                        {
                            // need to work in drawable space to handle selected items from multiple attachments
                            // (which have no shared frame of reference other than their render positions)
                            LLXform* parent_xform = object->mDrawable->getXform()->getParent();
                            new_position = (selectNode->mSavedPositionLocal * parent_xform->getWorldRotation()) + parent_xform->getWorldPosition();
                            old_position = (object->getPosition() * parent_xform->getWorldRotation()) + parent_xform->getWorldPosition();//object->getRenderPosition();
                        }
                        else
                        {
                            new_position = gAgent.getPosAgentFromGlobal(selectNode->mSavedPositionGlobal);
                            old_position = object->getPositionAgent();
                        }

                        new_position = (new_position - center) * mRotation;     // new relative rotated position
                        new_position += center;

                        if (object->isRootEdit() && !object->isAttachment())
                        {
                            LLVector3d new_pos_global = gAgent.getPosGlobalFromAgent(new_position);
                            new_pos_global = LLWorld::getInstance()->clipToVisibleRegions(selectNode->mSavedPositionGlobal, new_pos_global);
                            new_position = gAgent.getPosAgentFromGlobal(new_pos_global);
                        }

                        // for individually selected child objects
                        if (!object->isRootEdit() && selectNode->mIndividualSelection)
                        {
                            LLViewerObject* parentp = (LLViewerObject*)object->getParent();
                            if (!parentp->isSelected())
                            {
                                if (object->isAttachment() && object->mDrawable.notNull())
                                {
                                    // find position relative to render position of parent
                                    object->setPosition((new_position - parentp->getRenderPosition()) * ~parentp->getRenderRotation());
                                    LLManip::rebuild(object);
                                }
                                else
                                {
                                    object->setPositionParent((new_position - parentp->getPositionAgent()) * ~parentp->getRotationRegion());
                                    LLManip::rebuild(object);
                                }
                            }
                        }
                        else if (object->isRootEdit())
                        {
                            if (object->isAttachment() && object->mDrawable.notNull())
                            {
                                LLXform* parent_xform = object->mDrawable->getXform()->getParent();
                                object->setPosition((new_position - parent_xform->getWorldPosition()) * ~parent_xform->getWorldRotation());
                                LLManip::rebuild(object);
                            }
                            else
                            {
                                object->setPositionAgent(new_position);
                                LLManip::rebuild(object);
                            }
                        }

                        // for individually selected roots, we need to counter-translate all unselected children
                        if (object->isRootEdit() && selectNode->mIndividualSelection)
                        {
                            // only offset by parent's translation as we've already countered parent's rotation
                            LLManip::rebuild(object);
                            object->resetChildrenPosition(old_position - new_position);
                        }
                    }
                }
            }
        }

        // store changes to override updates
        for (LLObjectSelection::iterator iter = LLSelectMgr::getInstance()->getSelection()->begin();
             iter != LLSelectMgr::getInstance()->getSelection()->end(); iter++)
        {
            LLSelectNode* selectNode = *iter;
            LLViewerObject*cur = selectNode->getObject();
            LLViewerObject *root_object = (cur == NULL) ? NULL : cur->getRootEdit();

            if( cur->permModify() && cur->permMove() && !cur->isPermanentEnforced() &&
                ((root_object == NULL) || !root_object->isPermanentEnforced()) &&
                (!cur->isAvatar() || LLSelectMgr::getInstance()->mAllowSelectAvatar))
            {
               selectNode->mLastRotation = cur->getRotation();
               selectNode->mLastPositionLocal = cur->getPosition();
            }
        }

        LLSelectMgr::getInstance()->updateSelectionCenter();

        // RN: just clear focus so camera doesn't follow spurious object updates
        gAgentCamera.clearFocusObject();
        dialog_refresh_all();
    }

    // LLManipRotate::handleMouseUp(): the hasMouseCapture() branch, verbatim (mManipPart is the renderer's)
    void endRotate()
    {
        LLObjectSelectionHandle mObjectSelection = LLSelectMgr::getInstance()->getEditSelection();
        for (LLObjectSelection::iterator iter = mObjectSelection->begin();
         iter != mObjectSelection->end(); iter++)
        {
            LLSelectNode* selectNode = *iter;
            LLViewerObject* object = selectNode->getObject();
            LLViewerObject* root_object = (object == NULL) ? NULL : object->getRootEdit();

            // have permission to move and object is root of selection or individually selected
            if (object->permMove() && !object->isPermanentEnforced() &&
                ((root_object == NULL) || !root_object->isPermanentEnforced()) &&
                (object->isRootEdit() || selectNode->mIndividualSelection))
            {
                object->mUnselectedChildrenPositions.clear() ;
            }
        }

        // Might have missed last update due to timing.
        LLSelectMgr::getInstance()->sendMultipleUpdate( UPD_ROTATION | UPD_POSITION );
        LLSelectMgr::getInstance()->enableSilhouette(true);
        //gAgent.setObjectTracking(gSavedSettings.getBOOL("TrackFocusObject"));

        LLSelectMgr::getInstance()->updateSelectionCenter();
        LLSelectMgr::getInstance()->saveSelectedObjectTransform(SELECT_ACTION_TYPE_PICK);
    }
}

LLSD rotateState()
{
    LLSD out = LLSD::emptyMap();
    LLObjectSelectionHandle selection = LLSelectMgr::getInstance()->getEditSelection();
    if (selection.isNull())
    {
        return out;
    }
    out["can_rotate"] = canRotate(selection);

    LLViewerObject* first_object = selection->getFirstMoveableObject(true);
    out["has_first_object"] = first_object != NULL;
    if (first_object)
    {
        out["first_rotation_edit"] = ll_sd_from_quaternion(first_object->getRotationEdit());
    }

    LLSelectNode* first_node = selection->getFirstMoveableNode(true);
    out["has_first_node"] = first_node != NULL;
    if (first_node)
    {
        out["first_saved_rotation"] = ll_sd_from_quaternion(first_node->mSavedRotation);
        if (first_node->getObject())
        {
            out["first_render_rotation"] = ll_sd_from_quaternion(first_node->getObject()->getRenderRotation());
        }
    }

    out["rotation_step"] = gSavedSettings.getF32("RotationStep");
    out["agent_up_axis"] = ll_sd_from_vector3(gAgent.getUpAxis());
    return out;
}

void rotateAction(const LLSD& in)
{
    const std::string action = in["action"].asString();
    if (action == "begin")
    {
        beginRotate();
    }
    else if (action == "rotate")
    {
        rotate(quat(in["rotation"]), vec3(in["center"]), in["damped"].asBoolean());
    }
    else if (action == "end")
    {
        endRotate();
    }
}
}
}
