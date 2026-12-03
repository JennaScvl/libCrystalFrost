// Part of libcrystalfrost (LGPL 2.1). The camera pose Firestorm renders with, translated from:

using System;

namespace CrystalFrost.Runtime.Camera
{
    public sealed class LLViewerCamera
    {
        private readonly CameraSystem sys;

        public LLCoordFrame mFrame = LLCoordFrame.Create();

        public float mView = CameraConst.DEFAULT_FIELD_OF_VIEW;
        public float mAspect = CameraConst.DEFAULT_ASPECT_RATIO;
        public int mViewHeightInPixels = -1;
        public float mNearPlane = CameraConst.DEFAULT_NEAR_PLANE;
        public float mFarPlane = CameraConst.DEFAULT_FAR_PLANE;

        public LLVector3 mLastPointOfInterest;
        public LLVector3 mVelocityDir;
        public float mCameraFOVDefault = CameraConst.DEFAULT_FIELD_OF_VIEW;
        public float mCosHalfCameraFOV = MathF.Cos(CameraConst.DEFAULT_FIELD_OF_VIEW * 0.5f);
        public float mPixelMeterRatio;
        public int mScreenPixelArea;

        public LLViewerCamera(CameraSystem system)
        {
            sys = system;
        }

        public LLVector3 getOrigin() => mFrame.mOrigin;
        public LLVector3 getAtAxis() => mFrame.mXAxis;
        public LLVector3 getLeftAxis() => mFrame.mYAxis;
        public LLVector3 getUpAxis() => mFrame.mZAxis;
        public LLQuaternion getQuaternion() => mFrame.getQuaternion();
        public LLVector3 getPointOfInterest() => mLastPointOfInterest;
        public float getView() => mView;
        public float getAspect() => mAspect;
        public int getViewHeightInPixels() => mViewHeightInPixels;
        public float getNear() => mNearPlane;
        public float getFar() => mFarPlane;
        public float getDefaultFOV() => mCameraFOVDefault;
        public LLVector3 getVelocityDir() => mVelocityDir;

        public void setView(float vertical_fov_rads) =>
            mView = LLMathConst.llclamp(vertical_fov_rads, CameraConst.MIN_FIELD_OF_VIEW, CameraConst.MAX_FIELD_OF_VIEW);

        public void setViewHeightInPixels(int height) => mViewHeightInPixels = height;

        public void setAspect(float aspect_ratio) =>
            mAspect = LLMathConst.llclamp(aspect_ratio, CameraConst.MIN_ASPECT_RATIO, CameraConst.MAX_ASPECT_RATIO);

        public void setNear(float near_plane) =>
            mNearPlane = LLMathConst.llclamp(near_plane, CameraConst.MIN_NEAR_PLANE, CameraConst.MAX_NEAR_PLANE);

        public void setFar(float far_plane) =>
            mFarPlane = LLMathConst.llclamp(far_plane, CameraConst.MIN_FAR_PLANE, CameraConst.MAX_FAR_PLANE);

        public float getMinView() => mAspect > 1 ? CameraConst.MIN_FIELD_OF_VIEW : CameraConst.MIN_FIELD_OF_VIEW * 1 / mAspect;

        public float getMaxView() => mAspect > 1 ? CameraConst.MAX_FIELD_OF_VIEW / mAspect : CameraConst.MAX_FIELD_OF_VIEW;

        public void setDefaultFOV(float vertical_fov_rads)
        {
            // [RLVa:KB] - Checked: RLVa-2.0.0
            if (sys.Host.RlvIsEnabled && sys.Host.RlvGetCameraFOVLimits(out float nCamFOVMin, out float nCamFOVMax))
            {
                vertical_fov_rads = LLMathConst.llclamp(vertical_fov_rads, nCamFOVMin, nCamFOVMax);
            }
            // [/RLVa:KB]

            vertical_fov_rads = LLMathConst.llclamp(vertical_fov_rads, getMinView(), getMaxView());
            setView(vertical_fov_rads);
            mCameraFOVDefault = vertical_fov_rads;
            mCosHalfCameraFOV = MathF.Cos(mCameraFOVDefault * 0.5f);
        }

        public bool updateCameraLocation(LLVector3 center, LLVector3 up_direction, LLVector3 point_of_interest)
        {

            LLVector3 last_position = getOrigin();

            mLastPointOfInterest = point_of_interest;

            float water_height = sys.Host.WaterHeightAtPosAgent(getOrigin());

            LLVector3 origin = center;

            // Move origin[VZ] far enough (up or down) from the water surface
            const float MIN_DIST_TO_WATER = 0.2f;
            float zpos = origin.Z;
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
            origin.Z = zpos;

            LLVector3 at = point_of_interest - origin;
            at.normalize();
            if (at.isNull() || !at.isFinite())
            {
                return false;
            }

            LLVector3 left = LLVector3.Cross(up_direction, at);
            left.normalize();
            if (left.isNull() || !left.isFinite())
            {
                return false;
            }

            LLVector3 up = LLVector3.Cross(at, left);
            up.normalize();
            if (up.isNull() || !up.isFinite())
            {
                return false;
            }

            mFrame.setOrigin(origin);
            mFrame.setAxes(at, left, up);

            mVelocityDir = origin - last_position;
            mVelocityDir.normalize();

            mCosHalfCameraFOV = MathF.Cos(0.5f * getView() * LLMathConst.llmax(1.0f, getAspect()));

            // update pixel meter ratio using default fov, not modified one
            mPixelMeterRatio = (float)(getViewHeightInPixels() / (2f * MathF.Tan(mCameraFOVDefault * 0.5f)));
            // update screen pixel area
            mScreenPixelArea = (int)((float)getViewHeightInPixels() * ((float)getViewHeightInPixels() * getAspect()));

            return true;
        }

        public void display_update_camera()
        {
            float final_far = sys.gAgentCamera.mDrawDistance;
            if (ECameraMode.CAMERA_MODE_CUSTOMIZE_AVATAR == sys.gAgentCamera.getCameraMode())
            {
                final_far *= 0.5f;
            }
            else
            {
                float mem_factor = sys.Host.SystemMemoryBudgetFactor;
                if (sys.Host.FSDrawDistanceVRAMOptimization && mem_factor > 1.0f)
                {
                    final_far = LLMathConst.llmax(32.0f, final_far / mem_factor);
                }
            }
            // <FS:CR> Aurora sim
            if (sys.Host.LockedDrawDistance)
            {
                final_far = getFar();
            }
            setFar(final_far);
        }
    }
}
