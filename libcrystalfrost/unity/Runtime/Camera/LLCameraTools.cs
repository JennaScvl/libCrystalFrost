// Part of libcrystalfrost (LGPL 2.1). The mouse tools that move the camera, translated from:
//   port/lltoolfocus.cpp   LLToolCamera (alt-zoom / orbit / pan from mouse deltas; mouse-steering), minus the focus
//                          pick: that raycast stays in the library, which hands its result to pickCallback()
//   port/lltoolgun.cpp     LLToolGun::handleSelect / handleDeselect / handleHover (mouselook pitch and turn)
//   newview/lltoolpie.cpp  LLToolPie::startCameraSteering / steerCameraWithMouse (the click-drag yaw), with
//                          intersect_ray_with_sphere and LLViewerWindow::mouseDirectionGlobal
// The input router (which tool is active, the button and capture events) is the integrator's: Unity reads the raw
// input; CameraSystem.Step calls the active tool's handleHover where Firestorm's LLViewerWindow::updateUI() does.

using System;

namespace CrystalFrost.Runtime.Camera
{
    /// <summary>llrect.h LLRect (S32): only what the camera tools read.</summary>
    public struct LLRect
    {
        public int mLeft, mTop, mRight, mBottom;

        public LLRect(int left, int top, int right, int bottom)
        {
            mLeft = left;
            mTop = top;
            mRight = right;
            mBottom = bottom;
        }

        public int getWidth() => mRight - mLeft;
        public int getHeight() => mTop - mBottom;
        public int getCenterX() => (mLeft + mRight) / 2;
        public int getCenterY() => (mTop + mBottom) / 2;
    }

    /// <summary>lltoolfocus.cpp LLToolCamera.</summary>
    public sealed class LLToolCamera
    {
        private readonly CameraSystem sys;
        private ICameraHost host => sys.Host;

        public const int SLOP_RANGE = 4;

        // Globals (the camera floater's buttons: CF-CUT(UI), only the defaults matter)
        public bool gCameraBtnZoom = true;
        public bool gCameraBtnOrbit = false;
        public bool gCameraBtnPan = false;

        public int mAccumX;
        public int mAccumY;
        public int mMouseDownX;
        public int mMouseDownY;
        public bool mOutsideSlopX;
        public bool mOutsideSlopY;
        public bool mValidClickPoint;
        public bool mClickPickPending;
        public bool mValidSelection;
        public bool mMouseSteering;
        public int mMouseUpX;
        public int mMouseUpY;
        public uint mMouseUpMask;

        /// <summary>hasMouseCapture(): gFocusMgr's mouse captor is this tool.</summary>
        public bool mHasMouseCapture;

        // static right_hold_mouse_walk (<FS:JL> Mouse movement by Singularity)
        public bool right_hold_mouse_walk;

        public LLToolCamera(CameraSystem system)
        {
            sys = system;
        }

        public bool hasMouseCapture() => mHasMouseCapture;

        public bool mouseSteerMode() => mMouseSteering;

        /// <summary>LLTool::setMouseCapture via gFocusMgr: losing the capture calls onMouseCaptureLost().</summary>
        public void setMouseCapture(bool b)
        {
            if (b)
            {
                mHasMouseCapture = true;
            }
            else if (mHasMouseCapture)
            {
                mHasMouseCapture = false;
                onMouseCaptureLost();
            }
        }

        // CF-CUT(TOOLS): handleSelect() (the build floater's status text)
        // CF-CUT(UI): handleDeselect() (hiding menus and validating the selection when a modifier is held: library)

        public bool handleMouseDown(int x, int y, uint mask)
        {
            // Ensure a mouseup
            setMouseCapture(true);

            // call the base class to propogate info to sim
            host.ToolHandleMouseDown(x, y, mask);

            mAccumX = 0;
            mAccumY = 0;

            mOutsideSlopX = false;
            mOutsideSlopY = false;

            mValidClickPoint = false;

            // Sometimes Windows issues down and up events near simultaneously
            // without giving async pick a chance to trigged
            // Ex: mouse from numlock emulation
            mClickPickPending = true;

            // If mouse capture gets ripped away, claim we moused up
            // at the point we moused down. JC
            mMouseUpX = x;
            mMouseUpY = y;
            mMouseUpMask = mask;

            host.HideCursor();

            // gViewerWindow->pickAsync(x, y, mask, pickCallback, transparent false, rigged false, unselectable true):
            // the library picks with this frame's camera and its one answer goes to pickCallback()
            host.PickAsync(x, y, mask);

            return true;
        }

        /// <summary>pickCallback(pick_info): the focus pick's result (cf_camera_pick's answer, CF_EVENT_CAMERA_PICK).</summary>
        public void pickCallback(in CameraPickInfo pick_info)
        {
            if (!mClickPickPending)
            {
                return;
            }
            mClickPickPending = false;

            mMouseDownX = pick_info.mMousePtX;
            mMouseDownY = pick_info.mMousePtY;

            host.MoveCursorToCenter();

            // Potentially recenter if click outside rectangle
            ulong hit_obj = pick_info.mObjectID != 0 && host.ObjectFind(pick_info.mObjectID) ? pick_info.mObjectID : 0;

            // Check for hit the sky, or some other invalid point
            if (hit_obj == 0 && pick_info.mPosGlobal.isExactlyZero())
            {
                mValidClickPoint = false;
                return;
            }

            // check for hud attachments
            if (hit_obj != 0 && host.ObjectIsHUDAttachment(hit_obj))
            {
                if (!host.IsHudSelection)
                {
                    mValidClickPoint = false;
                    return;
                }
            }

            LLAgentCamera gAgentCamera = sys.gAgentCamera;
            if (ECameraMode.CAMERA_MODE_CUSTOMIZE_AVATAR == gAgentCamera.getCameraMode())
            {
                bool good_customize_avatar_hit = false;
                if (hit_obj != 0)
                {
                    if (host.IsAgentAvatarValid && (hit_obj == host.AgentAvatarId))
                    {
                        // It's you
                        good_customize_avatar_hit = true;
                    }
                    else if (host.ObjectIsAttachment(hit_obj) && host.ObjectPermYouOwner(hit_obj))
                    {
                        // It's an attachment that you're wearing
                        good_customize_avatar_hit = true;
                    }
                }

                if (!good_customize_avatar_hit)
                {
                    mValidClickPoint = false;
                    return;
                }

                // CF-CUT(UI): gMorphView->setCameraDrivenByKeys(false)
            }
            //RN: check to see if this is mouse-driving as opposed to ALT-zoom or Focus tool
            else if ((pick_info.mKeyMask & CameraConst.MASK_ALT) != 0 ||
                    host.CurrentToolIsCamera)
            {
                if (hit_obj != 0)
                {
                    // ...clicked on a world object, so focus at its position
                    if (!host.ObjectIsHUDAttachment(hit_obj))
                    {
                        gAgentCamera.setFocusOnAvatar(false, CameraConst.ANIMATE);
                        gAgentCamera.setFocusGlobal(pick_info);
                    }
                }
                else if (!pick_info.mPosGlobal.isExactlyZero())
                {
                    // Hit the ground
                    gAgentCamera.setFocusOnAvatar(false, CameraConst.ANIMATE);
                    gAgentCamera.setFocusGlobal(pick_info);
                }

                bool zoom_tool = gCameraBtnZoom && host.BaseToolIsCamera;
                if ((pick_info.mKeyMask & CameraConst.MASK_ALT) == 0 &&
                    // CF-CUT(UI): !LLFloaterCamera::inFreeCameraMode() (never here)
                    !zoom_tool &&
                    gAgentCamera.cameraThirdPerson() &&
                    host.LeftMouseDown &&
                    !host.FreezeTime &&
                    (hit_obj == host.AgentAvatarId ||
                     (hit_obj != 0 && host.ObjectIsAttachment(hit_obj) && host.ObjectIsSelfAttachment(hit_obj))))
                {
                    mMouseSteering = true;
                }
            }

            mValidClickPoint = true;

            if (ECameraMode.CAMERA_MODE_CUSTOMIZE_AVATAR == gAgentCamera.getCameraMode())
            {
                gAgentCamera.setFocusOnAvatar(false, false);

                LLVector3d cam_pos = gAgentCamera.getCameraPositionGlobal();

                gAgentCamera.setCameraPosAndFocusGlobal(cam_pos, pick_info.mPosGlobal, pick_info.mObjectID);
            }
        }

        // "Let go" of the mouse, for example on mouse up or when
        // we lose mouse capture.  This ensures that cursor becomes visible
        // if a modal dialog pops up during Alt-Zoom. JC
        public void releaseMouse()
        {
            // Need to tell the sim that the mouse button is up, since this
            // tool is no longer working and cursor is visible (despite actual
            // mouse button status).
            host.ToolHandleMouseUp(mMouseUpX, mMouseUpY, mMouseUpMask);

            host.ShowCursor();

            //for the situation when left click was performed on the Agent
            // CF-CUT(UI): if (!LLFloaterCamera::inFreeCameraMode()) (never here)
            host.ClearTransientTool();

            mMouseSteering = false;
            mValidClickPoint = false;
            mOutsideSlopX = false;
            mOutsideSlopY = false;
        }

        public bool handleMouseUp(int x, int y, uint mask)
        {
            // Claim that we're mousing up somewhere
            mMouseUpX = x;
            mMouseUpY = y;
            mMouseUpMask = mask;

            if (hasMouseCapture())
            {
                // Do not move camera if we haven't gotten a pick
                if (!mClickPickPending)
                {
                    if (mValidClickPoint)
                    {
                        if (ECameraMode.CAMERA_MODE_CUSTOMIZE_AVATAR == sys.gAgentCamera.getCameraMode())
                        {
                            // CF-PORT-NEXT(APPEARANCE): the cursor back over the avatar's focus point
                        }
                        else if (mMouseSteering)
                        {
                            host.SetMousePositionScreen(mMouseDownX, mMouseDownY);
                        }
                        else
                        {
                            host.MoveCursorToCenter();
                        }
                    }
                    else
                    {
                        // not a valid zoomable object
                        host.SetMousePositionScreen(mMouseDownX, mMouseDownY);
                    }
                }

                // calls releaseMouse() internally
                setMouseCapture(false);
            }
            else
            {
                releaseMouse();
            }

            return true;
        }

        /// <summary>handleHover(x, y, mask): dx/dy are gViewerWindow->getCurrentMouseDX/DY() (CameraSystem's input).</summary>
        public bool handleHover(int x, int y, uint mask)
        {
            //<FS:JL> Mouse movement by Singularity
            if (right_hold_mouse_walk)
            {
                host.AgentPushForward(EKeystate.KEYSTATE_LEVEL);
            }
            //</FS:JL>

            int dx = sys.mCurrentMouseDX;
            int dy = sys.mCurrentMouseDY;
            LLAgentCamera gAgentCamera = sys.gAgentCamera;

            if (hasMouseCapture() && mValidClickPoint)
            {
                mAccumX += Math.Abs(dx);
                mAccumY += Math.Abs(dy);

                if (mAccumX >= SLOP_RANGE)
                {
                    mOutsideSlopX = true;
                }

                if (mAccumY >= SLOP_RANGE)
                {
                    mOutsideSlopY = true;
                }
            }

            if (mOutsideSlopX || mOutsideSlopY)
            {
                if (!mValidClickPoint)
                {
                    host.SetCursor(ECursorType.UI_CURSOR_NO);
                    host.ShowCursor();
                    return true;
                }

                if (gCameraBtnOrbit ||
                    mask == CameraConst.MASK_ORBIT ||
                    mask == (CameraConst.MASK_ALT | CameraConst.MASK_ORBIT))
                {
                    // Orbit tool
                    if (hasMouseCapture())
                    {
                        float RADIANS_PER_PIXEL = 360.0f * LLMathConst.DEG_TO_RAD / host.WorldViewRectScaled.getWidth();

                        if (dx != 0)
                        {
                            gAgentCamera.cameraOrbitAround(-dx * RADIANS_PER_PIXEL);
                        }

                        if (dy != 0)
                        {
                            gAgentCamera.cameraOrbitOver(-dy * RADIANS_PER_PIXEL);
                        }

                        host.MoveCursorToCenter();
                    }
                }
                else if (gCameraBtnPan ||
                         mask == CameraConst.MASK_PAN ||
                         mask == (CameraConst.MASK_PAN | CameraConst.MASK_ALT))
                {
                    // Pan tool
                    if (hasMouseCapture())
                    {
                        LLVector3d camera_to_focus = gAgentCamera.getCameraPositionGlobal();
                        camera_to_focus -= gAgentCamera.getFocusGlobal();
                        float dist = (float)camera_to_focus.normalize();

                        // Fudge factor for pan
                        float meters_per_pixel = 3.0f * dist / host.WorldViewRectScaled.getWidth();

                        if (dx != 0)
                        {
                            gAgentCamera.cameraPanLeft(dx * meters_per_pixel);
                        }

                        if (dy != 0)
                        {
                            gAgentCamera.cameraPanUp(-dy * meters_per_pixel);
                        }

                        host.MoveCursorToCenter();
                    }
                }
                else if (gCameraBtnZoom)
                {
                    // Zoom tool
                    if (hasMouseCapture())
                    {
                        float RADIANS_PER_PIXEL = 360.0f * LLMathConst.DEG_TO_RAD / host.WorldViewRectScaled.getWidth();

                        if (dx != 0)
                        {
                            gAgentCamera.cameraOrbitAround(-dx * RADIANS_PER_PIXEL);
                        }

                        const float IN_FACTOR = 0.99f;

                        if (dy != 0 && mOutsideSlopY)
                        {
                            if (mMouseSteering)
                            {
                                gAgentCamera.cameraOrbitOver(-dy * RADIANS_PER_PIXEL);
                            }
                            else
                            {
                                gAgentCamera.cameraZoomIn((float)Math.Pow(IN_FACTOR, dy));
                            }
                        }

                        host.MoveCursorToCenter();
                    }
                }
            }

            if (gCameraBtnOrbit ||
                mask == CameraConst.MASK_ORBIT ||
                mask == (CameraConst.MASK_ALT | CameraConst.MASK_ORBIT))
            {
                host.SetCursor(ECursorType.UI_CURSOR_TOOLCAMERA);
            }
            else if (gCameraBtnPan ||
                     mask == CameraConst.MASK_PAN ||
                     mask == (CameraConst.MASK_PAN | CameraConst.MASK_ALT))
            {
                host.SetCursor(ECursorType.UI_CURSOR_TOOLPAN);
            }
            else
            {
                host.SetCursor(ECursorType.UI_CURSOR_TOOLZOOMIN);
            }

            return true;
        }

        //<FS:JL> Mouse movement by Singularity
        public bool handleRightMouseDown(int x, int y, uint mask)
        {
            if (mMouseSteering)
            {
                host.AgentPushForward(EKeystate.KEYSTATE_DOWN);
                right_hold_mouse_walk = true;
                return true;
            }
            return false;
        }

        public bool handleRightMouseUp(int x, int y, uint mask)
        {
            if (mMouseSteering || right_hold_mouse_walk)
            {
                host.AgentPushForward(EKeystate.KEYSTATE_UP);
                right_hold_mouse_walk = false;
                return true;
            }
            return false;
        }
        //</FS:JL>

        public void onMouseCaptureLost()
        {
            releaseMouse();
            // <FS:Ansariel> Mouse movement by Singularity
            handleRightMouseUp(0, 0, 0);
        }
    }

    /// <summary>lltoolgun.cpp LLToolGun: mouselook's pitch and turn from the mouse.</summary>
    public sealed class LLToolGun
    {
        private readonly CameraSystem sys;
        private ICameraHost host => sys.Host;

        public bool mIsSelected;

        public LLToolGun(CameraSystem system)
        {
            sys = system;
        }

        public void handleSelect()
        {
            // [RLVa:KB] - Checked: 2014-02-24 (RLVa-1.4.10)
            if (host.AppHasFocus)
            {
                // [/RLVa:KB]
                host.HideCursor();
                host.MoveCursorToCenter();
                host.SetMouseClipping(true);
                mIsSelected = true;
            }
        }

        public void handleDeselect()
        {
            host.MoveCursorToCenter();
            host.ShowCursor();
            host.SetMouseClipping(false);
            mIsSelected = false;
        }

        // CF-CUT(LIBRARY): handleMouseDown() (hands the click to LLToolGrab), draw() (the crosshair: UI)

        /// <summary>handleHover(x, y, mask): dx/dy are gViewerWindow->getCurrentMouseDX/DY() (CameraSystem's input).</summary>
        public bool handleHover(int x, int y, uint mask)
        {
            if (sys.gAgentCamera.cameraMouselook() && mIsSelected)
            {
                const float NOMINAL_MOUSE_SENSITIVITY = 0.0025f;

                // <FS:Ansariel> Use faster LLCachedControl
                float mouse_sensitivity = host.MouseSensitivity;
                mouse_sensitivity = LLMathConst.clamp_rescale(mouse_sensitivity, 0.0f, 15.0f, 0.5f, 2.75f) * NOMINAL_MOUSE_SENSITIVITY;

                // ...move the view with the mouse

                // get mouse movement delta
                int dx = -sys.mCurrentMouseDX;
                int dy = -sys.mCurrentMouseDY;

                if (dx != 0 || dy != 0)
                {
                    LLAgent gAgent = sys.gAgent;
                    // ...actually moved off center
                    if (host.InvertMouse)
                    {
                        gAgent.pitch(mouse_sensitivity * -dy);
                    }
                    else
                    {
                        gAgent.pitch(mouse_sensitivity * dy);
                    }
                    LLVector3 skyward = gAgent.getReferenceUpVector();
                    gAgent.rotate(mouse_sensitivity * dx, skyward.X, skyward.Y, skyward.Z);

                    // CF-CUT(LIBRARY): MouseSun / MouseMoon (debug settings that write the sky's sun and moon
                    // directions from the camera's at axis)

                    host.MoveCursorToCenter();
                    host.HideCursor();
                }
            }

            // HACK to avoid assert: error checking system makes sure that the cursor is set during every handleHover.
            host.SetCursor(ECursorType.UI_CURSOR_ARROW);

            return true;
        }
    }

    /// <summary>lltoolpie.cpp LLToolPie's camera steering (click-drag on land or self to turn the agent).</summary>
    public sealed class LLToolPieSteering
    {
        private readonly CameraSystem sys;
        private ICameraHost host => sys.Host;

        public bool mMouseButtonDown;
        public bool mMouseOutsideSlop;
        public int mMouseSteerX = -1;
        public int mMouseSteerY = -1;
        public bool mClockwise;
        /// <summary>mSteerPick.mPosGlobal: the steering pivot.</summary>
        public LLVector3d mSteerPickPosGlobal;

        public LLToolPieSteering(CameraSystem system)
        {
            sys = system;
        }

        public bool inCameraSteerMode() => mMouseButtonDown && mMouseOutsideSlop;

        public void stopCameraSteering()
        {
            mMouseOutsideSlop = false;
        }

        /// <summary>
        /// startCameraSteering(): mPick (the mouse-down pick, the library's) arrives as pick, with whether it was valid
        /// and whether its object is (or is attached to) the agent's own avatar; mouse_down_x/y are mMouseDownX/Y.
        /// </summary>
        public void startCameraSteering(in CameraPickInfo pick, bool pick_is_valid, bool pick_is_self_avatar, int mouse_down_x, int mouse_down_y)
        {
            // CF-CUT(UI): LLFirstUse::notMoving(false)
            mMouseOutsideSlop = true;

            LLAgent gAgent = sys.gAgent;
            LLViewerCamera camera = sys.gViewerCamera;
            if (sys.gAgentCamera.getFocusOnAvatar())
            {
                mSteerPickPosGlobal = pick.mPosGlobal;

                // if clicking on own avatar...
                if (pick_is_self_avatar)
                {
                    // ...project pick point a few meters in front of avatar
                    mSteerPickPosGlobal = gAgent.getPositionGlobal() + new LLVector3d(camera.getAtAxis()) * 3.0;
                }

                if (!pick_is_valid)
                {
                    mSteerPickPosGlobal = gAgent.getPosGlobalFromAgent(
                        camera.getOrigin() + mouseDirectionGlobal(pick.mMousePtX, pick.mMousePtY) * 100.0f);
                }

                // CF-CUT(LIBRARY): setMouseCapture(true) (the pie tool's capture is the input router's)

                mMouseSteerX = mouse_down_x;
                mMouseSteerY = mouse_down_y;
                LLVector3 camera_to_rotation_center = gAgent.getFrameAgent().getOrigin() - camera.getOrigin();
                LLVector3 rotation_center_to_pick = gAgent.getPosAgentFromGlobal(mSteerPickPosGlobal) - gAgent.getFrameAgent().getOrigin();

                mClockwise = LLVector3.Dot(camera_to_rotation_center, rotation_center_to_pick) < 0.0f;
                // the grab point blob (LLHUDEffectBlob) at the pivot: the library's HUD effect
                host.ShowSteerGrabPoint(mSteerPickPosGlobal);
            }
        }

        public void steerCameraWithMouse(int x, int y)
        {
            LLViewerCamera camera = sys.gViewerCamera;
            LLAgent gAgent = sys.gAgent;
            LLCoordFrame rotation_frame = gAgent.getFrameAgent();
            LLVector3 pick_pos = gAgent.getPosAgentFromGlobal(mSteerPickPosGlobal);
            LLVector3 pick_rotation_center = rotation_frame.getOrigin() + LLVector3.parallel_component(pick_pos - rotation_frame.getOrigin(), rotation_frame.getUpAxis());
            const float MIN_ROTATION_RADIUS_FRACTION = 0.2f;
            float min_rotation_radius = MIN_ROTATION_RADIUS_FRACTION * LLVector3.dist_vec(pick_rotation_center, camera.getOrigin());
            float pick_distance_from_rotation_center = LLMathConst.llclamp(LLVector3.dist_vec(pick_pos, pick_rotation_center), min_rotation_radius, LLMathConst.F32_MAX);
            LLVector3 camera_to_rotation_center = pick_rotation_center - camera.getOrigin();
            LLVector3 adjusted_camera_pos = camera.getOrigin() + LLVector3.projected_vec(camera_to_rotation_center, rotation_frame.getUpAxis());
            float camera_distance_from_rotation_center = LLVector3.dist_vec(adjusted_camera_pos, pick_rotation_center);

            LLVector3 mouse_ray = LLVector3.orthogonal_component(mouseDirectionGlobal(x, y), rotation_frame.getUpAxis());
            mouse_ray.normalize();

            LLVector3 old_mouse_ray = LLVector3.orthogonal_component(mouseDirectionGlobal(mMouseSteerX, mMouseSteerY), rotation_frame.getUpAxis());
            old_mouse_ray.normalize();

            float yaw_angle;
            float old_yaw_angle;

            if (intersect_ray_with_sphere(
                    adjusted_camera_pos,
                    mouse_ray,
                    pick_rotation_center,
                    pick_distance_from_rotation_center,
                    false /* FAR_INTERSECTION */,
                    out LLVector3 mouse_on_sphere))
            {
                LLVector3 mouse_sphere_offset = mouse_on_sphere - pick_rotation_center;
                yaw_angle = MathF.Atan2(LLVector3.Dot(mouse_sphere_offset, rotation_frame.getLeftAxis()), LLVector3.Dot(mouse_sphere_offset, rotation_frame.getAtAxis()));
            }
            else
            {
                yaw_angle = LLMathConst.F_PI_BY_TWO + MathF.Asin(pick_distance_from_rotation_center / camera_distance_from_rotation_center);
                if (LLVector3.Dot(mouse_ray, rotation_frame.getLeftAxis()) < 0.0f)
                {
                    yaw_angle *= -1.0f;
                }
            }

            if (intersect_ray_with_sphere(
                    adjusted_camera_pos,
                    old_mouse_ray,
                    pick_rotation_center,
                    pick_distance_from_rotation_center,
                    false /* FAR_INTERSECTION */,
                    out LLVector3 old_mouse_on_sphere))
            {
                LLVector3 mouse_sphere_offset = old_mouse_on_sphere - pick_rotation_center;
                old_yaw_angle = MathF.Atan2(LLVector3.Dot(mouse_sphere_offset, rotation_frame.getLeftAxis()), LLVector3.Dot(mouse_sphere_offset, rotation_frame.getAtAxis()));
            }
            else
            {
                old_yaw_angle = LLMathConst.F_PI_BY_TWO + MathF.Asin(pick_distance_from_rotation_center / camera_distance_from_rotation_center);

                if (LLVector3.Dot(mouse_ray, rotation_frame.getLeftAxis()) < 0.0f)
                {
                    old_yaw_angle *= -1.0f;
                }
            }

            float delta_angle = yaw_angle - old_yaw_angle;

            if (mClockwise)
            {
                gAgent.yaw(delta_angle);
            }
            else
            {
                gAgent.yaw(-delta_angle);
            }

            mMouseSteerX = x;
            mMouseSteerY = y;
        }

        /// <summary>lltoolpie.cpp intersect_ray_with_sphere (near_far: true = NEAR_INTERSECTION).</summary>
        public static bool intersect_ray_with_sphere(LLVector3 ray_pt, LLVector3 ray_dir, LLVector3 sphere_center, float sphere_radius, bool near_intersection, out LLVector3 intersection_pt)
        {
            // do ray/sphere intersection by solving quadratic equation
            LLVector3 sphere_to_ray_start_vec = ray_pt - sphere_center;
            float B = LLVector3.Dot(2.0f * ray_dir, sphere_to_ray_start_vec);
            float C = sphere_to_ray_start_vec.magVecSquared() - (sphere_radius * sphere_radius);

            float discriminant = B * B - 4.0f * C;
            if (discriminant >= 0.0f)
            {   // intersection detected, now find closest one
                float t0 = (-B - MathF.Sqrt(discriminant)) / 2.0f;

                if (t0 > 0.0f && near_intersection)
                {
                    intersection_pt = ray_pt + ray_dir * t0;
                }
                else
                {
                    float t1 = (-B + MathF.Sqrt(discriminant)) / 2.0f;
                    intersection_pt = ray_pt + ray_dir * t1;
                }
                return true;
            }
            // no intersection
            intersection_pt = LLVector3.zero;
            return false;
        }

        /// <summary>llviewerwindow.cpp LLViewerWindow::mouseDirectionGlobal(x, y): the ray through a window point.</summary>
        public LLVector3 mouseDirectionGlobal(int x, int y)
        {
            LLViewerCamera camera = sys.gViewerCamera;
            LLRect rect = host.WorldViewRectScaled;

            // find vertical field of view
            float fov = camera.getView();

            // find world view center in scaled ui coordinates
            float center_x = rect.getCenterX();
            float center_y = rect.getCenterY();

            // calculate pixel distance to screen
            float distance = ((float)rect.getHeight() * 0.5f) / (MathF.Tan(fov / 2.0f));

            // calculate click point relative to middle of screen
            float click_x = x - center_x;
            float click_y = y - center_y;

            // compute mouse vector
            LLVector3 mouse_vector = distance * camera.getAtAxis()
                                     - click_x * camera.getLeftAxis()
                                     + click_y * camera.getUpAxis();

            mouse_vector.normalize();

            return mouse_vector;
        }
    }
}
