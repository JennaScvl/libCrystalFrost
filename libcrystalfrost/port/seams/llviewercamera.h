/**
 * libcrystalfrost seam standing in for newview/llviewercamera.h.
 *
 * In Firestorm LLViewerCamera is the GL view camera (projection, frustum,
 * pixel/meter ratio). Here it keeps Firestorm's class shape (an LLCamera
 * simpleton with the camera-ID enum the octree code indexes by) and the
 * values the object code reads. The session feeds it from Unity's camera
 * (cf_set_camera) once per frame with setFromRenderer(), which does what
 * LLViewerCamera::updateCameraLocation() and setPerspective() do: origin and
 * axes, the default (unzoomed) FOV, aspect, view height, near/far clip, the
 * pixel/meter ratio, the screen pixel area and the agent frustum planes
 * (updateFrustumPlanes()).
 * CF-PORT-NEXT(camera): cf_set_camera carries no aspect ratio or viewport
 * height; the session uses 16:9 at 1080 pixels (the size it reports in
 * AgentHeightWidth). Unity's real viewport would refine pixel areas (LOD
 * of avatars, texture virtual sizes).
 *
 * This library is derived from the Firestorm viewer and is licensed under
 * the GNU Lesser General Public License, version 2.1.
 */
#ifndef LL_LLVIEWERCAMERA_H
#define LL_LLVIEWERCAMERA_H

#include "llcamera.h"
#include "llsingleton.h"
#include "lltimer.h"
#include "lltrace.h"
#include "m4math.h"

class LLViewerObject;

class alignas(16) LLViewerCamera : public LLCamera, public LLSimpleton<LLViewerCamera>
{
    LL_ALIGN_NEW
public:
    LLViewerCamera();

    typedef enum
    {
        CAMERA_WORLD = 0,
        CAMERA_SUN_SHADOW0,
        CAMERA_SUN_SHADOW1,
        CAMERA_SUN_SHADOW2,
        CAMERA_SUN_SHADOW3,
        CAMERA_SPOT_SHADOW0,
        CAMERA_SPOT_SHADOW1,
        CAMERA_WATER0,
        CAMERA_WATER1,
        NUM_CAMERAS
    } eCameraID;

    static eCameraID sCurCameraID;

    F32 getPixelMeterRatio() const              { return mPixelMeterRatio; }
    S32 getScreenPixelArea() const              { return mScreenPixelArea; }

    // llviewercamera.h, verbatim
    bool updateCameraLocation(const LLVector3 &center,
                                const LLVector3 &up_direction,
                                const LLVector3 &point_of_interest);
    const LLVector3& getPointOfInterest() const { return mLastPointOfInterest; }
    F32     getAverageSpeed() const { return mAverageSpeed; }
    F32     getAverageAngularSpeed() const { return mAverageAngularSpeed; }
    LLVector3 getVelocityDir() const {return mVelocityDir;}
    static LLTrace::CountStatHandle<>* getVelocityStat()           {return &sVelocityStat; }
    static LLTrace::CountStatHandle<>* getAngularVelocityStat()    {return &sAngularVelocityStat; }

    // libcrystalfrost setters (Firestorm computes these in setPerspective())
    void setPixelMeterRatio(F32 ratio)          { mPixelMeterRatio = ratio; }
    void setScreenPixelArea(S32 area)           { mScreenPixelArea = area; }

    // Default (unzoomed) vertical FOV. LLVOVolume::calcLOD() scales the LOD factor by
    // DEFAULT_FIELD_OF_VIEW / getDefaultFOV() unless IgnoreFOVZoomForLODs.
    // setFromRenderer() calls setDefaultFOV() with Unity's FOV (Firestorm: the CameraAngle setting).
    F32 getCosHalfFov() const { return mCosHalfCameraFOV; }

    // libcrystalfrost: the camera Unity renders with, in agent space (SL axes). See the header comment.
    void setFromRenderer(const LLVector3& origin, const LLVector3& at, const LLVector3& up,
                         F32 vertical_fov_rads, F32 aspect, S32 view_height_pixels, F32 far_clip);

    // llviewercamera.cpp updateFrustumPlanes(camera) (no ortho, no zflip, no hacks off): the frustum's 8 corners
    // (Firestorm unprojects the GL viewport corners; here they come from the camera frame) -> calcAgentFrustumPlanes().
    static void updateFrustumPlanes(LLCamera& camera);
    F32 getDefaultFOV() const { return mCameraFOVDefault; }
    void setDefaultFOV(F32 fov) ;               // verbatim minus the RLVa FOV clamp
    bool isDefaultFOVChanged();                 // verbatim

    // llviewercamera.h, verbatim: the high-res snapshot tiling zoom (never set here: 1, no tiles)
    void setZoomParameters(F32 factor, S16 subregion) { mZoomFactor = factor; mZoomSubregion = subregion; }
    F32 getZoomFactor() const { return mZoomFactor; }
    S16 getZoomSubRegion() const { return mZoomSubregion; }

protected:
    // llviewercamera.h
    static LLTrace::CountStatHandle<> sVelocityStat;
    static LLTrace::CountStatHandle<> sAngularVelocityStat;
    LLVector3 mVelocityDir ;
    F32       mAverageSpeed = 0.f;
    F32       mAverageAngularSpeed = 0.f;
    LLVector3           mLastPointOfInterest;

    F32                 mPixelMeterRatio; // Divide by distance from camera to get pixels per meter at that distance.
    S32                 mScreenPixelArea; // Pixel area of entire window
    F32                 mCameraFOVDefault;
    F32                 mPrevCameraFOVDefault;
    F32                 mCosHalfCameraFOV;
    F32                 mZoomFactor = 1.f;
    S16                 mZoomSubregion = 1;
public:
    bool cameraUnderWater() const;   // llviewercamera.cpp, verbatim
};

#endif // LL_LLVIEWERCAMERA_H
