// Part of libcrystalfrost (LGPL 2.1). Firestorm's camera, translated function by function from port/llagentcamera.cpp/.h
// (Firestorm's llagentcamera.cpp as libcrystalfrost runs it), in the same order and with the same float arithmetic.
// Every field LLAgentCamera's camera code touches is a public field with Firestorm's name, so the library's state
// snapshots can be copied in and out wholesale. Reads of anything outside the camera go through ICameraHost; the
// library-side effects of commands (toolsets, animations, control flags, look-at effects, menus) are ICameraHost hooks.

using System;

namespace CrystalFrost.Runtime.Camera
{
    public sealed class LLAgentCamera
    {
        // Mousewheel camera zoom
        public const float MIN_ZOOM_FRACTION = 0.25f;
        public const float INITIAL_ZOOM_FRACTION = 1.0f;
        public const float MAX_ZOOM_FRACTION = 8.0f;

        public const float CAMERA_ZOOM_HALF_LIFE = 0.07f;    // seconds
        public const float FOV_ZOOM_HALF_LIFE = 0.07f;       // seconds

        public const float CAMERA_FOCUS_HALF_LIFE = 0.0f;    //0.02f;
        public const float CAMERA_LAG_HALF_LIFE = 0.25f;
        public const float MIN_CAMERA_LAG = 0.5f;
        public const float MAX_CAMERA_LAG = 5.0f;

        public const float CAMERA_COLLIDE_EPSILON = 0.1f;
        public const float MIN_CAMERA_DISTANCE = 0.1f;

        public const float AVATAR_ZOOM_MIN_X_FACTOR = 0.55f;
        public const float AVATAR_ZOOM_MIN_Y_FACTOR = 0.7f;
        public const float AVATAR_ZOOM_MIN_Z_FACTOR = 1.15f;

        public const float MAX_CAMERA_DISTANCE_FROM_AGENT = 50.0f;
        public const float MAX_CAMERA_DISTANCE_FROM_OBJECT = 496.0f;
        public const float CAMERA_FUDGE_FROM_OBJECT = 16.0f;

        public const float MAX_CAMERA_SMOOTH_DISTANCE = 50.0f;

        public const float HEAD_BUFFER_SIZE = 0.3f;

        public const float CUSTOMIZE_AVATAR_CAMERA_ANIM_SLOP = 0.1f;

        public const float LAND_MIN_ZOOM = 0.15f;

        public const float AVATAR_MIN_ZOOM = 0.5f;
        public const float OBJECT_MIN_ZOOM = 0.02f;

        public const float APPEARANCE_MIN_ZOOM = 0.39f;
        public const float APPEARANCE_MAX_ZOOM = 8.0f;

        public const float CUSTOMIZE_AVATAR_CAMERA_DEFAULT_DIST = 3.5f;

        public const float GROUND_TO_AIR_CAMERA_TRANSITION_TIME = 0.5f;
        public const float GROUND_TO_AIR_CAMERA_TRANSITION_START_TIME = 0.5f;

        public const float OBJECT_EXTENTS_PADDING = 0.5f;

        private readonly CameraSystem sys;
        private ICameraHost host => sys.Host;
        private LLAgent gAgent => sys.gAgent;
        private LLViewerCamera camera => sys.gViewerCamera;

        // ---- state (Firestorm's members, Firestorm's names) --------------------------------------------------------

        public bool mInitialized;
        public float mDrawDistance = CameraConst.DEFAULT_FAR_PLANE;

        public float mHUDTargetZoom = 1.0f;     // Target zoom level for HUD objects (used when editing)
        public float mHUDCurZoom = 1.0f;        // Current animated zoom level for HUD objects

        public bool mForceMouselook;

        // Mode
        public ECameraMode mCameraMode = ECameraMode.CAMERA_MODE_THIRD_PERSON;      // Target mode after transition animation is done
        public ECameraMode mLastCameraMode = ECameraMode.CAMERA_MODE_THIRD_PERSON;

        // Preset
        public ECameraPreset mCameraPreset = ECameraPreset.CAMERA_PRESET_REAR_VIEW;
        public LLQuaternion mInitSitRot = LLQuaternion.DEFAULT;

        // Animation
        public bool mCameraAnimating;                       // Camera is transitioning from one mode to another
        public LLVector3d mAnimationCameraStartGlobal;      // Camera start position, global coords
        public LLVector3d mAnimationFocusStartGlobal;       // Camera focus point, global coords
        /// <summary>mAnimationTimer: the frame time (seconds) it was last reset at (LLFrameTimer reads the frame time).</summary>
        public double mAnimationTimerStart;
        public float mAnimationDuration = 0.33f;            // In seconds

        // Position
        public float mCameraFOVZoomFactor;                  // Amount of fov zoom applied to camera when zeroing in on an object
        public float mCameraCurrentFOVZoomFactor;           // Interpolated fov zoom
        public LLVector3d mCameraFocusOffset;               // Offset from focus point in build mode
        public LLVector4 mCameraCollidePlane;               // Colliding plane for camera
        public float mCurrentCameraDistance = 2.0f;         // Current camera offset from avatar
        public float mTargetCameraDistance = 2.0f;          // Target camera offset from avatar
        public float mCameraZoomFraction = 1.0f;            // Mousewheel driven fraction of zoom
        public LLVector3 mThirdPersonHeadOffset = new LLVector3(0.0f, 0.0f, 1.0f);   // Head offset for third person camera position
        public LLVector3 mCameraVirtualPositionAgent;       // Camera virtual position (target) before performing FOV zoom
        public LLVector3d mCameraSmoothingLastPositionGlobal;
        public LLVector3d mCameraSmoothingLastPositionAgent;
        public bool mCameraSmoothingStop;
        public LLVector3 mCameraLag;                        // Third person camera lag
        public LLVector3 mCameraUpVector = LLVector3.z_axis;// Camera's up direction in world coordinates (determines the 'roll' of the view)

        // Follow
        public readonly LLFollowCam mFollowCam;             // Ventrella

        // Sit
        public ulong mSitCameraReferenceObject;             // Object to which camera is related when sitting (0 = none)
        public bool mSitCameraEnabled;                      // Use provided camera information when sitting?
        public LLVector3 mSitCameraPos;                     // Root relative camera pos when sitting
        public LLVector3 mSitCameraFocus;                   // Root relative camera target when sitting

        // Focus
        public LLVector3d mCameraFocusOffsetTarget;         // Target towards which we are lerping the camera's focus offset
        public bool mFocusOnAvatar = true;
        public bool mAllowChangeToFollow;
        public LLVector3d mFocusGlobal;
        public LLVector3d mFocusTargetGlobal;
        public ulong mFocusObject;                          // LLPointer<LLViewerObject> (0 = none)
        public float mFocusObjectDist;
        public LLVector3 mFocusObjectOffset;
        public bool mTrackFocusObject = true;

        // RLVa
        public bool m_fRlvMaxDist;                          // True if the camera is at max distance
        public bool m_fRlvMinDist;                          // True if the camera is at min distance
        public LLVector3d m_posRlvRefGlobal;                // Current reference point for distance calculations

        // Keys
        public int mAtKey;              // Either 1, 0, or -1. Indicates that movement key is pressed
        public int mWalkKey;            // Like AtKey, but causes less forward thrust
        public int mLeftKey;
        public int mUpKey;
        public float mYawKey;
        public float mPitchKey;

        // Orbit
        public float mOrbitLeftKey;
        public float mOrbitRightKey;
        public float mOrbitUpKey;
        public float mOrbitDownKey;
        public float mOrbitInKey;
        public float mOrbitOutKey;

        public float mOrbitAroundRadians;
        public float mOrbitOverAngle;

        // <FS:Chanayane> Camera roll (from Alchemy)
        public float mRollLeftKey;
        public float mRollRightKey;
        public float mRollAngle;

        // Pan
        public float mPanUpKey;
        public float mPanDownKey;
        public float mPanLeftKey;
        public float mPanRightKey;
        public float mPanInKey;
        public float mPanOutKey;

        public LLVector3d mPanFocusDiff;

        //-----------------------------------------------------------------------------
        // LLAgentCamera()
        //-----------------------------------------------------------------------------
        public LLAgentCamera(CameraSystem system)
        {
            sys = system;
            mFollowCam = new LLFollowCam(system);
            mFollowCam.setMaxCameraDistantFromSubject(MAX_CAMERA_DISTANCE_FROM_AGENT);

            clearGeneralKeys();
            clearOrbitKeys();
            clearPanKeys();

            resetPanDiff();
            resetOrbitDiff();
            // <FS:Chanayane> Camera roll (from Alchemy)
            resetCameraRoll();
        }

        //-----------------------------------------------------------------------------
        // init(): requires the settings
        //-----------------------------------------------------------------------------
        public void init()
        {
            mDrawDistance = host.RenderFarClip;

            camera.setView(CameraConst.DEFAULT_FIELD_OF_VIEW);
            // Leave at 0.1 meters until we have real near clip management
            camera.setNear(0.1f);
            camera.setFar(mDrawDistance);           // if you want to change camera settings, do so in camera.h
            camera.setAspect(host.WorldViewAspectRatio);   // default, overridden in LLViewerWindow::reshape
            camera.setViewHeightInPixels(768);      // default, overridden in LLViewerWindow::reshape

            mCameraFocusOffsetTarget = new LLVector3d(host.CameraOffsetBuild);

            mCameraPreset = host.CameraPresetType;

            // CF-CUT(LIBRARY): [RLVa:KB] the declared CameraOffsetRLVaView / CameraOffsetScaleRLVa / FocusOffsetRLVaView
            // controls (the host reads them)

            mCameraCollidePlane.clearVec();
            mCurrentCameraDistance = getCameraOffsetInitial().magVec() * host.CameraOffsetScale;
            mTargetCameraDistance = mCurrentCameraDistance;
            mCameraZoomFraction = 1.0f;
            mTrackFocusObject = host.TrackFocusObject;

            mInitialized = true;
        }

        public bool isInitialized() => mInitialized;

        // ---- mode ----------------------------------------------------------------------------------------------------

        public bool cameraThirdPerson() => mCameraMode == ECameraMode.CAMERA_MODE_THIRD_PERSON && mLastCameraMode == ECameraMode.CAMERA_MODE_THIRD_PERSON;
        public bool cameraMouselook() => mCameraMode == ECameraMode.CAMERA_MODE_MOUSELOOK && mLastCameraMode == ECameraMode.CAMERA_MODE_MOUSELOOK;
        public bool cameraCustomizeAvatar() => mCameraMode == ECameraMode.CAMERA_MODE_CUSTOMIZE_AVATAR /*&& !mCameraAnimating*/;
        public bool cameraFollow() => mCameraMode == ECameraMode.CAMERA_MODE_FOLLOW && mLastCameraMode == ECameraMode.CAMERA_MODE_FOLLOW;
        public ECameraMode getCameraMode() => mCameraMode;
        public ECameraMode getLastCameraMode() => mLastCameraMode;
        public ECameraPreset getCameraPreset() => mCameraPreset;

        // ---- simple accessors (llagentcamera.h) ----------------------------------------------------------------------

        public void setCameraCollidePlane(LLVector4 plane) => mCameraCollidePlane = plane;
        public float getCurrentCameraBuildOffset() => (float)mCameraFocusOffset.magVec();
        public void clearCameraLag() => mCameraLag.clearVec();
        public LLVector3 getCameraUpVector() => mCameraUpVector;
        public bool sitCameraEnabled() => mSitCameraEnabled;
        public void setCameraAnimating(bool b) => mCameraAnimating = b;
        public bool getCameraAnimating() => mCameraAnimating;
        public bool getFocusOnAvatar() => mFocusOnAvatar;
        public ulong getFocusObject() => mFocusObject;
        public float getFocusObjectDist() => mFocusObjectDist;
        public void setAllowChangeToFollow(bool focus) => mAllowChangeToFollow = focus;
        public void setObjectTracking(bool track) => mTrackFocusObject = track;
        public LLVector3d getFocusGlobal() => mFocusGlobal;
        public LLVector3d getFocusTargetGlobal() => mFocusTargetGlobal;
        public void setThirdPersonHeadOffset(LLVector3 offset) => mThirdPersonHeadOffset = offset;
        public float getRollAngle() => mRollAngle;
        public void setRollAngle(float radians) => mRollAngle = radians;
        public float getCurrentCameraZoomFraction() => mCameraZoomFraction;
        public bool getForceMouselook() => mForceMouselook;
        public void setForceMouselook(bool mouselook) => mForceMouselook = mouselook;
        public void setInitSitRot(LLQuaternion sit_rot) => mInitSitRot = sit_rot;

        private bool isDisableCameraConstraints() => host.DisableCameraConstraints;

        // HUD selection: LLSelectMgr's selection->getObjectCount() && getSelectType() == SELECT_TYPE_HUD
        private bool hudSelection() => host.IsHudSelection;

        // LLAnimationTimer: LLFrameTimer::getElapsedTimeF32() against the frame time
        private float animationElapsed() => (float)(sys.gFrameTimeSeconds - mAnimationTimerStart);

        //-----------------------------------------------------------------------------
        // resetView()
        //-----------------------------------------------------------------------------
        // <FS:CR> FIRE-8798: Option to prevent camera reset on movement
        public void resetView(bool reset_camera = true, bool change_camera = false, bool movement = false)
        {
            if (host.IsDisconnected)
            {
                return;
            }

            // stopAutoPilot(), selection unhighlight / attachment deselect, hiding popup menus: the library
            // CF-DEVIATION: all of resetView()'s library side runs here in one hook, before the camera part (Firestorm
            // interleaves the toolset / floater / cursor and the AllowSelectAvatar reset with it)
            host.ResetViewLibrary(reset_camera, change_camera, movement);

            // <FS:CR> FIRE-8798: Option to prevent camera reset on movement
            if (host.FSResetCameraOnMovement || movement == false)
            {
                // <FS:PP> Speed optimisation
                bool freeze_time = host.FreezeTime;
                if (change_camera && !freeze_time)
                {
                    changeCameraToDefault();

                    // CF-CUT(JOYSTICK): handle_toggle_flycam()
                    // CF-CUT(UI): hiding the build floater, switching back to the basic toolset, showCursor() (in
                    // ResetViewLibrary)
                }

                if (reset_camera && !freeze_time)
                {
                    if (!host.LeftMouseDown && cameraThirdPerson())
                    {
                        // leaving mouse-steer mode
                        LLVector3 agent_at_axis = gAgent.getAtAxis();
                        agent_at_axis -= LLVector3.projected_vec(agent_at_axis, gAgent.getReferenceUpVector());
                        agent_at_axis.normalize();
                        gAgent.resetAxes(LLVector3.lerp(gAgent.getAtAxis(), agent_at_axis, sys.gSmoothInterpolation.getInterpolant(0.3f)));
                    }

                    setFocusOnAvatar(true, CameraConst.ANIMATE);

                    mCameraFOVZoomFactor = 0.0f;
                    // <FS:Chanayane> Camera roll (from Alchemy)
                    resetCameraRoll();
                }
                resetPanDiff();
                resetOrbitDiff();
                mHUDTargetZoom = 1.0f;
            }
            // CF-CUT(LIBRARY): AllowSelectAvatar's resetObjectOverrides() (in ResetViewLibrary)
        }

        // Allow camera to be moved somewhere other than behind avatar.
        public void unlockView()
        {
            if (getFocusOnAvatar())
            {
                if (host.IsAgentAvatarValid)
                {
                    setFocusGlobal(LLVector3d.zero, host.AgentAvatarId);
                }
                setFocusOnAvatar(false, false); // no animation
            }
        }

        public void slamLookAt(LLVector3 look_at)
        {
            LLVector3 look_at_norm = look_at;
            look_at_norm.Z = 0.0f;
            look_at_norm.normalize();
            gAgent.resetAxes(look_at_norm);
        }

        // CF-CUT(LIBRARY): calcFocusOffset() (only the focus pick uses it; the pick stays in the library)

        //-----------------------------------------------------------------------------
        // calcCameraMinDistance()
        //-----------------------------------------------------------------------------
        public bool calcCameraMinDistance(out float obj_min_distance)
        {
            bool soft_limit = false; // is the bounding box to be treated literally (volumes) or as an approximation (avatars)

            if (mFocusObject == 0 || host.ObjectIsDead(mFocusObject) ||
                host.ObjectIsMesh(mFocusObject) ||
                isDisableCameraConstraints())
            {
                obj_min_distance = 0.0f;
                return true;
            }

            if (!host.ObjectHasDrawable(mFocusObject))
            {
                // LL_WARNS: "Focus object with no drawable!"
                obj_min_distance = 0.0f;
                return true;
            }

            LLQuaternion inv_object_rot = ~host.ObjectGetRenderRotation(mFocusObject);
            LLVector3 target_offset_origin = mFocusObjectOffset;
            LLVector3 camera_offset_target = getCameraPositionAgent() - gAgent.getPosAgentFromGlobal(mFocusTargetGlobal);

            // convert offsets into object local space
            camera_offset_target = camera_offset_target * inv_object_rot;
            target_offset_origin = target_offset_origin * inv_object_rot;

            // push around object extents based on target offset
            LLVector3 object_extents = host.ObjectGetScale(mFocusObject);
            if (host.ObjectIsAvatar(mFocusObject))
            {
                // fudge factors that lets you zoom in on avatars a bit more (which don't do FOV zoom)
                object_extents.X *= AVATAR_ZOOM_MIN_X_FACTOR;
                object_extents.Y *= AVATAR_ZOOM_MIN_Y_FACTOR;
                object_extents.Z *= AVATAR_ZOOM_MIN_Z_FACTOR;
                soft_limit = true;
            }
            LLVector3 abs_target_offset = target_offset_origin;
            abs_target_offset.abs();

            LLVector3 target_offset_dir = target_offset_origin;

            bool target_outside_object_extents = false;

            for (int i = 0; i <= 2; i++)
            {
                if (abs_target_offset[i] * 2.0f > object_extents[i] + OBJECT_EXTENTS_PADDING)
                {
                    target_outside_object_extents = true;
                }
                if (camera_offset_target[i] > 0.0f)
                {
                    object_extents[i] -= target_offset_origin[i] * 2.0f;
                }
                else
                {
                    object_extents[i] += target_offset_origin[i] * 2.0f;
                }
            }

            // don't shrink the object extents so far that the object inverts
            object_extents.clamp(0.001f, LLMathConst.F32_MAX);

            // move into first octant
            LLVector3 camera_offset_target_abs_norm = camera_offset_target;
            camera_offset_target_abs_norm.abs();
            // make sure offset is non-zero
            camera_offset_target_abs_norm.clamp(0.001f, LLMathConst.F32_MAX);
            camera_offset_target_abs_norm.normalize();

            // find camera position relative to normalized object extents
            LLVector3 camera_offset_target_scaled = camera_offset_target_abs_norm;
            camera_offset_target_scaled.X /= object_extents.X;
            camera_offset_target_scaled.Y /= object_extents.Y;
            camera_offset_target_scaled.Z /= object_extents.Z;

            if (camera_offset_target_scaled.X > camera_offset_target_scaled.Y &&
                camera_offset_target_scaled.X > camera_offset_target_scaled.Z)
            {
                if (camera_offset_target_abs_norm.X < 0.001f)
                {
                    obj_min_distance = object_extents.X * 0.5f;
                }
                else
                {
                    obj_min_distance = object_extents.X * 0.5f / camera_offset_target_abs_norm.X;
                }
            }
            else if (camera_offset_target_scaled.Y > camera_offset_target_scaled.Z)
            {
                if (camera_offset_target_abs_norm.Y < 0.001f)
                {
                    obj_min_distance = object_extents.Y * 0.5f;
                }
                else
                {
                    obj_min_distance = object_extents.Y * 0.5f / camera_offset_target_abs_norm.Y;
                }
            }
            else
            {
                if (camera_offset_target_abs_norm.Z < 0.001f)
                {
                    obj_min_distance = object_extents.Z * 0.5f;
                }
                else
                {
                    obj_min_distance = object_extents.Z * 0.5f / camera_offset_target_abs_norm.Z;
                }
            }

            LLVector3 object_split_axis;
            LLVector3 target_offset_scaled = target_offset_origin;
            target_offset_scaled.abs();
            target_offset_scaled.normalize();
            target_offset_scaled.X /= object_extents.X;
            target_offset_scaled.Y /= object_extents.Y;
            target_offset_scaled.Z /= object_extents.Z;

            if (target_offset_scaled.X > target_offset_scaled.Y &&
                target_offset_scaled.X > target_offset_scaled.Z)
            {
                object_split_axis = LLVector3.x_axis;
            }
            else if (target_offset_scaled.Y > target_offset_scaled.Z)
            {
                object_split_axis = LLVector3.y_axis;
            }
            else
            {
                object_split_axis = LLVector3.z_axis;
            }

            LLVector3 camera_offset_object = getCameraPositionAgent() - host.ObjectGetPositionAgent(mFocusObject);

            float camera_offset_clip = LLVector3.Dot(camera_offset_object, object_split_axis);
            float target_offset_clip = LLVector3.Dot(target_offset_dir, object_split_axis);

            // target has moved outside of object extents
            // check to see if camera and target are on same side
            if (target_outside_object_extents)
            {
                if (camera_offset_clip > 0.0f && target_offset_clip > 0.0f)
                {
                    return false;
                }
                else if (camera_offset_clip < 0.0f && target_offset_clip < 0.0f)
                {
                    return false;
                }
            }

            // clamp obj distance to diagonal of 10 by 10 cube
            obj_min_distance = LLMathConst.llmin(obj_min_distance, 10.0f * LLMathConst.F_SQRT3);

            obj_min_distance += camera.getNear() + (soft_limit ? 0.1f : 0.2f);

            return true;
        }

        public float getCameraZoomFraction(bool get_third_person = false)
        {
            // 0.f -> camera zoomed all the way out
            // 1.f -> camera zoomed all the way in
            if (hudSelection())
            {
                // already [0,1]
                return mHUDTargetZoom;
            }

            if (get_third_person || (mFocusOnAvatar && cameraThirdPerson()))
            {
                return LLMathConst.clamp_rescale(mCameraZoomFraction, MIN_ZOOM_FRACTION, MAX_ZOOM_FRACTION, 1.0f, 0.0f);
            }

            if (cameraCustomizeAvatar())
            {
                float dist = (float)mCameraFocusOffsetTarget.magVec();
                return LLMathConst.clamp_rescale(dist, APPEARANCE_MIN_ZOOM, APPEARANCE_MAX_ZOOM, 1.0f, 0.0f);
            }

            float min_zoom;
            float max_zoom = getCameraMaxZoomDistance();
            if (isDisableCameraConstraints())
            {
                max_zoom = MAX_CAMERA_DISTANCE_FROM_OBJECT;
            }

            float distance = (float)mCameraFocusOffsetTarget.magVec();
            if (mFocusObject != 0)
            {
                if (host.ObjectIsAvatar(mFocusObject))
                {
                    min_zoom = AVATAR_MIN_ZOOM;
                }
                else
                {
                    min_zoom = OBJECT_MIN_ZOOM;
                }
            }
            else
            {
                min_zoom = LAND_MIN_ZOOM;
            }

            return LLMathConst.clamp_rescale(distance, min_zoom, max_zoom, 1.0f, 0.0f);
        }

        public void setCameraZoomFraction(float fraction)
        {
            // 0.f -> camera zoomed all the way out
            // 1.f -> camera zoomed all the way in
            if (hudSelection())
            {
                mHUDTargetZoom = fraction;
            }
            else if (mFocusOnAvatar && cameraThirdPerson())
            {
                mCameraZoomFraction = LLMathConst.rescale(fraction, 0.0f, 1.0f, MAX_ZOOM_FRACTION, MIN_ZOOM_FRACTION);
            }
            else if (cameraCustomizeAvatar())
            {
                LLVector3d camera_offset_dir = mCameraFocusOffsetTarget;
                camera_offset_dir.normalize();
                mCameraFocusOffsetTarget = camera_offset_dir * LLMathConst.rescale(fraction, 0.0f, 1.0f, APPEARANCE_MAX_ZOOM, APPEARANCE_MIN_ZOOM);
            }
            else
            {
                float min_zoom = LAND_MIN_ZOOM;
                float max_zoom = getCameraMaxZoomDistance();
                if (isDisableCameraConstraints())
                {
                    max_zoom = MAX_CAMERA_DISTANCE_FROM_OBJECT;
                }

                if (mFocusObject != 0)
                {
                    if (host.ObjectIsAvatar(mFocusObject))
                    {
                        min_zoom = AVATAR_MIN_ZOOM;
                    }
                    else
                    {
                        min_zoom = OBJECT_MIN_ZOOM;
                    }
                }

                LLVector3d camera_offset_dir = mCameraFocusOffsetTarget;
                camera_offset_dir.normalize();
                // [RLVa:KB] - Checked: 2.0.0
                LLVector3d focus_offset_target = camera_offset_dir * LLMathConst.rescale(fraction, 0.0f, 1.0f, max_zoom, min_zoom);
                if (host.RlvIsEnabled && !allowFocusOffsetChange(focus_offset_target))
                {
                    return;
                }
                mCameraFocusOffsetTarget = focus_offset_target;
                // [/RLVa:KB]
            }

            startCameraAnimation();
        }

        public float getAgentHUDTargetZoom()
        {
            float hud_scale_factor = host.HUDScaleFactor;
            return hudSelection() ? hud_scale_factor * mHUDTargetZoom : hud_scale_factor;
        }

        //-----------------------------------------------------------------------------
        // cameraOrbitAround()
        //-----------------------------------------------------------------------------
        public void cameraOrbitAround(float radians)
        {
            if (hudSelection())
            {
                // do nothing for hud selection
            }
            else if (mFocusOnAvatar && (mCameraMode == ECameraMode.CAMERA_MODE_THIRD_PERSON || mCameraMode == ECameraMode.CAMERA_MODE_FOLLOW))
            {
                gAgent.yaw(radians);
            }
            else
            {
                mOrbitAroundRadians += radians;
                mCameraFocusOffsetTarget.rotVec(radians, 0.0f, 0.0f, 1.0f);

                cameraZoomIn(1.0f);
            }
        }

        //-----------------------------------------------------------------------------
        // cameraOrbitOver()
        //-----------------------------------------------------------------------------
        public void cameraOrbitOver(float angle)
        {
            if (hudSelection())
            {
                // do nothing for hud selection
            }
            else if (mFocusOnAvatar && mCameraMode == ECameraMode.CAMERA_MODE_THIRD_PERSON)
            {
                gAgent.pitch(angle);
            }
            else
            {
                LLVector3 camera_offset_unit = new LLVector3(mCameraFocusOffsetTarget);
                camera_offset_unit.normalize();

                float angle_from_up = MathF.Acos(LLVector3.Dot(camera_offset_unit, gAgent.getReferenceUpVector()));

                LLVector3d left_axis = new LLVector3d(camera.getLeftAxis());
                float new_angle = LLMathConst.llclamp(angle_from_up - angle, 1.0f * LLMathConst.DEG_TO_RAD, 179.0f * LLMathConst.DEG_TO_RAD);
                mOrbitOverAngle += angle_from_up - new_angle;
                mCameraFocusOffsetTarget.rotVec(angle_from_up - new_angle, left_axis);

                cameraZoomIn(1.0f);
            }
        }

        // <FS:Chanayane> Camera roll (from Alchemy)
        public void cameraRollOver(float angle)
        {
            mRollAngle += angle % LLMathConst.F_TWO_PI;     // fmodf
        }

        public void resetCameraRoll()
        {
            mRollAngle = 0.0f;
        }
        // </FS:Chanayane>

        public void resetCameraOrbit()
        {
            LLVector3 camera_offset_unit = new LLVector3(mCameraFocusOffsetTarget);
            camera_offset_unit.normalize();

            LLVector3d left_axis = new LLVector3d(camera.getLeftAxis());
            mCameraFocusOffsetTarget.rotVec(-mOrbitOverAngle, left_axis);

            mCameraFocusOffsetTarget.rotVec(-mOrbitAroundRadians, 0.0f, 0.0f, 1.0f);

            cameraZoomIn(1.0f);
            resetOrbitDiff();
            // <FS:Chanayane> Camera roll (from Alchemy)
            resetCameraRoll();
        }

        public void resetOrbitDiff()
        {
            mOrbitAroundRadians = 0;
            mOrbitOverAngle = 0;
        }

        //-----------------------------------------------------------------------------
        // cameraZoomIn()
        //-----------------------------------------------------------------------------
        public void cameraZoomIn(float fraction)
        {
            if (host.IsDisconnected)
            {
                return;
            }

            if (host.InBuildMode && hudSelection())
            {
                // just update hud zoom level
                mHUDTargetZoom /= fraction;
                return;
            }

            LLVector3d camera_offset_unit = mCameraFocusOffsetTarget;
            float current_distance = (float)camera_offset_unit.normalize();
            float new_distance = current_distance * fraction;

            // Unless camera is unlocked
            if (!isDisableCameraConstraints())
            {
                float min_zoom = LAND_MIN_ZOOM;

                // Don't move through focus point
                if (mFocusObject != 0)
                {
                    if (host.ObjectIsAvatar(mFocusObject))
                    {
                        calcCameraMinDistance(out min_zoom);
                    }
                    else
                    {
                        min_zoom = OBJECT_MIN_ZOOM;
                    }
                }

                new_distance = LLMathConst.llmax(new_distance, min_zoom);

                // <FS:Ansariel> FIRE-23470: Fix camera controls zoom glitch
                float max_distance = getCameraMaxZoomDistance(true);
                max_distance = LLMathConst.llmin(max_distance, current_distance * 4.0f); //Scaled max relative to current distance.  MAINT-3154
                new_distance = LLMathConst.llmin(new_distance, max_distance);

                if (cameraCustomizeAvatar())
                {
                    new_distance = LLMathConst.llclamp(new_distance, APPEARANCE_MIN_ZOOM, APPEARANCE_MAX_ZOOM);
                }
            }
            else
            {
                // <FS:TJ> FIRE-23470: Fix camera controls zoom glitch
                new_distance = LLMathConst.llmin(new_distance, getCameraMaxZoomDistance(true));
            }

            // [RLVa:KB] - Checked: 2.0.0
            if (host.RlvIsEnabled && !allowFocusOffsetChange(new_distance * camera_offset_unit))
            {
                return;
            }
            // [/RLVa:KB]

            mCameraFocusOffsetTarget = new_distance * camera_offset_unit;
        }

        //-----------------------------------------------------------------------------
        // cameraOrbitIn()
        //-----------------------------------------------------------------------------
        public void cameraOrbitIn(float meters)
        {
            if (mFocusOnAvatar && mCameraMode == ECameraMode.CAMERA_MODE_THIRD_PERSON)
            {
                // [RLVa:KB] - @setcam_eyeoffsetscale
                float camera_offset_dist = LLMathConst.llmax(0.001f, getCameraOffsetInitial().magVec() * getCameraOffsetScale());
                // [/RLVa:KB]

                mCameraZoomFraction = (mTargetCameraDistance - meters) / camera_offset_dist;

                // <FS:PP> Speed optimisation
                if (!host.FreezeTime && mCameraZoomFraction < MIN_ZOOM_FRACTION && meters > 0.0f)
                {
                    // No need to animate, camera is already there.
                    changeCameraToMouselook(false);
                }

                if (!isDisableCameraConstraints())
                {
                    mCameraZoomFraction = LLMathConst.llclamp(mCameraZoomFraction, MIN_ZOOM_FRACTION, MAX_ZOOM_FRACTION);
                }
            }
            else
            {
                LLVector3d camera_offset_unit = mCameraFocusOffsetTarget;
                float current_distance = (float)camera_offset_unit.normalize();
                float new_distance = current_distance - meters;

                // Unless camera is unlocked
                if (!isDisableCameraConstraints())
                {
                    float min_zoom = LAND_MIN_ZOOM;

                    // Don't move through focus point
                    if (mFocusObject != 0)
                    {
                        if (host.ObjectIsAvatar(mFocusObject))
                        {
                            min_zoom = AVATAR_MIN_ZOOM;
                        }
                        else
                        {
                            min_zoom = OBJECT_MIN_ZOOM;
                        }
                    }

                    new_distance = LLMathConst.llmax(new_distance, min_zoom);

                    // <FS:Ansariel> FIRE-23470: Fix camera controls zoom glitch
                    float max_distance = getCameraMaxZoomDistance(true);
                    new_distance = LLMathConst.llmin(new_distance, max_distance);

                    if (ECameraMode.CAMERA_MODE_CUSTOMIZE_AVATAR == getCameraMode())
                    {
                        new_distance = LLMathConst.llclamp(new_distance, APPEARANCE_MIN_ZOOM, APPEARANCE_MAX_ZOOM);
                    }
                }
                else
                {
                    // <FS:TJ> FIRE-23470: Fix camera controls zoom glitch
                    new_distance = LLMathConst.llmin(new_distance, getCameraMaxZoomDistance(true));
                }

                // [RLVa:KB] - Checked: 2.0.0
                if (host.RlvIsEnabled && !allowFocusOffsetChange(new_distance * camera_offset_unit))
                {
                    return;
                }
                // [/RLVa:KB]

                // Compute new camera offset
                mCameraFocusOffsetTarget = new_distance * camera_offset_unit;
                cameraZoomIn(1.0f);
            }
        }

        //-----------------------------------------------------------------------------
        // cameraPanIn()
        //-----------------------------------------------------------------------------
        public void cameraPanIn(float meters)
        {
            LLVector3d at_axis = new LLVector3d(camera.getAtAxis());

            mPanFocusDiff += meters * at_axis;

            mFocusTargetGlobal += meters * at_axis;
            mFocusGlobal = mFocusTargetGlobal;
            // don't enforce zoom constraints as this is the only way for users to get past them easily
            updateFocusOffset();
            // NOTE: panning movements expect the camera to move exactly with the focus target, not animated behind -Nyx
            mCameraSmoothingLastPositionGlobal = calcCameraPositionTargetGlobal(out _);
        }

        //-----------------------------------------------------------------------------
        // cameraPanLeft()
        //-----------------------------------------------------------------------------
        public void cameraPanLeft(float meters)
        {
            LLVector3d left_axis = new LLVector3d(camera.getLeftAxis());

            mPanFocusDiff += meters * left_axis;

            mFocusTargetGlobal += meters * left_axis;
            mFocusGlobal = mFocusTargetGlobal;

            // disable smoothing for camera pan, which causes some residents unhappiness
            mCameraSmoothingStop = true;

            cameraZoomIn(1.0f);
            updateFocusOffset();
            // NOTE: panning movements expect the camera to move exactly with the focus target, not animated behind - Nyx
            mCameraSmoothingLastPositionGlobal = calcCameraPositionTargetGlobal(out _);
        }

        //-----------------------------------------------------------------------------
        // cameraPanUp()
        //-----------------------------------------------------------------------------
        public void cameraPanUp(float meters)
        {
            LLVector3d up_axis = new LLVector3d(camera.getUpAxis());

            mPanFocusDiff += meters * up_axis;

            mFocusTargetGlobal += meters * up_axis;
            mFocusGlobal = mFocusTargetGlobal;

            // disable smoothing for camera pan, which causes some residents unhappiness
            mCameraSmoothingStop = true;

            cameraZoomIn(1.0f);
            updateFocusOffset();
            // NOTE: panning movements expect the camera to move exactly with the focus target, not animated behind -Nyx
            mCameraSmoothingLastPositionGlobal = calcCameraPositionTargetGlobal(out _);
        }

        public void resetCameraPan()
        {
            mFocusTargetGlobal -= mPanFocusDiff;

            mFocusGlobal = mFocusTargetGlobal;
            mCameraSmoothingStop = true;

            cameraZoomIn(1.0f);
            updateFocusOffset();

            mCameraSmoothingLastPositionGlobal = calcCameraPositionTargetGlobal(out _);

            resetPanDiff();
        }

        public void resetPanDiff()
        {
            mPanFocusDiff.clear();
        }

        // updateLookAt(): the look-at HUD effect, which stays in the library (ICameraHost.UpdateLookAt, called from
        // LLAgent.updateAgentPosition where Firestorm calls it).

        //-----------------------------------------------------------------------------
        // updateCamera()
        //-----------------------------------------------------------------------------
        public void updateCamera()
        {
            // CF-CUT(GL): if (gCubeSnapshot) return; (reflection probe captures are the renderer's)

            // - changed camera_skyward to the new global "mCameraUpVector"
            mCameraUpVector = LLVector3.z_axis;

            // [RLVa:KB] - Checked: RLVa-2.0.0
            // Set focus back on our avie if something changed it
            if (host.RlvHasBehaviourSetcamUnlock && (cameraThirdPerson() || cameraFollow()) && !getFocusOnAvatar())
            {
                setFocusOnAvatar(true, false);
            }
            // [/RLVa:KB]

            ECameraMode camera_mode = mCameraAnimating ? mLastCameraMode : mCameraMode;

            validateFocusObject();

            if (host.IsAgentAvatarValid &&
                host.AvatarIsSitting &&
                camera_mode == ECameraMode.CAMERA_MODE_MOUSELOOK)
            {
                //changed camera_skyward to the new global "mCameraUpVector"
                mCameraUpVector = mCameraUpVector * host.AvatarGetRenderRotation;
            }

            if (cameraThirdPerson() && (mFocusOnAvatar || mAllowChangeToFollow) && sys.gFollowCamMgr.getActiveFollowCamParams() != null)
            {
                mAllowChangeToFollow = false;
                mFocusOnAvatar = true;
                changeCameraToFollow();
            }

            //NOTE - this needs to be integrated into a general upVector system here within llAgent.
            if (camera_mode == ECameraMode.CAMERA_MODE_FOLLOW && mFocusOnAvatar)
            {
                mCameraUpVector = mFollowCam.getUpVector();
            }

            if (mSitCameraEnabled)
            {
                if (host.ObjectIsDead(mSitCameraReferenceObject))
                {
                    setSitCamera(0);
                }
            }

            // CF-CUT(UI): the camera floaters' rotate and track controls follow the orbit and pan keys

            // Handle camera movement based on keyboard.
            const float ORBIT_OVER_RATE = 90.0f * LLMathConst.DEG_TO_RAD;       // radians per second
            const float ORBIT_AROUND_RATE = 90.0f * LLMathConst.DEG_TO_RAD;     // radians per second
            const float PAN_RATE = 5.0f;                                        // meters per second
            // <FS:Chanayane> Camera roll (from Alchemy)
            const float ROLL_RATE = 45.0f * LLMathConst.DEG_TO_RAD;             // radians per second

            float gFPSClamped = sys.gFPSClamped;

            if (getOrbitUpKey() != 0f || getOrbitDownKey() != 0f)
            {
                float input_rate = getOrbitUpKey() - getOrbitDownKey();
                cameraOrbitOver(input_rate * ORBIT_OVER_RATE / gFPSClamped);
            }

            if (getOrbitLeftKey() != 0f || getOrbitRightKey() != 0f)
            {
                float input_rate = getOrbitLeftKey() - getOrbitRightKey();
                cameraOrbitAround(input_rate * ORBIT_AROUND_RATE / gFPSClamped);
            }

            if (getOrbitInKey() != 0f || getOrbitOutKey() != 0f)
            {
                float input_rate = getOrbitInKey() - getOrbitOutKey();

                LLVector3d to_focus = gAgent.getPosGlobalFromAgent(camera.getOrigin()) - calcFocusPositionTargetGlobal();
                float distance_to_focus = (float)to_focus.magVec();
                // Move at distance (in meters) meters per second
                cameraOrbitIn(input_rate * distance_to_focus / gFPSClamped);
            }

            if (getPanInKey() != 0f || getPanOutKey() != 0f)
            {
                float input_rate = getPanInKey() - getPanOutKey();
                cameraPanIn(input_rate * PAN_RATE / gFPSClamped);
            }

            if (getPanRightKey() != 0f || getPanLeftKey() != 0f)
            {
                float input_rate = getPanRightKey() - getPanLeftKey();
                cameraPanLeft(input_rate * -PAN_RATE / gFPSClamped);
            }

            if (getPanUpKey() != 0f || getPanDownKey() != 0f)
            {
                float input_rate = getPanUpKey() - getPanDownKey();
                cameraPanUp(input_rate * PAN_RATE / gFPSClamped);
            }

            // <FS:Chanayane> Camera roll (from Alchemy)
            if (getRollLeftKey() != 0f || getRollRightKey() != 0f)
            {
                float input_rate = getRollRightKey() - getRollLeftKey();
                cameraRollOver(input_rate * ROLL_RATE / gFPSClamped);
            }
            // </FS:Chanayane>

            // Clear camera keyboard keys.
            clearOrbitKeys();
            clearPanKeys();

            // lerp camera focus offset
            mCameraFocusOffset = LLVector3d.lerp(mCameraFocusOffset, mCameraFocusOffsetTarget, sys.gSmoothInterpolation.getInterpolant(CAMERA_FOCUS_HALF_LIFE));

            if (mCameraMode == ECameraMode.CAMERA_MODE_FOLLOW)
            {
                if (host.IsAgentAvatarValid)
                {
                    //--------------------------------------------------------------------------------
                    // this is where the avatar's position and rotation are given to followCam, and
                    // where it is updated. All three of its attributes are updated: (1) position,
                    // (2) focus, and (3) upvector. They can then be queried elsewhere in llAgent.
                    //--------------------------------------------------------------------------------
                    // *TODO: use combined rotation of frameagent and sit object
                    LLQuaternion avatarRotationForFollowCam = host.AvatarIsSitting ? host.AvatarGetRenderRotation : gAgent.getFrameAgent().getQuaternion();

                    LLFollowCamParams current_cam = sys.gFollowCamMgr.getActiveFollowCamParams();
                    if (current_cam != null)
                    {
                        mFollowCam.copyParams(current_cam);
                        mFollowCam.setSubjectPositionAndRotation(host.AvatarGetRenderPosition, avatarRotationForFollowCam);
                        mFollowCam.update();
                        // CF-CUT(JOYSTICK): LLViewerJoystick::setCameraNeedsUpdate(true)
                    }
                    else
                    {
                        changeCameraToThirdPerson(true);
                    }
                }
            }

            LLVector3d camera_pos_global;
            LLVector3d camera_target_global = calcCameraPositionTargetGlobal(out bool hit_limit);
            mCameraVirtualPositionAgent = gAgent.getPosAgentFromGlobal(camera_target_global);
            LLVector3d focus_target_global = calcFocusPositionTargetGlobal();

            // perform field of view correction
            mCameraFOVZoomFactor = calcCameraFOVZoomFactor();
            camera_target_global = focus_target_global + (camera_target_global - focus_target_global) * (1.0f + mCameraFOVZoomFactor);

            gAgent.setShowAvatar(true); // can see avatar by default

            // Adjust position for animation
            if (mCameraAnimating)
            {
                float time = animationElapsed();

                // yet another instance of critically damped motion, hooray!
                // F32 fraction_of_animation = 1.f - pow(2.f, -time / CAMERA_ZOOM_HALF_LIFE);

                // linear interpolation
                float fraction_of_animation = time / mAnimationDuration;

                bool isfirstPerson = mCameraMode == ECameraMode.CAMERA_MODE_MOUSELOOK;
                bool wasfirstPerson = mLastCameraMode == ECameraMode.CAMERA_MODE_MOUSELOOK;
                float fraction_animation_to_skip;

                if (mAnimationCameraStartGlobal == camera_target_global)
                {
                    fraction_animation_to_skip = 0.0f;
                }
                else
                {
                    LLVector3d cam_delta = mAnimationCameraStartGlobal - camera_target_global;
                    fraction_animation_to_skip = HEAD_BUFFER_SIZE / (float)cam_delta.magVec();
                }
                float animation_start_fraction = wasfirstPerson ? fraction_animation_to_skip : 0.0f;
                float animation_finish_fraction = isfirstPerson ? (1.0f - fraction_animation_to_skip) : 1.0f;

                if (fraction_of_animation < animation_finish_fraction)
                {
                    if (fraction_of_animation < animation_start_fraction || fraction_of_animation > animation_finish_fraction)
                    {
                        gAgent.setShowAvatar(false);
                    }

                    // ...adjust position for animation
                    float smooth_fraction_of_animation = LLMathConst.llsmoothstep(0.0f, 1.0f, fraction_of_animation);
                    camera_pos_global = LLVector3d.lerp(mAnimationCameraStartGlobal, camera_target_global, smooth_fraction_of_animation);
                    mFocusGlobal = LLVector3d.lerp(mAnimationFocusStartGlobal, focus_target_global, smooth_fraction_of_animation);
                }
                else
                {
                    // ...animation complete
                    mCameraAnimating = false;

                    camera_pos_global = camera_target_global;
                    mFocusGlobal = focus_target_global;

                    gAgent.endAnimationUpdateUI();
                    gAgent.setShowAvatar(true);
                }

                if (host.IsAgentAvatarValid && (mCameraMode != ECameraMode.CAMERA_MODE_MOUSELOOK))
                {
                    host.AvatarUpdateAttachmentVisibility(mCameraMode);
                }
            }
            else
            {
                camera_pos_global = camera_target_global;
                mFocusGlobal = focus_target_global;
                gAgent.setShowAvatar(true);
            }

            // smoothing
            {
                LLVector3d agent_pos = gAgent.getPositionGlobal();
                LLVector3d camera_pos_agent = camera_pos_global - agent_pos;
                // Sitting on what you're manipulating can cause camera jitter with smoothing.
                // This turns off smoothing while editing. -MG
                bool in_build_mode = host.InBuildMode;
                mCameraSmoothingStop = mCameraSmoothingStop || in_build_mode;

                if (cameraThirdPerson() && !mCameraSmoothingStop)
                {
                    const float SMOOTHING_HALF_LIFE = 0.02f;

                    // <FS:PP> Speed optimisation
                    float smoothing = sys.gSmoothInterpolation.getInterpolant(host.CameraPositionSmoothing * SMOOTHING_HALF_LIFE, false);

                    if (mFocusOnAvatar && mFocusObject == 0) // we differentiate on avatar mode
                    {
                        // for avatar-relative focus, we smooth in avatar space -
                        // the avatar moves too jerkily w/r/t global space to smooth there.

                        LLVector3d delta = camera_pos_agent - mCameraSmoothingLastPositionAgent;
                        if (delta.magVec() < MAX_CAMERA_SMOOTH_DISTANCE)  // only smooth over short distances please
                        {
                            camera_pos_agent = LLVector3d.lerp(mCameraSmoothingLastPositionAgent, camera_pos_agent, smoothing);
                            camera_pos_global = camera_pos_agent + agent_pos;
                        }
                    }
                    else
                    {
                        LLVector3d delta = camera_pos_global - mCameraSmoothingLastPositionGlobal;
                        if (delta.magVec() < MAX_CAMERA_SMOOTH_DISTANCE) // only smooth over short distances please
                        {
                            camera_pos_global = LLVector3d.lerp(mCameraSmoothingLastPositionGlobal, camera_pos_global, smoothing);
                        }
                    }
                }

                mCameraSmoothingLastPositionGlobal = camera_pos_global;
                mCameraSmoothingLastPositionAgent = camera_pos_agent;
                mCameraSmoothingStop = false;
            }

            mCameraCurrentFOVZoomFactor = LLMathConst.lerp(mCameraCurrentFOVZoomFactor, mCameraFOVZoomFactor, sys.gSmoothInterpolation.getInterpolant(FOV_ZOOM_HALF_LIFE));

            LLVector3 focus_agent = gAgent.getPosAgentFromGlobal(mFocusGlobal);
            LLVector3 position_agent = gAgent.getPosAgentFromGlobal(camera_pos_global);

            // Try to move the camera

            if (!camera.updateCameraLocation(position_agent, mCameraUpVector, focus_agent))
            {
                return;
            }

            // Change FOV
            camera.setView(camera.getDefaultFOV() / (1.0f + mCameraCurrentFOVZoomFactor));

            // follow camera when in customize mode
            if (cameraCustomizeAvatar())
            {
                setLookAt(ELookAtType.LOOKAT_TARGET_FOCUS, 0, position_agent);
            }

            // CF-CUT(LIBRARY): the travel distance stat (gAgent.setDistanceTraveled / setLastPositionGlobal): "this isn't
            // directly related to the camera"; the library keeps it from its own agent position

            if (host.VisibleInFirstPerson && host.IsAgentAvatarValid && !host.AvatarIsSitting && cameraMouselook())
            {
                // SL-315 / FIRE-10574: the pelvis moved so the head sits at the camera, the skeleton and attachments
                // re-matrixed (writes the avatar's joints): the library's
                host.MouselookSkeletonUpdate(position_agent);
            }

            // <FS:Chanayane> Camera roll (from Alchemy)
            //     We have do this at the very end to make sure it takes all previous calculations into
            //     account and then applies our roll on top of it, besides it wouldn't even work otherwise.
            LLQuaternion rot_quat = camera.getQuaternion();
            LLMatrix3 rot_mat = LLMatrix3.FromEulerAngles(mRollAngle, 0.0f, 0.0f);
            rot_quat = LLQuaternion.FromMatrix(rot_mat) * rot_quat;

            LLMatrix3 mat = LLMatrix3.FromQuaternion(rot_quat);

            camera.mFrame.mXAxis = mat.getFwdRow();
            camera.mFrame.mYAxis = mat.getLeftRow();
            camera.mFrame.mZAxis = mat.getUpRow();
            // </FS:Chanayane>
        }

        public void updateLastCamera()
        {
            mLastCameraMode = mCameraMode;
        }

        public void updateFocusOffset()
        {
            validateFocusObject();
            if (mFocusObject != 0)
            {
                LLVector3d obj_pos = gAgent.getPosGlobalFromAgent(host.ObjectGetRenderPosition(mFocusObject));
                mFocusObjectOffset = new LLVector3(mFocusTargetGlobal - obj_pos);
            }
        }

        public void validateFocusObject()
        {
            if (mFocusObject != 0 &&
                host.ObjectIsDead(mFocusObject))
            {
                mFocusObjectOffset.clearVec();
                clearFocusObject();
                mCameraFOVZoomFactor = 0.0f;
            }
        }

        //-----------------------------------------------------------------------------
        // calcFocusPositionTargetGlobal()
        //-----------------------------------------------------------------------------
        public LLVector3d calcFocusPositionTargetGlobal()
        {
            if (mFocusObject != 0 && host.ObjectIsDead(mFocusObject))
            {
                clearFocusObject();
            }

            if (mCameraMode == ECameraMode.CAMERA_MODE_FOLLOW && mFocusOnAvatar)
            {
                mFocusTargetGlobal = gAgent.getPosGlobalFromAgent(mFollowCam.getSimulatedFocus());
                return mFocusTargetGlobal;
            }
            else if (mCameraMode == ECameraMode.CAMERA_MODE_MOUSELOOK)
            {
                LLVector3d at_axis = new LLVector3d(1.0, 0.0, 0.0);
                LLQuaternion agent_rot = gAgent.getFrameAgent().getQuaternion();
                ulong parent = host.IsAgentAvatarValid ? host.AvatarGetParent : 0;
                if (parent != 0)
                {
                    if (!host.ObjectFlagCameraDecoupled(host.AvatarGetRoot))
                    {
                        agent_rot *= host.ObjectGetRenderRotation(parent);
                    }
                }
                at_axis = at_axis * agent_rot;
                mFocusTargetGlobal = calcCameraPositionTargetGlobal(out _) + at_axis;
                return mFocusTargetGlobal;
            }
            else if (mCameraMode == ECameraMode.CAMERA_MODE_CUSTOMIZE_AVATAR)
            {
                if (mFocusOnAvatar)
                {
                    LLVector3 focus_target = host.IsAgentAvatarValid
                        ? host.AvatarHeadWorldPosition
                        : gAgent.getPositionAgent();
                    LLVector3d focus_target_global = gAgent.getPosGlobalFromAgent(focus_target);
                    mFocusTargetGlobal = focus_target_global;
                }
                return mFocusTargetGlobal;
            }
            else if (!mFocusOnAvatar)
            {
                if (mFocusObject != 0 && !host.ObjectIsDead(mFocusObject) && host.ObjectHasDrawable(mFocusObject))
                {
                    if (mTrackFocusObject &&
                        host.ObjectDrawableIsActive(mFocusObject))
                    {
                        // CF-CUT(LIBRARY): gPipeline.updateMoveNormalAsync / updateMoveDampedAsync(drawable) for a
                        // non-avatar focus object: drawables are moved every frame by the renderer's motion simulation
                    }
                    // if not tracking object, update offset based on new object position
                    else
                    {
                        updateFocusOffset();
                    }
                    LLVector3 focus_agent = host.ObjectGetRenderPosition(mFocusObject) + mFocusObjectOffset;
                    mFocusTargetGlobal = gAgent.getPosGlobalFromAgent(focus_agent);
                }
                return mFocusTargetGlobal;
            }
            else if (mSitCameraEnabled && host.IsAgentAvatarValid && host.AvatarIsSitting && mSitCameraReferenceObject != 0)
            {
                // sit camera
                LLVector3 object_pos = host.ObjectGetRenderPosition(mSitCameraReferenceObject);
                LLQuaternion object_rot = host.ObjectGetRenderRotation(mSitCameraReferenceObject);

                LLVector3 target_pos = object_pos + (mSitCameraFocus * object_rot);
                return gAgent.getPosGlobalFromAgent(target_pos);
            }
            else
            {
                return gAgent.getPositionGlobal() + calcThirdPersonFocusOffset();
            }
        }

        public LLVector3d calcThirdPersonFocusOffset()
        {
            // ...offset from avatar
            LLQuaternion agent_rot = gAgent.getFrameAgent().getQuaternion();
            if (host.IsAgentAvatarValid && host.AvatarGetParent != 0)
            {
                agent_rot *= host.ObjectGetRenderRotation(host.AvatarGetParent);
            }

            // [RLVa:KB] - @setcam_focusoffset
            LLVector3d focus_offset_initial = getFocusOffsetInitial();
            // [/RLVa:KB]
            return focus_offset_initial * agent_rot;
        }

        public void setupSitCamera()
        {
            // agent frame entering this function is in world coordinates
            if (host.IsAgentAvatarValid && host.AvatarGetParent != 0)
            {
                LLQuaternion parent_rot = host.ObjectGetRenderRotation(host.AvatarGetParent);
                // slam agent coordinate frame to proper parent local version
                LLVector3 at_axis = gAgent.getFrameAgent().getAtAxis();
                at_axis.Z = 0.0f;
                at_axis.normalize();
                gAgent.resetAxes(at_axis * ~parent_rot);
            }
        }

        public LLVector3 getCameraPositionAgent() => camera.getOrigin();

        public LLVector3d getCameraPositionGlobal() => gAgent.getPosGlobalFromAgent(camera.getOrigin());

        //-----------------------------------------------------------------------------
        // calcCameraFOVZoomFactor()
        //-----------------------------------------------------------------------------
        public float calcCameraFOVZoomFactor()
        {
            LLVector3 camera_offset_dir = new LLVector3(mCameraFocusOffset);

            if (mCameraMode == ECameraMode.CAMERA_MODE_MOUSELOOK)
            {
                return 0.0f;
            }
            else if (mFocusObject != 0 && !host.ObjectIsAvatar(mFocusObject) && !mFocusOnAvatar)
            {
                // don't FOV zoom on mostly transparent objects
                float obj_min_dist = 0.0f;
                // Freeing the camera movement some more -KC
                if (!isDisableCameraConstraints())
                {
                    calcCameraMinDistance(out obj_min_dist);
                }
                float current_distance = LLMathConst.llmax(0.001f, camera_offset_dir.magVec());

                mFocusObjectDist = obj_min_dist - current_distance;

                float new_fov_zoom = LLMathConst.llclamp(mFocusObjectDist / current_distance, 0.0f, 1000.0f);
                return new_fov_zoom;
            }
            else // focusing on land or avatar
            {
                // keep old field of view until user changes focus explicitly
                return mCameraFOVZoomFactor;
                //return 0.f;
            }
        }

        //-----------------------------------------------------------------------------
        // calcCameraPositionTargetGlobal()
        //-----------------------------------------------------------------------------
        public LLVector3d calcCameraPositionTargetGlobal(out bool hit_limit)
        {
            // Compute base camera position and look-at points.
            LLVector3d frame_center_global = !host.IsAgentAvatarValid ?
                gAgent.getPositionGlobal() :
                gAgent.getPosGlobalFromAgent(getAvatarRootPosition());

            bool isConstrained = false;
            LLVector3d head_offset = new LLVector3d(mThirdPersonHeadOffset);

            LLVector3d camera_position_global;

            if (mCameraMode == ECameraMode.CAMERA_MODE_FOLLOW && mFocusOnAvatar)
            {
                camera_position_global = gAgent.getPosGlobalFromAgent(mFollowCam.getSimulatedPosition());
            }
            else if (mCameraMode == ECameraMode.CAMERA_MODE_MOUSELOOK)
            {
                if (!host.IsAgentAvatarValid || !host.AvatarHasDrawable)
                {
                    // LL_WARNS: "Null avatar drawable!"
                    hit_limit = false;
                    return LLVector3d.zero;
                }

                head_offset.clear();
                if (host.AvatarHasPelvisFixup(out float fixup) && !host.AvatarIsSitting)
                {
                    head_offset.Z -= fixup;
                }
                if (host.AvatarIsSitting)
                {
                    head_offset.Z += 0.1;
                }

                if (host.AvatarIsSitting && host.AvatarGetParent != 0)
                {
                    LLVector3 avatar_head_offset = host.AvatarUpdateHeadOffset();     // updateHeadOffset(), then mHeadOffset
                    head_offset.X += avatar_head_offset.X;
                    head_offset.Y += avatar_head_offset.Y;
                    head_offset.Z += avatar_head_offset.Z;
                    // getRenderMatrix() of the parent: its drawable's world matrix, which has no scale (LLDrawable's
                    // xform scale is always 1), so (v * mat) is v rotated by the render rotation, plus the render position
                    ulong parent = host.AvatarGetParent;
                    LLVector3 local = host.AvatarGetPosition + new LLVector3(head_offset) * host.AvatarGetRotation;
                    LLVector3 world = local * LLMatrix3.FromQuaternion(host.ObjectGetRenderRotation(parent)) + host.ObjectGetRenderPosition(parent);
                    camera_position_global = gAgent.getPosGlobalFromAgent(world);
                }
                else
                {
                    head_offset.Z += host.AvatarHeadOffset.Z;
                    camera_position_global = gAgent.getPosGlobalFromAgent(host.AvatarGetRenderPosition);//frame_center_global;
                    head_offset = head_offset * host.AvatarGetRenderRotation;
                    camera_position_global = camera_position_global + head_offset;
                }
            }
            else if (mCameraMode == ECameraMode.CAMERA_MODE_THIRD_PERSON && mFocusOnAvatar)
            {
                LLVector3 local_camera_offset;
                float camera_distance = 0.0f;

                if (mSitCameraEnabled
                    && host.IsAgentAvatarValid
                    && host.AvatarIsSitting
                    && mSitCameraReferenceObject != 0)
                {
                    // sit camera
                    LLVector3 object_pos = host.ObjectGetRenderPosition(mSitCameraReferenceObject);
                    LLQuaternion object_rot = host.ObjectGetRenderRotation(mSitCameraReferenceObject);

                    LLVector3 target_pos = object_pos + (mSitCameraPos * object_rot);

                    camera_position_global = gAgent.getPosGlobalFromAgent(target_pos);
                }
                else
                {
                    // [RLVa:KB] - @setcam_eyeoffsetscale
                    local_camera_offset = mCameraZoomFraction * getCameraOffsetInitial() * getCameraOffsetScale();
                    // [/RLVa:KB]

                    // are we sitting down?
                    if (host.IsAgentAvatarValid && host.AvatarGetParent != 0)
                    {
                        LLQuaternion parent_rot = host.ObjectGetRenderRotation(host.AvatarGetParent);
                        // slam agent coordinate frame to proper parent local version
                        LLVector3 at_axis = gAgent.getFrameAgent().getAtAxis() * parent_rot;
                        at_axis.Z = 0.0f;
                        at_axis.normalize();
                        gAgent.resetAxes(at_axis * ~parent_rot);

                        local_camera_offset = local_camera_offset * gAgent.getFrameAgent().getQuaternion() * parent_rot;
                    }
                    else
                    {
                        local_camera_offset = gAgent.getFrameAgent().rotateToAbsolute(local_camera_offset);
                    }

                    if (!isDisableCameraConstraints() && !mCameraCollidePlane.isExactlyZero() &&
                        (!host.IsAgentAvatarValid || !host.AvatarIsSitting))
                    {
                        LLVector3 plane_normal = new LLVector3(mCameraCollidePlane.X, mCameraCollidePlane.Y, mCameraCollidePlane.Z);

                        float offset_dot_norm = LLVector3.Dot(local_camera_offset, plane_normal);
                        if (LLMathConst.llabs(offset_dot_norm) < 0.001f)
                        {
                            offset_dot_norm = 0.001f;
                        }

                        camera_distance = local_camera_offset.normalize();

                        float pos_dot_norm = LLVector3.Dot(gAgent.getPosAgentFromGlobal(frame_center_global + head_offset), plane_normal);

                        // if agent is outside the colliding half-plane
                        if (pos_dot_norm > mCameraCollidePlane.W)
                        {
                            // check to see if camera is on the opposite side (inside) the half-plane
                            if (offset_dot_norm + pos_dot_norm < mCameraCollidePlane.W)
                            {
                                // diminish offset by factor to push it back outside the half-plane
                                camera_distance *= (pos_dot_norm - mCameraCollidePlane.W - CAMERA_COLLIDE_EPSILON) / -offset_dot_norm;
                            }
                        }
                        else
                        {
                            if (offset_dot_norm + pos_dot_norm > mCameraCollidePlane.W)
                            {
                                camera_distance *= (mCameraCollidePlane.W - pos_dot_norm - CAMERA_COLLIDE_EPSILON) / offset_dot_norm;
                            }
                        }
                    }
                    else
                    {
                        camera_distance = local_camera_offset.normalize();
                    }

                    mTargetCameraDistance = LLMathConst.llmax(camera_distance, MIN_CAMERA_DISTANCE);

                    if (mTargetCameraDistance != mCurrentCameraDistance)
                    {
                        float camera_lerp_amt = sys.gSmoothInterpolation.getInterpolant(CAMERA_ZOOM_HALF_LIFE);

                        mCurrentCameraDistance = LLMathConst.lerp(mCurrentCameraDistance, mTargetCameraDistance, camera_lerp_amt);
                    }

                    // Make the camera distance current
                    local_camera_offset *= mCurrentCameraDistance;

                    // set the global camera position
                    LLVector3d camera_offset = new LLVector3d(local_camera_offset);
                    camera_position_global = frame_center_global + head_offset + camera_offset;

                    if (host.IsAgentAvatarValid)
                    {
                        float lag_interp = sys.gSmoothInterpolation.getInterpolant(CAMERA_LAG_HALF_LIFE);
                        LLVector3 target_lag;
                        LLVector3 vel = gAgent.getVelocity();

                        // lag by appropriate amount for flying
                        float time_in_air = host.AvatarTimeInAir;
                        if (!mCameraAnimating && host.AvatarInAir && time_in_air > GROUND_TO_AIR_CAMERA_TRANSITION_START_TIME)
                        {
                            LLVector3 frame_at_axis = gAgent.getFrameAgent().getAtAxis();
                            frame_at_axis -= LLVector3.projected_vec(frame_at_axis, gAgent.getReferenceUpVector());
                            frame_at_axis.normalize();

                            //transition smoothly in air mode, to avoid camera pop
                            float u = (time_in_air - GROUND_TO_AIR_CAMERA_TRANSITION_START_TIME) / GROUND_TO_AIR_CAMERA_TRANSITION_TIME;
                            u = LLMathConst.llclamp(u, 0.0f, 1.0f);

                            lag_interp *= u;

                            if (host.LeftMouseDown && host.LastPickObjectId == host.AgentAvatarId)
                            {
                                // disable camera lag when using mouse-directed steering
                                target_lag = LLVector3.zero;
                            }
                            else
                            {
                                target_lag = vel * host.DynamicCameraStrength / 30.0f;
                            }

                            mCameraLag = LLVector3.lerp(mCameraLag, target_lag, lag_interp);

                            float lag_dist = mCameraLag.magVec();
                            if (lag_dist > MAX_CAMERA_LAG)
                            {
                                mCameraLag = mCameraLag * MAX_CAMERA_LAG / lag_dist;
                            }

                            // clamp camera lag so that avatar is always in front
                            float dot = LLVector3.Dot(mCameraLag - (frame_at_axis * (MIN_CAMERA_LAG * u)), frame_at_axis);
                            if (dot < -(MIN_CAMERA_LAG * u))
                            {
                                mCameraLag -= (dot + (MIN_CAMERA_LAG * u)) * frame_at_axis;
                            }
                        }
                        else
                        {
                            mCameraLag = LLVector3.lerp(mCameraLag, LLVector3.zero, sys.gSmoothInterpolation.getInterpolant(0.15f));
                        }

                        LLVector3d camera_lag_d = new LLVector3d(mCameraLag);
                        camera_position_global = camera_position_global - camera_lag_d;
                    }
                }
            }
            else
            {
                LLVector3d focusPosGlobal = calcFocusPositionTargetGlobal();
                // camera gets pushed out later wrt mCameraFOVZoomFactor...this is "raw" value
                camera_position_global = focusPosGlobal + mCameraFocusOffset;
            }

            if (!isDisableCameraConstraints() && !gAgent.isGodlike())
            {
                bool constrain = true;
                // LLWorld::getRegionFromPosGlobal(camera_position_global)->canManageEstate()
                if (host.RegionCanManageEstateAtGlobal(camera_position_global))
                {
                    constrain = false;
                }
                if (constrain)
                {
                    float max_dist = (ECameraMode.CAMERA_MODE_CUSTOMIZE_AVATAR == mCameraMode) ? APPEARANCE_MAX_ZOOM : mDrawDistance;

                    LLVector3d camera_offset = camera_position_global - gAgent.getPositionGlobal();
                    float camera_distance = (float)camera_offset.magVec();

                    if (camera_distance > max_dist)
                    {
                        camera_position_global = gAgent.getPositionGlobal() + (max_dist / camera_distance) * camera_offset;
                        isConstrained = true;
                    }
                }
            }

            // [RLVa:KB] - Checked: RLVa-2.0.0
            if (host.RlvIsEnabled && ((ECameraMode.CAMERA_MODE_THIRD_PERSON == mCameraMode) || (ECameraMode.CAMERA_MODE_FOLLOW == mCameraMode)) && host.RlvIsCameraDistanceClamped)
            {
                m_fRlvMinDist = m_fRlvMaxDist = false;

                // Av-locked | Focus-locked | Result
                // ===================================================
                //     T     |      T       | skip focus => slam av
                //     T     |      F       | skip focus => slam av
                //     F     |      T       | skip av    => slam focus
                //     F     |      F       | clamp focus then av
                bool fCamAvDistClamped, fCamAvDistLocked = false;
                if (fCamAvDistClamped = host.RlvGetCameraAvatarDistanceLimits(out float nCamAvDistLimitMin, out float nCamAvDistLimitMax))
                {
                    fCamAvDistLocked = nCamAvDistLimitMin == nCamAvDistLimitMax;
                }
                bool fCamOriginDistClamped = host.RlvGetCameraOriginDistanceLimits(out float nCamOriginDistLimitMin, out float nCamOriginDistLimitMax);

                // Check focus distance limits
                if (fCamOriginDistClamped && !fCamAvDistLocked)
                {
                    // [RLVa:KB] - @setcam_eyeoffsetscale
                    LLVector3 offsetCameraLocal = mCameraZoomFraction * getCameraOffsetInitial() * getCameraOffsetScale();
                    // [/RLVa:KB]
                    LLVector3d offsetCamera = new LLVector3d(gAgent.getFrameAgent().rotateToAbsolute(offsetCameraLocal));
                    LLVector3d posFocusCam = frame_center_global + head_offset + offsetCamera;
                    if (clampCameraPosition(ref camera_position_global, posFocusCam, nCamOriginDistLimitMin, nCamOriginDistLimitMax))
                    {
                        isConstrained = true;
                    }
                }

                // Check avatar distance limits
                if (fCamAvDistClamped && (fCamAvDistLocked || !fCamOriginDistClamped))
                {
                    LLVector3d posAvatarCam = gAgent.getPosGlobalFromAgent(host.IsAgentAvatarValid ? host.AvatarHeadWorldPosition : gAgent.getPositionAgent());
                    if (clampCameraPosition(ref camera_position_global, posAvatarCam, nCamAvDistLimitMin, nCamAvDistLimitMax))
                    {
                        isConstrained = true;
                    }
                }
            }
            // [/RLVa:KB]

            // Don't let camera go underground if constrained
            // If not constrained, permit going 1000m below 0, use case: retrieving objects
            float camera_min_off_ground = getCameraMinOffGround(); // checks isDisableCameraConstraints
            float camera_land_height = host.ResolveLandHeightGlobal(camera_position_global);
            float minZ = camera_land_height + camera_min_off_ground;
            if (camera_position_global.Z < minZ)
            {
                camera_position_global.Z = minZ;
                isConstrained = true;
            }

            hit_limit = isConstrained;

            return camera_position_global;
        }

        // [RLVa:KB] - Checked: RLVa-2.0.0
        public bool allowFocusOffsetChange(LLVector3d offsetFocus)
        {
            if (host.RlvIsCameraDistanceClamped)
            {
                if (((ECameraMode.CAMERA_MODE_THIRD_PERSON == getCameraMode()) || (ECameraMode.CAMERA_MODE_FOLLOW == getCameraMode())) && (m_fRlvMinDist || m_fRlvMaxDist))
                {
                    LLVector3d posFocusGlobal = calcFocusPositionTargetGlobal();
                    // Don't allow moving the focus offset if at minimum and moving closer (or if at maximum and moving further) to prevent camera warping
                    float nCurDist = (float)Math.Abs((posFocusGlobal + mCameraFocusOffsetTarget - m_posRlvRefGlobal).magVec());
                    float nNewDist = (float)Math.Abs((posFocusGlobal + offsetFocus - m_posRlvRefGlobal).magVec());
                    if ((m_fRlvMaxDist && (nNewDist > nCurDist)) || (m_fRlvMinDist && (nNewDist < nCurDist)))
                    {
                        return false;
                    }
                }
            }
            return true;
        }

        public bool clampCameraPosition(ref LLVector3d posCamGlobal, LLVector3d posCamRefGlobal, float nDistMin, float nDistMax)
        {
            LLVector3d offsetCamera = posCamGlobal - posCamRefGlobal;

            float nCamAvDist = (float)Math.Abs(offsetCamera.magVec()), nDistMult = float.NaN;
            if (nCamAvDist > nDistMax)
            {
                nDistMult = nDistMax / nCamAvDist;
                m_fRlvMaxDist = true;
            }
            else if (nCamAvDist < nDistMin)
            {
                nDistMult = nDistMin / nCamAvDist;
                m_fRlvMinDist = true;
            }

            if (!float.IsNaN(nDistMult))
            {
                posCamGlobal = posCamRefGlobal + nDistMult * offsetCamera;
                m_posRlvRefGlobal = posCamRefGlobal;
                return true;
            }
            return false;
        }
        // [/RLVa:KB]

        public LLVector3 getCurrentCameraOffset() =>
            (camera.getOrigin() - getAvatarRootPosition() - mThirdPersonHeadOffset) * ~getCurrentAvatarRotation();

        public LLVector3d getCurrentFocusOffset() =>
            (mFocusTargetGlobal - gAgent.getPositionGlobal()) * ~getCurrentAvatarRotation();

        public LLQuaternion getCurrentAvatarRotation()
        {
            ulong sit_object = host.AvatarGetParent;

            LLQuaternion av_rot = gAgent.getFrameAgent().getQuaternion();
            LLQuaternion obj_rot = sit_object != 0 ? host.ObjectGetRenderRotation(sit_object) : LLQuaternion.DEFAULT;
            return av_rot * obj_rot;
        }

        public bool isJoystickCameraUsed() =>
            (mOrbitAroundRadians != 0) || (mOrbitOverAngle != 0) || !mPanFocusDiff.isNull();

        public LLVector3 getCameraOffsetInitial()
        {
            // [RLVa:KB] - @setcam_eyeoffset
            return ECameraPreset.CAMERA_RLV_SETCAM_VIEW != mCameraPreset ? host.CameraOffsetRearView : host.CameraOffsetRLVaView;
            // [/RLVa:KB]
        }

        public LLVector3d getFocusOffsetInitial()
        {
            // [RLVa:KB] - @setcam_focusoffset
            return ECameraPreset.CAMERA_RLV_SETCAM_VIEW != mCameraPreset ? host.FocusOffsetRearView : host.FocusOffsetRLVaView;
            // [/RLVa:KB]
        }

        // [RLVa:KB] - @setcam_eyeoffsetscale
        public float getCameraOffsetScale() =>
            (ECameraPreset.CAMERA_RLV_SETCAM_VIEW != mCameraPreset) ? host.CameraOffsetScale : host.CameraOffsetScaleRLVa;
        // [/RLVa:KB]

        // <FS:Ansariel> FIRE-23470: Fix camera controls zoom glitch
        public float getCameraMaxZoomDistance(bool allow_disabled_constraints = false)
        {
            // Ignore "DisableCameraConstraints", we don't want to be out of draw range when we focus onto objects or avatars
            // Freeing the camera movement some more... ok, a lot -KC
            bool disable_constraints = host.DisableCameraConstraints;
            // <FS:Beq/> Make the existing conversion to the floating-point camera distance explicit.
            return (allow_disabled_constraints && disable_constraints) ? (float)LLMathConst.INT_MAX : LLMathConst.llmin(MAX_CAMERA_DISTANCE_FROM_OBJECT,
                mDrawDistance - 1, // convenience, don't hit draw limit when focusing on something
                host.RegionWidthInMeters - CAMERA_FUDGE_FROM_OBJECT);
        }

        public LLVector3 getAvatarRootPosition()
        {
            return host.HoverHeightAffectsCamera ? host.AvatarRootWorldPosition : host.AvatarRootWorldPosition - host.AvatarGetHoverOffset;
        }

        //-----------------------------------------------------------------------------
        // handleScrollWheel()
        //-----------------------------------------------------------------------------
        public void handleScrollWheel(int clicks)
        {
            // <FS:PP> Option to disable mouse wheel for camera zooming in/out
            bool FSDisableMouseWheelCameraZoom = host.FSDisableMouseWheelCameraZoom;

            if (mCameraMode == ECameraMode.CAMERA_MODE_FOLLOW && getFocusOnAvatar())
            {
                // <FS:Ansariel> Option to disable mouse wheel for camera zooming in/out
                if (FSDisableMouseWheelCameraZoom)
                {
                    return;
                }
                // </FS:Ansariel>

                if (!mFollowCam.getPositionLocked()) // not if the followCam position is locked in place
                {
                    mFollowCam.zoom(clicks);
                    if (mFollowCam.isZoomedToMinimumDistance())
                    {
                        changeCameraToMouselook(false);
                    }
                }
            }
            else
            {
                float ROOT_ROOT_TWO = MathF.Sqrt(LLMathConst.F_SQRT2);

                // Block if camera is animating
                if (mCameraAnimating)
                {
                    return;
                }

                if (hudSelection())
                {
                    float zoom_factor = (float)Math.Pow(0.8, -clicks);
                    cameraZoomIn(zoom_factor);
                }
                // <FS:Ansariel> Option to disable mouse wheel for camera zooming in/out
                else if (FSDisableMouseWheelCameraZoom)
                {
                    return;
                }
                // </FS:Ansariel>
                else if (mFocusOnAvatar && (mCameraMode == ECameraMode.CAMERA_MODE_THIRD_PERSON))
                {
                    // <FS:Zi> Camera focus and offset with CTRL/SHIFT + Scroll wheel
                    uint mask = host.KeyboardCurrentMask;
                    if ((mask & CameraConst.MASK_SHIFT) != 0)
                    {
                        LLVector3d offset = host.FocusOffsetRearView;
                        offset.Z += 0.1f * (float)clicks;
                        host.SetFocusOffsetRearView(offset);
                        return;
                    }
                    else if ((mask & CameraConst.MASK_CONTROL) != 0)
                    {
                        LLVector3 offset = host.CameraOffsetRearView;
                        offset.Z += 0.1f * (float)clicks;
                        host.SetCameraOffsetRearView(offset);
                        return;
                    }
                    // </FS:Zi>

                    float camera_offset_initial_mag = getCameraOffsetInitial().magVec();

                    // [RLVa:KB] - @setcam_eyeoffsetscale
                    float current_zoom_fraction = mTargetCameraDistance / (camera_offset_initial_mag * getCameraOffsetScale());
                    // [/RLVa:KB]
                    current_zoom_fraction *= 1.0f - (float)Math.Pow(ROOT_ROOT_TWO, clicks);

                    // [RLVa:KB] - @setcam_eyeoffsetscale
                    cameraOrbitIn(current_zoom_fraction * camera_offset_initial_mag * getCameraOffsetScale());
                    // [/RLVa:KB]
                }
                else
                {
                    float current_zoom_fraction = (float)mCameraFocusOffsetTarget.magVec();
                    cameraOrbitIn(current_zoom_fraction * (1.0f - (float)Math.Pow(ROOT_ROOT_TWO, clicks)));
                }
            }
        }

        //-----------------------------------------------------------------------------
        // getCameraMinOffGround()
        //-----------------------------------------------------------------------------
        public float getCameraMinOffGround()
        {
            if (mCameraMode == ECameraMode.CAMERA_MODE_MOUSELOOK)
            {
                return 0.0f;
            }

            if (isDisableCameraConstraints())
            {
                return -1000.0f;
            }

            return 0.5f;
        }

        //-----------------------------------------------------------------------------
        // resetCamera()
        //-----------------------------------------------------------------------------
        public void resetCamera()
        {
            // Remove any pitch from the avatar
            LLVector3 at = gAgent.getFrameAgent().getAtAxis();
            at.Z = 0.0f;
            at.normalize();
            gAgent.resetAxes(at);
            // have to explicitly clear field of view zoom now
            mCameraFOVZoomFactor = 0.0f;

            updateCamera();
        }

        //-----------------------------------------------------------------------------
        // changeCameraToMouselook()
        //-----------------------------------------------------------------------------
        public void changeCameraToMouselook(bool animate = true)
        {
            if (!host.EnableMouselook
                // [RLVa:KB] - Checked: RLVa-2.0.0
                || (host.RlvIsEnabled && !host.RlvCanChangeToMouselook)
                // [/RLVa:KB]
                // CF-CUT(JOYSTICK): || LLViewerJoystick::getInstance()->getOverrideCamera()
                )
            {
                return;
            }

            bool mode_changed = mCameraMode != ECameraMode.CAMERA_MODE_MOUSELOOK;

            // resetBusyCount, hiding menus and popups, unpauseAnimation, the mouselook toolset, stopping body noise and
            // breathing, deselectAll; when the mode changes: keyboard focus, AO inMouselook(true), AGENT_CONTROL_MOUSELOOK
            // CF-DEVIATION: the library side runs in one hook before the mode changes (Firestorm interleaves it)
            host.ChangeCameraModeLibrary(ECameraMode.CAMERA_MODE_MOUSELOOK, mode_changed);

            if (mode_changed)
            {
                updateLastCamera();
                mCameraMode = ECameraMode.CAMERA_MODE_MOUSELOOK;

                if (animate)
                {
                    startCameraAnimation();
                }
                else
                {
                    mCameraAnimating = false;
                    gAgent.endAnimationUpdateUI();
                }
            }
        }

        //-----------------------------------------------------------------------------
        // changeCameraToDefault()
        //-----------------------------------------------------------------------------
        public void changeCameraToDefault()
        {
            // CF-CUT(JOYSTICK): if (LLViewerJoystick::getInstance()->getOverrideCamera()) return;

            if (sys.gFollowCamMgr.getActiveFollowCamParams() != null)
            {
                changeCameraToFollow();
            }
            else
            {
                changeCameraToThirdPerson();
            }
            // CF-CUT(UI): HideUIControls (setUIVisibility(false), the stand/stop-flying panel)
        }

        //-----------------------------------------------------------------------------
        // changeCameraToFollow()
        //-----------------------------------------------------------------------------
        public void changeCameraToFollow(bool animate = true)
        {
            // CF-CUT(JOYSTICK): if (LLViewerJoystick::getInstance()->getOverrideCamera()) return;

            if (mCameraMode != ECameraMode.CAMERA_MODE_FOLLOW)
            {
                if (mCameraMode == ECameraMode.CAMERA_MODE_MOUSELOOK)
                {
                    animate = false;
                }
                startCameraAnimation();

                updateLastCamera();
                mCameraMode = ECameraMode.CAMERA_MODE_FOLLOW;

                // bang-in the current focus, position, and up vector of the follow cam
                mFollowCam.reset(camera.getOrigin(), camera.getPointOfInterest(), LLVector3.z_axis);

                // AO inMouselook(false), the basic toolset, the pelvis back to zero (SL-315), body noise and breathing,
                // unpauseAnimation, clearing AGENT_CONTROL_MOUSELOOK
                // CF-DEVIATION: the library side in one hook (Firestorm interleaves it)
                host.ChangeCameraModeLibrary(ECameraMode.CAMERA_MODE_FOLLOW, true);

                if (animate)
                {
                    startCameraAnimation();
                }
                else
                {
                    mCameraAnimating = false;
                    gAgent.endAnimationUpdateUI();
                }
            }
        }

        //-----------------------------------------------------------------------------
        // changeCameraToThirdPerson()
        //-----------------------------------------------------------------------------
        public void changeCameraToThirdPerson(bool animate = true)
        {
            // CF-CUT(JOYSTICK): if (LLViewerJoystick::getInstance()->getOverrideCamera()) return;

            mCameraZoomFraction = INITIAL_ZOOM_FRACTION;

            bool mode_changed = mCameraMode != ECameraMode.CAMERA_MODE_THIRD_PERSON;

            // resetBusyCount, the pelvis back to zero when not sitting (SL-315), body noise and breathing,
            // unpauseAnimation; when the mode changes: the basic toolset, AO inMouselook(false), clearing
            // AGENT_CONTROL_MOUSELOOK
            // CF-DEVIATION: the library side runs in one hook before the mode changes (Firestorm interleaves it)
            host.ChangeCameraModeLibrary(ECameraMode.CAMERA_MODE_THIRD_PERSON, mode_changed);

            LLVector3 at_axis;

            if (mode_changed)
            {
                mCameraLag.clearVec();
                if (mCameraMode == ECameraMode.CAMERA_MODE_MOUSELOOK)
                {
                    mCurrentCameraDistance = MIN_CAMERA_DISTANCE;
                    mTargetCameraDistance = MIN_CAMERA_DISTANCE;
                    animate = false;
                }
                updateLastCamera();
                mCameraMode = ECameraMode.CAMERA_MODE_THIRD_PERSON;
            }

            // Remove any pitch from the avatar
            if (!host.IsAgentAvatarValid || host.AvatarGetParent == 0)
            {
                at_axis = gAgent.getFrameAgent().getAtAxis();
                at_axis.Z = 0.0f;
                at_axis.normalize();
                gAgent.resetAxes(at_axis);
            }

            if (animate)
            {
                startCameraAnimation();
            }
            else
            {
                mCameraAnimating = false;
                gAgent.endAnimationUpdateUI();
            }
        }

        //-----------------------------------------------------------------------------
        // changeCameraToCustomizeAvatar()
        //-----------------------------------------------------------------------------
        public void changeCameraToCustomizeAvatar()
        {
            // CF-CUT(JOYSTICK): LLViewerJoystick::getInstance()->getOverrideCamera() ||
            if (!host.IsAgentAvatarValid)
            {
                return;
            }

            // [RLVa:KB] - Checked: 2010-03-07 (RLVa-1.2.0c) | Modified: RLVa-1.0.0g
            if (host.RlvIsEnabled && !host.RlvCanStand)
            {
                return;
            }
            // [/RLVa:KB]

            bool mode_changed = mCameraMode != ECameraMode.CAMERA_MODE_CUSTOMIZE_AVATAR;

            // standUp(), resetBusyCount, deselecting attachments, the face edit toolset; when the mode changes: clearing
            // AGENT_CONTROL_MOUSELOOK, keyboard focus and mouse capture, the morph view, the customize animation
            // CF-DEVIATION: the library side runs in one hook before the mode changes (Firestorm interleaves it)
            host.ChangeCameraModeLibrary(ECameraMode.CAMERA_MODE_CUSTOMIZE_AVATAR, mode_changed);

            startCameraAnimation();

            if (mode_changed)
            {
                updateLastCamera();
                mCameraMode = ECameraMode.CAMERA_MODE_CUSTOMIZE_AVATAR;

                // Remove any pitch or rotation from the avatar
                LLVector3 at = gAgent.getAtAxis();
                at.Z = 0.0f;
                at.normalize();
                gAgent.resetAxes(at);

                float turn_motion_duration = host.CustomizeTurnMotionDuration;   // findMotion(ANIM_AGENT_CUSTOMIZE)
                if (turn_motion_duration >= 0.0f)
                {
                    // delay camera animation long enough to play through turn animation
                    setAnimationDuration(turn_motion_duration + CUSTOMIZE_AVATAR_CAMERA_ANIM_SLOP);
                }
            }

            LLVector3 agent_at = gAgent.getAtAxis();
            agent_at.Z = 0.0f;
            agent_at.normalize();

            // default focus point for customize avatar
            LLVector3 focus_target = host.IsAgentAvatarValid
                ? host.AvatarHeadWorldPosition
                : gAgent.getPositionAgent();

            LLVector3d camera_offset = new LLVector3d(agent_at * -1.0f);
            // push camera up and out from avatar
            camera_offset.Z = 0.1f;
            camera_offset = camera_offset * CUSTOMIZE_AVATAR_CAMERA_DEFAULT_DIST;
            LLVector3d focus_target_global = gAgent.getPosGlobalFromAgent(focus_target);
            setAnimationDuration(host.ZoomTime);
            setCameraPosAndFocusGlobal(focus_target_global + camera_offset, focus_target_global, gAgent.getID());
        }

        // CF-CUT(LIBRARY): switchCameraPreset() (presets are the library's: it sends the resulting state),
        // lookAtLastChat() (the last chatter), storeCameraPosition() / loadCameraPosition() (per-account settings)

        //
        // Focus point management
        //

        public void setAnimationDuration(float duration)
        {
            if (mCameraAnimating)
            {
                // do not cut any existing camera animation short
                float animation_left = LLMathConst.llmax(0.0f, mAnimationDuration - animationElapsed());
                mAnimationDuration = LLMathConst.llmax(duration, animation_left);
            }
            else
            {
                mAnimationDuration = duration;
            }
        }

        //-----------------------------------------------------------------------------
        // startCameraAnimation()
        //-----------------------------------------------------------------------------
        public void startCameraAnimation()
        {
            mAnimationCameraStartGlobal = getCameraPositionGlobal();
            mAnimationFocusStartGlobal = mFocusGlobal;
            setAnimationDuration(host.ZoomTime);
            mAnimationTimerStart = sys.gFrameTimeSeconds;      // mAnimationTimer.reset()
            mCameraAnimating = true;
        }

        //-----------------------------------------------------------------------------
        // stopCameraAnimation()
        //-----------------------------------------------------------------------------
        public void stopCameraAnimation()
        {
            mCameraAnimating = false;
        }

        public void clearFocusObject()
        {
            if (mFocusObject != 0)
            {
                startCameraAnimation();

                setFocusObject(0);
                mFocusObjectOffset.clearVec();
            }
        }

        public void setFocusObject(ulong @object)
        {
            mFocusObject = @object;
        }

        // gObjectList.findObject(id): the id if the library has the object, else none
        private ulong findObject(ulong id) => id != 0 && host.ObjectFind(id) ? id : 0;

        // Focus on a point, but try to keep camera position stable.
        //-----------------------------------------------------------------------------
        // setFocusGlobal(const LLPickInfo&)
        //-----------------------------------------------------------------------------
        public void setFocusGlobal(in CameraPickInfo pick)
        {
            ulong objectp = findObject(pick.mObjectID);

            if (objectp != 0 && pick.mGLTFNodeIndex == -1)
            {
                // focus on object plus designated offset
                // which may or may not be same as pick.mPosGlobal
                setFocusGlobal(host.ObjectGetPositionGlobal(objectp) + new LLVector3d(pick.mObjectOffset), pick.mObjectID);
            }
            else
            {
                // focus directly on point where user clicked
                setFocusGlobal(pick.mPosGlobal, pick.mObjectID);
            }
        }

        public void setFocusGlobal(LLVector3d focus, ulong object_id = 0)
        {
            setFocusObject(findObject(object_id));
            LLVector3d old_focus = mFocusTargetGlobal;
            ulong focus_obj = mFocusObject;

            // if focus has changed
            if (old_focus != focus)
            {
                if (focus.isExactlyZero())
                {
                    if (host.IsAgentAvatarValid)
                    {
                        mFocusTargetGlobal = gAgent.getPosGlobalFromAgent(host.AvatarHeadWorldPosition);
                    }
                    else
                    {
                        mFocusTargetGlobal = gAgent.getPositionGlobal();
                    }
                    mCameraFocusOffsetTarget = getCameraPositionGlobal() - mFocusTargetGlobal;
                    mCameraFocusOffset = mCameraFocusOffsetTarget;
                    setLookAt(ELookAtType.LOOKAT_TARGET_CLEAR);
                }
                else
                {
                    mFocusTargetGlobal = focus;
                    if (focus_obj == 0)
                    {
                        mCameraFOVZoomFactor = 0.0f;
                    }

                    mCameraFocusOffsetTarget = gAgent.getPosGlobalFromAgent(mCameraVirtualPositionAgent) - mFocusTargetGlobal;

                    startCameraAnimation();

                    if (focus_obj != 0)
                    {
                        if (host.ObjectIsAvatar(focus_obj))
                        {
                            setLookAt(ELookAtType.LOOKAT_TARGET_FOCUS, focus_obj);
                        }
                        else
                        {
                            setLookAt(ELookAtType.LOOKAT_TARGET_FOCUS, focus_obj, (gAgent.getPosAgentFromGlobal(focus) - host.ObjectGetRenderPosition(focus_obj)) * ~host.ObjectGetRenderRotation(focus_obj));
                        }
                    }
                    else
                    {
                        setLookAt(ELookAtType.LOOKAT_TARGET_FOCUS, 0, gAgent.getPosAgentFromGlobal(mFocusTargetGlobal));
                    }
                }
            }
            else // focus == mFocusTargetGlobal
            {
                if (focus.isExactlyZero())
                {
                    if (host.IsAgentAvatarValid)
                    {
                        mFocusTargetGlobal = gAgent.getPosGlobalFromAgent(host.AvatarHeadWorldPosition);
                    }
                    else
                    {
                        mFocusTargetGlobal = gAgent.getPositionGlobal();
                    }
                }
                mCameraFocusOffsetTarget = (getCameraPositionGlobal() - mFocusTargetGlobal) / (1.0f + mCameraFOVZoomFactor);
                mCameraFocusOffset = mCameraFocusOffsetTarget;
            }

            if (mFocusObject != 0)
            {
                // for attachments, make offset relative to avatar, not the attachment
                if (host.ObjectIsAttachment(mFocusObject))
                {
                    while (mFocusObject != 0 && !host.ObjectIsAvatar(mFocusObject))
                    {
                        mFocusObject = host.ObjectGetParent(mFocusObject);
                    }
                    setFocusObject(mFocusObject);
                }
                updateFocusOffset();
            }
        }

        // Used for avatar customization
        //-----------------------------------------------------------------------------
        // setCameraPosAndFocusGlobal()
        //-----------------------------------------------------------------------------
        public void setCameraPosAndFocusGlobal(LLVector3d camera_pos, LLVector3d focus, ulong object_id)
        {
            LLVector3d old_focus = mFocusTargetGlobal.isExactlyZero() ? focus : mFocusTargetGlobal;

            double focus_delta_squared = (old_focus - focus).magVecSquared();
            const double ANIM_EPSILON_SQUARED = 0.0001;
            if (focus_delta_squared > ANIM_EPSILON_SQUARED)
            {
                startCameraAnimation();
            }

            //LLViewerCamera::getInstance()->setOrigin( gAgent.getPosAgentFromGlobal( camera_pos ) );
            setFocusObject(findObject(object_id));
            mFocusTargetGlobal = focus;
            mCameraFocusOffsetTarget = camera_pos - focus;
            mCameraFocusOffset = mCameraFocusOffsetTarget;

            if (mFocusObject != 0)
            {
                if (host.ObjectIsAvatar(mFocusObject))
                {
                    setLookAt(ELookAtType.LOOKAT_TARGET_FOCUS, mFocusObject);
                }
                else
                {
                    setLookAt(ELookAtType.LOOKAT_TARGET_FOCUS, mFocusObject, (gAgent.getPosAgentFromGlobal(focus) - host.ObjectGetRenderPosition(mFocusObject)) * ~host.ObjectGetRenderRotation(mFocusObject));
                }
            }
            else
            {
                setLookAt(ELookAtType.LOOKAT_TARGET_FOCUS, 0, gAgent.getPosAgentFromGlobal(mFocusTargetGlobal));
            }

            if (mCameraAnimating)
            {
                const double ANIM_METERS_PER_SECOND = 10.0;
                const double MIN_ANIM_SECONDS = 0.5;
                //const F64 MAX_ANIM_SECONDS = 10.0;
                double MAX_ANIM_SECONDS = 1.0; // Andromeda radar cam patch, make camming faster
                double anim_duration = LLMathConst.llmax(MIN_ANIM_SECONDS, Math.Sqrt(focus_delta_squared) / ANIM_METERS_PER_SECOND);
                anim_duration = LLMathConst.llmin(anim_duration, MAX_ANIM_SECONDS);
                setAnimationDuration((float)anim_duration);
            }

            updateFocusOffset();
        }

        //-----------------------------------------------------------------------------
        // setSitCamera()
        //-----------------------------------------------------------------------------
        public void setSitCamera(ulong object_id, LLVector3 camera_pos = default, LLVector3 camera_focus = default)
        {
            bool camera_enabled = object_id != 0;

            if (camera_enabled)
            {
                ulong reference_object = findObject(object_id);
                if (reference_object != 0)
                {
                    //convert to root object relative?
                    mSitCameraPos = camera_pos;
                    mSitCameraFocus = camera_focus;
                    mSitCameraReferenceObject = reference_object;
                    mSitCameraEnabled = true;
                }
            }
            else
            {
                mSitCameraPos.clearVec();
                mSitCameraFocus.clearVec();
                mSitCameraReferenceObject = 0;
                mSitCameraEnabled = false;
            }
        }

        //-----------------------------------------------------------------------------
        // setFocusOnAvatar()
        //-----------------------------------------------------------------------------
        public void setFocusOnAvatar(bool focus_on_avatar, bool animate, bool reset_axes = true)
        {
            if (focus_on_avatar != mFocusOnAvatar)
            {
                if (animate)
                {
                    startCameraAnimation();
                }
                else
                {
                    stopCameraAnimation();
                }
            }

            //RN: when focused on the avatar, we're not "looking" at it
            // looking implies intent while focusing on avatar means
            // you're just walking around with a camera on you...eesh.
            if (!mFocusOnAvatar && focus_on_avatar && reset_axes)
            {
                setFocusGlobal(LLVector3d.zero);
                mCameraFOVZoomFactor = 0.0f;
                if (mCameraMode == ECameraMode.CAMERA_MODE_THIRD_PERSON)
                {
                    LLVector3 at_axis;
                    if (!host.IsAgentAvatarValid || host.AvatarGetParent == 0)
                    {
                        // In case of front view rotate agent to look into direction opposite to camera
                        // In case of rear view rotate agent into diraction same as camera, e t c
                        LLVector3 vect = getCameraOffsetInitial();
                        float rotxy = MathF.Atan2(vect.Y, vect.X);

                        LLCoordFrame frameCamera = camera.mFrame;
                        // front view angle rotxy is zero, rear view rotxy angle is 180, compensate
                        frameCamera.yaw((180 * LLMathConst.DEG_TO_RAD) - rotxy);
                        at_axis = frameCamera.getAtAxis();
                        at_axis.Z = 0.0f;
                        at_axis.normalize();
                        gAgent.resetAxes(at_axis);
                        gAgent.yaw(0);
                    }
                }
            }
            // unlocking camera from avatar
            else if (mFocusOnAvatar && !focus_on_avatar)
            {
                // keep camera focus point consistent, even though it is now unlocked
                setFocusGlobal(gAgent.getPositionGlobal() + calcThirdPersonFocusOffset(), gAgent.getID());
                mAllowChangeToFollow = false;
            }

            mFocusOnAvatar = focus_on_avatar;
        }

        /// <summary>setLookAt(): the look-at HUD effect, which stays in the library (hook).</summary>
        public bool setLookAt(ELookAtType target_type, ulong @object = 0, LLVector3 position = default) =>
            host.SetLookAt(target_type, @object, position);

        public bool isfollowCamLocked() => mFollowCam.getPositionLocked();

        public void rotateToInitSitRot()
        {
            gAgent.rotate(~gAgent.getFrameAgent().getQuaternion());
            gAgent.rotate(mInitSitRot);
        }

        public void resetCameraZoomFraction()
        {
            mCameraZoomFraction = INITIAL_ZOOM_FRACTION;
        }

        // ---- keys ----------------------------------------------------------------------------------------------------

        public int getAtKey() => mAtKey;
        public int getWalkKey() => mWalkKey;
        public int getLeftKey() => mLeftKey;
        public int getUpKey() => mUpKey;
        public float getYawKey() => mYawKey;
        public float getPitchKey() => mPitchKey;

        public void setAtKey(int mag) => mAtKey = mag;
        public void setWalkKey(int mag) => mWalkKey = mag;
        public void setLeftKey(int mag) => mLeftKey = mag;
        public void setUpKey(int mag) => mUpKey = mag;
        public void setYawKey(float mag) => mYawKey = mag;
        public void setPitchKey(float mag) => mPitchKey = mag;

        public float getOrbitLeftKey() => mOrbitLeftKey;
        public float getOrbitRightKey() => mOrbitRightKey;
        public float getOrbitUpKey() => mOrbitUpKey;
        public float getOrbitDownKey() => mOrbitDownKey;
        public float getOrbitInKey() => mOrbitInKey;
        public float getOrbitOutKey() => mOrbitOutKey;
        public float getRollLeftKey() => mRollLeftKey;
        public float getRollRightKey() => mRollRightKey;

        public void setOrbitLeftKey(float mag) => mOrbitLeftKey = mag;
        public void setOrbitRightKey(float mag) => mOrbitRightKey = mag;
        public void setOrbitUpKey(float mag) => mOrbitUpKey = mag;
        public void setOrbitDownKey(float mag) => mOrbitDownKey = mag;
        public void setOrbitInKey(float mag) => mOrbitInKey = mag;
        public void setOrbitOutKey(float mag) => mOrbitOutKey = mag;
        public void setRollLeftKey(float mag) => mRollLeftKey = mag;
        public void setRollRightKey(float mag) => mRollRightKey = mag;

        public float getPanLeftKey() => mPanLeftKey;
        public float getPanRightKey() => mPanRightKey;
        public float getPanUpKey() => mPanUpKey;
        public float getPanDownKey() => mPanDownKey;
        public float getPanInKey() => mPanInKey;
        public float getPanOutKey() => mPanOutKey;

        public void setPanLeftKey(float mag) => mPanLeftKey = mag;
        public void setPanRightKey(float mag) => mPanRightKey = mag;
        public void setPanUpKey(float mag) => mPanUpKey = mag;
        public void setPanDownKey(float mag) => mPanDownKey = mag;
        public void setPanInKey(float mag) => mPanInKey = mag;
        public void setPanOutKey(float mag) => mPanOutKey = mag;

        public void clearGeneralKeys()
        {
            mAtKey = 0;
            mWalkKey = 0;
            mLeftKey = 0;
            mUpKey = 0;
            mYawKey = 0.0f;
            mPitchKey = 0.0f;
        }

        public void clearOrbitKeys()
        {
            mOrbitLeftKey = 0.0f;
            mOrbitRightKey = 0.0f;
            mOrbitUpKey = 0.0f;
            mOrbitDownKey = 0.0f;
            mOrbitInKey = 0.0f;
            mOrbitOutKey = 0.0f;
            // <FS:Chanayane> Camera roll (from Alchemy)
            mRollLeftKey = 0.0f;
            mRollRightKey = 0.0f;
            // </FS:Chanayane>
        }

        public void clearPanKeys()
        {
            mPanRightKey = 0.0f;
            mPanLeftKey = 0.0f;
            mPanUpKey = 0.0f;
            mPanDownKey = 0.0f;
            mPanInKey = 0.0f;
            mPanOutKey = 0.0f;
        }

        public static int directionToKey(int direction)
        {
            if (direction > 0) return 1;
            if (direction < 0) return -1;
            return 0;
        }
    }
}
