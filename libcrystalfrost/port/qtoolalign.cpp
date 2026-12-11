/**
 * @file lltoolface.cpp
 * @brief A tool to align objects
 */

#include "llviewerprecompiledheaders.h"

// File includes
#include "qtoolalign.h"

// Library includes
#include "v3math.h"

// Viewer includes
#include "llagentcamera.h"
// CF-PORT-NEXT(MANIP): #include "llbox.h", "llcylinder.h" (GL: the bounding box and the arrow cones)
#include "llselectmgr.h"
#include "llviewercamera.h"
#include "llviewercontrol.h"
#include "llviewerobject.h"
#include "llviewerwindow.h"

constexpr F32 MANIPULATOR_SIZE = 5.0f;
constexpr F32 MANIPULATOR_SELECT_SIZE = 20.0f;

QToolAlign::QToolAlign()
:   LLTool(std::string("Align")),
    // libcrystalfrost: Firestorm leaves these uninitialized until the first hover (findSelectedManipulator()); a click
    // that arrives before any hover would read them
    mManipulatorSize(0.f),
    mHighlightedAxis(-1),
    mHighlightedDirection(0.f),
    mForce(false)
{
}

bool QToolAlign::handleMouseDown(S32 x, S32 y, MASK mask)
{
    if (mHighlightedAxis != -1)
    {
        align();
    }
    else
    {
        gViewerWindow->pickAsync(x, y, mask, pickCallback);
    }

    return true;
}

void QToolAlign::pickCallback(const LLPickInfo& pick_info)
{
    LLSelectMgr* select_mgr = LLSelectMgr::getInstance();
    LLViewerObject* object = pick_info.getObject();

    if (object)
    {
        if (object->isAvatar())
        {
            return;
        }

        if (pick_info.mKeyMask & MASK_SHIFT)
        {
            // If object not selected, select it
            if (!object->isSelected())
            {
                select_mgr->selectObjectAndFamily(object);
            }
            else
            {
                select_mgr->deselectObjectAndFamily(object);
            }
        }
        else
        {
            select_mgr->deselectAll();
            select_mgr->selectObjectAndFamily(object);
        }
    }
    else
    {
        if (pick_info.mKeyMask != MASK_SHIFT)
        {
            select_mgr->deselectAll();
        }
    }

    select_mgr->promoteSelectionToRoot();
}

void QToolAlign::handleSelect()
{
    // no parts, please

    LL_WARNS("ToolAlign") << "in select" << LL_ENDL;
    LLSelectMgr::getInstance()->promoteSelectionToRoot();
}

void QToolAlign::handleDeselect()
{
}

bool QToolAlign::findSelectedManipulator(S32 x, S32 y)
{
    mHighlightedAxis = -1;
    mHighlightedDirection = 0;

    // CF-PORT-NEXT(MANIP): the six arrow handles (the gizmo session draws and picks them). Firestorm projects each
    // handle's center through the camera's model view / projection (or the HUD transform) and highlights the one
    // within MANIPULATOR_SELECT_SIZE pixels of the mouse; the library's LLViewerCamera has no projection
    // (seams/llviewercamera.h), so no handle is ever highlighted and a click selects (pickCallback) as Firestorm
    // does when the mouse is over no handle.
    // CF-PORT-NEXT(MANIP): LLViewerCamera* camera = LLViewerCamera::getInstance();

    // CF-PORT-NEXT(MANIP): LLMatrix4 transform;
    // CF-PORT-NEXT(MANIP): if (LLSelectMgr::getInstance()->getSelection()->getSelectType() == SELECT_TYPE_HUD)
    // CF-PORT-NEXT(MANIP): {
    // CF-PORT-NEXT(MANIP):     LLVector4 translation(mBBox.getCenterAgent());
    // CF-PORT-NEXT(MANIP):     transform.initRotTrans(mBBox.getRotation(), translation);
    // CF-PORT-NEXT(MANIP):     LLMatrix4 cfr(OGL_TO_CFR_ROTATION);
    // CF-PORT-NEXT(MANIP):     transform *= cfr;
    // CF-PORT-NEXT(MANIP):     LLMatrix4 window_scale;
    // CF-PORT-NEXT(MANIP):     F32 zoom_level = 2.f * gAgentCamera.mHUDCurZoom;
    // CF-PORT-NEXT(MANIP):     window_scale.initAll(LLVector3(zoom_level / camera->getAspect(), zoom_level, 0.f),
    // CF-PORT-NEXT(MANIP):                          LLQuaternion::DEFAULT,
    // CF-PORT-NEXT(MANIP):                          LLVector3::zero);
    // CF-PORT-NEXT(MANIP):     transform *= window_scale;
    // CF-PORT-NEXT(MANIP): }
    // CF-PORT-NEXT(MANIP): else
    // CF-PORT-NEXT(MANIP): {
    // CF-PORT-NEXT(MANIP):     transform.initAll(LLVector3(1.f, 1.f, 1.f), mBBox.getRotation(), mBBox.getCenterAgent());

    // CF-PORT-NEXT(MANIP):     LLMatrix4 projection_matrix = camera->getProjection();
    // CF-PORT-NEXT(MANIP):     LLMatrix4 model_matrix = camera->getModelview();

    // CF-PORT-NEXT(MANIP):     transform *= model_matrix;
    // CF-PORT-NEXT(MANIP):     transform *= projection_matrix;
    // CF-PORT-NEXT(MANIP): }


    // CF-PORT-NEXT(MANIP): LLRect world_view_rect = gViewerWindow->getWorldViewRectScaled();
    // CF-PORT-NEXT(MANIP): F32 half_width = (F32)world_view_rect.getWidth() / 2.f;
    // CF-PORT-NEXT(MANIP): F32 half_height = (F32)world_view_rect.getHeight() / 2.f;
    // CF-PORT-NEXT(MANIP): LLVector2 manip2d;
    // CF-PORT-NEXT(MANIP): LLVector2 mousePos((F32)x - half_width, (F32)y - half_height);
    // CF-PORT-NEXT(MANIP): LLVector2 delta;

    // CF-PORT-NEXT(MANIP): LLVector3 bbox_scale = mBBox.getMaxLocal() - mBBox.getMinLocal();

    // CF-PORT-NEXT(MANIP): for (S32 axis = VX; axis <= VZ; axis++)
    // CF-PORT-NEXT(MANIP): {
    // CF-PORT-NEXT(MANIP):     for (F32 direction = -1.0f; direction <= 1.0f; direction += 2.0f)
    // CF-PORT-NEXT(MANIP):     {
    // CF-PORT-NEXT(MANIP):         LLVector3 axis_vector = LLVector3(0.f, 0.f, 0.f);
    // CF-PORT-NEXT(MANIP):         axis_vector.mV[axis] = direction * bbox_scale.mV[axis] / 2.0f;

    // CF-PORT-NEXT(MANIP):         LLVector4 manipulator_center = LLVector4(axis_vector);

    // CF-PORT-NEXT(MANIP):         LLVector4 screen_center = manipulator_center * transform;
    // CF-PORT-NEXT(MANIP):         screen_center /= screen_center.mV[VW];

    // CF-PORT-NEXT(MANIP):         manip2d.setVec(screen_center.mV[VX] * half_width, screen_center.mV[VY] * half_height);

    // CF-PORT-NEXT(MANIP):         delta = manip2d - mousePos;

    // CF-PORT-NEXT(MANIP):         if (delta.magVecSquared() < MANIPULATOR_SELECT_SIZE * MANIPULATOR_SELECT_SIZE)
    // CF-PORT-NEXT(MANIP):         {
    // CF-PORT-NEXT(MANIP):             mHighlightedAxis = axis;
    // CF-PORT-NEXT(MANIP):             mHighlightedDirection = direction;
    // CF-PORT-NEXT(MANIP):             return true;
    // CF-PORT-NEXT(MANIP):         }
    // CF-PORT-NEXT(MANIP):     }
    // CF-PORT-NEXT(MANIP): }

    return false;
}

bool QToolAlign::handleHover(S32 x, S32 y, MASK mask)
{
    if (mask & MASK_SHIFT)
    {
        mForce = false;
    }
    else
    {
        mForce = true;
    }

    gViewerWindow->setCursor(UI_CURSOR_ARROW);
    return findSelectedManipulator(x, y);
}

// CF-PORT-NEXT(MANIP): setup_transforms_bbox(), render_bbox(), render_cone_bbox(): the bounding box (gBox) and the
// arrow cones (gCone), GL (the gizmo session draws them)

// the selection bbox isn't axis aligned, so we must construct one
// should this be cached in the selection manager?  yes.
LLBBox get_selection_axis_aligned_bbox()
{
    LLSelectMgr* select_mgr = LLSelectMgr::getInstance();
    LLBBox selection_bbox = select_mgr->getBBoxOfSelection();
    LLVector3 position = selection_bbox.getPositionAgent();

    LLBBox axis_aligned_bbox = LLBBox(position, LLQuaternion(), LLVector3(), LLVector3());
    axis_aligned_bbox.addPointLocal(LLVector3());

    // cycle over the nodes in selection
    for (LLObjectSelection::iterator selection_iter = select_mgr->getSelection()->begin();
         selection_iter != select_mgr->getSelection()->end();
         ++selection_iter)
    {
        LLSelectNode *select_node = *selection_iter;
        if (select_node)
        {
            LLViewerObject* object = select_node->getObject();
            if (object)
            {
                axis_aligned_bbox.addBBoxAgent(object->getBoundingBoxAgent());
            }
        }
    }

    return axis_aligned_bbox;
}

void QToolAlign::computeManipulatorSize()
{
    LLViewerCamera* camera = LLViewerCamera::getInstance();

    if (LLSelectMgr::getInstance()->getSelection()->getSelectType() == SELECT_TYPE_HUD)
    {
        mManipulatorSize = MANIPULATOR_SIZE / (camera->getViewHeightInPixels() *
                                               gAgentCamera.mHUDCurZoom);
    }
    else
    {
        F32 distance = dist_vec(gAgentCamera.getCameraPositionAgent(), mBBox.getCenterAgent());

        if (distance > F_ALMOST_ZERO)
        {
            // range != zero
            F32 fraction_of_fov = MANIPULATOR_SIZE / camera->getViewHeightInPixels();
            F32 apparent_angle = fraction_of_fov * camera->getView();  // radians
            mManipulatorSize = MANIPULATOR_SIZE * distance * tan(apparent_angle);
        }
        else
        {
            // range == zero
            mManipulatorSize = MANIPULATOR_SIZE;
        }
    }

    //Assume that UI scale factor is equivalent for X and Y axi
    F32 ui_scale_factor = LLUI::getScaleFactor().mV[VX];
    mManipulatorSize *= ui_scale_factor;
}


LLColor4 manipulator_color[3] = { LLColor4(0.7f, 0.0f, 0.0f, 0.5f),
                                   LLColor4(0.0f, 0.7f, 0.0f, 0.5f),
                                   LLColor4(0.0f, 0.0f, 0.7f, 0.5f) };


// CF-PORT-NEXT(MANIP): the six arrow cones around the selection's box (two while force mode, the highlighted one
// 1.25x larger and brighter: manipulator_color[axis]), render_cone_bbox() each (the gizmo session draws them)
void QToolAlign::renderManipulators()
{
    computeManipulatorSize();
}

bool QToolAlign::canAffectSelection()
{
    // An selection is scalable if you are allowed to move the objects
    // and it does not have any sitting agents. In case of editing linked parts,
    // the object itself has to be modifiable.
    static LLCachedControl<bool> edit_linked_parts(gSavedSettings, "EditLinkedParts");
    LLSelectMgr* select_mgr = LLSelectMgr::getInstance();
    bool can_scale = select_mgr->getSelection()->getObjectCount() != 0;
    if (can_scale)
    {
        struct f : public LLSelectedObjectFunctor
        {
            virtual bool apply(LLViewerObject* objectp)
            {
                return (!edit_linked_parts || objectp->permModify()) && objectp->permMove() && !objectp->isSeat();
            }
        } func;
        can_scale = select_mgr->getSelection()->applyToObjects(&func);
    }
    return can_scale;
}

void QToolAlign::render()
{
    if(canAffectSelection())
    {
        mBBox = get_selection_axis_aligned_bbox();

        // CF-PORT-NEXT(MANIP): Draw bounding box: LLGLSUIDefault, GL_BLEND, no depth test, color (0.7, 0.7, 0.7, 0.1),
        // render_bbox(mBBox) (the gizmo session draws it)
        renderManipulators();
    }
}

// only works for our specialized (AABB, position centered) bboxes
bool bbox_overlap(LLBBox bbox1, LLBBox bbox2)
{
    LLVector3 delta = bbox1.getCenterAgent() - bbox2.getCenterAgent();

    LLVector3 half_extent = (bbox1.getExtentLocal() + bbox2.getExtentLocal()) / 2.0f;

    return ((fabs(delta.mV[VX]) < half_extent.mV[VX] - F_ALMOST_ZERO) &&
            (fabs(delta.mV[VY]) < half_extent.mV[VY] - F_ALMOST_ZERO) &&
            (fabs(delta.mV[VZ]) < half_extent.mV[VZ] - F_ALMOST_ZERO));
}

// used to sort bboxes before packing
class BBoxCompare
{
public:
    BBoxCompare(S32 axis, F32 direction, std::map<LLPointer<LLViewerObject>, LLBBox >& bboxes) :
        mAxis(axis), mDirection(direction), mBBoxes(bboxes) {}

    bool operator() (LLViewerObject* object1, LLViewerObject* object2)
    {
        LLVector3 corner1 = mBBoxes[object1].getCenterAgent() -
            mDirection * mBBoxes[object1].getExtentLocal() / 2.0f;

        LLVector3 corner2 = mBBoxes[object2].getCenterAgent() -
            mDirection * mBBoxes[object2].getExtentLocal() / 2.0f;


        return mDirection * corner1.mV[mAxis] < mDirection * corner2.mV[mAxis];
    }

    S32 mAxis;
    F32 mDirection;
    std::map<LLPointer<LLViewerObject>, LLBBox >& mBBoxes;
};

void QToolAlign::align()
{
    LLSelectMgr* select_mgr = LLSelectMgr::getInstance();

    // no linkset parts, please
    select_mgr->promoteSelectionToRoot();

    std::vector<LLPointer<LLViewerObject> > objects;
    std::map<LLPointer<LLViewerObject>, LLBBox > original_bboxes;

    // cycle over the nodes in selection and collect them into an array
    for (LLObjectSelection::root_iterator selection_iter = select_mgr->getSelection()->root_begin();
         selection_iter != select_mgr->getSelection()->root_end();
         ++selection_iter)
    {
        LLSelectNode *select_node = *selection_iter;
        if (select_node)
        {
            LLViewerObject* object = select_node->getObject();
            if (object)
            {
                LLVector3 position = object->getPositionAgent();

                LLBBox bbox = LLBBox(position, LLQuaternion(), LLVector3(), LLVector3());
                bbox.addPointLocal(LLVector3());

                // add the parent's bbox
                bbox.addBBoxAgent(object->getBoundingBoxAgent());
                LLViewerObject::const_child_list_t& children = object->getChildren();

                for (LLViewerObject::const_child_list_t::const_iterator it = children.begin();
                     it != children.end(); it++)
                {
                    // add the child's bbox
                    LLViewerObject* child = *it;
                    bbox.addBBoxAgent(child->getBoundingBoxAgent());
                }

                objects.push_back(object);
                original_bboxes[object] = bbox;
            }
        }
    }

    S32 axis = mHighlightedAxis;
    F32 direction = mHighlightedDirection;

    // sort them into positional order for proper packing
    BBoxCompare compare(axis, direction, original_bboxes);
    sort(objects.begin(), objects.end(), compare);

    // storage for their new position after alignment - start with original position first
    std::map<LLPointer<LLViewerObject>, LLBBox > new_bboxes = original_bboxes;

    // find new positions
    for (size_t i = 0; i < objects.size(); i++)
    {
        LLBBox target_bbox = mBBox;
        LLVector3 target_corner = target_bbox.getCenterAgent() -
            direction * target_bbox.getExtentLocal() / 2.0f;

        LLViewerObject* object = objects[i];

        LLBBox this_bbox = original_bboxes[object];
        LLVector3 this_corner = this_bbox.getCenterAgent() -
            direction * this_bbox.getExtentLocal() / 2.0f;

        // for packing, we cycle over several possible positions, taking the smallest that does not overlap
        F32 smallest = direction * 9999999.f;  // 999999 guarenteed not to be the smallest
        for (size_t j = 0; j <= i; j++)
        {
            // how far must it move?
            LLVector3 delta = target_corner - this_corner;

            // new position moves only on one axis, please
            LLVector3 delta_one_axis = LLVector3(0.f, 0.f, 0.f);
            delta_one_axis.mV[axis] = delta.mV[axis];

            LLVector3 new_position = this_bbox.getCenterAgent() + delta_one_axis;

            // construct the new bbox
            LLBBox new_bbox = LLBBox(new_position, LLQuaternion(), LLVector3(), LLVector3());
            new_bbox.addPointLocal(this_bbox.getExtentLocal() / 2.0f);
            new_bbox.addPointLocal(-1.0f * this_bbox.getExtentLocal() / 2.0f);

            // check to see if it overlaps the previously placed objects
            bool overlap = false;

            //LL_DEBUGS("ToolAlign") << "i=" << i << " j=" << j << LL_ENDL;

            if (!mForce) // well, don't check if in force mode
            {
                for (size_t k = 0; k < i; k++)
                {
                    LLViewerObject* other_object = objects[k];
                    LLBBox other_bbox = new_bboxes[other_object];

                    bool overlaps_this = bbox_overlap(other_bbox, new_bbox);

                    //if (overlaps_this)
                    //{
                    //  LL_WARNS("ToolAlign") << "overlap" << new_bbox.getCenterAgent() << other_bbox.getCenterAgent() << LL_ENDL;
                    //  LL_WARNS("ToolAlign") << "extent" << new_bbox.getExtentLocal() << other_bbox.getExtentLocal() << LL_ENDL;
                    //}

                    overlap = (overlap || overlaps_this);
                }
            }

            if (!overlap)
            {
                F32 this_value = (new_bbox.getCenterAgent() -
                                  direction * new_bbox.getExtentLocal() / 2.0f).mV[axis];

                if (direction * this_value < direction * smallest)
                {
                    smallest = this_value;
                    // store it
                    new_bboxes[object] = new_bbox;
                }
            }

            // update target for next time through the loop
            if (j < objects.size())
            {
                LLBBox next_bbox = new_bboxes[objects[j]];
                target_corner = next_bbox.getCenterAgent() +
                    direction * next_bbox.getExtentLocal() / 2.0f;
            }
        }
    }

    // now move them
    for (size_t i = 0; i < objects.size(); i++)
    {
        LLViewerObject* object = objects[i];

        LLBBox original_bbox = original_bboxes[object];
        LLBBox new_bbox = new_bboxes[object];

        LLVector3 delta = new_bbox.getCenterAgent() - original_bbox.getCenterAgent();

        LLVector3 original_position = object->getPositionAgent();
        LLVector3 new_position = original_position + delta;

        object->setPosition(new_position);
    }

    select_mgr->sendMultipleUpdate(UPD_POSITION);
}
