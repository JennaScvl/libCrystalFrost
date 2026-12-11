/**
 * libcrystalfrost seam standing in for newview/llviewerwindow.h.
 *
 * Firestorm's LLViewerWindow is the GL window, the world and UI render
 * passes, picking and the input dispatch. The library keeps the UI part,
 * verbatim in llviewerwindow.cpp (this folder) with cuts marked: the window
 * (Firestorm's own LLWindowHeadless, created in client/cf_ui.cpp; Unity is
 * the real window and forwards its input through the UI bridge), the display
 * scale, the mouse and keyboard dispatch into the UI (clicks, hover and
 * tooltips, the scroll wheel, keys and characters), the UI's per-frame update
 * and its draw pass. What the UI does not handle goes to the world, which is
 * Unity's: CF-CUT(TOOLS) where Firestorm hands it to the current tool.
 *
 * Picking (LLPickInfo, pickImmediate(), cursorIntersect()) and the current
 * tool's share of the input (clicks and hover: LLToolMgr) are Firestorm's,
 * verbatim. What the tools find is what the library can intersect: the HUD
 * (LLPipeline::lineSegmentIntersectInHUD()); CF-PORT-NEXT(WORLD-PICK) the
 * world, land and particles are not picked yet, so the world's mouse is still
 * Unity's camera.
 *
 * This library is derived from the Firestorm viewer and is licensed under
 * the GNU Lesser General Public License, version 2.1.
 */
#ifndef LL_LLVIEWERWINDOW_H
#define LL_LLVIEWERWINDOW_H

#include "llwindowcallbacks.h"
#include "llwindow.h" // libcrystalfrost: upstream callers reach LLWindow through llviewerwindow.h's includes
#include "llcoord.h"
#include "llhandle.h"
#include "llmousehandler.h"
#include "llrect.h"
#include "lltimer.h"
#include "llframetimer.h"
#include "v2math.h"
#include "lltrace.h"
#include <vector>
#include "llvector4a.h"
#include "v4math.h"
#include "v3dmath.h"
#include "lluuid.h"
#include "llpointer.h"

#include <set>

class LLRootView;
class LLHUDIcon;
class LLViewerObject;
class LLPopupView;
class LLView;
class LLWindow;

// llviewerwindow.h, verbatim
class LLPickInfo
{
public:
    typedef enum
    {
        PICK_OBJECT,
        PICK_FLORA,
        PICK_LAND,
        PICK_ICON,
        PICK_PARCEL_WALL,
        PICK_INVALID
    } EPickType;

public:
    LLPickInfo();
    LLPickInfo(const LLCoordGL& mouse_pos,
        MASK keyboard_mask,
        bool pick_transparent,
        bool pick_rigged,
        bool pick_particle,
        bool pick_reflection_probe,
        bool pick_surface_info,
        bool pick_unselectable,
        void (*pick_callback)(const LLPickInfo& pick_info));

    void fetchResults();
    LLPointer<LLViewerObject> getObject() const;
    LLUUID getObjectID() const { return mObjectID; }
    bool isValid() const { return mPickType != PICK_INVALID; }

    static bool isFlora(LLViewerObject* object);

public:
    LLCoordGL       mMousePt;
    MASK            mKeyMask;
    void            (*mPickCallback)(const LLPickInfo& pick_info);

    EPickType       mPickType;
    LLCoordGL       mPickPt;
    LLVector3d      mPosGlobal;
    LLVector3       mObjectOffset;
    LLUUID          mObjectID;
    LLUUID          mParticleOwnerID;
    LLUUID          mParticleSourceID;
    S32             mObjectFace;
    S32             mGLTFNodeIndex = -1;
    S32             mGLTFPrimitiveIndex = -1;
    LLHUDIcon*      mHUDIcon;
    LLVector3       mIntersection;
    LLVector2       mUVCoords;
    LLVector2       mSTCoords;
    LLCoordScreen   mXYCoords;
    LLVector3       mNormal;
    LLVector4       mTangent;
    LLVector3       mBinormal;
    bool            mPickTransparent;
    bool            mPickRigged;
    bool            mPickParticle;
    bool            mPickUnselectable;
    bool            mPickReflectionProbe = false;
    bool            mPickHUD{ false };
    void            getSurfaceInfo();

private:
    void            updateXYCoords();

    bool            mWantSurfaceInfo;   // do we populate mUVCoord, mNormal, mBinormal?

};

class LLViewerWindow : public LLWindowCallbacks
{
public:
    // llviewerwindow.h, verbatim
    LLWindow*       getWindow()         const   { return mWindow; }
    LLRootView*     getRootView()       const;
    // llviewerwindow.h: MainPanel* getMainView() (libcrystalfrost: the main view as an LLView; cf_ui sets it)
    LLView*         getMainView()       const { return mMainView; }

    // llviewerwindow.h, verbatim. CF-PORT-NEXT(UI): updateWorldViewRect() is cut (the world view is the whole
    // window), so the signal never fires.
    // signal on update of WorldView rect
    typedef std::function<void (LLRect old_world_rect, LLRect new_world_rect)> world_rect_callback_t;
    typedef boost::signals2::signal<void (LLRect old_world_rect, LLRect new_world_rect)> world_rect_signal_t;
    world_rect_signal_t mOnWorldViewRectUpdated;
    boost::signals2::connection setOnWorldViewRectUpdated(world_rect_callback_t cb) { return mOnWorldViewRectUpdated.connect(cb); }
    void            setMenuBackgroundColor(bool god_mode = false, bool dev_grid = false);   // llviewerwindow.h, verbatim
    void            setNormalControlsVisible( bool visible );   // llviewerwindow.h, verbatim

    //
    // LLWindowCallback interface implementation
    //
    /*virtual*/ bool handleTranslatedKeyDown(KEY key,  MASK mask, bool repeated);
    /*virtual*/ bool handleTranslatedKeyUp(KEY key,  MASK mask);
    /*virtual*/ void handleScanKey(KEY key, bool key_down, bool key_up, bool key_level);
    /*virtual*/ bool handleUnicodeChar(llwchar uni_char, MASK mask);  // NOT going to handle extended
    /*virtual*/ bool handleMouseDown(LLWindow *window,  LLCoordGL pos, MASK mask);
    /*virtual*/ bool handleMouseUp(LLWindow *window,  LLCoordGL pos, MASK mask);
    /*virtual*/ bool handleRightMouseDown(LLWindow *window,  LLCoordGL pos, MASK mask);
    /*virtual*/ bool handleRightMouseUp(LLWindow *window,  LLCoordGL pos, MASK mask);
    /*virtual*/ bool handleMiddleMouseDown(LLWindow *window,  LLCoordGL pos, MASK mask);
    /*virtual*/ bool handleMiddleMouseUp(LLWindow *window,  LLCoordGL pos, MASK mask);
    /*virtual*/ bool handleDoubleClick(LLWindow *window,  LLCoordGL pos, MASK mask);
    /*virtual*/ void handleMouseMove(LLWindow *window,  LLCoordGL pos, MASK mask);
    /*virtual*/ void handleMouseLeave(LLWindow *window);
    /*virtual*/ void handleScrollWheel(LLWindow *window,  S32 clicks);
    /*virtual*/ void handleScrollHWheel(LLWindow *window,  S32 clicks);

    bool handleAnyMouseClick(LLWindow *window, LLCoordGL pos, MASK mask, EMouseClickType clicktype, bool down, bool &is_toolmgr_action);

    void            reshape(S32 width, S32 height);
    void            draw();
    void            updateUI();     // Once per frame, update UI based on mouse position, calls following update* functions
    void                updateLayout();
    void                updateMouseDelta();
    void                updateKeyboardFocus();

    bool handleKey(KEY key, MASK mask);
    bool handleKeyUp(KEY key, MASK mask);
    void handleScrollWheel  (S32 clicks);
    void handleScrollHWheel (S32 clicks);

    // Window in scaled pixels (via UI scale), use for most UI computations
    LLRect          getWindowRectScaled()       const { return mWindowRectScaled; }
    S32             getWindowHeightScaled()     const;
    S32             getWindowWidthScaled()      const;

    // Window in raw pixels as seen on screen.
    LLRect          getWindowRectRaw()          const { return mWindowRectRaw; }
    S32             getWindowHeightRaw()        const;
    S32             getWindowWidthRaw()         const;

    // CF-CUT(GL): the world view is the whole window (the renderer draws the world under the UI)
    S32             getWorldViewHeightScaled() const { return getWindowHeightScaled(); }
    S32             getWorldViewWidthScaled() const { return getWindowWidthScaled(); }
    LLRect          getWorldViewRectScaled() const  { return mWindowRectScaled; }
    LLRect          getWorldViewRectRaw() const     { return mWindowRectRaw; }
    S32             getWorldViewHeightRaw() const   { return mWindowRectRaw.getHeight(); }
    S32             getWorldViewWidthRaw() const    { return mWindowRectRaw.getWidth(); }
    // llviewerwindow.cpp, verbatim (mWorldViewRectRaw: the window)
    F32             getWorldViewAspectRatio() const
    {
        F32 world_aspect = (F32)mWindowRectRaw.getWidth() / (F32)mWindowRectRaw.getHeight();
        return world_aspect;
    }

    LLVector2       getDisplayScale()   const   { return mDisplayScale; }
    void            calcDisplayScale();
    void            initFonts(F32 zoom_factor = 1.f);

    LLRect          getChatConsoleRect(); // Get optimal cosole rect.
    S32             getChatConsoleBottomPad();   // <FS:Ansariel> Factor out calculation of chat console bottom pad

    LLCoordGL       getCurrentMouse()       const   { return mCurrentMousePoint; }
    S32             getCurrentMouseDX()     const   { return mCurrentMouseDelta.mX; }
    S32             getCurrentMouseDY()     const   { return mCurrentMouseDelta.mY; }
    LLCoordGL       getLastMouse()          const   { return mLastMousePoint; }
    S32             getLastMouseX()         const   { return mLastMousePoint.mX; }
    S32             getLastMouseY()         const   { return mLastMousePoint.mY; }
    bool            getLeftMouseDown()  const   { return mLeftMouseDown; }
    bool            getMiddleMouseDown()    const   { return mMiddleMouseDown; }
    bool            getRightMouseDown() const   { return mRightMouseDown; }

    void            addPopup(LLView* popup);
    void            removePopup(LLView* popup);
    void            clearPopups();

    // libcrystalfrost: whether the last updateUI() hover went to a view (else Firestorm's tool: the world, Unity's)
    bool            getHoverHandledByUI() const { return mHoverHandledByUI; }

    // llviewerwindow.h, verbatim: the UI's visibility (mouselook hides it with HideUIControls) and the mouse speed
    void            setUIVisibility(bool);
    bool            getUIVisibility();
    static LLTrace::SampleStatHandle<>* getMouseVelocityStat()      { return &sMouseVelocityStat; }
    static LLTrace::SampleStatHandle<> sMouseVelocityStat;
    bool            mUIVisible = true;

    // llviewerwindow.h, verbatim: the cursor
    S32             getCurrentMouseX()      const   { return mCurrentMousePoint.mX; }
    S32             getCurrentMouseY()      const   { return mCurrentMousePoint.mY; }
    void            setCursor( ECursorType c );
    void            showCursor();
    void            hideCursor();
    bool            getCursorHidden() { return mCursorHidden; }
    void            moveCursorToCenter();                               // move to center of window

    // llviewerwindow.h, verbatim: picking
    const LLPickInfo&   getLastPick() const { return mLastPick; }

    LLVector3       mouseDirectionGlobal(const S32 x, const S32 y) const;
    LLVector3       mousePointHUD(const S32 x, const S32 y) const;

    void            performPick();
    void            returnEmptyPicks();

    void            pickAsync(  S32 x,
                                S32 y_from_bot,
                                MASK mask,
                                void (*callback)(const LLPickInfo& pick_info),
                                bool pick_transparent = false,
                                bool pick_rigged = false,
                                bool pick_unselectable = false,
                                bool pick_reflection_probes = false);
    LLPickInfo      pickImmediate(S32 x, S32 y, bool pick_transparent, bool pick_rigged = false, bool pick_particle = false, bool pick_unselectable = true, bool pick_reflection_probe = false);
    LLHUDIcon* cursorIntersectIcon(S32 mouse_x, S32 mouse_y, F32 depth,
                                           LLVector4a* intersection);

    LLViewerObject* cursorIntersect(S32 mouse_x = -1, S32 mouse_y = -1, F32 depth = 512.f,
                                    LLViewerObject *this_object = NULL,
                                    S32 this_face = -1,
                                    bool pick_transparent = false,
                                    bool pick_rigged = false,
                                    bool pick_unselectable = true,
                                    bool pick_reflection_probe = true,
                                    S32* face_hit = NULL,
                                    S32* gltf_node_hit = nullptr,
                                    S32* gltf_primitive_hit = nullptr,
                                    LLVector4a *intersection = NULL,
                                    LLVector2 *uv = NULL,
                                    LLVector4a *normal = NULL,
                                    LLVector4a *tangent = NULL,
                                    LLVector4a* start = NULL,
                                    LLVector4a* end = NULL);

    // mousePointOnLand() returns true if found point
    bool            mousePointOnLandGlobal(const S32 x, const S32 y, LLVector3d *land_pos_global, bool ignore_distance = false);
    bool            mousePointOnPlaneGlobal(LLVector3d& point, const S32 x, const S32 y, const LLVector3d &plane_point, const LLVector3 &plane_normal);

    void            schedulePick(LLPickInfo& pick_info);

    // llviewerwindow.h, the progress screen (login, teleport, logout): LLProgressView is the renderer's, driven by
    // the "progress" model (port/cf_progress_model.h, which defines these)
    void            setShowProgress(const bool show, bool fullscreen);
    bool            getShowProgress() const;
    void            setProgressString(const std::string& string);
    void            setProgressPercent(const F32 percent);
    void            setProgressMessage(const std::string& msg);
    void            setProgressCancelButtonVisible( bool b, const std::string& label = LLStringUtil::null );

private:
    void            saveLastMouse(const LLCoordGL &point);

public:
    LLWindow*       mWindow = nullptr;                      // graphical window object
    LLRootView*     mRootView = nullptr;
    LLView*         mMainView = nullptr;   // llviewerwindow.h: MainPanel* mMainView                    // a view of size mWindowRectRaw, containing all child views
    LLPopupView*    mPopupView = nullptr;   // container for transient popups

    LLRect          mWindowRectRaw;             // whole window, including UI
    LLRect          mWindowRectScaled;          // whole window, scaled by UI size

    LLVector2       mDisplayScale = LLVector2(1.f, 1.f);

    LLCoordGL       mCurrentMousePoint;         // last mouse position in GL coords
    LLCoordGL       mLastMousePoint;        // Mouse point at last frame.
    LLCoordGL       mCurrentMouseDelta;     //amount mouse moved this frame
    bool            mLeftMouseDown = false;
    bool            mMiddleMouseDown = false;
    bool            mRightMouseDown = false;
    bool            mMouseInWindow = false;             // True if the mouse is over our window or if we have captured the mouse.
    LLFrameTimer    mMouseDownTimer;
    bool            mAllowMouseDragging = true;

    typedef std::set<LLHandle<LLView> > view_handle_set_t;
    view_handle_set_t mMouseHoverViews;

    bool            mHoverHandledByUI = false;  // libcrystalfrost

    // llviewerwindow.h
    bool            mCursorHidden = false;
    LLPickInfo      mLastPick;
    std::vector<LLPickInfo> mPicks;
};

extern LLViewerWindow* gViewerWindow;

// llviewerwindow.h, verbatim
extern LLFrameTimer     gAwayTimer;             // tracks time before setting the avatar away state to true
extern LLFrameTimer     gAwayTriggerTimer;      // how long the avatar has been away

#endif // LL_LLVIEWERWINDOW_H
