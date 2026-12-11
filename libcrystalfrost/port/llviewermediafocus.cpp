/**
 * libcrystalfrost - newview/llviewermediafocus.cpp, see port/seams/llviewermediafocus.h. Bodies are Firestorm's;
 * "libcrystalfrost:" marks the impl calls that became media bridge input events and the face table lookups.
 *
 * This library is derived from the Firestorm viewer and is licensed under
 * the GNU Lesser General Public License, version 2.1.
 */
#include "llviewerprecompiledheaders.h"
#include "llviewermediafocus.h"

#include "../client/cf_media_bridge.h"
#include "llagent.h"
#include "llagentcamera.h"
#include "llbbox.h"
#include "llkeyboard.h"
#include "llparcel.h"
#include "lltoolmgr.h"
#include "llviewercamera.h"
#include "llviewerobject.h"
#include "llviewerobjectlist.h"
#include "llviewerparcelmgr.h"
#include "llviewerwindow.h"
#include "llvovolume.h"
#include "llsdserialize.h"
#include "llvolume.h"
#include <sstream>

namespace
{
    // LLPanelPrimMediaControls: kZoomLevels and the panel's zoom paddings (panel_prim_media_controls.xml)
    const LLViewerMediaFocus::EZoomLevel kZoomLevels[] = { LLViewerMediaFocus::ZOOM_NONE, LLViewerMediaFocus::ZOOM_MEDIUM };
    const int kNumZoomLevels = 2;
    const F32 kZoomNearPadding = 1.0f;
    const F32 kZoomMediumPadding = 1.1f;
    const F32 kZoomFarPadding = 1.5f;

    void input(const char* op, const LLUUID& media_id, const LLSD& extra = LLSD())
    {
        cf::media_bridge::inputEvent(op, media_id, extra);
    }

    LLSD uv(const LLVector2& texture_coords)
    {
        LLSD a = LLSD::emptyArray();
        a.append(texture_coords.mV[VX]);
        a.append(texture_coords.mV[VY]);
        return a;
    }
}

LLViewerMediaFocus::LLViewerMediaFocus()
:   mFocusedObjectFace(0),
    mHoverObjectFace(0)
{
}

LLViewerMediaFocus::~LLViewerMediaFocus()
{
    // The destructor for LLSingletons happens at atexit() time, which is too late to do much.
    // Clean up in cleanupClass() instead.
    gFocusMgr.removeKeyboardFocusWithoutCallback(this);
}

void LLViewerMediaFocus::setFocusFace(LLPointer<LLViewerObject> objectp, S32 face, const LLUUID& media_impl, LLVector3 pick_normal)
{
    LLParcel *parcel = LLViewerParcelMgr::getInstance()->getAgentParcel();

    LLUUID old_media_impl = getFocusedMediaImpl();
    if(old_media_impl.notNull())
    {
        input("focus", old_media_impl, LLSD().with("focus", false));    // old_media_impl->focus(false)
    }

    // Always clear the current selection.  If we're setting focus on a face, we'll reselect the correct object below.
    LLSelectMgr::getInstance()->deselectAll();
    mSelection = NULL;

    if (media_impl.notNull() && objectp.notNull())
    {
        bool face_auto_zoom = false;

        mPrevFocusedImplID = LLUUID::null;
        mFocusedImplID = media_impl;
        mFocusedObjectID = objectp->getID();
        mFocusedObjectFace = face;
        mFocusedObjectNormal = pick_normal;

        // Set the selection in the selection manager so we can draw the focus ring.
        mSelection = LLSelectMgr::getInstance()->selectObjectOnly(objectp, face);

        // libcrystalfrost: media_impl->setDisabled(false); [media_impl->navigateTo(url, "", true)]; media_impl->focus(true)
        // in one event, in that order (the C#'s LLViewerMediaFocus)
        LLSD focus_face;
        focus_face["object"] = objectp->getID();
        focus_face["face"] = face;
        const cf::media_bridge::FaceMedia* mep = cf::media_bridge::faceMedia(objectp->getID(), face);
        if(mep)
        {
            face_auto_zoom = mep->auto_zoom;
            if(!mep->impl_has_media)
            {
                std::string url = mep->current_url.empty() ? mep->home_url : mep->current_url;
                focus_face["navigate"] = url;
            }
        }
        input("focus_face", media_impl, focus_face);

        // Set the focus to this object
        gFocusMgr.setKeyboardFocus(this);
        // CF-CUT(MEDIA): LLEditMenuHandler::gEditMenuHandler = impl (the impl's edit commands are the C#'s)

        // We must do this before  processing the media HUD zoom, or it may zoom to the wrong face.
        update();

        if(face_auto_zoom && !static_cast<bool>(parcel ? parcel->getMediaPreventCameraZoom() : false))
        {
            // Zoom in on this face
            resetZoomLevel(false);
            nextZoomLevel();
        }
        else
        {
            // Reset the controls' zoom level without moving the camera.
            // This fixes the case where clicking focus between two non-autozoom faces doesn't change the zoom-out button back to a zoom-in button.
            resetZoomLevel(false);
        }
    }
    else
    {
        if(hasFocus())
        {
            gFocusMgr.setKeyboardFocus(NULL);
        }

        mFocusedImplID = LLUUID::null;
        if (objectp.notNull())
        {
            // Still record the focused object...it may mean we need to load media data.
            // This will aid us in determining this object is "important enough"
            mFocusedObjectID = objectp->getID();
            mFocusedObjectFace = face;
        }
        else {
            mFocusedObjectID = LLUUID::null;
            mFocusedObjectFace = 0;
        }
        LLSD focus_object;
        focus_object["object"] = mFocusedObjectID;
        focus_object["face"] = mFocusedObjectFace;
        input("focus_object", LLUUID::null, focus_object);  // the C#'s focused object id (media priority)
    }
}

void LLViewerMediaFocus::clearFocus()
{
    setFocusFace(NULL, 0, LLUUID::null);
}

void LLViewerMediaFocus::setHoverFace(LLPointer<LLViewerObject> objectp, S32 face, const LLUUID& media_impl, LLVector3 pick_normal)
{
    if (media_impl.notNull())
    {
        mHoverImplID = media_impl;
        mHoverObjectID = objectp->getID();
        mHoverObjectFace = face;
        mHoverObjectNormal = pick_normal;
    }
    else
    {
        mHoverObjectID = LLUUID::null;
        mHoverObjectFace = 0;
        mHoverImplID = LLUUID::null;
    }
}

void LLViewerMediaFocus::clearHover()
{
    setHoverFace(NULL, 0, LLUUID::null);
}

bool LLViewerMediaFocus::getFocus()
{
    if (gFocusMgr.getKeyboardFocus() == this)
    {
        return true;
    }
    return false;
}

// This function selects an ideal viewing distance based on the focused object, pick normal, and padding value
LLVector3d LLViewerMediaFocus::setCameraZoom(LLViewerObject* object, LLVector3 normal, F32 padding_factor, bool zoom_in_only)
{
    LLVector3d camera_pos;
    if (object)
    {
        gAgentCamera.setFocusOnAvatar(false, ANIMATE);

        LLBBox bbox = object->getBoundingBoxAgent();
        LLVector3d center = gAgent.getPosGlobalFromAgent(bbox.getCenterAgent());
        F32 height;
        F32 width;
        F32 depth;
        F32 angle_of_view;
        F32 distance;

        // We need the aspect ratio, and the 3 components of the bbox as height, width, and depth.
        F32 aspect_ratio = getBBoxAspectRatio(bbox, normal, &height, &width, &depth);
        F32 camera_aspect = LLViewerCamera::getInstance()->getAspect();

        // We will normally use the side of the volume aligned with the short side of the screen (i.e. the height for
        // a screen in a landscape aspect ratio), however there is an edge case where the aspect ratio of the object is
        // more extreme than the screen.  In this case we invert the logic, using the longer component of both the object
        // and the screen.
        bool invert = (camera_aspect > 1.0f && aspect_ratio > camera_aspect) ||
            (camera_aspect < 1.0f && aspect_ratio < camera_aspect);

        // To calculate the optimum viewing distance we will need the angle of the shorter side of the view rectangle.
        // In portrait mode this is the width, and in landscape it is the height.
        // We then calculate the distance based on the corresponding side of the object bbox (width for portrait, height for landscape)
        // We will add half the depth of the bounding box, as the distance projection uses the center point of the bbox.
        if(camera_aspect < 1.0f || invert)
        {
            angle_of_view = llmax(0.1f, LLViewerCamera::getInstance()->getView() * LLViewerCamera::getInstance()->getAspect());
            distance = width * 0.5f * padding_factor / tanf(angle_of_view * 0.5f );
        }
        else
        {
            angle_of_view = llmax(0.1f, LLViewerCamera::getInstance()->getView());
            distance = height * 0.5f * padding_factor / tanf(angle_of_view * 0.5f );
        }

        distance += depth * 0.5f;

        // Finally animate the camera to this new position and focal point
        LLVector3d target_pos;
        // The target lookat position is the center of the selection (in global coords)
        target_pos = center;
        // Target look-from (camera) position is "distance" away from the target along the normal
        LLVector3d pickNormal = LLVector3d(normal);
        pickNormal.normalize();
        camera_pos = target_pos + pickNormal * distance;
        if (pickNormal == LLVector3d::z_axis || pickNormal == LLVector3d::z_axis_neg)
        {
            // If the normal points directly up, the camera will "flip" around.
            // We try to avoid this by adjusting the target camera position a
            // smidge towards current camera position
            // *NOTE: this solution is not perfect.  All it attempts to solve is the
            // "looking down" problem where the camera flips around when it animates
            // to that position.  You still are not guaranteed to be looking at the
            // media in the correct orientation.  What this solution does is it will
            // put the camera into position keeping as best it can the current
            // orientation with respect to the face.  In other words, if before zoom
            // the media appears "upside down" from the camera, after zooming it will
            // still be upside down, but at least it will not flip.
            LLVector3d cur_camera_pos = LLVector3d(gAgentCamera.getCameraPositionGlobal());
            LLVector3d delta = (cur_camera_pos - camera_pos);
            F64 len = delta.length();
            delta.normalize();
            // Move 1% of the distance towards original camera location
            camera_pos += 0.01 * len * delta;
        }

        // If we are not allowing zooming out and the old camera position is closer to
        // the center then the new intended camera position, don't move camera and return
        if (zoom_in_only &&
            (dist_vec_squared(gAgentCamera.getCameraPositionGlobal(), target_pos) < dist_vec_squared(camera_pos, target_pos)))
        {
            return camera_pos;
        }

        gAgentCamera.setCameraPosAndFocusGlobal(camera_pos, target_pos, object->getID() );

    }
    else
    {
        // If we have no object, focus back on the avatar.
        gAgentCamera.setFocusOnAvatar(true, ANIMATE);
    }
    return camera_pos;
}

void LLViewerMediaFocus::onFocusReceived()
{
    LLUUID media_impl = getFocusedMediaImpl();
    if(media_impl.notNull())
        input("focus", media_impl, LLSD().with("focus", true));

    LLFocusableElement::onFocusReceived();
}

void LLViewerMediaFocus::onFocusLost()
{
    LLUUID media_impl = getFocusedMediaImpl();
    if(media_impl.notNull())
        input("focus", media_impl, LLSD().with("focus", false));

    // CF-CUT(MEDIA): gViewerWindow->focusClient() (the OS window; the renderer owns it)
    LLFocusableElement::onFocusLost();
}

bool LLViewerMediaFocus::handleKey(KEY key, MASK mask, bool called_from_parent)
{
    LLUUID media_impl = getFocusedMediaImpl();
    if(media_impl.notNull())
    {
        LLSD k;
        k["key"] = (S32)key;
        k["mask"] = (S32)mask;
        input("key_down", media_impl, k);   // media_impl->handleKeyHere(key, mask)

        if (KEY_ESCAPE == key)
        {
            // Reset camera zoom in this case.
            if(mFocusedImplID.notNull())
            {
                resetZoomLevel(true);
            }

            clearFocus();
        }

        // CF-PORT-NEXT(MEDIA): KEY_F1 shows the media controls' help topic (the controls panel is the renderer's)
    }

    return true;
}

bool LLViewerMediaFocus::handleKeyUp(KEY key, MASK mask, bool called_from_parent)
{
    LLUUID media_impl = getFocusedMediaImpl();
    if (media_impl.notNull())
    {
        LLSD k;
        k["key"] = (S32)key;
        k["mask"] = (S32)mask;
        input("key_up", media_impl, k);     // media_impl->handleKeyUpHere(key, mask)
    }
    return true;
}

bool LLViewerMediaFocus::handleUnicodeChar(llwchar uni_char, bool called_from_parent)
{
    LLUUID media_impl = getFocusedMediaImpl();
    if(media_impl.notNull())
    {
        LLSD c;
        c["char"] = (S32)uni_char;
        c["mask"] = (S32)(gKeyboard ? gKeyboard->currentMask(true) : 0);
        input("char", media_impl, c);       // media_impl->handleUnicodeCharHere(uni_char)
    }
    return true;
}

bool LLViewerMediaFocus::handleScrollWheel(const LLVector2& texture_coords, S32 clicks_x, S32 clicks_y)
{
    bool retval = false;
    LLUUID media_impl = getFocusedMediaImpl();
    const cf::media_bridge::FaceMedia* fm = media_impl.notNull()
        ? cf::media_bridge::faceMedia(mFocusedObjectID, mFocusedObjectFace) : nullptr;
    if (fm && fm->impl_has_media)
    {
        LLSD s;
        s["uv"] = uv(texture_coords);
        s["x"] = clicks_x;
        s["y"] = clicks_y;
        s["mask"] = (S32)(gKeyboard ? gKeyboard->currentMask(true) : 0);
        input("scroll", media_impl, s);     // media_impl->scrollWheel(texture_coords, clicks_x, clicks_y, mask)
        retval = true;
    }
    return retval;
}

void LLViewerMediaFocus::update()
{
    if(mFocusedImplID.notNull())
    {
        // We have a focused impl/face.
        if(!getFocus())
        {
            // We've lost keyboard focus -- check to see whether the media controls have it
            // libcrystalfrost: the controls panel is the renderer's (it keeps no keyboard focus here)
            {
                // Media controls don't have focus -- clear our focus.
                mPrevFocusedImplID = mFocusedImplID;
                clearFocus();
            }
        }
        else if(LLToolMgr::getInstance()->inBuildMode())
        {
            // Build tools are selected -- clear focus.
            clearFocus();
        }
    }

    LLUUID media_impl = getFocusedMediaImpl();
    LLViewerObject *viewer_object = getFocusedObject();
    S32 face = mFocusedObjectFace;
    LLVector3 normal = mFocusedObjectNormal;

    if(media_impl.isNull() || !viewer_object)
    {
        media_impl = getHoverMediaImpl();
        viewer_object = getHoverObject();
        face = mHoverObjectFace;
        normal = mHoverObjectNormal;
    }

    if(media_impl.notNull() && viewer_object)
    {
        // We have an object and impl to point at.
        setControlsFace(viewer_object, face, media_impl, normal);
    }
    else
    {
        // The media HUD is no longer needed.
        setControlsFace(NULL, 0, LLUUID::null, LLVector3::zero);
    }

    updateControlsShape();
}

// LLPanelPrimMediaControls::updateShape, "Calculate position and shape of the controls": the face's volume-face extents
// as 8 corners through LLVOVolume::volumePositionToAgent, verbatim. libcrystalfrost: the projection to the screen and
// the rest of the placement run in the C# (LLPanelPrimMediaControls.ComputeShape) with the renderer's camera, every
// renderer frame, so the bar never lags the camera; this sends the corners (agent frame, or the HUD frame for a HUD
// attachment), whether the object is a HUD attachment, and the panel's zoom state (is_zoomed's inputs) when any of
// them change: when the target changes, the object moves or its volume is rebuilt.
void LLViewerMediaFocus::updateControlsShape()
{
    LLSD c;
    // The panel keeps its last target when the hover or focus goes (LLPanelPrimMediaControls::setMediaFace only sets
    // mClearFaceOnFade): the bar stays on that face until it has faded, so the shape follows the last target, not
    // the current one. libcrystalfrost: the panel is the C#; this keeps the face it is still drawn on.
    if (mControlsImplID.notNull() && mControlsObjectID.notNull())
    {
        mShapeObjectID = mControlsObjectID;
        mShapeObjectFace = mControlsObjectFace;
        mShapeNormal = mControlsNormal;
    }
    LLViewerObject* objectp = mShapeObjectID.notNull() ? gObjectList.findObject(mShapeObjectID) : nullptr;
    c["object"] = mShapeObjectID;
    c["face"] = mShapeObjectFace;
    LLSD n = LLSD::emptyArray();
    // the last target's normal too (setMediaFace(NULL) keeps mTargetObjectNormal): a click on the fading bar
    // (focusOnTarget) zooms with it -- a zero normal sent the camera off somewhere
    n.append(mShapeNormal.mV[VX]);
    n.append(mShapeNormal.mV[VY]);
    n.append(mShapeNormal.mV[VZ]);
    c["normal"] = n;                // mTargetObjectNormal (focusOnTarget's pick normal)
    c["zoom"] = (S32)mCurrentZoom;
    c["zoom_object"] = mZoomObjectID;
    c["zoom_face"] = mZoomObjectFace;
    LLSD zp = LLSD::emptyArray();
    zp.append(mZoomedCameraPos.mdV[VX]);
    zp.append(mZoomedCameraPos.mdV[VY]);
    zp.append(mZoomedCameraPos.mdV[VZ]);
    c["zoomed_camera_pos_global"] = zp;
    LLSD corners = LLSD::emptyArray();
    if (objectp)
    {
        c["is_hud"] = objectp->isHUDAttachment();
        LLVolume* volume = objectp->getVolume();
        LLVOVolume* vo = dynamic_cast<LLVOVolume*>(objectp);
        if (volume && vo && mShapeObjectFace >= 0 && mShapeObjectFace < volume->getNumVolumeFaces())
        {
            const LLVolumeFace& vf = volume->getVolumeFace(mShapeObjectFace);

            LLVector3 ext[2];
            ext[0].set(vf.mExtents[0].getF32ptr());
            ext[1].set(vf.mExtents[1].getF32ptr());

            LLVector3 center = (ext[0]+ext[1])*0.5f;
            LLVector3 size = (ext[1]-ext[0])*0.5f;
            LLVector3 vert[] =
            {
                center + size.scaledVec(LLVector3(1,1,1)),
                center + size.scaledVec(LLVector3(-1,1,1)),
                center + size.scaledVec(LLVector3(1,-1,1)),
                center + size.scaledVec(LLVector3(-1,-1,1)),
                center + size.scaledVec(LLVector3(1,1,-1)),
                center + size.scaledVec(LLVector3(-1,1,-1)),
                center + size.scaledVec(LLVector3(1,-1,-1)),
                center + size.scaledVec(LLVector3(-1,-1,-1)),
            };

            for (U32 i = 0; i < 8; i++)
            {
                LLVector3 a = vo->volumePositionToAgent(vert[i]);
                corners.append(a.mV[VX]);
                corners.append(a.mV[VY]);
                corners.append(a.mV[VZ]);
            }
        }
    }
    else
    {
        c["is_hud"] = false;
    }
    c["corners"] = corners;     // 24 numbers (8 x, y, z) or empty (no volume: Firestorm projects nothing)

    std::ostringstream key;
    key << LLSDNotationStreamer(c);
    if (key.str() == mLastControlsShape)
    {
        return;
    }
    mLastControlsShape = key.str();
    input("controls_shape", mControlsImplID, c);
}

// LLPanelPrimMediaControls::setMediaFace: the controls' target, told to the renderer when it changes
void LLViewerMediaFocus::setControlsFace(LLViewerObject* object, S32 face, const LLUUID& media_impl, const LLVector3& normal)
{
    const LLUUID object_id = object ? object->getID() : LLUUID::null;
    if (object_id == mControlsObjectID && face == mControlsObjectFace && media_impl == mControlsImplID &&
        normal == mControlsNormal)
    {
        return;
    }
    mControlsObjectID = object_id;
    mControlsObjectFace = face;
    mControlsImplID = media_impl;
    mControlsNormal = normal;
    LLSD c;
    c["object"] = object_id;
    c["face"] = face;
    c["focused"] = media_impl.notNull() && media_impl == mFocusedImplID;
    LLSD n = LLSD::emptyArray();
    n.append(normal.mV[VX]);
    n.append(normal.mV[VY]);
    n.append(normal.mV[VZ]);
    c["normal"] = n;
    input("controls", media_impl, c);
}

// This function calculates the aspect ratio and the world aligned components of a selection bounding box.
F32 LLViewerMediaFocus::getBBoxAspectRatio(const LLBBox& bbox, const LLVector3& normal, F32* height, F32* width, F32* depth)
{
    // Convert the selection normal and an up vector to local coordinate space of the bbox
    LLVector3 local_normal = bbox.agentToLocalBasis(normal);
    LLVector3 z_vec = bbox.agentToLocalBasis(LLVector3(0.0f, 0.0f, 1.0f));

    LLVector3 comp1(0.f,0.f,0.f);
    LLVector3 comp2(0.f,0.f,0.f);
    LLVector3 bbox_max = bbox.getExtentLocal();
    F32 dot1 = 0.f;
    F32 dot2 = 0.f;

    // The largest component of the localized normal vector is the depth component
    // meaning that the other two are the legs of the rectangle.
    local_normal.abs();

    // Using temporary variables for these makes the logic a bit more readable.
    bool XgtY = (local_normal.mV[VX] > local_normal.mV[VY]);
    bool XgtZ = (local_normal.mV[VX] > local_normal.mV[VZ]);
    bool YgtZ = (local_normal.mV[VY] > local_normal.mV[VZ]);

    if(XgtY && XgtZ)
    {
        comp1.mV[VY] = bbox_max.mV[VY];
        comp2.mV[VZ] = bbox_max.mV[VZ];
        *depth = bbox_max.mV[VX];
    }
    else if(!XgtY && YgtZ)
    {
        comp1.mV[VX] = bbox_max.mV[VX];
        comp2.mV[VZ] = bbox_max.mV[VZ];
        *depth = bbox_max.mV[VY];
    }
    else
    {
        comp1.mV[VX] = bbox_max.mV[VX];
        comp2.mV[VY] = bbox_max.mV[VY];
        *depth = bbox_max.mV[VZ];
    }

    // The height is the vector closest to vertical in the bbox coordinate space (highest dot product value)
    dot1 = comp1 * z_vec;
    dot2 = comp2 * z_vec;
    if(fabs(dot1) > fabs(dot2))
    {
        *height = comp1.length();
        *width = comp2.length();
    }
    else
    {
        *height = comp2.length();
        *width = comp1.length();
    }

    // Return the aspect ratio.
    return *width / *height;
}

bool LLViewerMediaFocus::isFocusedOnFace(LLPointer<LLViewerObject> objectp, S32 face)
{
    return objectp->getID() == mFocusedObjectID && face == mFocusedObjectFace;
}

bool LLViewerMediaFocus::isHoveringOverFace(LLPointer<LLViewerObject> objectp, S32 face)
{
    return objectp->getID() == mHoverObjectID && face == mHoverObjectFace;
}

LLUUID LLViewerMediaFocus::getFocusedMediaImpl()
{
    return cf::media_bridge::implExists(mFocusedImplID) ? mFocusedImplID : LLUUID::null;
}

LLViewerObject* LLViewerMediaFocus::getFocusedObject()
{
    return gObjectList.findObject(mFocusedObjectID);
}

LLUUID LLViewerMediaFocus::getHoverMediaImpl()
{
    return cf::media_bridge::implExists(mHoverImplID) ? mHoverImplID : LLUUID::null;
}

LLViewerObject* LLViewerMediaFocus::getHoverObject()
{
    return gObjectList.findObject(mHoverObjectID);
}

// libcrystalfrost: the C# finds the impl's object and face (impl->getSomeObject, getFaceIndexWithMediaImpl) and asks
// with op focus_zoom; the face's real normal is as Firestorm approximates it.
void LLViewerMediaFocus::focusZoomOnMedia(LLUUID media_id, LLViewerObject* obj, S32 face)
{
    if(media_id.notNull() && cf::media_bridge::implExists(media_id) && obj)
    {
        LLVOVolume* volume = dynamic_cast<LLVOVolume*>(obj);
        // We don't have a proper pick normal here, and finding a face's real normal is... complicated.
        LLVector3 normal = volume ? volume->getApproximateFaceNormal((U8)face) : LLVector3::zero;
        if(normal.isNull())
        {
            // If that didn't work, use the inverse of the camera "look at" axis, which should keep the camera pointed in the same direction.
            normal = LLViewerCamera::getInstance()->getAtAxis();
            normal *= (F32)-1.0f;
        }

        // Attempt to focus/zoom on that face.
        setFocusFace(obj, face, media_id, normal);

        resetZoomLevel();
        nextZoomLevel();
    }
}

void LLViewerMediaFocus::unZoom()
{
    resetZoomLevel();
}

bool LLViewerMediaFocus::isZoomed() const
{
    return mCurrentZoom != ZOOM_NONE;
}

bool LLViewerMediaFocus::isZoomedOnMedia(LLUUID media_id)
{
    if (isZoomed())
    {
        return (mFocusedImplID == media_id) || (mPrevFocusedImplID == media_id);
    }
    return false;
}

LLUUID LLViewerMediaFocus::getControlsMediaID()
{
    if(getFocusedMediaImpl().notNull())
    {
        return mFocusedImplID;
    }
    else if(getHoverMediaImpl().notNull())
    {
        return mHoverImplID;
    }
    return LLUUID::null;
}

bool LLViewerMediaFocus::wantsKeyUpKeyDown() const
{
    return true;
}

bool LLViewerMediaFocus::wantsReturnKey() const
{
    return true;
}

// ---- LLPanelPrimMediaControls' zoom (llpanelprimmediacontrols.cpp, verbatim but for the target accessors) ----

void LLViewerMediaFocus::resetZoomLevel(bool reset_camera)
{
    if(mCurrentZoom != ZOOM_NONE)
    {
        mCurrentZoom = ZOOM_NONE;
        if(reset_camera)
        {
            updateZoom();
        }
    }
}

void LLViewerMediaFocus::nextZoomLevel()
{
    LLViewerObject* objectp = gObjectList.findObject(mControlsObjectID);
    if(objectp && objectp->isHUDAttachment())
    {
        // Never allow zooming on HUD attachments.
        return;
    }

    int index = 0;
    while (index < kNumZoomLevels)
    {
        if (kZoomLevels[index] == mCurrentZoom)
        {
            index++;
            break;
        }
        index++;
    }
    mCurrentZoom = kZoomLevels[index % kNumZoomLevels];
    updateZoom();
}

void LLViewerMediaFocus::updateZoom()
{
    F32 zoom_padding = 0.0f;
    switch (mCurrentZoom)
    {
    case ZOOM_NONE:
        {
            gAgentCamera.setFocusOnAvatar(true, ANIMATE);
            break;
        }
    case ZOOM_FAR:
        {
            zoom_padding = kZoomFarPadding;
            break;
        }
    case ZOOM_MEDIUM:
        {
            zoom_padding = kZoomMediumPadding;
            break;
        }
    case ZOOM_NEAR:
        {
            zoom_padding = kZoomNearPadding;
            break;
        }
    default:
        {
            gAgentCamera.setFocusOnAvatar(true, ANIMATE);
            break;
        }
    }

    if (zoom_padding > 0.0f)
    {
        // since we only zoom into medium for now, always set zoom_in constraint to true
        mZoomedCameraPos = LLViewerMediaFocus::setCameraZoom(gObjectList.findObject(mControlsObjectID), mControlsNormal,
                                                             zoom_padding, true);
    }

    // Remember the object ID/face we zoomed into, so we can update the zoom icon appropriately
    mZoomObjectID = mControlsObjectID;
    mZoomObjectFace = mControlsObjectFace;
}
