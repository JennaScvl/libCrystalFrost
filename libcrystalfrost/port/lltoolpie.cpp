/**
 * @file lltoolpie.cpp
 * libcrystalfrost: Firestorm's lltoolpie.cpp, verbatim but for the marked cuts (CF-CUT / CF-PORT-NEXT).
 * @brief LLToolPie class implementation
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

#include "lltoolpie.h"
#include "../client/cf_media_bridge.h"   // CF-PORT(MEDIA)
#include "llviewermediafocus.h"
#include "cf_menu_unported.h"    // libcrystalfrost: the not-ported stubs

#include "indra_constants.h"
#include "llclickaction.h"
#include "llhudeffecttrail.h"
#include "llhudmanager.h"
#include "llparcel.h"

#include "llagent.h"
#include "llagentcamera.h"
#include "llavatarnamecache.h"
#include "llfocusmgr.h"
#include "llfirstuse.h"
#include "llfloaterland.h"
#include "llfloaterreg.h"
#include "llfloaterscriptdebug.h"
#include "lltooltip.h"
// CF-PORT-NEXT(TOOLS): #include "llhudeffecttrail.h"
#include "llhudicon.h"
// CF-PORT-NEXT(TOOLS): #include "llhudmanager.h"
#include "llkeyboard.h"
#include "llmediaentry.h"
#include "llmenugl.h"
#include "llmeshrepository.h"
#include "llmutelist.h"
#include "piemenu.h"    // ## Zi: Pie menu
#include "llresmgr.h"  // getMonetaryString
#include "llselectmgr.h"
#include "lltoolfocus.h"
#include "lltoolgrab.h"
#include "lltoolmgr.h"
#include "lltoolselect.h"
#include "lltrans.h"
#include "llviewercamera.h"
// CF-PORT-NEXT(TOOLS): #include "llviewerparcelmedia.h"
#include "llviewercontrol.h"
#include "llviewermenu.h"
#include "llviewerobjectlist.h"
#include "llviewerobject.h"
#include "llviewerparcelmgr.h"
#include "llviewerregion.h"
#include "llviewerwindow.h"
#include "llviewerinput.h"
#include "llviewermedia.h"
#include "llvoavatarself.h"
#include "llviewermediafocus.h"
#include "llworld.h"
#include "llui.h"
#include "llweb.h"
#include "pipeline.h"   // setHighlightObject
#include "lluiusage.h"
#include "llcallingcard.h"
// [RLVa:KB] - Checked: 2010-03-06 (RLVa-1.2.0c)
#include "rlvactions.h"
#include "rlvhandler.h"
// [/RLVa:KB]

#include "llviewernetwork.h"    // <FS:CR> For prim equivilance hiding
#include "cf_context_menu_model.h"  // libcrystalfrost: the renderer's right-click menus

extern bool gDebugClicks;

static void handle_click_action_play();
static void handle_click_action_open_media(LLPointer<LLViewerObject> objectp);
// CF-PORT-NEXT(MEDIA): cursor_from_parcel_media

LLToolPie::LLToolPie()
:   LLTool(std::string("Pie")),
    mMouseButtonDown( false ),
    mMouseOutsideSlop( false ),
    mMouseSteerX(-1),
    mMouseSteerY(-1),
    mClickAction(0),
    mClickActionBuyEnabled( true ),
    mClickActionPayEnabled( true ),
    mDoubleClickTimer()
{
}

bool LLToolPie::handleAnyMouseClick(S32 x, S32 y, MASK mask, EMouseClickType clicktype, bool down)
{
    bool result = LLMouseHandler::handleAnyMouseClick(x, y, mask, clicktype, down);

    // This override DISABLES the keyboard focus reset that LLTool::handleAnyMouseClick adds.
    // LLToolPie will do the right thing in its pick callback.

    return result;
}

bool LLToolPie::handleMouseDown(S32 x, S32 y, MASK mask)
{
    if (mDoubleClickTimer.getStarted())
    {
        mDoubleClickTimer.stop();
    }

    mMouseOutsideSlop = false;
    mMouseDownX = x;
    mMouseDownY = y;
    LLTimer pick_timer;
    bool pick_rigged = false; //gSavedSettings.getBOOL("AnimatedObjectsAllowLeftClick");
    LLPickInfo transparent_pick = gViewerWindow->pickImmediate(x, y, true /*includes transparent*/, pick_rigged, false, true, false);
    LLPickInfo visible_pick = gViewerWindow->pickImmediate(x, y, false, pick_rigged);
    LLViewerObject *transp_object = transparent_pick.getObject();
    LLViewerObject *visible_object = visible_pick.getObject();

    // Current set of priorities
    // 1. Transparent attachment pick
    // 2. Transparent actionable pick
    // 3. Visible attachment pick (e.x we click on attachment under invisible floor)
    // 4. Visible actionable pick
    // 5. Transparent pick (e.x. movement on transparent object/floor, our default pick)
    // left mouse down always picks transparent (but see handleMouseUp).
    // Also see LLToolPie::handleHover() - priorities are a bit different there.
    // Todo: we need a more consistent set of rules to work with
    if (transp_object == visible_object || !visible_object ||
        !transp_object) // avoid potential for null dereference below, don't make assumptions about behavior of pickImmediate
    {
        mPick = transparent_pick;
    }
    // <FS:ND> FIRE-29031; Handle transparent being nullptr (due to RLVa?). visible_object cannot be invalid here or the if above had been entered
    else if( !transp_object)
    {
        mPick = visible_pick;
    }
    // </FS:ND>
    else
    {
        // Select between two non-null picks
        LLViewerObject *transp_parent = transp_object->getRootEdit();
        LLViewerObject *visible_parent = visible_object->getRootEdit();
        if (transp_object->isAttachment())
        {
            // 1. Transparent attachment
            mPick = transparent_pick;
        }
        else if (transp_object->getClickAction() != CLICK_ACTION_DISABLED
                 && (useClickAction(mask, transp_object, transp_parent) || transp_object->flagHandleTouch() || (transp_parent && transp_parent->flagHandleTouch())))
        {
            // 2. Transparent actionable pick
            mPick = transparent_pick;
        }
        else if (visible_object->isAttachment())
        {
            // 3. Visible attachment pick
            mPick = visible_pick;
        }
        else if (visible_object->getClickAction() != CLICK_ACTION_DISABLED
                 && (useClickAction(mask, visible_object, visible_parent) || visible_object->flagHandleTouch() || (visible_parent && visible_parent->flagHandleTouch())))
        {
            // 4. Visible actionable pick
            mPick = visible_pick;
        }
        else
        {
            // 5. Default: transparent
            mPick = transparent_pick;
        }
    }
    LL_INFOS() << "pick_rigged is " << (S32) pick_rigged << " pick time elapsed " << pick_timer.getElapsedTimeF32() << LL_ENDL;

    mPick.mKeyMask = mask;

    mMouseButtonDown = true;

    // If nothing clickable is picked, needs to return
    // false for click-to-walk or click-to-teleport to work.
    return handleLeftClickPick();
}

bool LLToolPie::handleRightMouseDown(S32 x, S32 y, MASK mask)
{
    bool pick_reflection_probe = gSavedSettings.getBOOL("SelectReflectionProbes");

    // don't pick transparent so users can't "pay" transparent objects
    mPick = gViewerWindow->pickImmediate(x, y,
                                         /*bool pick_transparent*/ gSavedSettings.getBOOL("FSEnableRightclickOnTransparentObjects"), // false, // <FS:Ansariel> FIRE-1396: Allow selecting transparent objects
                                         /*bool pick_rigged*/ true,
                                         /*bool pick_particle*/ true,
                                         /*bool pick_unselectable*/ true,
                                         pick_reflection_probe);
    mPick.mKeyMask = mask;

    // libcrystalfrost (CF-DEVIATION): the renderer picks a right click in the world itself and opens its menu at once
    // (port/cf_context_menu_model.h "open"); only a HUD attachment, which it does not pick, is still the library's
    if (cf::contextmenu::rendererOwns() && !mPick.mPickHUD)
    {
        return false;
    }

    // claim not handled so UI focus stays same
    // <FS:Ansariel> Enable context/pie menu in mouselook
    //if(gAgentCamera.getCameraMode() != CAMERA_MODE_MOUSELOOK)
    if(gAgentCamera.getCameraMode() != CAMERA_MODE_MOUSELOOK || gSavedSettings.getBOOL("FSEnableRightclickMenuInMouselook"))
    // </FS:Ansariel>
    {
        handleRightClickPick();
    }
    return false;
}

bool LLToolPie::handleRightMouseUp(S32 x, S32 y, MASK mask)
{
    LLToolMgr::getInstance()->clearTransientTool();
    return LLTool::handleRightMouseUp(x, y, mask);
}

bool LLToolPie::handleScrollWheelAny(S32 x, S32 y, S32 clicks_x, S32 clicks_y)
{
    bool res = false;
    // mHoverPick should have updated on its own and we should have a face
    // in LLViewerMediaFocus in case of media, so just reuse mHoverPick
    if (mHoverPick.mUVCoords.mV[VX] >= 0.f && mHoverPick.mUVCoords.mV[VY] >= 0.f)
    {
        res = LLViewerMediaFocus::getInstance()->handleScrollWheel(mHoverPick.mUVCoords, clicks_x, clicks_y);
    }
    // CF-CUT(MEDIA): else LLViewerMediaFocus::handleScrollWheel(x, y, ...) - screen coordinates on a media browser
    // floater ("won't provide correct coordinates in case of object selection"); no such floater here
    return res;
}

bool LLToolPie::handleScrollWheel(S32 x, S32 y, S32 clicks)
{
    return handleScrollWheelAny(x, y, 0, clicks);
}

bool LLToolPie::handleScrollHWheel(S32 x, S32 y, S32 clicks)
{
    return handleScrollWheelAny(x, y, clicks, 0);
}

// lltoolpie.cpp, verbatim (see the cuts)
bool LLToolPie::handleLeftClickPick()
{
    S32 x = mPick.mMousePt.mX;
    S32 y = mPick.mMousePt.mY;
    MASK mask = mPick.mKeyMask;
    // CF-PORT-NEXT(WORLD-PICK): if (mPick.mPickType == LLPickInfo::PICK_PARCEL_WALL) buy a pass or show the
    // land's About Land (parcel walls are not picked yet)

    // didn't click in any UI object, so must have clicked in the world
    LLViewerObject *object = mPick.getObject();
    LLViewerObject *parent = NULL;

    // CF-PORT-NEXT(WORLD-PICK): if (mPick.mPickType != LLPickInfo::PICK_LAND) LLViewerParcelMgr::deselectLand()

    if (object)
    {
        parent = object->getRootEdit();
    }

    if (handleMediaClick(mPick))
    {
        return true;
    }

    // If it's a left-click, and we have a special action, do it.
    if (useClickAction(mask, object, parent))
    {
// [RLVa:KB] - Checked: RLVa-1.1.0
        // Blanket block all left-click special actions on objects the user can't interact with
        if ( (RlvActions::isRlvEnabled()) && (!RlvActions::canInteract(object, mPick.mObjectOffset)) )
        {
            return true;
        }
// [/RLVa:KB]

// [RLVa:KB] - @buy
        const std::function<bool(const LLUUID&, U8)> fnRlvCheck = [](const LLUUID& idObj, U8 clickAction) {
            switch (clickAction)
            {
                case CLICK_ACTION_BUY:
                    return RlvActions::canBuyObject(idObj);
                case CLICK_ACTION_PAY:
                    return RlvActions::canPayObject(idObj);
                default:
                    return true;
            }
        };
// [/RLVa:KB]
        mClickAction = 0;
        if (object && object->getClickAction())
        {
            mClickAction = object->getClickAction();
// [RLVa:KB] - @buy
            if ( (RlvActions::isRlvEnabled()) && (!fnRlvCheck(object->getID(), mClickAction)) )
            {
                mClickAction = CLICK_ACTION_NONE;
            }
// [/RLVa:KB]
        }
        else if (parent && parent->getClickAction())
        {
            mClickAction = parent->getClickAction();
// [RLVa:KB] - @buy
            if ((RlvActions::isRlvEnabled()) && (!fnRlvCheck(parent->getID(), mClickAction)))
            {
                mClickAction = CLICK_ACTION_NONE;
            }
// [/RLVa:KB]
        }

        switch(mClickAction)
        {
        case CLICK_ACTION_TOUCH:
            // touch behavior down below...
            break;
        case CLICK_ACTION_SIT:
            {
                if (isAgentAvatarValid() && !gAgentAvatarp->isSitting() && !gSavedSettings.getBOOL("FSBlockClickSit")) // agent not already sitting
                {
                    handle_object_sit_or_stand();
                    // put focus in world when sitting on an object
                    gFocusMgr.setKeyboardFocus(NULL);
                    return true;
                } // else nothing (fall through to touch)
            }
        case CLICK_ACTION_PAY:
            if ( mClickActionPayEnabled )
            {
                if ((object && object->flagTakesMoney())
                    || (parent && parent->flagTakesMoney()))
                {
                    // pay event goes to object actually clicked on
                    mClickActionObject = object;
                    mLeftClickSelection = LLToolSelect::handleObjectSelection(mPick, false, true);
                    if (LLSelectMgr::getInstance()->selectGetAllValid())
                    {
                        // call this right away, since we have all the info we need to continue the action
                        selectionPropertiesReceived();
                    }
                    return true;
                }
            }
            break;
        case CLICK_ACTION_BUY:
            if ( mClickActionBuyEnabled )
            {
                mClickActionObject = parent;
                mLeftClickSelection = LLToolSelect::handleObjectSelection(mPick, false, true, true);
                if (LLSelectMgr::getInstance()->selectGetAllValid())
                {
                    // call this right away, since we have all the info we need to continue the action
                    selectionPropertiesReceived();
                }
                return true;
            }
            break;
        case CLICK_ACTION_OPEN:
            if (parent && parent->allowOpen())
            {
                mClickActionObject = parent;
                mLeftClickSelection = LLToolSelect::handleObjectSelection(mPick, false, true, true);
                if (LLSelectMgr::getInstance()->selectGetAllValid())
                {
                    // call this right away, since we have all the info we need to continue the action
                    selectionPropertiesReceived();
                }
            }
            return true;
        case CLICK_ACTION_PLAY:
            handle_click_action_play();
            return true;
        case CLICK_ACTION_OPEN_MEDIA:
            // mClickActionObject = object;
            handle_click_action_open_media(object);
            return true;
        case CLICK_ACTION_ZOOM:
            {
                const F32 PADDING_FACTOR = 2.f;
                LLViewerObject* object = gObjectList.findObject(mPick.mObjectID);

                if (object)
                {
                    gAgentCamera.setFocusOnAvatar(false, ANIMATE);

                    LLBBox bbox = object->getBoundingBoxAgent() ;
                    F32 angle_of_view = llmax(0.1f, LLViewerCamera::getInstance()->getAspect() > 1.f ? LLViewerCamera::getInstance()->getView() * LLViewerCamera::getInstance()->getAspect() : LLViewerCamera::getInstance()->getView());
                    F32 distance = bbox.getExtentLocal().magVec() * PADDING_FACTOR / atan(angle_of_view);

                    LLVector3 obj_to_cam = LLViewerCamera::getInstance()->getOrigin() - bbox.getCenterAgent();
                    obj_to_cam.normVec();

                    LLVector3d object_center_global = gAgent.getPosGlobalFromAgent(bbox.getCenterAgent());
                    gAgentCamera.setCameraPosAndFocusGlobal(object_center_global + LLVector3d(obj_to_cam * distance),
                                                      object_center_global,
                                                      mPick.mObjectID );
                }
            }
            return true;
        case CLICK_ACTION_DISABLED:
            return true;
        default:
            // nothing
            break;
        }
    }

    // put focus back "in world"
    if (gFocusMgr.getKeyboardFocus())
    {
        gFocusMgr.setKeyboardFocus(NULL);
    }

    bool touchable = object
                     && (object->getClickAction() != CLICK_ACTION_DISABLED)
                     && (object->flagHandleTouch() || (parent && parent->flagHandleTouch()));

    // Switch to grab tool if physical or triggerable
    if (object &&
        !object->isAvatar() &&
        ((object->flagUsePhysics() || (parent && !parent->isAvatar() && parent->flagUsePhysics())) || touchable)
        )
    {
// [RLVa:KB] - Checked: RLVa-1.1.0
        // Triggered by left-clicking on a touchable object
        if ( (RlvActions::isRlvEnabled()) && (!RlvActions::canTouch(object, mPick.mObjectOffset)) )
        {
            return LLTool::handleMouseDown(x, y, mask);
        }
// [/RLVa:KB]

        gGrabTransientTool = this;
        mMouseButtonDown = false;
        // <FS:Ansariel> FIRE-15578: After exiting mouselook, left clicking on a touchable object opens build floater; We have it fixed within LLToolGrab
        //LLToolGrab::getInstance()->setClickedInMouselook(gAgentCamera.cameraMouselook());
        // </FS:Ansariel>
        LLToolMgr::getInstance()->getCurrentToolset()->selectTool( LLToolGrab::getInstance() );
        return LLToolGrab::getInstance()->handleObjectHit( mPick );
    }

    LLHUDIcon* last_hit_hud_icon = mPick.mHUDIcon;
    // <FS:Ansariel> FIRE-11024: Only open script debug floater if it's a script error
    //if (!object && last_hit_hud_icon && last_hit_hud_icon->getSourceObject())
    if (!object && last_hit_hud_icon && last_hit_hud_icon->getScriptError() && last_hit_hud_icon->getSourceObject())
    {
        LLFloaterScriptDebug::show(last_hit_hud_icon->getSourceObject()->getID());
    }

    // If left-click never selects or spawns a menu
    // Eat the event.

    // mouse already released
    if (!mMouseButtonDown)
    {
        return true;
    }

    while (object && object->isAttachment() && !object->flagHandleTouch())
    {
        // don't pick avatar through hud attachment
        if (object->isHUDAttachment())
        {
            break;
        }
        object = (LLViewerObject*)object->getParent();
    }
    if (object && object == gAgentAvatarp)
    {
        // we left clicked on avatar, switch to focus mode
        mMouseButtonDown = false;
        LLToolMgr::getInstance()->setTransientTool(LLToolCamera::getInstance());
        gViewerWindow->hideCursor();
        LLToolCamera::getInstance()->setMouseCapture(true);
        LLToolCamera::getInstance()->setClickPickPending();
        LLToolCamera::getInstance()->pickCallback(mPick);
        if(!gSavedSettings.getBOOL("ClickOnAvatarKeepsCamera")) // <FS:Zi> keep camera in place when clicking on ourselves
            gAgentCamera.setFocusOnAvatar(true, true);

        return true;
    }
    //////////
    //  // Could be first left-click on nothing
    //  LLFirstUse::useLeftClickNoHit();
    /////////

    return LLTool::handleMouseDown(x, y, mask);
}

// lltoolpie.cpp, verbatim
bool LLToolPie::useClickAction(MASK mask,
                               LLViewerObject* object,
                               LLViewerObject* parent)
{
    return  mask == MASK_NONE
            && object
            && !object->isAttachment()
            && LLPrimitive::isPrimitive(object->getPCode())
                // useClickAction does not handle Touch (0) or Disabled action
            && ((object->getClickAction() && object->getClickAction() != CLICK_ACTION_DISABLED)
                || (parent && parent->getClickAction() && parent->getClickAction() != CLICK_ACTION_DISABLED));

}

// lltoolpie.cpp, verbatim
U8 final_click_action(LLViewerObject* obj)
{
    if (!obj) return CLICK_ACTION_NONE;
    if (obj->isAttachment()) return CLICK_ACTION_NONE;

    U8 click_action = CLICK_ACTION_TOUCH;
    LLViewerObject* parent = obj->getRootEdit();
    U8 object_action = obj->getClickAction();
    U8 parent_action = parent ? parent->getClickAction() : CLICK_ACTION_TOUCH;
    if (parent_action == CLICK_ACTION_DISABLED || object_action)
    {
        // CLICK_ACTION_DISABLED ("None" in UI) is intended for child action to
        // override parent's action when assigned to parent or to child
        click_action = object_action;
    }
    else if (parent_action)
    {
        click_action = parent_action;
    }
    return click_action;
}

// lltoolpie.cpp, verbatim (see the cuts)
ECursorType LLToolPie::cursorFromObject(LLViewerObject* object)
{
    LLViewerObject* parent = NULL;
    if (object)
    {
        parent = object->getRootEdit();
    }
    U8 click_action = final_click_action(object);
    ECursorType cursor = UI_CURSOR_ARROW;
    switch(click_action)
    {
    case CLICK_ACTION_SIT:
        {
//          if (isAgentAvatarValid() && !gAgentAvatarp->isSitting()) // not already sitting?
// [RLVa:KB] - Checked: 2010-03-06 (RLVa-1.2.0c) | Modified: RLVa-1.2.0g
            if ( (isAgentAvatarValid() && !gAgentAvatarp->isSitting()) &&
                 ((!rlv_handler_t::isEnabled()) || (RlvActions::canSit(object, LLToolPie::getInstance()->getHoverPick().mObjectOffset))) )
// [/RLVa:KB]
            {
                cursor = UI_CURSOR_TOOLSIT;
            }
        }
        break;
    case CLICK_ACTION_BUY:
        if ( mClickActionBuyEnabled )
        {
            LLSelectNode* node = LLSelectMgr::getInstance()->getHoverNode();
            if (!node || node->mSaleInfo.isForSale())
            {
// [RLVa:KB] - @buy
                cursor = (!object || RlvActions::canBuyObject(parent ? parent->getID() : object->getID()))
                    ? UI_CURSOR_TOOLBUY
                    : ((object && object->flagHandleTouch()) || (parent && parent->flagHandleTouch())) ? UI_CURSOR_HAND : UI_CURSOR_ARROW;
// [/RLVa:KB]
//              cursor = UI_CURSOR_TOOLBUY;
            }
        }
        break;
    case CLICK_ACTION_OPEN:
        // Open always opens the parent.
        if (parent && parent->allowOpen())
        {
            cursor = UI_CURSOR_TOOLOPEN;
        }
        break;
    case CLICK_ACTION_PAY:
        if ( mClickActionPayEnabled )
        {
            if ((object && object->flagTakesMoney())
                || (parent && parent->flagTakesMoney()))
            {
                //cursor = UI_CURSOR_TOOLBUY;  FIRESTORM - pay cursor is separate from buy cursor
// [RLVa:KB] - @buy
                cursor = ((object && RlvActions::canPayObject(object->getID())) || (parent && RlvActions::canPayObject(parent->getID())))
                    ? UI_CURSOR_TOOLPAY
                    : ((object && object->flagHandleTouch()) || (parent && parent->flagHandleTouch())) ? UI_CURSOR_HAND : UI_CURSOR_ARROW;
// [/RLVa:KB]
//              cursor = UI_CURSOR_TOOLPAY;
            }
        }
        break;
    case CLICK_ACTION_ZOOM:
            cursor = UI_CURSOR_TOOLZOOMIN;
            break;
    case CLICK_ACTION_PLAY:
    case CLICK_ACTION_OPEN_MEDIA:
        // CF-PORT-NEXT(MEDIA): cursor = cursor_from_parcel_media(click_action);
        break;
    case CLICK_ACTION_DISABLED:
        break;
    default:
        break;
    }
    return cursor;
}

void LLToolPie::resetSelection()
{
    mLeftClickSelection = NULL;
    mClickActionObject = NULL;
    mClickAction = 0;
}

bool LLToolPie::walkToClickedLocation()
{
    // CF-PORT-NEXT(WORLD-PICK): click to walk needs land picks
    return false;
}

bool LLToolPie::teleportToClickedLocation()
{
    // CF-PORT-NEXT(WORLD-PICK): click to teleport needs land picks
    return false;
}

// When we get object properties after left-clicking on an object
// with left-click = buy, if it's the same object, do the buy.

// static
void LLToolPie::selectionPropertiesReceived()
{
    // Make sure all data has been received.
    // This function will be called repeatedly as the data comes in.
    if (!LLSelectMgr::getInstance()->selectGetAllValid())
    {
        return;
    }

    LLObjectSelection* selection = LLToolPie::getInstance()->getLeftClickSelection();
    if (selection)
    {
        LLViewerObject* selected_object = selection->getPrimaryObject();
        // since we don't currently have a way to lock a selection, it could have changed
        // after we initially clicked on the object
        if (selected_object == LLToolPie::getInstance()->getClickActionObject())
        {
            U8 click_action = LLToolPie::getInstance()->getClickAction();
            switch (click_action)
            {
            case CLICK_ACTION_BUY:
                if ( LLToolPie::getInstance()->mClickActionBuyEnabled )
                {
                    handle_buy();
                }
                break;
            case CLICK_ACTION_PAY:
                if ( LLToolPie::getInstance()->mClickActionPayEnabled )
                {
                    handle_give_money_dialog();
                }
                break;
            case CLICK_ACTION_OPEN:
                LLFloaterReg::showInstance("openobject");
                break;
            case CLICK_ACTION_DISABLED:
                break;
            default:
                break;
            }
        }
    }
    LLToolPie::getInstance()->resetSelection();
}

// lltoolpie.cpp, verbatim (see the cuts)
bool LLToolPie::handleHover(S32 x, S32 y, MASK mask)
{
    bool pick_rigged = false; //gSavedSettings.getBOOL("AnimatedObjectsAllowLeftClick");
    // CF-CUT(HUDTEXT): [FIRE-35019] un-highlight the previous hover object's hover text
    mHoverPick = gViewerWindow->pickImmediate(x, y, false, pick_rigged);
    LLViewerObject *parent = NULL;
    LLViewerObject *object = mHoverPick.getObject();
// [RLVa:KB] - Checked: RLVa-1.1.0
    // Blanket block all left-click special actions on objects the user can't interact with
    if ( (RlvActions::isRlvEnabled()) && (!RlvActions::canInteract(object, mHoverPick.mObjectOffset)) )
    {
        gViewerWindow->setCursor(UI_CURSOR_ARROW);
        return true;
    }
// [/RLVa:KB]
    LLSelectMgr::getInstance()->setHoverObject(object, mHoverPick.mObjectFace);
    if (object)
    {
        parent = object->getRootEdit();
    }

    // CF-CUT(CAMERA): camera steering when the left click is bound to moving (Unity's camera); with the
    // default bindings gViewerInput.isMouseBindUsed(CLICK_LEFT, MASK_NONE, MODE_THIRD_PERSON) is false.
    // handleMediaHover still runs first, as in Firestorm's condition.
    if (!handleMediaHover(mHoverPick) && false)
    {
    }
// [RLVa:KB] - Checked: RLVa-1.1.0
    else if ( (object) && (RlvActions::isRlvEnabled()) && (!RlvActions::canTouch(object, mHoverPick.mObjectOffset)) )
    {
        // Block showing the "grab" or "touch" cursor if we can't touch/grab the object
        gViewerWindow->setCursor(UI_CURSOR_ARROW);
    }
// [/RLVa:KB]
    else if (inCameraSteerMode())
    {
        // CF-CUT(CAMERA): steerCameraWithMouse(x, y);
        gViewerWindow->setCursor(UI_CURSOR_TOOLGRAB);
    }
    else
    {
        // perform a separate pick that detects transparent objects since they respond to 1-click actions
        LLPickInfo click_action_pick = gViewerWindow->pickImmediate(x, y, false, pick_rigged);

        LLViewerObject* click_action_object = click_action_pick.getObject();

        if (click_action_object && useClickAction(mask, click_action_object, click_action_object->getRootEdit()))
        {
            ECursorType cursor = cursorFromObject(click_action_object);
            gViewerWindow->setCursor(cursor);
            LL_DEBUGS("UserInput") << "hover handled by LLToolPie (inactive)" << LL_ENDL;
        }
// [RLVa:KB] - Checked: RLVa-1.1.0
        else if ( (object) && (RlvActions::isRlvEnabled()) && (!RlvActions::canTouch(object, mHoverPick.mObjectOffset)) )
        {
            // Block showing the "grab" or "touch" cursor if we can't touch/grab the object
            gViewerWindow->setCursor(UI_CURSOR_ARROW);
        }
// [/RLVa:KB]
        else if ((object && !object->isAvatar() && object->flagUsePhysics())
                 || (parent && !parent->isAvatar() && parent->flagUsePhysics()))
        {
            gViewerWindow->setCursor(UI_CURSOR_TOOLGRAB);
            LL_DEBUGS("UserInput") << "hover handled by LLToolPie (inactive)" << LL_ENDL;
        }
        else if ((!object || object->getClickAction() != CLICK_ACTION_DISABLED)
                 && ((object && object->flagHandleTouch()) || (parent && parent->flagHandleTouch()))
                 && (!object || !object->isAvatar()))
        {
            gViewerWindow->setCursor(UI_CURSOR_HAND);
            LL_DEBUGS("UserInput") << "hover handled by LLToolPie (inactive)" << LL_ENDL;
        }
        else
        {
            gViewerWindow->setCursor(UI_CURSOR_ARROW);
            LL_DEBUGS("UserInput") << "hover handled by LLToolPie (inactive)" << LL_ENDL;
        }
    }

    if (!object)
    {
        LLViewerMediaFocus::getInstance()->clearHover();
    }
    // CF-CUT(HUDTEXT): [FIRE-35019] else highlight the hover object's (root's) hover text

    return true;
}

// lltoolpie.cpp, verbatim
bool LLToolPie::handleMouseUp(S32 x, S32 y, MASK mask)
{
    if (!mDoubleClickTimer.getStarted())
    {
        mDoubleClickTimer.start();
    }
    else
    {
        mDoubleClickTimer.reset();
    }
    LLViewerObject* obj = mPick.getObject();

    stopCameraSteering();
    mMouseButtonDown = false;

    gViewerWindow->setCursor(UI_CURSOR_ARROW);
    if (hasMouseCapture())
    {
        setMouseCapture(false);
    }

    LLToolMgr::getInstance()->clearTransientTool();
    gAgentCamera.setLookAt(LOOKAT_TARGET_CONVERSATION, obj); // maybe look at object/person clicked on (CF-PORT-NEXT(LOOKAT))

    return LLTool::handleMouseUp(x, y, mask);
}

void LLToolPie::stopClickToWalk()
{
    // CF-PORT-NEXT(WORLD-PICK): click to walk (its autopilot and destination blob) is not ported
}

// lltoolpie.cpp, verbatim (see the cuts)
bool LLToolPie::handleDoubleClick(S32 x, S32 y, MASK mask)
{
    if (gDebugClicks)
    {
        LL_INFOS() << "LLToolPie handleDoubleClick (becoming mouseDown)" << LL_ENDL;
    }

    if (handleMediaDblClick(mPick))
    {
        return true;
    }

    // <FS:Ansariel> FIRE-1765: Allow double-click walk/teleport to scripted objects
    // modified for FIRE-32943 by Beq
    //if (!mDoubleClickTimer.getStarted() || (mDoubleClickTimer.getElapsedTimeF32() > 0.3f))
    // {
    //  mDoubleClickTimer.stop();
    //  return false;
    // }
    bool canDoubleClickTP = gSavedSettings.getBOOL("DoubleClickTeleport");
    bool allowDoubleClickOnScriptedObjects = gSavedSettings.getBOOL("FSAllowDoubleClickOnScriptedObjects");
    if ( canDoubleClickTP && allowDoubleClickOnScriptedObjects )
    {
        mDoubleClickTimer.stop();
        // CF-PORT-NEXT(WORLD-PICK): teleportToClickedLocation(); (double-click teleport needs world picks)
        return true;
    }
    // </FS:Ansariel>

    mDoubleClickTimer.stop();

    return false;
}
// CF-PORT-NEXT(HOVERTIPS): needs_tooltip
// CF-PORT-NEXT(HOVERTIPS): LLToolPie, LLToolPie::handleTooltipLand
// CF-PORT-NEXT(HOVERTIPS): LLToolPie, LLToolPie::handleTooltipObject

// CF-PORT-NEXT(HOVERTIPS): the object and land hover tips (handleTooltipObject(), handleTooltipLand())
bool LLToolPie::handleToolTip(S32 local_x, S32 local_y, MASK mask)
{
    return false;
}
// CF-PORT-NEXT(HOVERTIPS): show_inspector
// CF-PORT-NEXT(HOVERTIPS): show_inspector
// CF-PORT-NEXT(HOVERTIPS): LLToolPie, LLToolPie::showAvatarInspector
// CF-PORT-NEXT(HOVERTIPS): LLToolPie, LLToolPie::showObjectInspector
// CF-PORT-NEXT(HOVERTIPS): LLToolPie, LLToolPie::showObjectInspector
// CF-PORT-NEXT(MEDIA): LLToolPie, LLToolPie::playCurrentMedia
// CF-PORT-NEXT(MEDIA): LLToolPie, LLToolPie::VisitHomePage

// lltoolpie.cpp, verbatim
void LLToolPie::handleSelect()
{
    // tool is reselected when app gets focus, etc.
}

// lltoolpie.cpp, verbatim (see the cut)
void LLToolPie::handleDeselect()
{
    if( hasMouseCapture() )
    {
        setMouseCapture( false );  // Calls onMouseCaptureLost() indirectly
    }
    // remove temporary selection for pie menu
    LLSelectMgr::getInstance()->setHoverObject(NULL);

    // Menu may be still up during transfer to different tool.
    // toolfocus and toolgrab should retain menu, they will clear it if needed
    MASK override_mask = gKeyboard ? gKeyboard->currentMask(true) : 0;
    if (gMenuHolder && (!gMenuHolder->getVisible() || (override_mask & (MASK_ALT | MASK_CONTROL)) == 0))
    {
        // in most cases menu is useless without correct selection, so either keep both or discard both
        gMenuHolder->hideMenus();
        LLSelectMgr::getInstance()->validateSelection();
    }
}

// lltoolpie.cpp, verbatim
LLTool* LLToolPie::getOverrideTool(MASK mask)
{
    static LLCachedControl<bool> enable_grab(gSavedSettings, "EnableGrab");
    if (enable_grab)
    {
        if (mask == DEFAULT_GRAB_MASK)
        {
            return LLToolGrab::getInstance();
        }
        else if (mask == (MASK_CONTROL | MASK_SHIFT))
        {
            return LLToolGrab::getInstance();
        }
    }
    return LLTool::getOverrideTool(mask);
}

void LLToolPie::stopEditing()
{
    if( hasMouseCapture() )
    {
        setMouseCapture( false );  // Calls onMouseCaptureLost() indirectly
    }
}

void LLToolPie::onMouseCaptureLost()
{
    stopCameraSteering();
    mMouseButtonDown = false;
    handleMediaMouseUp();
}

void LLToolPie::stopCameraSteering()
{
    mMouseOutsideSlop = false;
}

bool LLToolPie::inCameraSteerMode()
{
    return mMouseButtonDown && mMouseOutsideSlop;
}

bool LLToolPie::outsideSlop(S32 x, S32 y, S32 start_x, S32 start_y)
{
    S32 dx = x - start_x;
    S32 dy = y - start_y;

    return (dx <= -2 || 2 <= dx || dy <= -2 || 2 <= dy);
}

void LLToolPie::render()
{
    return;
}

static void handle_click_action_play()
{
    // CF-PORT-NEXT(MEDIA): parcel media play / pause
    cf::menu::notPorted("click action: play media");
}
bool LLToolPie::shouldAllowFirstMediaInteraction(const LLPickInfo& pick, bool moap_flag)
{
    // Early failure cases
    if(!pick.getObject())
    {
        LL_WARNS() << "pick.getObject() is NULL" << LL_ENDL;
        return false;
    }

    static LLCachedControl<S32> FirstClickPref(gSavedSettings, "MediaFirstClickInteract", 1);

    // Special / early-exit cases first, then checks get more complex and needy as we go down
    // Feature disabled
    if(FirstClickPref == MEDIA_FIRST_CLICK_NONE)
    {
        return false;
    }

    // Every check beyond this point requires PRIM_MEDIA_FIRST_CLICK_INTERACT to be TRUE
    if(!moap_flag && !(FirstClickPref & MEDIA_FIRST_CLICK_BYPASS_MOAP_FLAG))
    {
        return false;
    }

    // Any object with PRIM_MEDIA_FIRST_CLICK_INTERACT set to TRUE
    if((FirstClickPref & MEDIA_FIRST_CLICK_ANY) == MEDIA_FIRST_CLICK_ANY)
    {
        return true;
    }

    // The following checks require some object information so we obtain that
    LLPointer<LLViewerObject> object = pick.getObject();
    if(object.isNull())
    {
        LL_WARNS() << "pick.getObject() is NULL" << LL_ENDL;
        return false;
    }

    // HUD attachments
    if((FirstClickPref & MEDIA_FIRST_CLICK_HUD) && object->isHUDAttachment())
    {
        return true;
    }

    // Further object detail required beyond this point
    LLSelectNode* hover_node = LLSelectMgr::instance().getHoverNode();
    if (hover_node == nullptr)
    {
        LL_WARNS() << "No Hover node" << LL_ENDL;
        return false;
    }
    LLPermissions* perms = hover_node->mPermissions;
    if(perms == nullptr)
    {
        LL_WARNS() << "LLSelectMgr::getInstance()->getHoverNode()->mPermissions is NULL" << LL_ENDL;
        return false;
    }
    LLUUID owner_id = perms->getOwner();
    LLUUID group_id = perms->getGroup();
    if(owner_id.isNull() && group_id.isNull())
    {
        LL_WARNS() << "Owner information was not reliably obtained" << LL_ENDL;
        return false;
    }

    // Own objects
    if((FirstClickPref & MEDIA_FIRST_CLICK_OWN) && owner_id == gAgent.getID())
    {
        return true;
    }
    // Check if the object is owned by a friend of the agent
    if(FirstClickPref & MEDIA_FIRST_CLICK_FRIEND)
    {
        if(LLAvatarTracker::instance().isBuddy(owner_id))
        {
            return true;
        }
    }
    // Check for objects set to or owned by the active group
    if(FirstClickPref & MEDIA_FIRST_CLICK_GROUP)
    {
        if(gAgent.isInGroup(group_id) || gAgent.isInGroup(owner_id))
        {
            return true;
        }
    }
    // This check ensures that the following conditions are met:
    // 1. The object is located in the same parcel as the agent.
    // 2. One of the following is true:
    //    a. The object is owned by the same group as the parcel.
    //    b. The object is set to the same group as the parcel.
    //    c. The object is owned by the same owner as the parcel.
    // Conditions 2a and 2b are mutually exclusive, our check is the same for both.
    if(FirstClickPref & MEDIA_FIRST_CLICK_LAND)
    {
        LLParcel* parcel = LLViewerParcelMgr::getInstance()->getAgentParcel();
        if(parcel == nullptr)
        {
            LL_WARNS() << "LLViewerParcelMgr::getInstance()->getAgentParcel() is NULL" << LL_ENDL;
            return false;
        }

        // Same parcel as the agent only
        if(!LLViewerParcelMgr::getInstance()->inAgentParcel(object->getPositionGlobal()))
        {
            LL_WARNS_ONCE() << "Object is not in the same parcel as the agent" << LL_ENDL;
            return false;
        }

        LLUUID parcel_owner = parcel->getOwnerID();
        LLUUID parcel_group = parcel->getGroupID();

        // The parcel owner and group can't both be null
        if(parcel_owner.isNull() && parcel_group.isNull())
        {
            LL_WARNS() << "Parcel owner and group are both null" << LL_ENDL;
            return false;
        }

        if(owner_id == parcel_owner || group_id == parcel_group)
        {
            return true;
        }
    }
    return false;
}

// libcrystalfrost (all four handlers): the face's LLMediaEntry and its impl come from the C#'s face table
// (cf::media_bridge::faceMedia: mep = the row, media_impl = its media id when has_impl); the impl calls are media
// bridge input events (the C# LLViewerMediaImpl runs them).
namespace
{
    LLSD mediaInput(const LLVector2& uv)
    {
        LLSD in;
        LLSD a = LLSD::emptyArray();
        a.append(uv.mV[VX]);
        a.append(uv.mV[VY]);
        in["uv"] = a;
        in["mask"] = (S32)gKeyboard->currentMask(true);
        return in;
    }
}

bool LLToolPie::handleMediaClick(const LLPickInfo& pick)
{
    //FIXME: how do we handle object in different parcel than us?
    LLParcel* parcel = LLViewerParcelMgr::getInstance()->getAgentParcel();
    LLPointer<LLViewerObject> objectp = pick.getObject();

    if (!parcel ||
        objectp.isNull() ||
        pick.mObjectFace < 0 ||
        pick.mObjectFace >= objectp->getNumTEs())
    {
        LLViewerMediaFocus::getInstance()->clearFocus();

        return false;
    }

    // Does this face have media?
    const LLTextureEntry* tep = objectp->getTE(pick.mObjectFace);
    if (!tep)
        return false;

    const cf::media_bridge::FaceMedia* mep = (tep->hasMedia())
        ? cf::media_bridge::faceMedia(objectp->getID(), pick.mObjectFace) : NULL;
    if (!mep)
        return false;

    LLUUID media_impl = mep->has_impl ? mep->media_id : LLUUID::null;

    if (gSavedSettings.getBOOL("MediaOnAPrimUI"))
    {
        if (!LLViewerMediaFocus::getInstance()->isFocusedOnFace(pick.getObject(), pick.mObjectFace) || media_impl.isNull())
        {
            // It's okay to give this a null impl
            LLViewerMediaFocus::getInstance()->setFocusFace(pick.getObject(), pick.mObjectFace, media_impl, pick.mNormal);
            if (shouldAllowFirstMediaInteraction(pick, mep->first_click_interact))
            {
                if (media_impl.notNull())
                {
                    cf::media_bridge::inputEvent("mouse_down", media_impl, mediaInput(pick.mUVCoords));
                    mMediaMouseCaptureID = mep->media_id;
                    setMouseCapture(true);
                    return true;
                }
            }
        }
        else
        {
            // Make sure keyboard focus is set to the media focus object.
            gFocusMgr.setKeyboardFocus(LLViewerMediaFocus::getInstance());
            // CF-CUT(MEDIA): LLEditMenuHandler::gEditMenuHandler = the focused impl (its edit commands are the C#'s)

            cf::media_bridge::inputEvent("mouse_down", media_impl, mediaInput(pick.mUVCoords));
            mMediaMouseCaptureID = mep->media_id;
            setMouseCapture(true);  // This object will send a mouse-up to the media when it loses capture.
        }

        return true;
    }

    LLViewerMediaFocus::getInstance()->clearFocus();

    return false;
}

bool LLToolPie::handleMediaDblClick(const LLPickInfo& pick)
{
    //FIXME: how do we handle object in different parcel than us?
    LLParcel* parcel = LLViewerParcelMgr::getInstance()->getAgentParcel();
    LLPointer<LLViewerObject> objectp = pick.getObject();

    if (!parcel ||
        objectp.isNull() ||
        pick.mObjectFace < 0 ||
        pick.mObjectFace >= objectp->getNumTEs())
    {
        LLViewerMediaFocus::getInstance()->clearFocus();

        return false;
    }

    // Does this face have media?
    const LLTextureEntry* tep = objectp->getTE(pick.mObjectFace);
    if (!tep)
        return false;

    const cf::media_bridge::FaceMedia* mep = (tep->hasMedia())
        ? cf::media_bridge::faceMedia(objectp->getID(), pick.mObjectFace) : NULL;
    if (!mep)
        return false;

    LLUUID media_impl = mep->has_impl ? mep->media_id : LLUUID::null;

    if (gSavedSettings.getBOOL("MediaOnAPrimUI"))
    {
        if (!LLViewerMediaFocus::getInstance()->isFocusedOnFace(pick.getObject(), pick.mObjectFace) || media_impl.isNull())
        {
            // It's okay to give this a null impl
            LLViewerMediaFocus::getInstance()->setFocusFace(pick.getObject(), pick.mObjectFace, media_impl, pick.mNormal);
        }
        else
        {
            // Make sure keyboard focus is set to the media focus object.
            gFocusMgr.setKeyboardFocus(LLViewerMediaFocus::getInstance());
            // CF-CUT(MEDIA): LLEditMenuHandler::gEditMenuHandler = the focused impl

            cf::media_bridge::inputEvent("double_click", media_impl, mediaInput(pick.mUVCoords));
            mMediaMouseCaptureID = mep->media_id;
            setMouseCapture(true);  // This object will send a mouse-up to the media when it loses capture.
        }

        return true;
    }

    LLViewerMediaFocus::getInstance()->clearFocus();

    return false;
}

bool LLToolPie::handleMediaHover(const LLPickInfo& pick)
{
    //FIXME: how do we handle object in different parcel than us?
    LLParcel* parcel = LLViewerParcelMgr::getInstance()->getAgentParcel();
    if (!parcel) return false;

    LLPointer<LLViewerObject> objectp = pick.getObject();

    // Early out cases.  Must clear media hover.
    // did not hit an object or did not hit a valid face
    if ( objectp.isNull() ||
        pick.mObjectFace < 0 ||
        pick.mObjectFace >= objectp->getNumTEs() )
    {
        LLViewerMediaFocus::getInstance()->clearHover();
        return false;
    }

    // Does this face have media?
    const LLTextureEntry* tep = objectp->getTE(pick.mObjectFace);
    if(!tep)
        return false;

    const cf::media_bridge::FaceMedia* mep = tep->hasMedia()
        ? cf::media_bridge::faceMedia(objectp->getID(), pick.mObjectFace) : NULL;
    if (mep
        && gSavedSettings.getBOOL("MediaOnAPrimUI"))
    {
        LLUUID media_impl = mep->has_impl ? mep->media_id : LLUUID::null;

        if(media_impl.notNull())
        {
            // Update media hover object
            if (!LLViewerMediaFocus::getInstance()->isHoveringOverFace(objectp, pick.mObjectFace))
            {
                LLViewerMediaFocus::getInstance()->setHoverFace(objectp, pick.mObjectFace, media_impl, pick.mNormal);
            }

            // If this is the focused media face, send mouse move events.
            if (LLViewerMediaFocus::getInstance()->isFocusedOnFace(objectp, pick.mObjectFace) || (shouldAllowFirstMediaInteraction(pick, mep->first_click_interact)))
            {
                cf::media_bridge::inputEvent("mouse_move", media_impl, mediaInput(pick.mUVCoords));
                // CF-PORT-NEXT(MEDIA): gViewerWindow->setCursor(media_impl->getLastSetCursor()) (the plugin's cursor)
                gViewerWindow->setCursor(UI_CURSOR_ARROW);
            }
            else
            {
                // This is not the focused face -- set the default cursor.
                gViewerWindow->setCursor(UI_CURSOR_ARROW);
            }

            return true;
        }
    }

    // In all other cases, clear media hover.
    LLViewerMediaFocus::getInstance()->clearHover();

    return false;
}

bool LLToolPie::handleMediaMouseUp()
{
    bool result = false;
    if(mMediaMouseCaptureID.notNull())
    {
        // Face media needs to know the mouse went up.
        if(cf::media_bridge::implExists(mMediaMouseCaptureID))
        {
            // This will send a mouseUp event to the plugin using the last known mouse coordinate (from a mouseDown or mouseMove), which is what we want.
            cf::media_bridge::inputEvent("capture_lost", mMediaMouseCaptureID, LLSD());
        }

        mMediaMouseCaptureID.setNull();

        result = true;
    }

    return result;
}

static void handle_click_action_open_media(LLPointer<LLViewerObject> objectp)
{
    // CF-PORT-NEXT(MEDIA): open the object's media URL
    cf::menu::notPorted("click action: open media");
}
// CF-PORT-NEXT(MEDIA): cursor_from_parcel_media


// True if we handled the event.
bool LLToolPie::handleRightClickPick()
{
    S32 x = mPick.mMousePt.mX;
    S32 y = mPick.mMousePt.mY;
    MASK mask = mPick.mKeyMask;

    if (mPick.mPickType != LLPickInfo::PICK_LAND)
    {
        LLViewerParcelMgr::getInstance()->deselectLand();
    }

    // didn't click in any UI object, so must have clicked in the world
    LLViewerObject *object = mPick.getObject();

    // Can't ignore children here.
    LLToolSelect::handleObjectSelection(mPick, false, true);

    // Spawn pie menu
    if (mPick.mPickType == LLPickInfo::PICK_LAND)
    {
        LLParcelSelectionHandle selection = LLViewerParcelMgr::getInstance()->selectParcelAt( mPick.mPosGlobal );
        gMenuHolder->setParcelSelection(selection);
        // <FS:Zi> Pie menu
        if (gSavedSettings.getBOOL("UsePieMenu"))
        {
            gPieMenuLand->show(x, y);
        }
        // </FS:Zi> Pie menu
        else
        gMenuLand->show(x, y);

        showVisualContextMenuEffect();

    }
    else if (mPick.mObjectID == gAgent.getID() )
    {
        // <FS:Zi> Pie menu
        if (gSavedSettings.getBOOL("UsePieMenu"))
        {
            if (!gPieMenuAvatarSelf)
            {
                //either at very early startup stage or at late quitting stage,
                //this event is ignored.
                return true;
            }

            gPieMenuAvatarSelf->show(x, y);
        }
        // </FS:Zi> Pie menu
        else
        {
            if(!gMenuAvatarSelf)
            {
                //either at very early startup stage or at late quitting stage,
                //this event is ignored.
                return true ;
            }

            gMenuAvatarSelf->show(x, y);
        }
    }
    else if (object)
    {
        gMenuHolder->setObjectSelection(LLSelectMgr::getInstance()->getSelection());

        bool is_other_attachment = (object->isAttachment() && !object->isHUDAttachment() && !object->permYouOwner());
        if (object->isAvatar() || is_other_attachment)
        {
            // Find the attachment's avatar
            while( object && object->isAttachment())
            {
                object = (LLViewerObject*)object->getParent();
                llassert(object);
            }

            if (!object)
            {
                return true; // unexpected, but escape
            }

            // Object is an avatar, so check for mute by id.
            LLVOAvatar* avatar = (LLVOAvatar*)object;
            std::string name = avatar->getFullname();
            std::string mute_msg;
            if (LLMuteList::getInstance()->isMuted(avatar->getID(), avatar->getFullname()))
            {
                mute_msg = LLTrans::getString("UnmuteAvatar");
            }
            else
            {
                mute_msg = LLTrans::getString("MuteAvatar");
            }

// [RLVa:KB] - Checked: 2010-04-11 (RLVa-1.2.0e) | Modified: RLVa-1.1.0l
            // Don't show the context menu on empty selection when fartouch restricted [see LLToolSelect::handleObjectSelection()]
            if ( (!rlv_handler_t::isEnabled()) || (!LLSelectMgr::getInstance()->getSelection()->isEmpty()) ||
                 (!gRlvHandler.hasBehaviour(RLV_BHVR_FARTOUCH)) )
            {
// [/RLVa:KB]
                if (is_other_attachment)
                {
                    // <FS:Zi> Pie menu
                    // gMenuAttachmentOther->getChild<LLUICtrl>("Avatar Mute")->setValue(mute_msg);
                    // gMenuAttachmentOther->show(x, y);
                    if(gSavedSettings.getBOOL("UsePieMenu"))
                    {
                        gPieMenuAttachmentOther->getChild<LLUICtrl>("Avatar Mute")->setValue(mute_msg);

                        static std::string checkmark("\xE2\x9C\x94");
                        gPieMenuAttachmentOther->getChild<LLUICtrl>("RenderNormally")->setValue((check_avatar_render_mode(0) ? (checkmark + " ") : "") + LLTrans::getString("Pie_av_render_normally"));
                        gPieMenuAttachmentOther->getChild<LLUICtrl>("DoNotRender")->setValue((check_avatar_render_mode(1) ? (checkmark + " ") : "") + LLTrans::getString("Pie_av_render_never"));
                        gPieMenuAttachmentOther->getChild<LLUICtrl>("AlwaysRenderFully")->setValue((check_avatar_render_mode(2) ? (checkmark + " ") : "") + LLTrans::getString("Pie_av_render_fully"));

                        gPieMenuAttachmentOther->show(x, y);
                    }
                    else
                    {
                        // getChild() seems to fail for LLMenuItemCallGL items, so we changed the XML instead
                        // gMenuAttachmentOther->getChild<LLUICtrl>("Avatar Mute")->setValue(mute_msg);
                        gMenuAttachmentOther->show(x, y);
                    }
                    // </FS:Zi>
                }
                else
                {
                    // <FS:Zi> Pie menu
                    // gMenuAvatarOther->getChild<LLUICtrl>("Avatar Mute")->setValue(mute_msg);
                    // gMenuAvatarOther->show(x, y);
                    if(gSavedSettings.getBOOL("UsePieMenu"))
                    {
                        gPieMenuAvatarOther->getChild<LLUICtrl>("Avatar Mute")->setValue(mute_msg);

                        static std::string checkmark("\xE2\x9C\x94");
                        gPieMenuAvatarOther->getChild<LLUICtrl>("RenderNormally")->setValue((check_avatar_render_mode(0) ? (checkmark + " ") : "") + LLTrans::getString("Pie_av_render_normally"));
                        gPieMenuAvatarOther->getChild<LLUICtrl>("DoNotRender")->setValue((check_avatar_render_mode(1) ? (checkmark + " ") : "") + LLTrans::getString("Pie_av_render_never"));
                        gPieMenuAvatarOther->getChild<LLUICtrl>("AlwaysRenderFully")->setValue((check_avatar_render_mode(2) ? (checkmark + " ") : "") + LLTrans::getString("Pie_av_render_fully"));

                        gPieMenuAvatarOther->show(x, y);
                    }
                    else
                    {
                        // getChild() seems to fail for LLMenuItemCallGL items, so we changed the XML instead
                        // gMenuAvatarOther->getChild<LLUICtrl>("Avatar Mute")->setValue(mute_msg);
                        gMenuAvatarOther->show(x, y);
                    }
                    // </FS:Zi>
                }
// [RLVa:KB] - Checked: 2010-04-11 (RLVa-1.2.0e) | Modified: RLVa-1.1.0l
            }
            else
            {
                make_ui_sound("UISndInvalidOp");
            }
// [/RLVa:KB]
        }
        else if (object->isAttachment())
        {
            // <FS:Zi> Pie menu
            if (gSavedSettings.getBOOL("UsePieMenu"))
            {
                gPieMenuAttachmentSelf->show(x, y);
            }
            // </FS:Zi> Pie menu
            else
            gMenuAttachmentSelf->show(x, y);
        }
        else
        {
            // BUG: What about chatting child objects?
            std::string name;
            LLSelectNode* node = LLSelectMgr::getInstance()->getSelection()->getFirstRootNode();
            if (node)
            {
                name = node->mName;
            }

// [RLVa:KB] - Checked: 2010-04-11 (RLVa-1.2.el) | Modified: RLVa-1.1.0l
            // Don't show the pie menu on empty selection when fartouch/interaction restricted
            // (not entirely accurate in case of Tools / Select Only XXX [see LLToolSelect::handleObjectSelection()]
            if ( (!rlv_handler_t::isEnabled()) || (!LLSelectMgr::getInstance()->getSelection()->isEmpty()) ||
                 (!gRlvHandler.hasBehaviour(RLV_BHVR_FARTOUCH)) )
            {
// [/RLVa:KB]
                // <FS:Zi> Pie menu
                // gMenuHolder->getChild<LLUICtrl>("Object Mute")->setValue(mute_msg);
                // gMenuObject->show(x, y);
                if (gSavedSettings.getBOOL("UsePieMenu"))
                {
                    std::string mute_msg;
                    if (LLMuteList::getInstance()->isMuted(object->getID(), name))
                    {
                        mute_msg = LLTrans::getString("UnmuteObject");
                    }
                    else
                    {
                        mute_msg = LLTrans::getString("MuteObject2");
                    }
                    gPieMenuObject->getChild<LLUICtrl>("Object Mute")->setValue(mute_msg);
                    gPieMenuObject->show(x, y);
                }
                else
                {
                    gMenuObject->setItemVisible("Take Multiple", (LLSelectMgr::getInstance()->getSelection()->getRootObjectCount() > 1));
                    gMenuObject->show(x, y);
                }
                // </FS:Zi>

                showVisualContextMenuEffect();
// [RLVa:KB] - Checked: 2010-04-11 (RLVa-1.2.el) | Modified: RLVa-1.1.0l
            }
            else
            {
                make_ui_sound("UISndInvalidOp");
            }
// [/RLVa:KB]
        }
    }
    else if (mPick.mParticleOwnerID.notNull())
    {
        // <FS:Ansariel> FIRE-12355: Pie menu for mute particle menu
        if (gSavedSettings.getBOOL("UsePieMenu"))
        {
            if (gPieMenuMuteParticle && mPick.mParticleOwnerID != gAgent.getID())
            {
                gPieMenuMuteParticle->show(x, y);
            }
        }
        else
        // </FS:Ansariel>
        if (gMenuMuteParticle && mPick.mParticleOwnerID != gAgent.getID())
        {
            gMenuMuteParticle->show(x,y);
        }
    }

    // non UI object - put focus back "in world"
    if (gFocusMgr.getKeyboardFocus())
    {
        gFocusMgr.setKeyboardFocus(NULL);
    }

    LLTool::handleRightMouseDown(x, y, mask);
    // We handled the event.
    return true;
}

void LLToolPie::showVisualContextMenuEffect()
{
    // VEFFECT: ShowPie
    LLHUDEffectSpiral *effectp = (LLHUDEffectSpiral *)LLHUDManager::getInstance()->createViewerEffect(LLHUDObject::LL_HUD_EFFECT_SPHERE, true);
    effectp->setPositionGlobal(mPick.mPosGlobal);
    effectp->setColor(LLColor4U(gAgent.getEffectColor()));
    effectp->setDuration(0.25f);
}

typedef enum e_near_far
{
    NEAR_INTERSECTION,
    FAR_INTERSECTION
} ENearFar;
// CF-PORT-NEXT(CAMERA): intersect_ray_with_sphere
// CF-PORT-NEXT(CAMERA): LLToolPie, LLToolPie::startCameraSteering
// CF-PORT-NEXT(CAMERA): LLToolPie, LLToolPie::steerCameraWithMouse

// <FS:ND> Keep track of name resolutions we made and delete them if needed to avoid crashing if this instance dies.
LLToolPie::~LLToolPie()
{
    std::vector< tNamecacheConnection >::iterator itr = mNamecacheConnections.begin();
    std::vector< tNamecacheConnection >::iterator itrEnd = mNamecacheConnections.end();

    while( itr != itrEnd )
    {
        itr->disconnect();
        ++itr;
    }
}
// CF-PORT-NEXT(HOVERTIPS): LLToolPie, LLToolPie::handleTooltipObjectById

// </FS:ND>
