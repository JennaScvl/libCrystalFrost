/**
 * libcrystalfrost seam standing in for newview/llviewercamera.cpp
 * (see seams/llviewercamera.h).
 *
 * This library is derived from the Firestorm viewer and is licensed under
 * the GNU Lesser General Public License, version 2.1.
 */
#include "llviewerprecompiledheaders.h"
#include "llviewercamera.h"
#include "lltracerecording.h"
#include "llworld.h"
#include "llviewerregion.h"
#include "llviewerjoystick.h"
#include "llagent.h"

#include "llviewercontrol.h"
// [RLVa:KB] - RLVa-2.0.0
#include "rlvactions.h"
#include "pipeline.h"
// [/RLVa:KB]

LLViewerCamera::eCameraID LLViewerCamera::sCurCameraID = LLViewerCamera::CAMERA_WORLD;

LLViewerCamera::LLViewerCamera()
:   LLCamera(),
    mPixelMeterRatio(0.f),
    mScreenPixelArea(0)
{
    mCameraFOVDefault = DEFAULT_FIELD_OF_VIEW;
    mPrevCameraFOVDefault = DEFAULT_FIELD_OF_VIEW;
    mCosHalfCameraFOV = cosf(mCameraFOVDefault * 0.5f);
}

void LLViewerCamera::setDefaultFOV(F32 vertical_fov_rads)
{
// [RLVa:KB] - Checked: RLVa-2.0.0
    F32 nCamFOVMin, nCamFOVMax;
    if ( (RlvActions::isRlvEnabled()) && (RlvActions::getCameraFOVLimits(nCamFOVMin, nCamFOVMax)) )
        vertical_fov_rads = llclamp(vertical_fov_rads, nCamFOVMin, nCamFOVMax);
// [/RLVa:KB]

    vertical_fov_rads = llclamp(vertical_fov_rads, getMinView(), getMaxView());
    setView(vertical_fov_rads);
    mCameraFOVDefault = vertical_fov_rads;
    mCosHalfCameraFOV = cosf(mCameraFOVDefault * 0.5f);
}

//static
void LLViewerCamera::updateFrustumPlanes(LLCamera& camera)
{
    LLVector3 frust[8];

    const LLVector3 origin = camera.getOrigin();
    const LLVector3 at = camera.getAtAxis();
    const LLVector3 left = camera.getLeftAxis();
    const LLVector3 up = camera.getUpAxis();
    const F32 near_clip = camera.getNear();
    const F32 half_height = near_clip * tanf(0.5f * camera.getView());
    const F32 half_width = half_height * camera.getAspect();
    const LLVector3 center = origin + at * near_clip;

    frust[0] = center + left * half_width - up * half_height;
    frust[1] = center - left * half_width - up * half_height;
    frust[2] = center - left * half_width + up * half_height;
    frust[3] = center + left * half_width + up * half_height;

    for (U32 i = 0; i < 4; i++)
    {
        LLVector3 vec = frust[i] - camera.getOrigin();
        vec.normVec();
        frust[i+4] = camera.getOrigin() + vec*camera.getFar();
    }

    camera.calcAgentFrustumPlanes(frust);
}

void LLViewerCamera::setFromRenderer(const LLVector3& origin, const LLVector3& at, const LLVector3& up_in,
                                     F32 vertical_fov_rads, F32 aspect, S32 view_height_pixels, F32 far_clip)
{
    LLVector3 left(up_in % at);
    left.normalize();
    LLVector3 up = at % left;
    up.normalize();
    if (!at.isFinite() || at.isNull() || !left.isFinite() || left.isNull() || !up.isFinite() || up.isNull())
    {
        return;
    }
    setOrigin(origin);
    setAxes(at, left, up);

    if (vertical_fov_rads > 0.f && vertical_fov_rads != mCameraFOVDefault)
    {
        setDefaultFOV(vertical_fov_rads);
    }
    setAspect(aspect);
    setViewHeightInPixels(view_height_pixels);
    setFar(far_clip);

    mCosHalfCameraFOV = cosf(0.5f * getView() * llmax(1.0f, getAspect()));

    // update pixel meter ratio using default fov, not modified one
    mPixelMeterRatio = (F32)(getViewHeightInPixels()/ (2.f*tanf(mCameraFOVDefault*0.5f)));
    // update screen pixel area
    mScreenPixelArea =(S32)((F32)getViewHeightInPixels() * ((F32)getViewHeightInPixels() * getAspect()));

    updateFrustumPlanes(*this);
}

bool LLViewerCamera::isDefaultFOVChanged()
{
    if(mPrevCameraFOVDefault != mCameraFOVDefault)
    {
        mPrevCameraFOVDefault = mCameraFOVDefault;
        // <FS:PP> Speed optimisation
        // return !gSavedSettings.getBOOL("IgnoreFOVZoomForLODs");
        static LLCachedControl<bool> ignore_fov_zoom_for_lods(gSavedSettings, "IgnoreFOVZoomForLODs");
        return !ignore_fov_zoom_for_lods();
        // </FS:PP>
    }
    return false;
}

LLTrace::CountStatHandle<> LLViewerCamera::sVelocityStat("camera_velocity");
LLTrace::CountStatHandle<> LLViewerCamera::sAngularVelocityStat("camera_angular_velocity");

bool LLViewerCamera::updateCameraLocation(const LLVector3 &center, const LLVector3 &up_direction, const LLVector3 &point_of_interest)
{
    // do not update if avatar didn't move
    if (!LLViewerJoystick::getInstance()->getCameraNeedsUpdate())
    {
        return true;
    }

    LLVector3 last_position = getOrigin();
    LLVector3 last_axis = getAtAxis();

    mLastPointOfInterest = point_of_interest;

    LLViewerRegion* regp = LLWorld::instance().getRegionFromPosAgent(getOrigin());
    if (!regp)
    {
        regp = gAgent.getRegion();
    }

    F32 water_height = regp ? regp->getWaterHeight() : 0.f;

    LLVector3 origin = center;

    // Move origin[VZ] far enough (up or down) from the water surface
    static const F32 MIN_DIST_TO_WATER = 0.2f;
    F32& zpos = origin.mV[VZ];
    if (zpos < water_height + MIN_DIST_TO_WATER)
    {
        if (zpos >= water_height)
        {
            zpos = water_height + MIN_DIST_TO_WATER;
        }
        else if (zpos > water_height - MIN_DIST_TO_WATER)
        {
            zpos = water_height - MIN_DIST_TO_WATER;
        }
    }

    LLVector3 at(point_of_interest - origin);
    at.normalize();
    if (at.isNull() || !at.isFinite())
        return false;

    LLVector3 left(up_direction % at);
    left.normalize();
    if (left.isNull() || !left.isFinite())
        return false;

    LLVector3 up = at % left;
    up.normalize();
    if (up.isNull() || !up.isFinite())
        return false;

    setOrigin(origin);
    setAxes(at, left, up);

    mVelocityDir = origin - last_position ;
    F32 dpos = mVelocityDir.normVec() ;
    LLQuaternion rotation;
    rotation.shortestArc(last_axis, getAtAxis());

    F32 drot, x, y, z;
    rotation.getAngleAxis(&drot, &x, &y, &z);

    add(sVelocityStat, dpos);
    add(sAngularVelocityStat, drot);

    mAverageSpeed = (F32)LLTrace::get_frame_recording().getPeriodMeanPerSec(sVelocityStat, 50);
    mAverageAngularSpeed = (F32)LLTrace::get_frame_recording().getPeriodMeanPerSec(sAngularVelocityStat);
    mCosHalfCameraFOV = cosf(0.5f * getView() * llmax(1.0f, getAspect()));

    // update pixel meter ratio using default fov, not modified one
    mPixelMeterRatio = (F32)(getViewHeightInPixels()/ (2.f*tanf(mCameraFOVDefault*0.5f)));
    // update screen pixel area
    mScreenPixelArea =(S32)((F32)getViewHeightInPixels() * ((F32)getViewHeightInPixels() * getAspect()));

    return true;
}

bool LLViewerCamera::cameraUnderWater() const
{
    LLViewerRegion* regionp = LLWorld::instance().getRegionFromPosAgent(getOrigin());

    if (gPipeline.mHeroProbeManager.isMirrorPass())
    {
        // TODO: figure out how to handle this case
        return false;
    }

    if (!regionp)
    {
        regionp = gAgent.getRegion();
    }

    if(!regionp)
    {
        return false ;
    }

    return getOrigin().mV[VZ] < regionp->getWaterHeight();
}
