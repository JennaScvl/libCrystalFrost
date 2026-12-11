/**
 * @file lltoolselectrect.cpp
 * @brief A tool to select multiple objects with a screen-space rectangle.
 *
 * $LicenseInfo:firstyear=2001&license=viewerlgpl$
 * Second Life Viewer Source Code
 * Copyright (C) 2010, Linden Research, Inc.
 *
 * This library is free software; you can redistribute it and/or
 * modify it under the terms of the GNU Lesser General Public
 * License as published by the Free Software Foundation;
 * version 2.1 of the License only.
 *
 * This library is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the GNU
 * Lesser General Public License for more details.
 *
 * You should have received a copy of the GNU Lesser General Public
 * License along with this library; if not, write to the Free Software
 * Foundation, Inc., 51 Franklin Street, Fifth Floor, Boston, MA  02110-1301  USA
 *
 * Linden Research, Inc., 945 Battery Street, San Francisco, CA  94111  USA
 * $/LicenseInfo$
 */

#include "llviewerprecompiledheaders.h"

// File includes
#include "lltoolselectrect.h"

// Library includes
// CF-CUT(GL): #include "llgl.h", "llrender.h" (the rubber band is drawn by the renderer)

// Viewer includes
#include "llviewercontrol.h"
#include "llui.h"
#include "llselectmgr.h"
#include "lltoolmgr.h"
#include "llviewerobject.h"
#include "llviewerobjectlist.h"
#include "llviewerwindow.h"
#include "llviewercamera.h"
#include "cf_select_rect.h"

// CF-CUT(GL): #include "llglheaders.h"
// libcrystalfrost: llglsandbox.cpp's LLToolSelectRect::handleRectangleSelection() (below) needs these
#include "llagent.h"
#include "lldrawable.h"
#include "llspatialpartition.h"
#include "llviewerregion.h"
#include "llworld.h"
// [RLVa:KB] - Checked: 2010-04-11 (RLVa-1.2.0e)
#include "rlvactions.h"
#include "rlvhandler.h"
#include "rlvmodifiers.h"
// [/RLVa:KB]

// Globals
const S32 SLOP_RADIUS = 5;


//
// Member functions
//

LLToolSelectRect::LLToolSelectRect( LLToolComposite* composite )
    :
    LLToolSelect( composite ),
    mDragStartX(0),
    mDragStartY(0),
    mDragEndX(0),
    mDragEndY(0),
    mDragLastWidth(0),
    mDragLastHeight(0),
    mMouseOutsideSlop(false)

{ }


void dialog_refresh_all(void);

bool LLToolSelectRect::handleMouseDown(S32 x, S32 y, MASK mask)
{
    bool pick_rigged = false; //gSavedSettings.getBOOL("AnimatedObjectsAllowLeftClick");
    handlePick(gViewerWindow->pickImmediate(x, y, true /* pick_transparent */, pick_rigged));

    LLTool::handleMouseDown(x, y, mask);

    return mPick.getObject().notNull();
}

void LLToolSelectRect::handlePick(const LLPickInfo& pick)
{
    mPick = pick;

    // start dragging rectangle
    setMouseCapture( true );

    mDragStartX = pick.mMousePt.mX;
    mDragStartY = pick.mMousePt.mY;
    mDragEndX = pick.mMousePt.mX;
    mDragEndY = pick.mMousePt.mY;

    mMouseOutsideSlop = false;

    // libcrystalfrost: the renderer drags the rectangle from here (port/cf_select_rect.h)
    cf::select_rect::begin(this, mDragStartX, mDragStartY);
}


bool LLToolSelectRect::handleMouseUp(S32 x, S32 y, MASK mask)
{
    // libcrystalfrost: the renderer's "end" came first and did the work below (rendererEnd()): only the capture is
    // left. Without it (the renderer never had the drag) this is Firestorm's own, as a click.
    if (cf::select_rect::endedByRenderer(this))
    {
        const bool outside_slop = mMouseOutsideSlop;
        mMouseOutsideSlop = false;
        setMouseCapture( false );
        return outside_slop ? true : LLTool::handleMouseUp(x, y, mask);
    }

    setMouseCapture( false );

    if( mMouseOutsideSlop )
    {
        mDragLastWidth = 0;
        mDragLastHeight = 0;

        mMouseOutsideSlop = false;

        if (mask == MASK_CONTROL)
        {
            LLSelectMgr::getInstance()->deselectHighlightedObjects();
        }
        else
        {
            LLSelectMgr::getInstance()->selectHighlightedObjects();
        }
        return true;
    }
    else
    {
        return LLToolSelect::handleMouseUp(x, y, mask);
    }
}


bool LLToolSelectRect::handleHover(S32 x, S32 y, MASK mask)
{
    // libcrystalfrost (CF-DEVIATION): while the button is held the renderer drags the rectangle (the slop check,
    // deselectAll, handleRectangleSelection: unity/Runtime/Manip/LLToolSelectRect.cs); the library keeps the
    // capture and the cursor, as LLToolSelect::handleHover would inside the slop region.
    if( hasMouseCapture() )
    {
        gViewerWindow->setCursor(UI_CURSOR_ARROW);
        LL_DEBUGS("UserInput") << "hover handled by LLToolSelectRect (renderer drag)" << LL_ENDL;
        return true;
    }
    if( hasMouseCapture() )
    {
        if (mMouseOutsideSlop || outsideSlop(x, y, mDragStartX, mDragStartY))
        {
            if (!mMouseOutsideSlop && !(mask & MASK_SHIFT) && !(mask & MASK_CONTROL))
            {
                // just started rect select, and not adding to current selection
                LLSelectMgr::getInstance()->deselectAll();
            }
            mMouseOutsideSlop = true;
            mDragEndX = x;
            mDragEndY = y;

            handleRectangleSelection(x, y, mask);
        }
        else
        {
            return LLToolSelect::handleHover(x, y, mask);
        }

        LL_DEBUGS("UserInput") << "hover handled by LLToolSelectRect (active)" << LL_ENDL;
    }
    else
    {
        LL_DEBUGS("UserInput") << "hover handled by LLToolSelectRect (inactive)" << LL_ENDL;
    }

    gViewerWindow->setCursor(UI_CURSOR_ARROW);
    return true;
}


// libcrystalfrost: the rubber band (yellow, red while ctrl deselects) is drawn by the renderer
// (unity/Runtime/Manip/LLToolSelectRect.cs draw()).
void LLToolSelectRect::draw()
{
}

// libcrystalfrost: the renderer's "end" (port/cf_select_rect.cpp): LLToolSelectRect::handleMouseUp()'s work, verbatim,
// before the library's own mouse up arrives (which then only releases the capture).
void LLToolSelectRect::rendererEnd(bool outside_slop, MASK mask)
{
    mMouseOutsideSlop = outside_slop;
    if( mMouseOutsideSlop )
    {
        mDragLastWidth = 0;
        mDragLastHeight = 0;

        if (mask == MASK_CONTROL)
        {
            LLSelectMgr::getInstance()->deselectHighlightedObjects();
        }
        else
        {
            LLSelectMgr::getInstance()->selectHighlightedObjects();
        }
    }
    else
    {
        // LLToolSelect::handleMouseUp(), but for LLTool::handleMouseUp (the library's own mouse up returns it)
        mIgnoreGroup = gSavedSettings.getBOOL("EditLinkedParts");

        handleObjectSelection(mPick, mIgnoreGroup, false);
    }
}

void LLToolSelectRect::onMouseCaptureLost()
{
    LLToolSelect::onMouseCaptureLost();
    // the drag is over in the library: the renderer drops it unless it ended it itself
    cf::select_rect::finish(this);
}

// true if x,y outside small box around start_x,start_y
bool LLToolSelectRect::outsideSlop(S32 x, S32 y, S32 start_x, S32 start_y)
{
    S32 dx = x - start_x;
    S32 dy = y - start_y;

    return (dx <= -SLOP_RADIUS || SLOP_RADIUS <= dx || dy <= -SLOP_RADIUS || SLOP_RADIUS <= dy);
}


//
// Static functions
//

// llglsandbox.cpp, LLToolSelectRect::handleRectangleSelection(): CF-CUT(MANIP). Not called: the renderer drags the
// rectangle, so this runs in C# (unity/Runtime/Manip/LLToolSelectRect.cs handleRectangleSelection: the selection
// frustum, sphereInFrustum, areVertsVisible and every filter below, against the snapshot port/cf_select_rect.cpp
// sends). Kept as Firestorm had it for reference; the parts that need the GL camera are commented out.
// Returns true if you got at least one object
void LLToolSelectRect::handleRectangleSelection(S32 x, S32 y, MASK mask)
{
// [RLVa:KB] - @edit* and @interact
    // Block rectangle selection if:
    //   - prevented from editing anything at all
    //   - prevented from interacting at all
    if (RlvActions::isRlvEnabled() && (RlvActions::canEdit(ERlvCheckType::Nothing) || RlvActions::hasBehaviour(RLV_BHVR_INTERACT)) )
    {
        return;
    }
// [/RLVa:KB]

    // <FS:Ansariel> Use faster LLCachedControls
    static LLCachedControl<F32> maxSelectDistance(gSavedSettings, "MaxSelectDistance");
    static LLCachedControl<bool> limitSelectDistance(gSavedSettings, "LimitSelectDistance");
    // </FS:Ansariel>

    LLVector3 av_pos = gAgent.getPositionAgent();
    // <FS:Ansariel> Use faster LLCachedControls
    //F32 select_dist_squared = gSavedSettings.getF32("MaxSelectDistance");
    //select_dist_squared = select_dist_squared * select_dist_squared;
    F32 select_dist_squared = maxSelectDistance * maxSelectDistance;
    // </FS:Ansariel>

    bool deselect = (mask == MASK_CONTROL);
    S32 left =  llmin(x, mDragStartX);
    S32 right = llmax(x, mDragStartX);
    S32 top =   llmax(y, mDragStartY);
    S32 bottom =llmin(y, mDragStartY);

    // <FS:Ansariel> Factor out getInstance calls
    LLViewerCamera& camera = LLViewerCamera::instance();
    LLVector2& scale_factor = LLUI::getScaleFactor();

    left = ll_round((F32) left * scale_factor.mV[VX]);
    right = ll_round((F32) right * scale_factor.mV[VX]);
    top = ll_round((F32) top * scale_factor.mV[VY]);
    bottom = ll_round((F32) bottom * scale_factor.mV[VY]);

    F32 old_far_plane = camera.getFar();
    F32 old_near_plane = camera.getNear();

    S32 width = right - left + 1;
    S32 height = top - bottom + 1;

    bool grow_selection = false;
    bool shrink_selection = false;

    if (height > mDragLastHeight || width > mDragLastWidth)
    {
        grow_selection = true;
    }
    if (height < mDragLastHeight || width < mDragLastWidth)
    {
        shrink_selection = true;
    }

    if (!grow_selection && !shrink_selection)
    {
        // nothing to do
        return;
    }

    mDragLastHeight = height;
    mDragLastWidth = width;

    // CF-CUT(MANIP): S32 center_x = (left + right) / 2; S32 center_y = (top + bottom) / 2;

    // CF-CUT(GL): save drawing mode: gGL.matrixMode(LLRender::MM_PROJECTION); gGL.pushMatrix();

    // <FS:Ansariel> Use faster LLCachedControls
    //bool limit_select_distance = gSavedSettings.getBOOL("LimitSelectDistance");
    bool limit_select_distance = limitSelectDistance();
    // </FS:Ansariel>
    if (limit_select_distance)
    {
        // ...select distance from control
        LLVector3 relative_av_pos = av_pos;
        relative_av_pos -= camera.getOrigin();

        // <FS:Ansariel> Use faster LLCachedControls
        //F32 new_far = relative_av_pos * LLViewerCamera::getInstance()->getAtAxis() + gSavedSettings.getF32("MaxSelectDistance");
        //F32 new_near = relative_av_pos * LLViewerCamera::getInstance()->getAtAxis() - gSavedSettings.getF32("MaxSelectDistance");
        F32 new_far = relative_av_pos * camera.getAtAxis() + maxSelectDistance;
        F32 new_near = relative_av_pos * camera.getAtAxis() - maxSelectDistance;
        // </FS:Ansariel>

        new_near = llmax(new_near, 0.1f);

        camera.setFar(new_far);
        camera.setNear(new_near);
    }
// [RLVa:KB] - Checked: 2010-04-11 (RLVa-1.2.0e) | Modified: RLVa-1.0.0g
    if (gRlvHandler.hasBehaviour(RLV_BHVR_FARTOUCH))
    {
        static RlvCachedBehaviourModifier<float> s_nFartouchDist(RLV_MODIFIER_FARTOUCHDIST);

        // We'll allow drag selection under fartouch, but only within the fartouch range
        // (just copy/paste the code above us to make that work, thank you Lindens!)
        LLVector3 relative_av_pos = av_pos;
        relative_av_pos -= camera.getOrigin();

        F32 new_far = relative_av_pos * camera.getAtAxis() + s_nFartouchDist;
        F32 new_near = relative_av_pos * camera.getAtAxis() - s_nFartouchDist;

        new_near = llmax(new_near, 0.1f);

        camera.setFar(new_far);
        camera.setNear(new_near);

        // Usurp these two
        limit_select_distance = true;
        select_dist_squared = s_nFartouchDist * s_nFartouchDist;
    }
// [/RLVa:KB]
    // CF-CUT(MANIP): camera.setPerspective(FOR_SELECTION, center_x-width/2, center_y-height/2, width, height,
    //                                              limit_select_distance);

    if (shrink_selection)
    {
        // CF-CUT(MANIP): unhighlightObjectOnly() each highlighted volume (not an attachment) whose bounding
        // sphere is outside the selection frustum (sphereInFrustum() == 0), or partly inside (1) with
        // !areVertsVisible(vobjp, LLSelectMgr::sRectSelectInclusive); nothing is ever highlighted here.
    }

    if (grow_selection)
    {
        std::vector<LLDrawable*> potentials;

        // CF-CUT(MANIP): for each region's spatial partitions: part->cull(camera, &potentials, true)
        // (needs the selection frustum above; without it the whole view would be selected)

        for (LLDrawable* drawable : potentials)
        {
            if (!drawable)
            {
                continue;
            }

            LLViewerObject* vobjp = drawable->getVObj();

            if (!vobjp ||
                vobjp->getPCode() != LL_PCODE_VOLUME ||
                vobjp->isAttachment() ||
                (deselect && !vobjp->isSelected()))
            {
                continue;
            }

            if (limit_select_distance && dist_vec_squared(drawable->getWorldPosition(), av_pos) > select_dist_squared)
            {
                continue;
            }

// [RLVa:KB] - Checked: 2010-11-29 (RLVa-1.3.0c) | Added: RLVa-1.3.0c
            if ( (RlvActions::isRlvEnabled()) && (!RlvActions::canEdit(vobjp)) )
            {
                continue;
            }
// [/RLVa:KB]

            // CF-CUT(MANIP): S32 result = camera.sphereInFrustum(drawable->getPositionAgent(), drawable->getRadius());
            // case 1: if (camera.areVertsVisible(vobjp, LLSelectMgr::sRectSelectInclusive)) highlightObjectOnly(vobjp);
            // case 2: highlightObjectOnly(vobjp);
            LLSelectMgr::getInstance()->highlightObjectOnly(vobjp);
        }
    }

    // CF-CUT(GL): restore drawing mode: gGL.matrixMode(LLRender::MM_PROJECTION); gGL.popMatrix();
    // gGL.matrixMode(LLRender::MM_MODELVIEW);

    // restore camera
    camera.setFar(old_far_plane);
    camera.setNear(old_near_plane);
    // CF-CUT(GL): gViewerWindow->setup3DRender();
}
