/**
 * libcrystalfrost seam for newview/llviewermediafocus.h (port/llviewermediafocus.cpp).
 *
 * Firestorm's LLViewerMediaFocus, verbatim where it touches native state (the focused / hovered face, keyboard focus
 * through gFocusMgr, the selection, the camera zoom, clearing focus in build mode). The media impls live in the C#
 * media code (unity/Runtime/Media): every call Firestorm makes on an impl (focus, mouse, keys, scroll, navigate) is a
 * media bridge event, and what Firestorm asks of an impl or a face's LLMediaEntry comes from the face table the C#
 * publishes (cf::media_bridge::faceMedia). LLPanelPrimMediaControls' zoom levels (resetZoomLevel / nextZoomLevel /
 * updateZoom) are kept here; the panel itself is the renderer's (the bridge's "controls" event says which face it is
 * attached to; "controls_shape" gives the face's extents in the agent frame for the panel's updateShape geometry,
 * which the C# LLPanelPrimMediaControls projects with the renderer's own camera).
 *
 * This library is derived from the Firestorm viewer and is licensed under
 * the GNU Lesser General Public License, version 2.1.
 */
#ifndef LL_LLVIEWERMEDIAFOCUS_H
#define LL_LLVIEWERMEDIAFOCUS_H

#include "llfocusmgr.h"
#include "llpointer.h"
#include "llselectmgr.h"
#include "llsingleton.h"
#include "lluuid.h"
#include "v2math.h"
#include "v3dmath.h"
#include "v3math.h"
#include <string>

class LLBBox;
class LLViewerObject;

class LLViewerMediaFocus :
    public LLFocusableElement,
    public LLSingleton<LLViewerMediaFocus>
{
    LLSINGLETON(LLViewerMediaFocus);
    ~LLViewerMediaFocus();

public:
    // Set/clear the face that has media focus (takes keyboard input and has the full set of controls).
    // libcrystalfrost: the impl is its media texture id (null: none), as in the face table.
    void setFocusFace(LLPointer<LLViewerObject> objectp, S32 face, const LLUUID& media_impl,
                      LLVector3 pick_normal = LLVector3::zero);
    void clearFocus();
    // Set/clear the face that has "media hover"
    void setHoverFace(LLPointer<LLViewerObject> objectp, S32 face, const LLUUID& media_impl,
                      LLVector3 pick_normal = LLVector3::zero);
    void clearHover();

    bool    getFocus();
    /*virtual*/ bool    handleKey(KEY key, MASK mask, bool called_from_parent) override;
    /*virtual*/ bool    handleKeyUp(KEY key, MASK mask, bool called_from_parent) override;
    /*virtual*/ bool    handleUnicodeChar(llwchar uni_char, bool called_from_parent) override;
    bool handleScrollWheel(const LLVector2& texture_coords, S32 clicks_x, S32 clicks_y);

    void update();

    static LLVector3d setCameraZoom(LLViewerObject* object, LLVector3 normal, F32 padding_factor,
                                    bool zoom_in_only = false);
    static F32 getBBoxAspectRatio(const LLBBox& bbox, const LLVector3& normal, F32* height, F32* width, F32* depth);

    bool isFocusedOnFace(LLPointer<LLViewerObject> objectp, S32 face);
    bool isHoveringOverFace(LLPointer<LLViewerObject> objectp, S32 face);
    bool isHoveringOverFocused() { return mFocusedObjectID == mHoverObjectID && mFocusedObjectFace == mHoverObjectFace; }

    // getFocusedMediaImpl / getHoverMediaImpl: the impl's media id when it still exists, else null
    LLUUID getFocusedMediaImpl();
    LLViewerObject* getFocusedObject();
    S32 getFocusedFace() { return mFocusedObjectFace; }
    LLUUID getFocusedObjectID() { return mFocusedObjectID; }
    LLUUID getHoverMediaImpl();
    LLViewerObject* getHoverObject();
    S32 getHoverFace() { return mHoverObjectFace; }

    void focusZoomOnMedia(LLUUID media_id, LLViewerObject* object, S32 face);
    bool isZoomed() const;
    bool isZoomedOnMedia(LLUUID media_id);
    void unZoom();
    LLUUID getControlsMediaID();

    virtual bool    wantsKeyUpKeyDown() const override;
    virtual bool    wantsReturnKey() const override;

    // LLPanelPrimMediaControls' zoom (llpanelprimmediacontrols.cpp)
    enum EZoomLevel { ZOOM_NONE = 0, ZOOM_FAR, ZOOM_MEDIUM, ZOOM_NEAR };
    void resetZoomLevel(bool reset_camera = true);
    void nextZoomLevel();
    EZoomLevel getZoomLevel() const { return mCurrentZoom; }

protected:
    /*virtual*/ void    onFocusReceived() override;
    /*virtual*/ void    onFocusLost() override;

private:
    void updateZoom();
    void setControlsFace(LLViewerObject* object, S32 face, const LLUUID& media_impl, const LLVector3& normal);
    // LLPanelPrimMediaControls::updateShape's geometry input: the controls' face extents in the agent frame (and the
    // zoom state the panel reads), sent as the "controls_shape" input event when they change
    void updateControlsShape();

    LLObjectSelectionHandle mSelection;
    LLUUID mFocusedObjectID;
    S32 mFocusedObjectFace;
    LLUUID mFocusedImplID;
    LLUUID mPrevFocusedImplID;
    LLVector3 mFocusedObjectNormal;

    LLUUID mHoverObjectID;
    S32 mHoverObjectFace;
    LLUUID mHoverImplID;
    LLVector3 mHoverObjectNormal;

    // LLPanelPrimMediaControls' target and zoom
    LLUUID mControlsObjectID;
    LLUUID mShapeObjectID;      // the controls' last target, which the bar stays on while it fades
    S32 mShapeObjectFace = 0;
    LLVector3 mShapeNormal;
    S32 mControlsObjectFace = 0;
    LLUUID mControlsImplID;
    LLVector3 mControlsNormal;
    EZoomLevel mCurrentZoom = ZOOM_NONE;
    LLUUID mZoomObjectID;
    S32 mZoomObjectFace = 0;
    LLVector3d mZoomedCameraPos;
    std::string mLastControlsShape;     // the last "controls_shape" sent (its LLSD as XML-less notation)
};

#endif // LL_LLVIEWERMEDIAFOCUS_H
