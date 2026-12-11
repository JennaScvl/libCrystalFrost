/**
 * libcrystalfrost seam standing in for newview/llmanip.cpp, llmanipscale.cpp, llmaniptranslate.cpp and
 * llmaniprotate.cpp (see seams/llmanip.h).
 *
 * The manipulators are the renderer's: their picking, dragging and drawing are ported to C#
 * (libcrystalfrost/unity/Runtime/Manip), and what they do to the selection is port/cf_manip_model.cpp's (the channel
 * "manip"). The renderer takes the mouse while a handle is highlighted or dragged, so the library's own manipulators
 * stay inert: here no handle is ever highlighted (highlightManipulators() leaves mHighlightedPart at LL_NO_PART)
 * and handleMouseDownOnPart() never takes the mouse, so the composite tools fall through to selection. Everything
 * that isn't drawing or dragging is Firestorm's, verbatim.
 *
 * This library is derived from the Firestorm viewer and is licensed under
 * the GNU Lesser General Public License, version 2.1.
 */
#include "llviewerprecompiledheaders.h"

#include "llmanip.h"
#include "llmanipscale.h"
#include "llmaniptranslate.h"
#include "llmaniprotate.h"

#include "lldrawable.h"
#include "llfloatertools.h"
#include "llmeshrepository.h"
#include "llselectmgr.h"
#include "llspatialpartition.h"
#include "llviewercontrol.h"
#include "llviewerobject.h"
#include "llviewerwindow.h"
#include "llworld.h"
#include "pipeline.h"

//////////////////////////////////////////////////////////////////////////////
// llmanip.cpp, verbatim

F32     LLManip::sHelpTextVisibleTime = 2.f;
F32     LLManip::sHelpTextFadeTime = 2.f;
S32     LLManip::sNumTimesHelpTextShown = 0;
S32     LLManip::sMaxTimesShowHelpText = 5;
F32     LLManip::sGridMaxSubdivisionLevel = 32.f;
F32     LLManip::sGridMinSubdivisionLevel = 1.f / 32.f;
LLVector2 LLManip::sTickLabelSpacing(60.f, 25.f);


//static
void LLManip::rebuild(LLViewerObject* vobj)
{
    LLDrawable* drawablep = vobj->mDrawable;
    if (drawablep && drawablep->getVOVolume())
    {
        gPipeline.markRebuild(drawablep,LLDrawable::REBUILD_VOLUME);
        drawablep->setState(LLDrawable::MOVE_UNDAMPED); // force to UNDAMPED
        drawablep->updateMove();
        LLSpatialGroup* group = drawablep->getSpatialGroup();
        if (group)
        {
            group->dirtyGeom();
            gPipeline.markRebuild(group);
        }

        LLViewerObject::const_child_list_t& child_list = vobj->getChildren();
        for (LLViewerObject::child_list_t::const_iterator iter = child_list.begin(), endIter = child_list.end();
             iter != endIter; ++iter)
        {
            LLViewerObject* child = *iter;
            rebuild(child);
        }
    }
}

//////////////////////////////////////////////////////////////////////////////
// LLManip


LLManip::LLManip( const std::string& name, LLToolComposite* composite )
    :
    LLTool( name, composite ),
    mInSnapRegime(false),
    mHighlightedPart(LL_NO_PART),
    mManipPart(LL_NO_PART)
{
}

void LLManip::handleSelect()
{
    mObjectSelection = LLSelectMgr::getInstance()->getEditSelection();
}

void LLManip::handleDeselect()
{
    mHighlightedPart = LL_NO_PART;
    mManipPart = LL_NO_PART;
    mObjectSelection = NULL;
}

LLObjectSelectionHandle LLManip::getSelection()
{
    return mObjectSelection;
}

bool LLManip::handleHover(S32 x, S32 y, MASK mask)
{
    // We only handle the event if mousedown started with us
    if( hasMouseCapture() )
    {
        if( mObjectSelection->isEmpty() )
        {
            // Somehow the object got deselected while we were dragging it.
            // Release the mouse
            setMouseCapture( false );
        }

        LL_DEBUGS("UserInput") << "hover handled by LLManip (active)" << LL_ENDL;
    }
    else
    {
        LL_DEBUGS("UserInput") << "hover handled by LLManip (inactive)" << LL_ENDL;
    }
    gViewerWindow->setCursor(UI_CURSOR_ARROW);
    return true;
}


bool LLManip::handleMouseUp(S32 x, S32 y, MASK mask)
{
    bool    handled = false;
    if( hasMouseCapture() )
    {
        handled = true;
        setMouseCapture( false );
    }
    return handled;
}

// CF-CUT(MANIP) the renderer's (unity/Runtime/Manip, port/cf_manip_model.cpp): the selection's guidelines (drawn by the renderer)
void LLManip::renderGuidelines(bool draw_x, bool draw_y, bool draw_z)
{
}

//////////////////////////////////////////////////////////////////////////////
// llmanipscale.cpp

bool LLManipScale::mInvertUniform = false;  // <FS:Zi> Add middle mouse control for switching uniform scaling on the fly

// verbatim
F32 get_default_max_prim_scale(bool is_flora)
{
    // a bit of a hack, but if it's foilage, we don't want to use the
    // new larger scale which would result in giant trees and grass
    if (gMeshRepo.meshRezEnabled() &&
        !is_flora)
    {
// <AW: opensim-limits>
//      return DEFAULT_MAX_PRIM_SCALE;
        return LLWorld::getInstance()->getRegionMaxPrimScale();
// </AW: opensim-limits>
    }
    else
    {
// <AW: opensim-limits>
//      return DEFAULT_MAX_PRIM_SCALE_NO_MESH;
        return LLWorld::getInstance()->getRegionMaxPrimScaleNoMesh();
// </AW: opensim-limits>
    }
}

// static, verbatim
void LLManipScale::setUniform(bool b)
{
    gSavedSettings.setBOOL("ScaleUniform", b);
}

// static, verbatim
void LLManipScale::setShowAxes(bool b)
{
    gSavedSettings.setBOOL("ScaleShowAxes", b);
}

// static, verbatim
void LLManipScale::setStretchTextures(bool b)
{
    gSavedSettings.setBOOL("ScaleStretchTextures", b);
}

// static, verbatim
bool LLManipScale::getUniform()
{
    // <FS:Zi> Add middle mouse control for switching uniform scaling on the fly
    // return gSavedSettings.getBOOL("ScaleUniform");
    return (gSavedSettings.getBOOL("ScaleUniform") ^ mInvertUniform);
    // </FS:Zi>
}

// static, verbatim
bool LLManipScale::getShowAxes()
{
    return gSavedSettings.getBOOL("ScaleShowAxes");
}

// static, verbatim
bool LLManipScale::getStretchTextures()
{
    return gSavedSettings.getBOOL("ScaleStretchTextures");
}

void LLManipScale::handleSelect()
{
    // CF-CUT(MANIP) the renderer's (unity/Runtime/Manip, port/cf_manip_model.cpp): LLBBox bbox = LLSelectMgr::getInstance()->getBBoxOfSelection(); updateSnapGuides(bbox);
    LLSelectMgr::getInstance()->saveSelectedObjectTransform(SELECT_ACTION_TYPE_PICK);
    if (gFloaterTools)
    {
        gFloaterTools->setStatusText("scale");
    }
    LLManip::handleSelect();
}

// CF-CUT(MANIP) the renderer's (unity/Runtime/Manip, port/cf_manip_model.cpp): the constructor's drawing / dragging members
LLManipScale::LLManipScale( LLToolComposite* composite )
    :
    LLManip( std::string("Scale"), composite )
{
}

LLManipScale::~LLManipScale()
{
}

// CF-CUT(MANIP) the renderer's (unity/Runtime/Manip, port/cf_manip_model.cpp): renderCorners(), renderFaces(), renderGuidelinesPart(), renderSnapGuides()
void LLManipScale::render()
{
}

// verbatim
bool LLManipScale::handleMouseDown(S32 x, S32 y, MASK mask)
{
    bool    handled = false;

    if(mHighlightedPart != LL_NO_PART)
    {
        handled = handleMouseDownOnPart( x, y, mask );
    }

    return handled;
}

// CF-CUT(MANIP) the renderer's (unity/Runtime/Manip, port/cf_manip_model.cpp): the drag (no handle is ever highlighted here)
bool LLManipScale::handleMouseDownOnPart( S32 x, S32 y, MASK mask )
{
    return false;
}

// CF-CUT(MANIP) the renderer's (unity/Runtime/Manip, port/cf_manip_model.cpp): sendUpdates(), adjustTexturesByScale() and the rest of the drag's end (the drag never starts)
bool LLManipScale::handleMouseUp(S32 x, S32 y, MASK mask)
{
    return LLManip::handleMouseUp(x, y, mask);
}

// CF-CUT(MANIP) the renderer's (unity/Runtime/Manip, port/cf_manip_model.cpp): drag() while dragging, highlightManipulators() otherwise; only the cursor here
bool LLManipScale::handleHover(S32 x, S32 y, MASK mask)
{
    return LLManip::handleHover(x, y, mask);
}

// CF-CUT(MANIP) the renderer's (unity/Runtime/Manip, port/cf_manip_model.cpp): picks the handle under the mouse; none here
void LLManipScale::highlightManipulators(S32 x, S32 y)
{
    mHighlightedPart = LL_NO_PART;
}

// verbatim
bool LLManipScale::canAffectSelection()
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

// <FS:Zi> Add middle mouse control for switching uniform scaling on the fly, verbatim
bool LLManipScale::handleMiddleMouseDown(S32 x, S32 y, MASK mask)
{
    LLManipScale::mInvertUniform = true;
    return handleMouseDown(x,y,mask);
}

bool LLManipScale::handleMiddleMouseUp(S32 x, S32 y, MASK mask)
{
    LLManipScale::mInvertUniform = false;
    return handleMouseUp(x, y, mask);
}
// </FS:Zi>

//////////////////////////////////////////////////////////////////////////////
// llmaniptranslate.cpp

// CF-CUT(MANIP) the renderer's (unity/Runtime/Manip, port/cf_manip_model.cpp): the constructor's drawing / dragging members and the grid texture (restoreGL())
LLManipTranslate::LLManipTranslate( LLToolComposite* composite )
:   LLManip( std::string("Move"), composite )
{
}

LLManipTranslate::~LLManipTranslate()
{
}

// CF-CUT(MANIP) the renderer's (unity/Runtime/Manip, port/cf_manip_model.cpp): the snap grid's texture (GL)
//static
U32 LLManipTranslate::getGridTexName()
{
    return 0;
}

//static
void LLManipTranslate::destroyGL()
{
}

//static
void LLManipTranslate::restoreGL()
{
}

void LLManipTranslate::handleSelect()
{
    LLSelectMgr::getInstance()->saveSelectedObjectTransform(SELECT_ACTION_TYPE_PICK);
    if (gFloaterTools)
    {
        gFloaterTools->setStatusText("move");
    }
    LLManip::handleSelect();
}

// verbatim
bool LLManipTranslate::handleMouseDown(S32 x, S32 y, MASK mask)
{
    bool    handled = false;

    // didn't click in any UI object, so must have clicked in the world
    if( (mHighlightedPart == LL_X_ARROW ||
         mHighlightedPart == LL_Y_ARROW ||
         mHighlightedPart == LL_Z_ARROW ||
         mHighlightedPart == LL_YZ_PLANE ||
         mHighlightedPart == LL_XZ_PLANE ||
         mHighlightedPart == LL_XY_PLANE ) )
    {
        handled = handleMouseDownOnPart( x, y, mask );
    }

    return handled;
}

// CF-CUT(MANIP) the renderer's (unity/Runtime/Manip, port/cf_manip_model.cpp): the drag (no handle is ever highlighted here)
bool LLManipTranslate::handleMouseDownOnPart( S32 x, S32 y, MASK mask )
{
    return false;
}

// CF-CUT(MANIP) the renderer's (unity/Runtime/Manip, port/cf_manip_model.cpp): the drag (no handle is ever highlighted here)
bool LLManipTranslate::handleHover(S32 x, S32 y, MASK mask)
{
    return LLManip::handleHover(x, y, mask);
}

// CF-CUT(MANIP) the renderer's (unity/Runtime/Manip, port/cf_manip_model.cpp): the drag's end (the drag never starts)
bool LLManipTranslate::handleMouseUp(S32 x, S32 y, MASK mask)
{
    return LLManip::handleMouseUp(x, y, mask);
}

// CF-CUT(MANIP) the renderer's (unity/Runtime/Manip, port/cf_manip_model.cpp): picks the arrow / plane under the mouse; none here
void LLManipTranslate::highlightManipulators(S32 x, S32 y)
{
    mHighlightedPart = LL_NO_PART;
}

// CF-CUT(MANIP) the renderer's (unity/Runtime/Manip, port/cf_manip_model.cpp): renderTranslationHandles(), renderSnapGuides(), renderText()
void LLManipTranslate::render()
{
}

// verbatim
bool LLManipTranslate::canAffectSelection()
{
    bool can_move = mObjectSelection->getObjectCount() != 0;
    if (can_move)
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
        can_move = mObjectSelection->applyToObjects(&func);
    }
    return can_move;
}

//////////////////////////////////////////////////////////////////////////////
// llmaniprotate.cpp

// CF-CUT(MANIP) the renderer's (unity/Runtime/Manip, port/cf_manip_model.cpp): the constructor's drawing / dragging members
LLManipRotate::LLManipRotate( LLToolComposite* composite )
:   LLManip( std::string("Rotate"), composite )
{ }

// verbatim
void LLManipRotate::handleSelect()
{
    // *FIX: put this in mouseDown?
    LLSelectMgr::getInstance()->saveSelectedObjectTransform(SELECT_ACTION_TYPE_PICK);
    if (gFloaterTools)
    {
        gFloaterTools->setStatusText("rotate");
    }
    LLManip::handleSelect();
}

// CF-CUT(MANIP) the renderer's (unity/Runtime/Manip, port/cf_manip_model.cpp): the rings
void LLManipRotate::render()
{
}

// verbatim
bool LLManipRotate::handleMouseDown(S32 x, S32 y, MASK mask)
{
    bool    handled = false;

    LLViewerObject* first_object = mObjectSelection->getFirstMoveableObject(true);
    if( first_object )
    {
        if( mHighlightedPart != LL_NO_PART )
        {
            handled = handleMouseDownOnPart( x, y, mask );
        }
    }

    return handled;
}

// CF-CUT(MANIP) the renderer's (unity/Runtime/Manip, port/cf_manip_model.cpp): the drag (no ring is ever highlighted here)
bool LLManipRotate::handleMouseDownOnPart( S32 x, S32 y, MASK mask )
{
    return false;
}

// CF-CUT(MANIP) the renderer's (unity/Runtime/Manip, port/cf_manip_model.cpp): the drag's end (the drag never starts)
bool LLManipRotate::handleMouseUp(S32 x, S32 y, MASK mask)
{
    return LLManip::handleMouseUp(x, y, mask);
}

// CF-CUT(MANIP) the renderer's (unity/Runtime/Manip, port/cf_manip_model.cpp): drag() while dragging, highlightManipulators() otherwise; only the cursor here
bool LLManipRotate::handleHover(S32 x, S32 y, MASK mask)
{
    return LLManip::handleHover(x, y, mask);
}

// CF-CUT(MANIP) the renderer's (unity/Runtime/Manip, port/cf_manip_model.cpp): picks the ring under the mouse; none here
void LLManipRotate::highlightManipulators( S32 x, S32 y )
{
    mHighlightedPart = LL_NO_PART;
}

// verbatim
bool LLManipRotate::canAffectSelection()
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
