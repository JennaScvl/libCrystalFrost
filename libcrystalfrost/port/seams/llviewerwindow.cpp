/*
 * libcrystalfrost - the UI part of newview/llviewerwindow.cpp (see llviewerwindow.h).
 *
 * Bodies verbatim, with cuts marked:
 *  - What the UI does not take goes to Firestorm's current tool (LLToolMgr: the pie, grab, camera and
 *    mouselook tools), and keys to LLViewerInput (key_bindings.xml: movement, camera); picking is Firestorm's
 *    (HUD only so far: CF-PORT-NEXT(WORLD-PICK)). LLViewerWindow::getHoverHandledByUI() tells the renderer
 *    whether a view took the hover.
 *  - CF-PORT-NEXT(GESTURES).
 *  - CF-CUT(GL): the render-debug UI toggle (the UI is always shown), the world view rectangle and camera, the
 *    debug raycast, window settings saved for the next run (Unity owns the window).
 *
 * This library is derived from the Firestorm viewer and is licensed under
 * the GNU Lesser General Public License, version 2.1.
 */
#include "llviewerprecompiledheaders.h"
#include "llviewerwindow.h"
#include "llviewernetwork.h"
#include "llstatusbar.h"
#include "llviewerparcelmgr.h"
#include "llselectmgr.h"
#include "llviewerregion.h"
#include "llworld.h"
#include "llsetkeybinddialog.h"
#include "llviewerinput.h"
#include "fscommon.h"
#include "rlvhandler.h"
#include "rlveffects.h"
#include "rlvactions.h"
#include "raytrace.h"
#include "pipeline.h"
#include "llvoavatarself.h"
#include "llvisualeffect.h"
#include "llviewertexture.h"
#include "llviewerobjectlist.h"
#include "llviewerjoystick.h"
#include "llviewerdisplay.h"
#include "llviewercamera.h"
#include "lltoolpie.h"
#include "lltoolmgr.h"
#include "lltoolfocus.h"
#include "lltooldraganddrop.h"
#include "lltoolcomp.h"         // the build tools (LLToolCompInspect, LLToolCompGun)
#include "llfloatertools.h"     // gFloaterTools (updateLayout())
#include "llhudicon.h"
#include "llfloaterreg.h"
#include "lldrawpoolalpha.h"
#include "lldrawable.h"
#include "llclickaction.h"
#include "llagentcamera.h"
#include "llagent.h"
#include "llchicletbar.h"
#include "cf_face_pick.h"

#include "fsfloaternearbychat.h"
#include "fsnearbychathub.h"
#include "llaccordionctrl.h"
#include "llappviewer.h"     // gFrameIntervalSeconds
#include "llconsole.h"
#include "llfloater.h"
#include "llfocusmgr.h"
#include "llfontfreetype.h"
#include "llfontgl.h"
#include "llglslshader.h"
#include "llkeyboard.h"
#include "lllayoutstack.h"
#include "llmenugl.h"
#include "llmodaldialog.h"
#include "llpopupview.h"
#include "llrender.h"
#include "llrootview.h"
#include "lltoolbar.h"
#include "lltoolbarview.h"
#include "lltooltip.h"
#include "llui.h"
#include "llviewercontrol.h"
#include "llviewereventrecorder.h"
#include "llviewermenu.h"

extern LLGLSLShader gUIProgram;     // llglslshader.cpp (port/stubs/cf_llui_stubs.cpp)

// llviewerwindow.cpp, verbatim
LLViewerWindow* gViewerWindow = NULL;

// llviewerwindow.cpp, verbatim
LLFrameTimer    gAwayTimer;
LLFrameTimer    gAwayTriggerTimer;

// llviewerwindow.cpp, verbatim
bool            gDebugClicks = false;
static const U8 NO_FACE = 255;

static const F32 MIN_UI_SCALE = 0.75f;
static const F32 MAX_UI_SCALE = 7.0f;
static const F32 MIN_DISPLAY_SCALE = 0.75f;

// llviewerwindow.cpp, verbatim
LLRootView* LLViewerWindow::getRootView() const
{
    return mRootView;
}

namespace
{
    // LLViewerWindow::handlePieMenu, verbatim (a file-local function here: the seam's header doesn't declare it)
    void handlePieMenu(S32 x, S32 y, MASK mask)
    {
        if (CAMERA_MODE_CUSTOMIZE_AVATAR != gAgentCamera.getCameraMode() && LLToolMgr::getInstance()->getCurrentTool() != LLToolPie::getInstance() && gAgent.isInitialized())
        {
            // If the current tool didn't process the click, we should show
            // the pie menu.  This can be done by passing the event to the pie
            // menu tool.
            LLToolPie::getInstance()->handleRightMouseDown(x, y, mask);
        }
    }
}

bool LLViewerWindow::handleAnyMouseClick(LLWindow *window, LLCoordGL pos, MASK mask, EMouseClickType clicktype, bool down, bool& is_toolmgr_action)
{
    const char* buttonname = "";
    const char* buttonstatestr = "";
    S32 x = pos.mX;
    S32 y = pos.mY;
    x = ll_round((F32)x / mDisplayScale.mV[VX]);
    y = ll_round((F32)y / mDisplayScale.mV[VY]);

    // Handle non-consuming global keybindings, like voice
    // Handle non-consuming global keybindings, like voice
    gViewerInput.handleGlobalBindsMouse(clicktype, mask, down);

    // only send mouse clicks to UI if UI is visible
    // CF-CUT(GL): if(gPipeline.hasRenderDebugFeatureMask(LLPipeline::RENDER_DEBUG_FEATURE_UI)): the UI is always shown
    {

        if (down)
        {
            buttonstatestr = "down" ;
        }
        else
        {
            buttonstatestr = "up" ;
        }

        switch (clicktype)
        {
        case CLICK_LEFT:
            mLeftMouseDown = down;
            buttonname = "Left";
            break;
        case CLICK_RIGHT:
            mRightMouseDown = down;
            buttonname = "Right";
            break;
        case CLICK_MIDDLE:
            mMiddleMouseDown = down;
            buttonname = "Middle";
            break;
        case CLICK_DOUBLELEFT:
            mLeftMouseDown = down;
            buttonname = "Left Double Click";
            break;
        case CLICK_BUTTON4:
            buttonname = "Button 4";
            break;
        case CLICK_BUTTON5:
            buttonname = "Button 5";
            break;
        default:
            break; // COUNT and NONE
        }

        LLView::sMouseHandlerMessage.clear();

        if (gMenuBarView)
        {
            // stop ALT-key access to menu
            gMenuBarView->resetMenuTrigger();
        }

        // CF-CUT(MISC): gDebugClicks logging

        // Make sure we get a corresponding mouseup event, even if the mouse leaves the window
        if (down)
            mWindow->captureMouse();
        else
            mWindow->releaseMouse();

        // Indicate mouse was active
        LLUI::getInstance()->resetMouseIdleTimer();

        // Don't let the user move the mouse out of the window until mouse up.
        if( LLToolMgr::getInstance()->getCurrentTool()->clipMouseWhenDown() )
        {
            mWindow->setMouseClipping(down);
        }

        LLMouseHandler* mouse_captor = gFocusMgr.getMouseCapture();
        if( mouse_captor )
        {
            S32 local_x;
            S32 local_y;
            mouse_captor->screenPointToLocal( x, y, &local_x, &local_y );
            if (LLView::sDebugMouseHandling)
            {
                LL_INFOS() << buttonname << " Mouse " << buttonstatestr << " handled by captor " << mouse_captor->getName() << LL_ENDL;
            }

            bool r = mouse_captor->handleAnyMouseClick(local_x, local_y, mask, clicktype, down);
            if (r) {

                LL_DEBUGS() << "LLViewerWindow::handleAnyMouseClick viewer with mousecaptor calling updatemouseeventinfo - local_x|global x  "<< local_x << " " << x  << "local/global y " << local_y << " " << y << LL_ENDL;

                LLViewerEventRecorder::instance().setMouseGlobalCoords(x,y);
                LLViewerEventRecorder::instance().logMouseEvent(std::string(buttonstatestr),std::string(buttonname));

            }
            else if (down && clicktype == CLICK_RIGHT)
            {
                handlePieMenu(x, y, mask);
                r = true;
            }
            return r;
        }

        // Mark the click as handled and return if we aren't within the root view to avoid spurious bugs
        if( !mRootView->pointInView(x, y) )
        {
            return true;
        }
        // Give the UI views a chance to process the click

        bool r= mRootView->handleAnyMouseClick(x, y, mask, clicktype, down) ;
        if (r)
        {

            LL_DEBUGS() << "LLViewerWindow::handleAnyMouseClick calling updatemouseeventinfo - global x  "<< " " << x   << "global y " << y  << "buttonstate: " << buttonstatestr << " buttonname " << buttonname << LL_ENDL;

            LLViewerEventRecorder::instance().setMouseGlobalCoords(x,y);

            // Clear local coords - this was a click on root window so these are not needed
            // By not including them, this allows the test skeleton generation tool to be smarter when generating code
            // the code generator can be smarter because when local coords are present it can try the xui path with local coords
            // and fallback to global coordinates only if needed.
            // The drawback to this approach is sometimes a valid xui path will appear to work fine, but NOT interact with the UI element
            // (VITA support not implemented yet or not visible to VITA due to widget further up xui path not being visible to VITA)
            // For this reason it's best to provide hints where possible here by leaving out local coordinates
            LLViewerEventRecorder::instance().setMouseLocalCoords(-1,-1);
            LLViewerEventRecorder::instance().logMouseEvent(buttonstatestr,buttonname);

            if (LLView::sDebugMouseHandling)
            {
                LL_INFOS() << buttonname << " Mouse " << buttonstatestr << " " << LLViewerEventRecorder::instance().get_xui()   << LL_ENDL;
            }
            return true;
        } else if (LLView::sDebugMouseHandling)
            {
                LL_INFOS() << buttonname << " Mouse " << buttonstatestr << " not handled by view" << LL_ENDL;
            }
    }

    // Do not allow tool manager to handle mouseclicks if we have disconnected
    if(!gDisconnected && LLToolMgr::getInstance()->getCurrentTool()->handleAnyMouseClick( x, y, mask, clicktype, down ) )
    {
        LLViewerEventRecorder::instance().clear_xui();
        is_toolmgr_action = true;
        return true;
    }

    if (down && clicktype == CLICK_RIGHT)
    {
        handlePieMenu(x, y, mask);
        return true;
    }

    // If we got this far on a down-click, it wasn't handled.
    // Up-clicks, though, are always handled as far as the OS is concerned.
    bool default_rtn = !down;
    return default_rtn;
}

bool LLViewerWindow::handleMouseDown(LLWindow *window,  LLCoordGL pos, MASK mask)
{
    mAllowMouseDragging = false;
    if (!mMouseDownTimer.getStarted())
    {
        mMouseDownTimer.start();
    }
    else
    {
        mMouseDownTimer.reset();
    }
    bool down = true;
    //handleMouse() loops back to LLViewerWindow::handleAnyMouseClick
    return gViewerInput.handleMouse(window, pos, mask, CLICK_LEFT, down);
}

bool LLViewerWindow::handleDoubleClick(LLWindow *window,  LLCoordGL pos, MASK mask)
{
    // try handling as a double-click first, then a single-click if that
    // wasn't handled.
    bool down = true;
    if (gViewerInput.handleMouse(window, pos, mask, CLICK_DOUBLELEFT, down))
    {
        return true;
    }
    return handleMouseDown(window, pos, mask);
}

bool LLViewerWindow::handleMouseUp(LLWindow *window,  LLCoordGL pos, MASK mask)
{
    if (mMouseDownTimer.getStarted())
    {
        mMouseDownTimer.stop();
    }
    bool down = false;
    return gViewerInput.handleMouse(window, pos, mask, CLICK_LEFT, down);
}
bool LLViewerWindow::handleRightMouseDown(LLWindow *window,  LLCoordGL pos, MASK mask)
{
    bool down = true;
    return gViewerInput.handleMouse(window, pos, mask, CLICK_RIGHT, down);
}

bool LLViewerWindow::handleRightMouseUp(LLWindow *window,  LLCoordGL pos, MASK mask)
{
    bool down = false;
    return gViewerInput.handleMouse(window, pos, mask, CLICK_RIGHT, down);
}

bool LLViewerWindow::handleMiddleMouseDown(LLWindow *window,  LLCoordGL pos, MASK mask)
{
    bool down = true;
    gViewerInput.handleMouse(window, pos, mask, CLICK_MIDDLE, down);

    // Always handled as far as the OS is concerned.
    return true;
}

bool LLViewerWindow::handleMiddleMouseUp(LLWindow *window,  LLCoordGL pos, MASK mask)
{
    bool down = false;
    gViewerInput.handleMouse(window, pos, mask, CLICK_MIDDLE, down);

    // Always handled as far as the OS is concerned.
    return true;
}

// WARNING: this is potentially called multiple times per frame
void LLViewerWindow::handleMouseMove(LLWindow *window,  LLCoordGL pos, MASK mask)
{
    S32 x = pos.mX;
    S32 y = pos.mY;

    x = ll_round((F32)x / mDisplayScale.mV[VX]);
    y = ll_round((F32)y / mDisplayScale.mV[VY]);

    mMouseInWindow = true;

    // Save mouse point for access during idle() and display()

    LLCoordGL mouse_point(x, y);

    if (mouse_point != mCurrentMousePoint)
    {
        LLUI::getInstance()->resetMouseIdleTimer();
    }

    saveLastMouse(mouse_point);

    mWindow->showCursorFromMouseMove();

    if (!gDisconnected)
    {
        if (gAwayTimer.getElapsedTimeF32() > LLAgent::MIN_AFK_TIME)
    {
        gAgent.clearAFK();
    }
        else
        {
            gAwayTriggerTimer.reset();
        }
    }
}

void LLViewerWindow::handleMouseLeave(LLWindow *window)
{
    // Note: we won't get this if we have captured the mouse.
    llassert( gFocusMgr.getMouseCapture() == NULL );
    mMouseInWindow = false;
    LLToolTipMgr::instance().blockToolTips();
}

bool LLViewerWindow::handleTranslatedKeyDown(KEY key,  MASK mask, bool repeated)
{
    // Handle non-consuming global keybindings, like voice
    // Never affects event processing.
    gViewerInput.handleGlobalBindsKeyDown(key, mask);

    if (gAwayTimer.getElapsedTimeF32() > LLAgent::MIN_AFK_TIME)
    {
        gAgent.clearAFK();
    }
    else
    {
        gAwayTriggerTimer.reset();
    }

    // *NOTE: We want to interpret KEY_RETURN later when it arrives as
    // a Unicode char, not as a keydown.  Otherwise when client frame
    // rate is really low, hitting return sends your chat text before
    // it's all entered/processed.
    if (key == KEY_RETURN && mask == MASK_NONE)
    {
        // RIDER: although, at times some of the controlls (in particular the CEF viewer
        // would like to know about the KEYDOWN for an enter key... so ask and pass it along.
        LLFocusableElement* keyboard_focus = gFocusMgr.getKeyboardFocus();
        if (keyboard_focus && !keyboard_focus->wantsReturnKey())
            return false;
    }

    // remaps, handles ignored cases and returns back to viewer window.
    return gViewerInput.handleKey(key, mask, repeated);
}

// llviewerwindow.cpp, verbatim
void LLViewerWindow::handleScanKey(KEY key, bool key_down, bool key_up, bool key_level)
{
    LLViewerJoystick::getInstance()->setCameraNeedsUpdate(true);
    gViewerInput.scanKey(key, key_down, key_up, key_level);
    return; // Be clear this function returns nothing
}

bool LLViewerWindow::handleTranslatedKeyUp(KEY key,  MASK mask)
{
    // Handle non-consuming global keybindings, like voice
    // Never affects event processing.
    gViewerInput.handleGlobalBindsKeyUp(key, mask);

    // Let the inspect tool code check for ALT key to set LLToolSelectRect active instead LLToolCamera
    LLToolCompInspect * tool_inspectp = LLToolCompInspect::getInstance();
    if (LLToolMgr::getInstance()->getCurrentTool() == tool_inspectp)
    {
        tool_inspectp->keyUp(key, mask);
    }

    return gViewerInput.handleKeyUp(key, mask);
}

void LLViewerWindow::handleScrollWheel(LLWindow *window,  S32 clicks)
{
    handleScrollWheel( clicks );
}

void LLViewerWindow::handleScrollHWheel(LLWindow *window,  S32 clicks)
{
    handleScrollHWheel(clicks);
}

void LLViewerWindow::reshape(S32 width, S32 height)
{
    // Destroying the window at quit time generates spurious
    // reshape messages.  We don't care about these, and we
    // don't want to send messages because the message system
    // may have been destructed.
    if (!LLApp::isExiting())
    {
        // CF-CUT(GL): gWindowResized

        // update our window rectangle
        mWindowRectRaw.mRight = mWindowRectRaw.mLeft + width;
        mWindowRectRaw.mTop = mWindowRectRaw.mBottom + height;

        // CF-CUT(GL): //glViewport(0, 0, width, height );

        LLViewerCamera * camera = LLViewerCamera::getInstance(); // simpleton, might not exist
        if (height > 0 && camera)
        {
            camera->setViewHeightInPixels( getWorldViewRectRaw().getHeight() );
            camera->setAspect( getWorldViewAspectRatio() );
        }

        calcDisplayScale();

        bool display_scale_changed = mDisplayScale != LLUI::getScaleFactor();
        LLUI::setScaleFactor(mDisplayScale);
        LLFontGL::sResolutionGeneration++;

        // update our window rectangle
        mWindowRectScaled.mRight = mWindowRectScaled.mLeft + ll_round((F32)width / mDisplayScale.mV[VX]);
        mWindowRectScaled.mTop = mWindowRectScaled.mBottom + ll_round((F32)height / mDisplayScale.mV[VY]);

        // CF-CUT(GL): setup2DViewport();

        // Inform lower views of the change
        // round up when converting coordinates to make sure there are no gaps at edge of window
        LLView::sForceReshape = display_scale_changed;
        mRootView->reshape(llceil((F32)width / mDisplayScale.mV[VX]), llceil((F32)height / mDisplayScale.mV[VY]));
        // CF-PORT-NEXT(UI): FSPanelLogin::reshapePanel() on a display scale change (the login panel is Unity's)
        LLView::sForceReshape = false;

        // CF-CUT(GL): LLHUDObject::reshapeAll() (the world's text), sendShapeToSim(), the window size settings and
        // statistics (Unity owns the window)

        LLLayoutStack::updateClass();
    }
}

void LLViewerWindow::draw()
{

//#if LL_DEBUG
    LLView::sIsDrawing = true;
//#endif
    stop_glerror();

    LLUI::setLineWidth(1.f);

    // Reset any left-over transforms
    gGL.matrixMode(LLRender::MM_MODELVIEW);

    gGL.loadIdentity();

    //S32 screen_x, screen_y;

    // libcrystalfrost: !LLPipeline::RenderUIBuffer
    {
        LLView::sDirtyRect = getWindowRectScaled();
    }

    // CF-CUT(MISC): the DisplayTimecode debug block

    // Draw all nested UI views.
    // No translation needed, this view is glued to 0,0

    gUIProgram.bind();
    gGL.color4f(1, 1, 1, 1);

    gGL.pushMatrix();
    LLUI::pushMatrix();
    {
        // scale view by UI global scale factor and aspect ratio correction factor
        gGL.scaleUI(mDisplayScale.mV[VX], mDisplayScale.mV[VY], 1.f);

        LLVector2 old_scale_factor = LLUI::getScaleFactor();
        // CF-CUT(GL): the camera zoom transform (high resolution snapshots)

        // CF-CUT(TOOLS): Draw tool specific overlay on world
        // CF-CUT(GL): <exodus> the mouselook HUD and the mouselook instructions (they draw over the world view)

        // Draw all nested UI views.
        // No translation needed, this view is glued to 0,0
        mRootView->draw();

        // CF-CUT(MISC): LLView::sDebugRects (gToolTipView->drawStickyRect())

        // Draw optional on-top-of-everyone view
        LLUICtrl* top_ctrl = gFocusMgr.getTopCtrl();
        if (top_ctrl && top_ctrl->getVisible())
        {
            S32 screen_x, screen_y;
            top_ctrl->localPointToScreen(0, 0, &screen_x, &screen_y);

            gGL.matrixMode(LLRender::MM_MODELVIEW);
            LLUI::pushMatrix();
            LLUI::translate( (F32) screen_x, (F32) screen_y);
            top_ctrl->draw();
            LLUI::popMatrix();
        }

        // CF-CUT(MISC): the overlay title (gShowOverlayTitle)

        LLUI::setScaleFactor(old_scale_factor);
    }
    LLUI::popMatrix();
    gGL.popMatrix();

    gUIProgram.unbind();

    LLView::sIsDrawing = false;
}

// Takes a single keyup event, usually when UI is visible
bool LLViewerWindow::handleKeyUp(KEY key, MASK mask)
{
    if (LLSetKeyBindDialog::recordKey(key, mask, false))
    {
        LL_DEBUGS() << "KeyUp handled by LLSetKeyBindDialog" << LL_ENDL;
        LLViewerEventRecorder::instance().logKeyEvent(key, mask);
        return true;
    }

    LLFocusableElement* keyboard_focus = gFocusMgr.getKeyboardFocus();

    if (keyboard_focus
        && !(mask & (MASK_CONTROL | MASK_ALT))
        && !gFocusMgr.getKeystrokesOnly())
    {
        // We have keyboard focus, and it's not an accelerator
        if (keyboard_focus && keyboard_focus->wantsKeyUpKeyDown())
        {
            return keyboard_focus->handleKeyUp(key, mask, false);
        }
        else if (key < 0x80)
        {
            // Not a special key, so likely (we hope) to generate a character.  Let it fall through to character handler first.
            return (gFocusMgr.getKeyboardFocus() != NULL);
        }
    }

    if (keyboard_focus)
    {
        if (keyboard_focus->handleKeyUp(key, mask, false))
        {
            LL_DEBUGS() << "LLviewerWindow::handleKeyUp - in 'traverse up' - no loops seen... just called keyboard_focus->handleKeyUp and it returned true" << LL_ENDL;
            LLViewerEventRecorder::instance().logKeyEvent(key, mask);
            return true;
        }
        else
        {
            LL_DEBUGS() << "LLviewerWindow::handleKeyUp - in 'traverse up' - no loops seen... just called keyboard_focus->handleKeyUp and it returned false" << LL_ENDL;
        }
    }

    // CF-PORT-NEXT(GESTURES): Try for a new-format gesture (LLGestureMgr::instance().triggerGestureRelease(key, mask))
    //Old format gestures do not support this, so no need to implement it.

    // don't pass keys on to world when something in ui has focus
    return gFocusMgr.childHasKeyboardFocus(mRootView)
        || LLMenuGL::getKeyboardMode()
        || (gMenuBarView && gMenuBarView->getHighlightedItem() && gMenuBarView->getHighlightedItem()->isActive());
}

// Takes a single keydown event, usually when UI is visible
bool LLViewerWindow::handleKey(KEY key, MASK mask)
{
    // hide tooltips on keypress
    LLToolTipMgr::instance().blockToolTips();

    // Menus get handled on key down instead of key up
    // so keybindings have to be recorded before that
    if (LLSetKeyBindDialog::recordKey(key, mask, true))
    {
        LL_DEBUGS() << "Key handled by LLSetKeyBindDialog" << LL_ENDL;
        LLViewerEventRecorder::instance().logKeyEvent(key,mask);
        return true;
    }

    LLFocusableElement* keyboard_focus = gFocusMgr.getKeyboardFocus();

    if (keyboard_focus
        && !gFocusMgr.getKeystrokesOnly())
    {
        //Most things should fall through, but mouselook is an exception,
        //don't switch to mouselook if any floater has focus
        // <FS:Ansariel> FIRE-31852: Now it aggressively executes gestures within focussed floaters...
        //if ((key == KEY_MOUSELOOK) && !(mask & (MASK_CONTROL | MASK_ALT)))
        //{
        //    return true;
        //}

        //LLUICtrl* cur_focus = dynamic_cast<LLUICtrl*>(keyboard_focus);
        //if (cur_focus && cur_focus->acceptsTextInput())
        // </FS:Ansariel>
        {
            // CF-CUT(WINDOW): the Windows Alt Gr check (LLWindowWin32's raw key; Unity sends Alt Gr characters as
            // characters)

            if (!(mask & (MASK_CONTROL | MASK_ALT)))
            {
                // We have keyboard focus, and it's not an accelerator
                if (keyboard_focus && keyboard_focus->wantsKeyUpKeyDown())
                {
                    return keyboard_focus->handleKey(key, mask, false);
                }
                else if (key < 0x80)
                {
                    // Not a special key, so likely (we hope) to generate a character.  Let it fall through to character handler first.
                    return true;
                }
            }
        }
    }

    // let menus handle navigation keys for navigation
    if ((gMenuBarView && gMenuBarView->handleKey(key, mask, true))
        ||(gLoginMenuBarView && gLoginMenuBarView->handleKey(key, mask, true))
        ||(gMenuHolder && gMenuHolder->handleKey(key, mask, true)))
    {
        LL_DEBUGS() << "LLviewerWindow::handleKey handle nav keys for nav" << LL_ENDL;
        LLViewerEventRecorder::instance().logKeyEvent(key,mask);
        return true;
    }


    // give menus a chance to handle modified (Ctrl, Alt) shortcut keys before current focus
    // as long as focus isn't locked
    if (mask & (MASK_CONTROL | MASK_ALT) && !gFocusMgr.focusLocked())
    {
        // Check the current floater's menu first, if it has one.
        if (gFocusMgr.keyboardFocusHasAccelerators()
            && keyboard_focus
            && keyboard_focus->handleKey(key,mask,false))
        {
            LLViewerEventRecorder::instance().logKeyEvent(key,mask);
            return true;
        }

        if (gAgent.isInitialized()
            && (gAgent.getTeleportState() == LLAgent::TELEPORT_NONE || gAgent.getTeleportState() == LLAgent::TELEPORT_LOCAL)
            && gMenuBarView
            && gMenuBarView->handleAcceleratorKey(key, mask))
        {
            LLViewerEventRecorder::instance().logKeyEvent(key, mask);
            return true;
        }

        if (gLoginMenuBarView && gLoginMenuBarView->handleAcceleratorKey(key, mask))
        {
            LLViewerEventRecorder::instance().logKeyEvent(key,mask);
            return true;
        }
    }

    // give floaters first chance to handle TAB key
    // so frontmost floater gets focus
    // if nothing has focus, go to first or last UI element as appropriate
    if (key == KEY_TAB && (mask & MASK_CONTROL || keyboard_focus == NULL))
    {
        LL_WARNS() << "LLviewerWindow::handleKey give floaters first chance at tab key " << LL_ENDL;
        if (gMenuHolder) gMenuHolder->hideMenus();

        // if CTRL-tabbing (and not just TAB with no focus), go into window cycle mode
        gFloaterView->setCycleMode((mask & MASK_CONTROL) != 0);

        // do CTRL-TAB and CTRL-SHIFT-TAB logic
        if (mask & MASK_SHIFT)
        {
            mRootView->focusPrevRoot();
        }
        else
        {
            mRootView->focusNextRoot();
        }
        LLViewerEventRecorder::instance().logKeyEvent(key,mask);
        return true;
    }
    // hidden edit menu for cut/copy/paste
    if (gEditMenu && gEditMenu->handleAcceleratorKey(key, mask))
    {
        LLViewerEventRecorder::instance().logKeyEvent(key,mask);
        return true;
    }

    LLFloater* focused_floaterp = gFloaterView->getFocusedFloater();
    std::string focusedFloaterName = (focused_floaterp ? focused_floaterp->getInstanceName() : "");

    if( keyboard_focus )
    {
        // <FS:Ansariel> [FS Communication UI]
        static LLCachedControl<bool> key_move(gSavedSettings, "ArrowKeysAlwaysMove");
        if(FSNearbyChat::instance().defaultChatBarHasFocus() &&
           (FSNearbyChat::instance().defaultChatBarIsIdle() ||
            key_move()))
        {
            // let Control-Up and Control-Down through for chat line history,
            //<FS:TS> Control-Right and Control-Left too for chat line editing
            if (!(key == KEY_UP && mask == MASK_CONTROL)
                && !(key == KEY_DOWN && mask == MASK_CONTROL)
                && !(key == KEY_LEFT && mask == MASK_CONTROL)
                && !(key == KEY_RIGHT && mask == MASK_CONTROL))
            {
                switch (key)
                {
                    case KEY_LEFT:
                    case KEY_RIGHT:
                    case KEY_UP:
                    case KEY_DOWN:
                    case KEY_PAGE_UP: //jump
                    case KEY_PAGE_DOWN: // down
                    case KEY_HOME: // toggle fly
                        // when chatbar is empty or ArrowKeysAlwaysMove set,
                        // pass arrow keys on to avatar...
                        return false;
                    default:
                        break;
                }
            }
        }
        // </FS:Ansariel> [FS Communication UI]

        if (keyboard_focus->handleKey(key, mask, false))
        {

            LL_DEBUGS("Window") << "LLViewerWindow::handleKey - in 'traverse up' - no loops seen... just called keyboard_focus->handleKey and it returned true" << LL_ENDL;
            LLViewerEventRecorder::instance().logKeyEvent(key,mask);
            return true;
        }
        else
        {
            LL_DEBUGS("Window") << "LLViewerWindow::handleKey - in 'traverse up' - no loops seen... just called keyboard_focus->handleKey and it returned false" << LL_ENDL;
        }
    }

    if( LLToolMgr::getInstance()->getCurrentTool()->handleKey(key, mask) )
    {
        LL_DEBUGS("Window") << "LLViewerWindow::handleKey toolbar handling?" << LL_ENDL;
        LLViewerEventRecorder::instance().logKeyEvent(key,mask);
        return true;
    }

    // CF-PORT-NEXT(GESTURES): Try for a new-format gesture (LLGestureMgr::instance().triggerGesture(key, mask)),
    // then an old-format gesture trigger (gGestureList.trigger(key, mask))

    // If "Pressing letter keys starts local chat" option is selected, we are not in mouselook,
    // no view has keyboard focus, this is a printable character key (and no modifier key is
    // pressed except shift), then give focus to nearby chat (STORM-560)

    // <FS:Ansariel> [FS Communication UI]
    // -- Also removed !gAgentCamera.cameraMouselook() because of FIRE-10906; Pressing letter keys SHOULD move focus to chat when this option is enabled, regardless of being in mouselook or not
    // -- The need to press Enter key while being in mouselook mode every time to say a sentence is not too coherent with user's expectation, if he/she checked "starts local chat"
    // -- Also check for KEY_DIVIDE as we remapped VK_OEM_2 to KEY_DIVIDE in LLKeyboardWin32 to fix starting gestures
    static LLCachedControl<bool> LetterKeysAffectsMovementNotFocusChatBar(gSavedSettings, "LetterKeysAffectsMovementNotFocusChatBar");
    static LLCachedControl<bool> fsLetterKeysFocusNearbyChatBar(gSavedSettings, "FSLetterKeysFocusNearbyChatBar");
    static LLCachedControl<bool> fsNearbyChatbar(gSavedSettings, "FSNearbyChatbar");
    if ( !LetterKeysAffectsMovementNotFocusChatBar &&
#if LL_WINDOWS
        !keyboard_focus && ((key < 0x80 && (mask == MASK_NONE || mask == MASK_SHIFT)) || (key == KEY_DIVIDE && mask == MASK_SHIFT)) )
#else
        !keyboard_focus && key < 0x80 && (mask == MASK_NONE || mask == MASK_SHIFT) )
#endif
    {
        FSFloaterNearbyChat* nearby_chat = FSFloaterNearbyChat::findInstance();
        if (fsLetterKeysFocusNearbyChatBar && fsNearbyChatbar && nearby_chat && nearby_chat->getVisible())
        {
            nearby_chat->setFocus(true);
        }
        else
        {
            FSNearbyChat::instance().showDefaultChatBar(true);
        }
        return true;
    }
    // </FS:Ansariel> [FS Communication UI]

    // give menus a chance to handle unmodified accelerator keys
    if (gAgent.isInitialized()
        && (gAgent.getTeleportState() == LLAgent::TELEPORT_NONE || gAgent.getTeleportState() == LLAgent::TELEPORT_LOCAL)
        && gMenuBarView
        && gMenuBarView->handleAcceleratorKey(key, mask))
    {
        LLViewerEventRecorder::instance().logKeyEvent(key, mask);
        return true;
    }

    if (gLoginMenuBarView && gLoginMenuBarView->handleAcceleratorKey(key, mask))
    {
        return true;
    }

    // don't pass keys on to world when something in ui has focus
    return gFocusMgr.childHasKeyboardFocus(mRootView)
        || LLMenuGL::getKeyboardMode()
        || (gMenuBarView && gMenuBarView->getHighlightedItem() && gMenuBarView->getHighlightedItem()->isActive());
}


bool LLViewerWindow::handleUnicodeChar(llwchar uni_char, MASK mask)
{
    // HACK:  We delay processing of return keys until they arrive as a Unicode char,
    // so that if you're typing chat text at low frame rate, we don't send the chat
    // until all keystrokes have been entered. JC
    // HACK: Numeric keypad <enter> on Mac is Unicode 3
    // HACK: Control-M on Windows is Unicode 13
    if ((uni_char == 13 && mask != MASK_CONTROL)
        || (uni_char == 3 && mask == MASK_NONE) )
    {
        if (mask != MASK_ALT)
        {
            // remaps, handles ignored cases and returns back to viewer window.
            return gViewerInput.handleKey(KEY_RETURN, mask, gKeyboard->getKeyRepeated(KEY_RETURN));
        }
    }

    // let menus handle navigation (jump) keys
    if (gMenuBarView && gMenuBarView->handleUnicodeChar(uni_char, true))
    {
        return true;
    }

    // Traverses up the hierarchy
    LLFocusableElement* keyboard_focus = gFocusMgr.getKeyboardFocus();
    if( keyboard_focus )
    {
        if (keyboard_focus->handleUnicodeChar(uni_char, false))
        {
            return true;
        }

        return true;
    }

    return false;
}


void LLViewerWindow::handleScrollWheel(S32 clicks)
{
    LLUI::getInstance()->resetMouseIdleTimer();

    LLMouseHandler* mouse_captor = gFocusMgr.getMouseCapture();
    if( mouse_captor )
    {
        S32 local_x;
        S32 local_y;
        mouse_captor->screenPointToLocal( mCurrentMousePoint.mX, mCurrentMousePoint.mY, &local_x, &local_y );
        mouse_captor->handleScrollWheel(local_x, local_y, clicks);
        if (LLView::sDebugMouseHandling)
        {
            LL_INFOS("Window") << "Scroll Wheel handled by captor " << mouse_captor->getName() << LL_ENDL;
        }
        return;
    }

    LLUICtrl* top_ctrl = gFocusMgr.getTopCtrl();
    if (top_ctrl)
    {
        S32 local_x;
        S32 local_y;
        top_ctrl->screenPointToLocal( mCurrentMousePoint.mX, mCurrentMousePoint.mY, &local_x, &local_y );
        if (top_ctrl->handleScrollWheel(local_x, local_y, clicks)) return;
    }

    if (mRootView->handleScrollWheel(mCurrentMousePoint.mX, mCurrentMousePoint.mY, clicks) )
    {
        if (LLView::sDebugMouseHandling)
        {
            LL_INFOS() << "Scroll Wheel" << LLView::sMouseHandlerMessage << LL_ENDL;
        }
        return;
    }
    else if (LLView::sDebugMouseHandling)
    {
        LL_INFOS("Window") << "Scroll Wheel not handled by view" << LL_ENDL;
    }

    // CF-CUT(TOOLS): Zoom the camera in and out behavior (gAgentCamera.handleScrollWheel(clicks): Unity's camera)

    return;
}

void LLViewerWindow::handleScrollHWheel(S32 clicks)
{
    // CF-CUT(MISC): LLAppViewer::instance()->quitRequested()

    LLUI::getInstance()->resetMouseIdleTimer();

    LLMouseHandler* mouse_captor = gFocusMgr.getMouseCapture();
    if (mouse_captor)
    {
        S32 local_x;
        S32 local_y;
        mouse_captor->screenPointToLocal(mCurrentMousePoint.mX, mCurrentMousePoint.mY, &local_x, &local_y);
        mouse_captor->handleScrollHWheel(local_x, local_y, clicks);
        if (LLView::sDebugMouseHandling)
        {
            LL_INFOS("Window") << "Scroll Horizontal Wheel handled by captor " << mouse_captor->getName() << LL_ENDL;
        }
        return;
    }

    LLUICtrl* top_ctrl = gFocusMgr.getTopCtrl();
    if (top_ctrl)
    {
        S32 local_x;
        S32 local_y;
        top_ctrl->screenPointToLocal(mCurrentMousePoint.mX, mCurrentMousePoint.mY, &local_x, &local_y);
        if (top_ctrl->handleScrollHWheel(local_x, local_y, clicks)) return;
    }

    if (mRootView->handleScrollHWheel(mCurrentMousePoint.mX, mCurrentMousePoint.mY, clicks))
    {
        if (LLView::sDebugMouseHandling)
        {
            LL_INFOS() << "Scroll Horizontal Wheel" << LLView::sMouseHandlerMessage << LL_ENDL;
        }
        return;
    }
    else if (LLView::sDebugMouseHandling)
    {
        LL_INFOS("Window") << "Scroll Horizontal Wheel not handled by view" << LL_ENDL;
    }

    return;
}

void LLViewerWindow::addPopup(LLView* popup)
{
    if (mPopupView)
    {
        mPopupView->addPopup(popup);
    }
}

void LLViewerWindow::removePopup(LLView* popup)
{
    if (mPopupView)
    {
        mPopupView->removePopup(popup);
    }
}

void LLViewerWindow::clearPopups()
{
    if (mPopupView)
    {
        mPopupView->clearPopups();
    }
}

void LLViewerWindow::updateUI()
{
    LL_PROFILE_ZONE_SCOPED_CATEGORY_UI;

    static std::string last_handle_msg;

    {
        LL_PROFILE_ZONE_NAMED("UI updateClass");
        LLConsole::updateClass();

        // execute postponed arrange calls
        LLAccordionCtrl::updateClass();
        // animate layout stacks so we have up to date rect for world view
        LLLayoutStack::updateClass();
    }

    // CF-CUT(GL): use full window for world view when not rendering UI (updateWorldViewRect(): the world view is
    // Unity's)

    LLView::sMouseHandlerMessage.clear();

    S32 x = mCurrentMousePoint.mX;
    S32 y = mCurrentMousePoint.mY;

    MASK    mask = gKeyboard->currentMask(true);

    // CF-CUT(GL): the RENDER_DEBUG_RAYCAST debug raycast

    updateMouseDelta();
    updateKeyboardFocus();

    bool handled = false;

    LLUICtrl* top_ctrl = gFocusMgr.getTopCtrl();
    LLMouseHandler* mouse_captor = gFocusMgr.getMouseCapture();
    LLView* captor_view = dynamic_cast<LLView*>(mouse_captor);

    //FIXME: only include captor and captor's ancestors if mouse is truly over them --RN

    //build set of views containing mouse cursor by traversing UI hierarchy and testing
    //screen rect against mouse cursor
    view_handle_set_t mouse_hover_set;

    // constraint mouse enter events to children of mouse captor
    LLView* root_view = captor_view;

    // if mouse captor doesn't exist or isn't a LLView
    // then allow mouse enter events on entire UI hierarchy
    if (!root_view)
    {
        root_view = mRootView;
    }

    // CF-CUT(MISC): the DumpMenuHolderSize debug dump

    // only update mouse hover set when UI is visible (since we shouldn't send hover events to invisible UI
    // CF-CUT(GL): if (gPipeline.hasRenderDebugFeatureMask(LLPipeline::RENDER_DEBUG_FEATURE_UI)): always
    {
        // include all ancestors of captor_view as automatically having mouse
        if (captor_view)
        {
            LLView* captor_parent_view = captor_view->getParent();
            while(captor_parent_view)
            {
                mouse_hover_set.insert(captor_parent_view->getHandle());
                captor_parent_view = captor_parent_view->getParent();
            }
        }

        // aggregate visible views that contain mouse cursor in display order
        LLPopupView::popup_list_t popups = mPopupView->getCurrentPopups();

        for(LLPopupView::popup_list_t::iterator popup_it = popups.begin(); popup_it != popups.end(); ++popup_it)
        {
            LLView* popup = popup_it->get();
            if (popup && popup->calcScreenBoundingRect().pointInRect(x, y))
            {
                // iterator over contents of top_ctrl, and throw into mouse_hover_set
                for (LLView::tree_iterator_t it = popup->beginTreeDFS();
                    it != popup->endTreeDFS();
                    ++it)
                {
                    LLView* viewp = *it;
                    if (viewp->getVisible()
                        && viewp->calcScreenBoundingRect().pointInRect(x, y))
                    {
                        // we have a view that contains the mouse, add it to the set
                        mouse_hover_set.insert(viewp->getHandle());
                    }
                    else
                    {
                        // skip this view and all of its children
                        it.skipDescendants();
                    }
                }
            }
        }

        // while the top_ctrl contains the mouse cursor, only it and its descendants will receive onMouseEnter events
        if (top_ctrl && top_ctrl->calcScreenBoundingRect().pointInRect(x, y))
        {
            // iterator over contents of top_ctrl, and throw into mouse_hover_set
            for (LLView::tree_iterator_t it = top_ctrl->beginTreeDFS();
                it != top_ctrl->endTreeDFS();
                ++it)
            {
                LLView* viewp = *it;
                if (viewp->getVisible()
                    && viewp->calcScreenBoundingRect().pointInRect(x, y))
                {
                    // we have a view that contains the mouse, add it to the set
                    mouse_hover_set.insert(viewp->getHandle());
                }
                else
                {
                    // skip this view and all of its children
                    it.skipDescendants();
                }
            }
        }
        else
        {
            // walk UI tree in depth-first order
            for (LLView::tree_iterator_t it = root_view->beginTreeDFS();
                it != root_view->endTreeDFS();
                ++it)
            {
                LLView* viewp = *it;
                // calculating the screen rect involves traversing the parent, so this is less than optimal
                if (viewp->getVisible()
                    && viewp->calcScreenBoundingRect().pointInRect(x, y))
                {

                    // if this view is mouse opaque, nothing behind it should be in mouse_hover_set
                    if (viewp->getMouseOpaque())
                    {
                        // constrain further iteration to children of this widget
                        it = viewp->beginTreeDFS();
                    }

                    // we have a view that contains the mouse, add it to the set
                    mouse_hover_set.insert(viewp->getHandle());
                }
                else
                {
                    // skip this view and all of its children
                    it.skipDescendants();
                }
            }
        }
    }

    typedef std::vector<LLHandle<LLView> > view_handle_list_t;

    // call onMouseEnter() on all views which contain the mouse cursor but did not before
    view_handle_list_t mouse_enter_views;
    std::set_difference(mouse_hover_set.begin(), mouse_hover_set.end(),
                        mMouseHoverViews.begin(), mMouseHoverViews.end(),
                        std::back_inserter(mouse_enter_views));
    for (view_handle_list_t::iterator it = mouse_enter_views.begin();
        it != mouse_enter_views.end();
        ++it)
    {
        LLView* viewp = it->get();
        if (viewp)
        {
            LLRect view_screen_rect = viewp->calcScreenRect();
            viewp->onMouseEnter(x - view_screen_rect.mLeft, y - view_screen_rect.mBottom, mask);
        }
    }

    // call onMouseLeave() on all views which no longer contain the mouse cursor
    view_handle_list_t mouse_leave_views;
    std::set_difference(mMouseHoverViews.begin(), mMouseHoverViews.end(),
                        mouse_hover_set.begin(), mouse_hover_set.end(),
                        std::back_inserter(mouse_leave_views));
    for (view_handle_list_t::iterator it = mouse_leave_views.begin();
        it != mouse_leave_views.end();
        ++it)
    {
        LLView* viewp = it->get();
        if (viewp)
        {
            LLRect view_screen_rect = viewp->calcScreenRect();
            viewp->onMouseLeave(x - view_screen_rect.mLeft, y - view_screen_rect.mBottom, mask);
        }
    }

    // store resulting hover set for next frame
    swap(mMouseHoverViews, mouse_hover_set);

    // only handle hover events when UI is enabled
    // CF-CUT(GL): if (gPipeline.hasRenderDebugFeatureMask(LLPipeline::RENDER_DEBUG_FEATURE_UI)): always
    {

        if( mouse_captor )
        {
            // Pass hover events to object capturing mouse events.
            S32 local_x;
            S32 local_y;
            mouse_captor->screenPointToLocal( x, y, &local_x, &local_y );
            handled = mouse_captor->handleHover(local_x, local_y, mask);
            if (LLView::sDebugMouseHandling)
            {
                LL_INFOS() << "Hover handled by captor " << mouse_captor->getName() << LL_ENDL;
            }

            if( !handled )
            {
                LL_DEBUGS("UserInput") << "hover not handled by mouse captor" << LL_ENDL;
            }
        }
        else
        {
            if (top_ctrl)
            {
                S32 local_x, local_y;
                top_ctrl->screenPointToLocal( x, y, &local_x, &local_y );
                handled = top_ctrl->pointInView(local_x, local_y) && top_ctrl->handleHover(local_x, local_y, mask);
            }

            if ( !handled )
            {
                // x and y are from last time mouse was in window
                // mMouseInWindow tracks *actual* mouse location
                if (mMouseInWindow && mRootView->handleHover(x, y, mask) )
                {
                    if (LLView::sDebugMouseHandling && LLView::sMouseHandlerMessage != last_handle_msg)
                    {
                        last_handle_msg = LLView::sMouseHandlerMessage;
                        LL_INFOS() << "Hover" << LLView::sMouseHandlerMessage << LL_ENDL;
                    }
                    handled = true;
                }
                else if (LLView::sDebugMouseHandling)
                {
                    if (last_handle_msg != LLStringUtil::null)
                    {
                        last_handle_msg.clear();
                        LL_INFOS() << "Hover not handled by view" << LL_ENDL;
                    }
                }
            }

            // libcrystalfrost: what the renderer needs to know: a view took the hover (else the world has the mouse)
            mHoverHandledByUI = handled;

            if (!handled)
            {
                LLTool *tool = LLToolMgr::getInstance()->getCurrentTool();

                if(mMouseInWindow && tool)
                {
                    handled = tool->handleHover(x, y, mask);
                }
            }
        }

        // Show a new tool tip (or update one that is already shown)
        bool tool_tip_handled = false;
        std::string tool_tip_msg;
        if( handled
            && !mWindow->isCursorHidden())
        {
            LLRect screen_sticky_rect = mRootView->getLocalRect();
            S32 local_x, local_y;

            // CF-CUT(MISC): the DebugShowXUINames tooltip
            // if there is a mouse captor, nothing else gets a tooltip
            if (mouse_captor)
            {
                mouse_captor->screenPointToLocal(x, y, &local_x, &local_y);
                tool_tip_handled = mouse_captor->handleToolTip(local_x, local_y, mask);
            }
            else
            {
                // next is top_ctrl
                if (!tool_tip_handled && top_ctrl)
                {
                    top_ctrl->screenPointToLocal(x, y, &local_x, &local_y);
                    tool_tip_handled = top_ctrl->handleToolTip(local_x, local_y, mask );
                }

                if (!tool_tip_handled)
                {
                    local_x = x; local_y = y;
                    tool_tip_handled = mRootView->handleToolTip(local_x, local_y, mask );
                }

                LLTool* current_tool = LLToolMgr::getInstance()->getCurrentTool();
                if (!tool_tip_handled && current_tool)
                {
                    current_tool->screenPointToLocal(x, y, &local_x, &local_y);
                    tool_tip_handled = current_tool->handleToolTip(local_x, local_y, mask );
                }
            }
        }
    }

    updateLayout();

    mLastMousePoint = mCurrentMousePoint;

    // cleanup unused selections when no modal dialogs are open
    if (LLModalDialog::activeCount() == 0)
    {
        LLViewerParcelMgr::getInstance()->deselectUnused();
    }

    if (LLModalDialog::activeCount() == 0)
    {
        LLSelectMgr::getInstance()->deselectUnused();
    }
}


void LLViewerWindow::updateLayout()
{
    LL_PROFILE_ZONE_SCOPED_CATEGORY_UI;
    LLTool* tool = LLToolMgr::getInstance()->getCurrentTool();
    if (gFloaterTools != NULL
        && tool != NULL
        && tool != gToolNull
        && tool != LLToolCompInspect::getInstance()
        && tool != LLToolDragAndDrop::getInstance()
        // <FS:PP> Speed optimisation
        // && !gSavedSettings.getBOOL("FreezeTime"))
        && !LLPipeline::FreezeTime)
        // </FS:PP>
    {
        // Suppress the toolbox view if our source tool was the pie tool,
        // and we've overridden to something else.
        bool suppress_toolbox =
            (LLToolMgr::getInstance()->getBaseTool() == LLToolPie::getInstance()) &&
            (LLToolMgr::getInstance()->getCurrentTool() != LLToolPie::getInstance());

        LLMouseHandler *captor = gFocusMgr.getMouseCapture();
        // With the null, inspect, or drag and drop tool, don't muck
        // with visibility.

        if (gFloaterTools->isMinimized()
            ||  (tool != LLToolPie::getInstance()                       // not default tool
                && tool != LLToolCompGun::getInstance()                 // not coming out of mouselook
                && !suppress_toolbox                                    // not override in third person
                && LLToolMgr::getInstance()->getCurrentToolset()->isShowFloaterTools()
                && (!captor || dynamic_cast<LLView*>(captor) != NULL)))                     // not dragging
        {
            // Force floater tools to be visible (unless minimized)
            if (!gFloaterTools->getVisible())
            {
                gFloaterTools->openFloater();
            }
            // Update the location of the blue box tool popup
            LLCoordGL select_center_screen;
            MASK    mask = gKeyboard->currentMask(true);
            gFloaterTools->updatePopup( select_center_screen, mask );
        }
        else
        {
            gFloaterTools->setVisible(false);
        }
        //gMenuBarView->setItemVisible("BuildTools", gFloaterTools->getVisible());
    }

    // Always update console
    if(gConsole)
    {
        LLRect console_rect = getChatConsoleRect();
        gConsole->reshape(console_rect.getWidth(), console_rect.getHeight());
        gConsole->setRect(console_rect);
    }
}

void LLViewerWindow::updateMouseDelta()
{
    // libcrystalfrost: the platform-independent delta (the headless window has no cursor delta)
    S32 dx = lltrunc((F32) (mCurrentMousePoint.mX - mLastMousePoint.mX) * LLUI::getScaleFactor().mV[VX]);
    S32 dy = lltrunc((F32) (mCurrentMousePoint.mY - mLastMousePoint.mY) * LLUI::getScaleFactor().mV[VY]);

    // CF-CUT(WINDOW): "fix for asynchronous notification of mouse leaving window not working" (the cursor
    // position test): Unity reports the mouse leaving the window (handleMouseLeave())

    LLVector2 mouse_vel;

    //if (gSavedSettings.getBOOL("MouseSmooth"))
    static LLCachedControl<bool> mouseSmooth(gSavedSettings, "MouseSmooth");
    if (mouseSmooth)
    {
        static F32 fdx = 0.f;
        static F32 fdy = 0.f;

        F32 amount = 16.f;
        fdx = fdx + ((F32) dx - fdx) * llmin(gFrameIntervalSeconds.value()*amount,1.f);
        fdy = fdy + ((F32) dy - fdy) * llmin(gFrameIntervalSeconds.value()*amount,1.f);

        mCurrentMouseDelta.set(ll_round(fdx), ll_round(fdy));
        mouse_vel.setVec(fdx,fdy);
    }
    else
    {
        mCurrentMouseDelta.set(dx, dy);
        mouse_vel.setVec((F32) dx, (F32) dy);
    }

    sample(sMouseVelocityStat, mouse_vel.magVec());
}

void LLViewerWindow::updateKeyboardFocus()
{
    // CF-CUT(GL): no keyboard focus while the UI is hidden (the UI is always shown)

    // clean up current focus
    LLUICtrl* cur_focus = dynamic_cast<LLUICtrl*>(gFocusMgr.getKeyboardFocus());
    if (cur_focus)
    {
        bool is_in_visible_chain = cur_focus->isInVisibleChain();
        bool is_in_enabled_chain = cur_focus->isInEnabledChain();
        if (!is_in_visible_chain || !is_in_enabled_chain)
        {
            // don't release focus, just reassign so that if being given
            // to a sibling won't call onFocusLost on all the ancestors
            // gFocusMgr.releaseFocusIfNeeded(cur_focus);

            LLUICtrl* parent = cur_focus->getParentUICtrl();
            const LLUICtrl* focus_root = cur_focus->findRootMostFocusRoot();
            bool new_focus_found = false;
            while(parent)
            {
                if (!is_in_visible_chain)
                {
                    is_in_visible_chain = parent->isInVisibleChain();
                }
                if (!is_in_enabled_chain)
                {
                    is_in_enabled_chain = parent->isInEnabledChain();
                }
                if (parent->isCtrl()
                    && (parent->hasTabStop() || parent == focus_root)
                    && !parent->getIsChrome()
                    && is_in_visible_chain
                    && is_in_enabled_chain)
                {
                    if (!parent->focusFirstItem())
                    {
                        parent->setFocus(true);
                    }
                    new_focus_found = true;
                    break;
                }
                parent = parent->getParentUICtrl();
            }

            // if we didn't find a better place to put focus, just release it
            // hasFocus() will return true if and only if we didn't touch focus since we
            // are only moving focus higher in the hierarchy
            if (!new_focus_found)
            {
                cur_focus->setFocus(false);
            }
        }
        else if (cur_focus->isFocusRoot())
        {
            // focus roots keep trying to delegate focus to their first valid descendant
            // this assumes that focus roots are not valid focus holders on their own
            cur_focus->focusFirstItem();
        }
    }

    // last ditch force of edit menu to selection manager
    if (LLEditMenuHandler::gEditMenuHandler == NULL && LLSelectMgr::getInstance()->getSelection()->getObjectCount())
    {
        LLEditMenuHandler::gEditMenuHandler = LLSelectMgr::getInstance();
    }

    if (gFloaterView->getCycleMode())
    {
        // sync all floaters with their focus state
        gFloaterView->highlightFocusedFloater();
        // CF-PORT-NEXT(UI): gSnapshotFloaterView->highlightFocusedFloater();
        MASK    mask = gKeyboard->currentMask(true);
        if ((mask & MASK_CONTROL) == 0)
        {
            // control key no longer held down, finish cycle mode
            gFloaterView->setCycleMode(false);

            gFloaterView->syncFloaterTabOrder();
        }
        else
        {
            // user holding down CTRL, don't update tab order of floaters
        }
    }
    else
    {
        // update focused floater
        gFloaterView->highlightFocusedFloater();
        // CF-PORT-NEXT(UI): gSnapshotFloaterView->highlightFocusedFloater();
        // make sure floater visible order is in sync with tab order
        gFloaterView->syncFloaterTabOrder();
    }
}

void LLViewerWindow::saveLastMouse(const LLCoordGL &point)
{
    // Store last mouse location.
    // If mouse leaves window, pretend last point was on edge of window

    if (point.mX < 0)
    {
        mCurrentMousePoint.mX = 0;
    }
    else if (point.mX > getWindowWidthScaled())
    {
        mCurrentMousePoint.mX = getWindowWidthScaled();
    }
    else
    {
        mCurrentMousePoint.mX = point.mX;
    }

    if (point.mY < 0)
    {
        mCurrentMousePoint.mY = 0;
    }
    else if (point.mY > getWindowHeightScaled() )
    {
        mCurrentMousePoint.mY = getWindowHeightScaled();
    }
    else
    {
        mCurrentMousePoint.mY = point.mY;
    }
}

S32 LLViewerWindow::getWindowHeightScaled() const
{
    return mWindowRectScaled.getHeight();
}

S32 LLViewerWindow::getWindowWidthScaled() const
{
    return mWindowRectScaled.getWidth();
}

S32 LLViewerWindow::getWindowHeightRaw()    const
{
    return mWindowRectRaw.getHeight();
}

S32 LLViewerWindow::getWindowWidthRaw() const
{
    return mWindowRectRaw.getWidth();
}

void LLViewerWindow::initFonts(F32 zoom_factor)
{
    LLFontGL::destroyAllGL();
    // Initialize with possibly different zoom factor

    LLFontManager::initClass();

    LLFontGL::initClass( gSavedSettings.getF32("FontScreenDPI"),
                                mDisplayScale.mV[VX] * zoom_factor,
                                mDisplayScale.mV[VY] * zoom_factor,
                                gDirUtilp->getAppRODataDir(),
                                gSavedSettings.getString("FSFontSettingsFile"),
                                gSavedSettings.getF32("FSFontSizeAdjustment"));
}

void LLViewerWindow::calcDisplayScale()
{
    F32 ui_scale_factor = llclamp(gSavedSettings.getF32("UIScaleFactor") * mWindow->getSystemUISize(), MIN_UI_SCALE, MAX_UI_SCALE);
    LLVector2 display_scale;
    display_scale.setVec(llmax(1.f / mWindow->getPixelAspectRatio(), 1.f), llmax(mWindow->getPixelAspectRatio(), 1.f));
    display_scale *= ui_scale_factor;

    // limit minimum display scale
    if (display_scale.mV[VX] < MIN_DISPLAY_SCALE || display_scale.mV[VY] < MIN_DISPLAY_SCALE)
    {
        display_scale *= MIN_DISPLAY_SCALE / llmin(display_scale.mV[VX], display_scale.mV[VY]);
    }

    if (display_scale != mDisplayScale)
    {
        LL_INFOS("Window") << "Setting display scale to " << display_scale << " for ui scale: " << ui_scale_factor << LL_ENDL;

        mDisplayScale = display_scale;
        // Init default fonts
        initFonts();
    }
}

S32 LLViewerWindow::getChatConsoleBottomPad()
{
    S32 offset = 0;

    if(gToolBarView)
    {
        // <FS:KC> Tie console to legacy snap edge when possible
        static LLUICachedControl<bool> legacy_snap ("FSLegacyEdgeSnap", false);
        if (legacy_snap)
        {
            LLRect snap_rect = gFloaterView->getSnapRect();
            offset = snap_rect.mBottom;
        }// </FS:KC> Tie console to legacy snap edge when possible
        else
        {
            // FS:Ansariel This gets called every frame, so don't call getChild/findChild every time!
            offset += gToolBarView->getBottomToolbar()->getRect().getHeight();
            LLView* chat_stack = gToolBarView->getBottomChatStack();
            if (chat_stack)
            {
                offset = chat_stack->getRect().getHeight();
            }
        }
    }
    // </FS:Ansariel>

    return offset;
}

LLRect LLViewerWindow::getChatConsoleRect()
{
    LLRect full_window(0, getWindowHeightScaled(), getWindowWidthScaled(), 0);
    LLRect console_rect = full_window;

    const S32 CONSOLE_PADDING_TOP = 24;
    const S32 CONSOLE_PADDING_LEFT = 24;
    const S32 CONSOLE_PADDING_RIGHT = 10;

    console_rect.mTop    -= CONSOLE_PADDING_TOP;
    console_rect.mBottom += getChatConsoleBottomPad();

    console_rect.mLeft   += CONSOLE_PADDING_LEFT;

    // <FS:Ansariel> This also works without relog!
    static LLCachedControl<bool> chatFullWidth(gSavedSettings, "ChatFullWidth");
    if (chatFullWidth)
    // </FS:Ansariel>
    {
        console_rect.mRight -= CONSOLE_PADDING_RIGHT;
    }
    else
    {
        // Make console rect somewhat narrow so having inventory open is
        // less of a problem.

        //AO, Have console reuse/respect the desired nearby popup width set in NearbyToastWidth
        //console_rect.mRight  = console_rect.mLeft + 2 * getWindowWidthScaled() / 3;
        static LLCachedControl<S32> nearbyToastWidth(gSavedSettings, "NearbyToastWidth");
        F32 percentage = nearbyToastWidth / 100.0f;
        console_rect.mRight = S32((console_rect.mRight - CONSOLE_PADDING_RIGHT ) * percentage);
        //</AO>
    }

    // <FS:Ansariel> Push the chat console out of the way of the vertical toolbars
    if (gToolBarView)
    {
        // <FS:KC> Tie console to legacy snap edge when possible
        static LLUICachedControl<bool> legacy_snap ("FSLegacyEdgeSnap", false);
        if (legacy_snap)
        {
            LLRect snap_rect = gFloaterView->getSnapRect();
            if (console_rect.mRight > snap_rect.mRight)
            {
                console_rect.mRight = snap_rect.mRight;
            }

            if (console_rect.mLeft < snap_rect.mLeft)
            {
                console_rect.mLeft = snap_rect.mLeft;
            }
        }// </FS:KC> Tie console to legacy snap edge when possible
        else
        {
            LLToolBar* toolbar_left = gToolBarView->getToolbar(LLToolBarEnums::TOOLBAR_LEFT);
            if (toolbar_left && toolbar_left->hasButtons())
            {
                console_rect.mLeft += toolbar_left->getRect().getWidth();
            }

            LLToolBar* toolbar_right = gToolBarView->getToolbar(LLToolBarEnums::TOOLBAR_RIGHT);
            LLRect toolbar_right_screen_rect;
            toolbar_right->localRectToScreen(toolbar_right->getRect(), &toolbar_right_screen_rect);
            if (toolbar_right && toolbar_right->hasButtons() && console_rect.mRight >= toolbar_right_screen_rect.mLeft)
            {
                console_rect.mRight -= toolbar_right->getRect().getWidth();
            }
        }
    }
    // </FS:Ansariel>

    return console_rect;
}

//////////////////////////////////////////////////////////////////////
// llviewerwindow.cpp, verbatim: the cursor and picking (see the header)
//

void LLViewerWindow::setCursor( ECursorType c )
{
    mWindow->setCursor( c );
}

void LLViewerWindow::showCursor()
{
    mWindow->showCursor();

    mCursorHidden = false;
}

void LLViewerWindow::hideCursor()
{
    // And hide the cursor
    mWindow->hideCursor();

    mCursorHidden = true;
}

void LLViewerWindow::moveCursorToCenter()
{
    bool mouse_warp = false;
    static LLCachedControl<S32> mouse_warp_mode(gSavedSettings, "MouseWarpMode", 1);

    switch (mouse_warp_mode())
    {
    case 0:
        // For Windows:
        // Mouse usually uses 'delta' position since it isn't aware of own location, keep it centered.
        // Touch screen reports absolute or virtual absolute position and warping a physical
        // touch is pointless, so don't move it.
        //
        // MacOS
        // If 'decoupled', CGAssociateMouseAndMouseCursorPosition can make mouse stay in
        // one place and not move, do not move it (needs testing).
        mouse_warp = mWindow->isWrapMouse();
        break;
    case 1:
        mouse_warp = true;
        break;
    default:
        mouse_warp = false;
        break;
    }

    if (mouse_warp)
    {
        S32 x = getWorldViewWidthScaled() / 2;
        S32 y = getWorldViewHeightScaled() / 2;

        LLUI::getInstance()->setMousePositionScreen(x, y);

        //on a forced move, all deltas get zeroed out to prevent jumping
        mCurrentMousePoint.set(x,y);
        mLastMousePoint.set(x,y);
        mCurrentMouseDelta.set(0,0);
    }
}

void LLViewerWindow::pickAsync( S32 x,
                                S32 y_from_bot,
                                MASK mask,
                                void (*callback)(const LLPickInfo& info),
                                bool pick_transparent,
                                bool pick_rigged,
                                bool pick_unselectable,
                                bool pick_reflection_probes)
{
    static LLCachedControl<bool> select_invisible_objects(gSavedSettings, "SelectInvisibleObjects");
    // "Show Debug Alpha" means no object actually transparent
    bool in_build_mode = LLFloaterReg::instanceVisible("build");
    if (LLDrawPoolAlpha::sShowDebugAlpha || (in_build_mode && select_invisible_objects))
    {
        pick_transparent = true;
    }

    LLPickInfo pick_info(LLCoordGL(x, y_from_bot), mask, pick_transparent, pick_rigged, false, pick_reflection_probes, true, pick_unselectable, callback);
    schedulePick(pick_info);
}

void LLViewerWindow::schedulePick(LLPickInfo& pick_info)
{
    if (mPicks.size() >= 1024 || mWindow->getMinimized())
    { //something went wrong, picks are being scheduled but not processed

        if (pick_info.mPickCallback)
        {
            pick_info.mPickCallback(pick_info);
        }

        return;
    }
    mPicks.push_back(pick_info);

    // delay further event processing until we receive results of pick
    // only do this for async picks so that handleMouseUp won't be called
    // until the pick triggered in handleMouseDown has been processed, for example
    mWindow->delayInputProcessing();
}

void LLViewerWindow::performPick()
{
    if (!mPicks.empty())
    {
        std::vector<LLPickInfo>::iterator pick_it;
        for (pick_it = mPicks.begin(); pick_it != mPicks.end(); ++pick_it)
        {
            pick_it->fetchResults();
        }

        mLastPick = mPicks.back();
        mPicks.clear();
    }
}

void LLViewerWindow::returnEmptyPicks()
{
    std::vector<LLPickInfo>::iterator pick_it;
    for (pick_it = mPicks.begin(); pick_it != mPicks.end(); ++pick_it)
    {
        mLastPick = *pick_it;
        // just trigger callback with empty results
        if (pick_it->mPickCallback)
        {
            pick_it->mPickCallback(*pick_it);
        }
    }
    mPicks.clear();
}

// Performs the GL object/land pick.
LLPickInfo LLViewerWindow::pickImmediate(S32 x, S32 y_from_bot, bool pick_transparent, bool pick_rigged, bool pick_particle, bool pick_unselectable, bool pick_reflection_probe)
{
    static LLCachedControl<bool> select_invisible_objects(gSavedSettings, "SelectInvisibleObjects");
    bool in_build_mode = LLFloaterReg::instanceVisible("build");
    if ((in_build_mode && select_invisible_objects) || LLDrawPoolAlpha::sShowDebugAlpha)
    {
        // build mode allows interaction with all transparent objects
        // "Show Debug Alpha" means no object actually transparent
        pick_transparent = true;
    }

    // shortcut queueing in mPicks and just update mLastPick in place
    MASK key_mask = gKeyboard->currentMask(true);
    mLastPick = LLPickInfo(LLCoordGL(x, y_from_bot), key_mask, pick_transparent, pick_rigged, pick_particle, pick_reflection_probe, true, false, NULL);
    mLastPick.fetchResults();

    return mLastPick;
}

// CF-PORT-NEXT(HUDICON): the in-world icons are not ported (seams/llhudicon.h): none is ever hit
LLHUDIcon* LLViewerWindow::cursorIntersectIcon(S32 mouse_x, S32 mouse_y, F32 depth,
                                           LLVector4a* intersection)
{
    return NULL;
}

LLViewerObject* LLViewerWindow::cursorIntersect(S32 mouse_x, S32 mouse_y, F32 depth,
                                                LLViewerObject *this_object,
                                                S32 this_face,
                                                bool pick_transparent,
                                                bool pick_rigged,
                                                bool pick_unselectable,
                                                bool pick_reflection_probe,
                                                S32* face_hit,
                                                S32* gltf_node_hit,
                                                S32* gltf_primitive_hit,
                                                LLVector4a *intersection,
                                                LLVector2 *uv,
                                                LLVector4a *normal,
                                                LLVector4a *tangent,
                                                LLVector4a* start,
                                                LLVector4a* end)
{
    S32 x = mouse_x;
    S32 y = mouse_y;

    if ((mouse_x == -1) && (mouse_y == -1)) // use current mouse position
    {
        x = getCurrentMouseX();
        y = getCurrentMouseY();
    }

    // HUD coordinates of mouse
    LLVector3 mouse_point_hud = mousePointHUD(x, y);
    LLVector3 mouse_hud_start = mouse_point_hud - LLVector3(depth, 0, 0);
    LLVector3 mouse_hud_end   = mouse_point_hud + LLVector3(depth, 0, 0);

    // world coordinates of mouse
    LLVector3 mouse_direction_global = mouseDirectionGlobal(x,y);
    LLVector3 mouse_point_global = LLViewerCamera::getInstance()->getOrigin();

    //get near clip plane
    LLVector3 n = LLViewerCamera::getInstance()->getAtAxis();
    LLVector3 p = mouse_point_global + n * LLViewerCamera::getInstance()->getNear();

    //project mouse point onto plane
    LLVector3 pos;
    line_plane(mouse_point_global, mouse_direction_global, p, n, pos);
    mouse_point_global = pos;

    LLVector3 mouse_world_start = mouse_point_global;
    LLVector3 mouse_world_end   = mouse_point_global + mouse_direction_global * depth;

    // CF-CUT(GL): gDebugRaycastIntersection (the depth of field focus and the raycast debug display)

    LLVector4a mw_start;
    mw_start.load3(mouse_world_start.mV);
    LLVector4a mw_end;
    mw_end.load3(mouse_world_end.mV);

    LLVector4a mh_start;
    mh_start.load3(mouse_hud_start.mV);
    LLVector4a mh_end;
    mh_end.load3(mouse_hud_end.mV);

    if (start)
    {
        *start = mw_start;
    }

    if (end)
    {
        *end = mw_end;
    }

    LLViewerObject* found = NULL;

    if (this_object)  // check only this object
    {
        if (this_object->isHUDAttachment()) // is a HUD object?
        {
            if (this_object->lineSegmentIntersect(mh_start, mh_end, this_face, pick_transparent, pick_rigged, pick_unselectable,
                                                  face_hit, intersection, uv, normal, tangent))
            {
                found = this_object;
            }
        }
        else // is a world object
        {
            if ((pick_reflection_probe || !this_object->isReflectionProbe())
                && this_object->lineSegmentIntersect(mw_start, mw_end, this_face, pick_transparent, pick_rigged, pick_unselectable,
                                                  face_hit, intersection, uv, normal, tangent))
            {
                found = this_object;
            }
        }
    }
    else // check ALL objects
    {
        found = gPipeline.lineSegmentIntersectInHUD(mh_start, mh_end, pick_transparent,
                                                    face_hit, intersection, uv, normal, tangent);

// [RLVa:KB] - Checked: 2010-03-31 (RLVa-1.2.0c) | Modified: RLVa-1.2.0c
        if ( (rlv_handler_t::isEnabled()) && (found) &&
             (LLToolCamera::getInstance()->hasMouseCapture()) && (gKeyboard->currentMask(true) & MASK_ALT) )
        {
            found = NULL;
        }
// [/RLVa:KB]
        if (!found) // if not found in HUD, look in world:
        {
            found = gPipeline.lineSegmentIntersectInWorld(mw_start, mw_end, pick_transparent, pick_rigged, pick_unselectable, pick_reflection_probe,
                                                          face_hit, gltf_node_hit, gltf_primitive_hit, intersection, uv, normal, tangent);
            // CF-CUT(GL): if (found && !pick_transparent) gDebugRaycastIntersection = *intersection;
        }

// [RLVa:KB] - Checked: RLVa-1.2.0
        if ( (found) && ((gTeleportDisplay) || ((rlv_handler_t::isEnabled()) && (gRlvHandler.hasBehaviour(RLV_BHVR_INTERACT)))) )
        {
            // Allow picking if:
            //   - the drag-and-drop tool is active (allows inventory offers)
            //   - the camera tool is active
            //   - the pie tool is active *and* we picked our own avie (allows "mouse steering" and the self pie menu)
            LLTool* pCurTool = LLToolMgr::getInstance()->getCurrentTool();
            if ( (LLToolDragAndDrop::getInstance() != pCurTool) &&
                 (!LLToolCamera::getInstance()->hasMouseCapture()) &&
                 ((LLToolPie::getInstance() != pCurTool) || (gAgent.getID() != found->getID())) )
            {
                found = NULL;
            }
        }
// [/RLVa:KB]
    }

    return found;
}

// Returns unit vector relative to camera
// indicating direction of point on screen x,y
LLVector3 LLViewerWindow::mouseDirectionGlobal(const S32 x, const S32 y) const
{
    // find vertical field of view
    F32         fov = LLViewerCamera::getInstance()->getView();

    // find world view center in scaled ui coordinates
    F32         center_x = (F32)getWorldViewRectScaled().getCenterX();
    F32         center_y = (F32)getWorldViewRectScaled().getCenterY();

    // calculate pixel distance to screen
    F32         distance = ((F32)getWorldViewHeightScaled() * 0.5f) / (tan(fov / 2.f));

    // calculate click point relative to middle of screen
    F32         click_x = x - center_x;
    F32         click_y = y - center_y;

    // compute mouse vector
    LLVector3   mouse_vector =  distance * LLViewerCamera::getInstance()->getAtAxis()
                                - click_x * LLViewerCamera::getInstance()->getLeftAxis()
                                + click_y * LLViewerCamera::getInstance()->getUpAxis();

    mouse_vector.normVec();

    return mouse_vector;
}

LLVector3 LLViewerWindow::mousePointHUD(const S32 x, const S32 y) const
{
    // find screen resolution
    S32         height = getWorldViewHeightScaled();

    // find world view center
    F32         center_x = (F32)getWorldViewRectScaled().getCenterX();
    F32         center_y = (F32)getWorldViewRectScaled().getCenterY();

    // remap with uniform scale (1/height) so that top is -0.5, bottom is +0.5
    F32 hud_x = -((F32)x - center_x)  / height;
    F32 hud_y = ((F32)y - center_y) / height;

    return LLVector3(0.f, hud_x/gAgentCamera.mHUDCurZoom, hud_y/gAgentCamera.mHUDCurZoom);
}

// llviewerwindow.cpp, verbatim but for the region surface (see the comment inside)
bool LLViewerWindow::mousePointOnLandGlobal(const S32 x, const S32 y, LLVector3d *land_position_global, bool ignore_distance)
{
    LLVector3       mouse_direction_global = mouseDirectionGlobal(x,y);
    F32             mouse_dir_scale;
    bool            hit_land = false;
    LLViewerRegion  *regionp;
    F32         land_z;
    const F32   FIRST_PASS_STEP = 1.0f;     // meters
    const F32   SECOND_PASS_STEP = 0.1f;    // meters
    const F32   draw_distance = ignore_distance ? MAX_FAR_CLIP : gAgentCamera.mDrawDistance;
    LLVector3d  camera_pos_global;

    camera_pos_global = gAgentCamera.getCameraPositionGlobal();
    LLVector3d      probe_point_global;
    LLVector3       probe_point_region;

    // walk forwards to find the point
    for (mouse_dir_scale = FIRST_PASS_STEP; mouse_dir_scale < draw_distance; mouse_dir_scale += FIRST_PASS_STEP)
    {
        LLVector3d mouse_direction_global_d;
        mouse_direction_global_d.setVec(mouse_direction_global * mouse_dir_scale);
        probe_point_global = camera_pos_global + mouse_direction_global_d;

        regionp = LLWorld::getInstance()->resolveRegionGlobal(probe_point_region, probe_point_global);

        if (!regionp)
        {
            // ...we're outside the world somehow
            continue;
        }

        // libcrystalfrost: the region's surface (LLSurface) is not kept; its grid is the region's metres
        // (getMetersPerGrid() 1, mGridsPerEdge the region width), its heights LLWorld's (resolveLandHeightGlobal())
        S32 i = (S32) (probe_point_region.mV[VX]/1.f);
        S32 j = (S32) (probe_point_region.mV[VY]/1.f);
        S32 grids_per_edge = (S32) regionp->getWidth();
        if ((i >= grids_per_edge) || (j >= grids_per_edge))
        {
            //LL_INFOS() << "LLViewerWindow::mousePointOnLand probe_point is out of region" << LL_ENDL;
            continue;
        }

        land_z = LLWorld::getInstance()->resolveLandHeightGlobal(probe_point_global);

        //LL_INFOS() << "mousePointOnLand initial z " << land_z << LL_ENDL;

        if (probe_point_region.mV[VZ] < land_z)
        {
            // ...just went under land

            // cout << "under land at " << probe_point << " scale " << mouse_vec_scale << endl;

            hit_land = true;
            break;
        }
    }


    if (hit_land)
    {
        // Don't go more than one step beyond where we stopped above.
        // This can't just be "mouse_vec_scale" because floating point error
        // will stop the loop before the last increment.... X - 1.0 + 0.1 + 0.1 + ... + 0.1 != X
        F32 stop_mouse_dir_scale = mouse_dir_scale + FIRST_PASS_STEP;

        // take a step backwards, then walk forwards again to refine position
        for ( mouse_dir_scale -= FIRST_PASS_STEP; mouse_dir_scale <= stop_mouse_dir_scale; mouse_dir_scale += SECOND_PASS_STEP)
        {
            LLVector3d mouse_direction_global_d;
            mouse_direction_global_d.setVec(mouse_direction_global * mouse_dir_scale);
            probe_point_global = camera_pos_global + mouse_direction_global_d;

            regionp = LLWorld::getInstance()->resolveRegionGlobal(probe_point_region, probe_point_global);

            if (!regionp)
            {
                // ...we're outside the world somehow
                continue;
            }

            /*
            i = (S32) (local_probe_point.mV[VX]/regionp->getLand().getMetersPerGrid());
            j = (S32) (local_probe_point.mV[VY]/regionp->getLand().getMetersPerGrid());
            if ((i >= regionp->getLand().mGridsPerEdge) || (j >= regionp->getLand().mGridsPerEdge))
            {
                // LL_INFOS() << "LLViewerWindow::mousePointOnLand probe_point is out of region" << LL_ENDL;
                continue;
            }
            land_z = regionp->getLand().mSurfaceZ[ i + j * (regionp->getLand().mGridsPerEdge) ];
            */

            land_z = LLWorld::getInstance()->resolveLandHeightGlobal(probe_point_global);

            //LL_INFOS() << "mousePointOnLand refine z " << land_z << LL_ENDL;

            if (probe_point_region.mV[VZ] < land_z)
            {
                // ...just went under land again

                *land_position_global = probe_point_global;
                return true;
            }
        }
    }

    return false;
}

bool LLViewerWindow::mousePointOnPlaneGlobal(LLVector3d& point, const S32 x, const S32 y,
                                        const LLVector3d &plane_point_global,
                                        const LLVector3 &plane_normal_global)
{
    LLVector3d  mouse_direction_global_d;

    mouse_direction_global_d.setVec(mouseDirectionGlobal(x,y));
    LLVector3d  plane_normal_global_d;
    plane_normal_global_d.setVec(plane_normal_global);
    F64 plane_mouse_dot = (plane_normal_global_d * mouse_direction_global_d);
    LLVector3d plane_origin_camera_rel = plane_point_global - gAgentCamera.getCameraPositionGlobal();
    F64 mouse_look_at_scale = (plane_normal_global_d * plane_origin_camera_rel)
                                / plane_mouse_dot;
    if (llabs(plane_mouse_dot) < 0.00001)
    {
        // if mouse is parallel to plane, return closest point on line through plane origin
        // that is parallel to camera plane by scaling mouse direction vector
        // by distance to plane origin, modulated by deviation of mouse direction from plane origin
        LLVector3d plane_origin_dir = plane_origin_camera_rel;
        plane_origin_dir.normVec();

        mouse_look_at_scale = plane_origin_camera_rel.magVec() / (plane_origin_dir * mouse_direction_global_d);
    }

    point = gAgentCamera.getCameraPositionGlobal() + mouse_look_at_scale * mouse_direction_global_d;

    return mouse_look_at_scale > 0.0;
}

////////////////////////////////////////////////////////////////////////////
//
// LLPickInfo
//

LLPickInfo::LLPickInfo()
    : mKeyMask(MASK_NONE),
      mPickCallback(nullptr),
      mPickType(PICK_INVALID),
      mWantSurfaceInfo(false),
      mObjectFace(-1),
      mUVCoords(-1.f, -1.f),
      mSTCoords(-1.f, -1.f),
      mXYCoords(-1, -1),
      mIntersection(),
      mNormal(),
      mTangent(),
      mBinormal(),
      mHUDIcon(nullptr),
      mPickTransparent(false),
      mPickRigged(false),
      mPickParticle(false)
{
}

LLPickInfo::LLPickInfo(const LLCoordGL& mouse_pos,
    MASK keyboard_mask,
    bool pick_transparent,
    bool pick_rigged,
    bool pick_particle,
    bool pick_reflection_probe,
    bool pick_surface_info,
    bool pick_unselectable,
    void (*pick_callback)(const LLPickInfo& pick_info))
    : mMousePt(mouse_pos),
    mKeyMask(keyboard_mask),
    mPickCallback(pick_callback),
    mPickType(PICK_INVALID),
    mWantSurfaceInfo(pick_surface_info),
    mObjectFace(-1),
    mUVCoords(-1.f, -1.f),
    mSTCoords(-1.f, -1.f),
    mXYCoords(-1, -1),
    mNormal(),
    mTangent(),
    mBinormal(),
    mHUDIcon(NULL),
    mPickTransparent(pick_transparent),
    mPickRigged(pick_rigged),
    mPickParticle(pick_particle),
    mPickReflectionProbe(pick_reflection_probe),
      mPickUnselectable(pick_unselectable)
{
}

void LLPickInfo::fetchResults()
{
    S32 face_hit = -1;

    LLVector4a intersection, normal;
    LLVector4a tangent;

    LLVector2 uv;

    LLHUDIcon* hit_icon = gViewerWindow->cursorIntersectIcon(mMousePt.mX, mMousePt.mY, 512.f, &intersection);

    LLVector4a origin;
    origin.load3(LLViewerCamera::getInstance()->getOrigin().mV);
    F32 icon_dist = 0.f;
    LLVector4a start;
    LLVector4a end;
    LLVector4a particle_end;

    if (hit_icon)
    {
        LLVector4a delta;
        delta.setSub(intersection, origin);
        icon_dist = delta.getLength3().getF32();
    }
    LLViewerObject* hit_object = gViewerWindow->cursorIntersect(mMousePt.mX, mMousePt.mY, 512.f,
                                    nullptr, -1, mPickTransparent, mPickRigged, mPickUnselectable, mPickReflectionProbe, &face_hit, &mGLTFNodeIndex, &mGLTFPrimitiveIndex,
                                &intersection, &uv, &normal, &tangent, &start, &end);

    mPickPt = mMousePt;

// [RLVa:KB] - Checked: RLVa-2.2 (@setoverlay)
    if ( (RlvActions::hasBehaviour(RLV_BHVR_SETOVERLAY)) && (hit_object) && (!hit_object->isHUDAttachment()) )
    {
        std::list<RlvOverlayEffect*> effects;
        LLVfxManager::instance().getEffects<RlvOverlayEffect>(effects);
        for (const RlvOverlayEffect* pEffect : effects)
        {
            if (pEffect->getEnabled() && pEffect->hitTest(mMousePt))
            {
                hit_object = nullptr;
                break;
            }
        }
    }
// [/RLVa:KB]

    U32 te_offset = face_hit > -1 ? face_hit : 0;

    if (mPickParticle)
    { //get the end point of line segement to use for particle raycast
        if (hit_object)
        {
            particle_end = intersection;
        }
        else
        {
            particle_end = end;
        }
    }

    LLViewerObject* objectp = hit_object;


    LLVector4a delta;
    delta.setSub(origin, intersection);

    if (hit_icon &&
        (!objectp ||
        icon_dist < delta.getLength3().getF32()))
    {
        // was this name referring to a hud icon?
        mHUDIcon = hit_icon;
        mPickType = PICK_ICON;
        mPosGlobal = mHUDIcon->getPositionGlobal();

    }
    else if (objectp)
    {
        if( objectp->getPCode() == LLViewerObject::LL_VO_SURFACE_PATCH )
        {
            // Hit land
            mPickType = PICK_LAND;
            mObjectID.setNull(); // land has no id

            // put global position into land_pos
            LLVector3d land_pos;
            if (!gViewerWindow->mousePointOnLandGlobal(mPickPt.mX, mPickPt.mY, &land_pos, mPickUnselectable))
            {
                // The selected point is beyond the draw distance or is otherwise
                // not selectable. Return before calling mPickCallback().
                return;
            }

            // Fudge the land focus a little bit above ground.
            mPosGlobal = land_pos + LLVector3d::z_axis * 0.1f;
        }
        else
        {
            if(isFlora(objectp))
            {
                mPickType = PICK_FLORA;
            }
            else
            {
                mPickType = PICK_OBJECT;
            }

            LLVector3 v_intersection(intersection.getF32ptr());

            mObjectOffset = gAgentCamera.calcFocusOffset(objectp, v_intersection, mPickPt.mX, mPickPt.mY);
            mObjectID = objectp->mID;
            mObjectFace = (te_offset == NO_FACE) ? -1 : (S32)te_offset;
            mPickHUD = objectp->isHUDAttachment();


            mPosGlobal = gAgent.getPosGlobalFromAgent(v_intersection);

            if (mWantSurfaceInfo)
            {
                getSurfaceInfo();
            }
        }
    }

    // CF-PORT-NEXT(PARTICLES): if (mPickParticle) the closest particle to the click (gPipeline.lineSegmentIntersectParticle():
    // mParticleOwnerID, mParticleSourceID); particles are not simulated in the library

    if (mPickCallback)
    {
        mPickCallback(*this);
    }
}

LLPointer<LLViewerObject> LLPickInfo::getObject() const
{
    return gObjectList.findObject( mObjectID );
}

void LLPickInfo::updateXYCoords()
{
    if (mObjectFace > -1)
    {
        const LLTextureEntry &tep = getObject()->getTEref(mObjectFace);
        LLPointer<LLViewerTexture> imagep = LLViewerTextureManager::getFetchedTexture(tep.getID());
        if(mUVCoords.mV[VX] >= 0.f && mUVCoords.mV[VY] >= 0.f && imagep.notNull())
        {
            mXYCoords.mX = ll_round(mUVCoords.mV[VX] * (F32)imagep->getWidth());
            mXYCoords.mY = ll_round((1.f - mUVCoords.mV[VY]) * (F32)imagep->getHeight());
        }
    }
}

void LLPickInfo::getSurfaceInfo()
{
    // set values to uninitialized - this is what we return if no intersection is found
    mObjectFace   = -1;
    mUVCoords     = LLVector2(-1, -1);
    mSTCoords     = LLVector2(-1, -1);
    mXYCoords     = LLCoordScreen(-1, -1);
    mIntersection = LLVector3(0,0,0);
    mNormal       = LLVector3(0,0,0);
    mBinormal     = LLVector3(0,0,0);
    mTangent      = LLVector4(0,0,0,0);

    LLVector4a tangent;
    LLVector4a intersection;
    LLVector4a normal;

    tangent.clear();
    normal.clear();
    intersection.clear();

    LLViewerObject* objectp = getObject();

    if (objectp)
    {
        if (gViewerWindow->cursorIntersect(ll_round((F32)mMousePt.mX), ll_round((F32)mMousePt.mY), 1024.f,
                                           objectp, -1, mPickTransparent, mPickRigged, mPickUnselectable, mPickReflectionProbe,
                                           &mObjectFace,
                                           &mGLTFNodeIndex,
                                           &mGLTFPrimitiveIndex,
                                           &intersection,
                                           &mSTCoords,
                                           &normal,
                                           &tangent))
        {
            // if we succeeded with the intersect above, compute the texture coordinates:

            // CF-CUT(GL): the face's texture coordinates without the LLFace (seams/cf_face_pick.h)
            if (objectp->mDrawable.notNull() && mObjectFace > -1 && mObjectFace < objectp->getNumTEs())
            {
                {
                    mUVCoords = cf_face_surface_to_texture(objectp, mObjectFace, mSTCoords, intersection, normal);
            }
            }

            mIntersection.set(intersection.getF32ptr());
            mNormal.set(normal.getF32ptr());
            mTangent.set(tangent.getF32ptr());

            //extrapoloate binormal from normal and tangent

            LLVector4a binormal;
            binormal.setCross3(normal, tangent);
            binormal.mul(tangent.getF32ptr()[3]);

            mBinormal.set(binormal.getF32ptr());

            mBinormal.normalize();
            mNormal.normalize();
            mTangent.normalize();

            // and XY coords:
            updateXYCoords();

        }
    }
}

//static
bool LLPickInfo::isFlora(LLViewerObject* object)
{
    if (!object) return false;

    LLPCode pcode = object->getPCode();

    if( (LL_PCODE_LEGACY_GRASS == pcode)
        || (LL_PCODE_LEGACY_TREE == pcode)
        || (LL_PCODE_TREE_NEW == pcode))
    {
        return true;
    }
    return false;
}

// llviewerwindow.cpp, verbatim
LLTrace::SampleStatHandle<> LLViewerWindow::sMouseVelocityStat("Mouse Velocity");

// llviewerwindow.cpp, verbatim (see the cuts)
void LLViewerWindow::setUIVisibility(bool visible)
{
    mUIVisible = visible;

    if (!visible)
    {
        gAgentCamera.changeCameraToThirdPerson(false);
        gFloaterView->hideAllFloaters();
    }
    else
    {
        gFloaterView->showHiddenFloaters();
    }

    if (gToolBarView)
    {
        gToolBarView->setToolBarsVisible(visible);
    }

    // <FS:Ansariel> Notification not showing if hiding the UI
    static LLCachedControl<bool> autohide_chat_bar(gSavedSettings, "AutohideChatBar");
    static LLCachedControl<bool> show_navbar_navigation_panel(gSavedSettings, "ShowNavbarNavigationPanel");
    static LLCachedControl<bool> show_navbar_favorites_panel(gSavedSettings, "ShowNavbarFavoritesPanel");
    static LLCachedControl<bool> internal_show_group_notices_top_right(gSavedSettings, "InternalShowGroupNoticesTopRight");
    FSNearbyChat::instance().showDefaultChatBar(visible && !autohide_chat_bar());
    gSavedSettings.setBOOL("FSInternalShowNavbarNavigationPanel", visible && show_navbar_navigation_panel());
    gSavedSettings.setBOOL("FSInternalShowNavbarFavoritesPanel", visible && show_navbar_favorites_panel());
    mRootView->getChildView("chiclet_container")->setVisible(visible && internal_show_group_notices_top_right());
    mRootView->getChildView("chiclet_container_bottom")->setVisible(visible && !internal_show_group_notices_top_right());
    // </FS:Ansariel>

    // <FS:Zi> Is done inside XUI now, using visibility_control
    //LLNavigationBar::getInstance()->setVisible(visible ? gSavedSettings.getBOOL("ShowNavbarNavigationPanel") : false);
    // <FS:Zi> We don't use the mini location panel in Firestorm
    // LLPanelTopInfoBar::getInstance()->setVisible(visible? gSavedSettings.getBOOL("ShowMiniLocationPanel") : false);
    // CF-PORT-NEXT(UI): mStatusBarContainer->setVisible(visible); (the status bar)

    // <FS:Zi> hide utility bar if we are on a skin that uses it, i.e. Vintage
    // Beq Note: Added a skin check to fix FIRE-29517 "hitch when entering mouselook"
    // This was caused having to search for a non-existent childview. If another skin other than vintage
    // ever needs chat_bar_utility_bar_stack in the future, this will need to be updated.
    if (FSCommon::isLegacySkin())
    {
        if (LLView* utilityBarStack = mRootView->findChildView("chat_bar_utility_bar_stack"); utilityBarStack)
        {
            utilityBarStack->setVisible(visible);
        }
    }
    // </FS:Zi>
}

// llviewerwindow.cpp, verbatim
bool LLViewerWindow::getUIVisibility()
{
    return mUIVisible;
}

// llviewerwindow.cpp, verbatim (restored with the menu bar)
void LLViewerWindow::setMenuBackgroundColor(bool god_mode, bool dev_grid)
{
    LLSD args;
    LLUIColor new_bg_color;

    // god more important than project, proj more important than grid
    if ( god_mode )
    {
        //if ( LLGridManager::getInstance()->isInProductionGrid() ) <FS:TM> use our grid code and not LL's
        if ( !LLGridManager::getInstance()->isInSLBeta() )
        {
            new_bg_color = LLUIColorTable::instance().getColor( "MenuBarGodBgColor" );
        }
        else
        {
            new_bg_color = LLUIColorTable::instance().getColor( "MenuNonProductionGodBgColor" );
        }
    }
    else
    {
        // <FS:Ansariel> Don't care about viewer maturity
        //switch (LLVersionInfo::instance().getViewerMaturity())
        //{
        //case LLVersionInfo::TEST_VIEWER:
        //    new_bg_color = LLUIColorTable::instance().getColor( "MenuBarTestBgColor" );
        //    break;

        //case LLVersionInfo::PROJECT_VIEWER:
        //    new_bg_color = LLUIColorTable::instance().getColor( "MenuBarProjectBgColor" );
        //    break;
        //
        //case LLVersionInfo::BETA_VIEWER:
        //    new_bg_color = LLUIColorTable::instance().getColor( "MenuBarBetaBgColor" );
        //    break;
        //
        //case LLVersionInfo::RELEASE_VIEWER:
        //    if(!LLGridManager::getInstance()->isInProductionGrid())
        //    {
        //        new_bg_color = LLUIColorTable::instance().getColor( "MenuNonProductionBgColor" );
        //    }
        //    else
        //    {
        //        new_bg_color = LLUIColorTable::instance().getColor( "MenuBarBgColor" );
        //    }
        //    break;
        //}
        if (LLGridManager::getInstance()->isInSLBeta())
        {
            new_bg_color = LLUIColorTable::instance().getColor( "MenuNonProductionBgColor" );
        }
        else
        {
            new_bg_color = LLUIColorTable::instance().getColor( "MenuBarBgColor" );
        }
        // </FS:Ansariel>
    }

    if(gMenuBarView)
    {
        gMenuBarView->setBackgroundColor( new_bg_color );
    }

    if(gStatusBar)
    {
        gStatusBar->setBackgroundColor( new_bg_color );
    }
}

// llviewerwindow.cpp, verbatim but for the chiclet bar (restored with the menu bar)
// Hide normal UI when a logon fails
void LLViewerWindow::setNormalControlsVisible( bool visible )
{
    if(LLChicletBar::instanceExists())
    {
        LLChicletBar::getInstance()->setVisible(visible);
        LLChicletBar::getInstance()->setEnabled(visible);
    }

    if ( gMenuBarView )
    {
        gMenuBarView->setVisible( visible );
        gMenuBarView->setEnabled( visible );

        // ...and set the menu color appropriately.
        setMenuBackgroundColor(gAgent.getGodLevel() > GOD_NOT,
            !LLGridManager::getInstance()->isInSLBeta());
    }

    if ( gStatusBar )
    {
        gStatusBar->setVisible( visible );
        gStatusBar->setEnabled( visible );
    }

    // <FS:Zi> Is done inside XUI now, using visibility_control
    //if (mNavBarContainer)
    //{
    //  // when it's time to show navigation bar we need to ensure that the user wants to see it
    //  // i.e. ShowNavbarNavigationPanel option is true
    //  mNavBarContainer->setVisible( visible && gSavedSettings.getBOOL("ShowNavbarNavigationPanel") );
    //}
    // </FS:Zi>
}
