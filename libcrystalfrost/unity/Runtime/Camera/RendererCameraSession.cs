// Part of libcrystalfrost (LGPL 2.1). The renderer camera (cf_set_camera_control(2)) in one place: the camera port

using System;
using CrystalFrost.Runtime.Motion;

namespace CrystalFrost.Runtime.Camera
{
    public struct RendererMouseInput
    {
        public int X;
        public int Y;
        public int DeltaX;
        public int DeltaY;
        public bool LeftDown;
        public bool LeftPressed;
        public bool LeftReleased;
        public bool RightPressed;
        public bool RightReleased;
        public int WheelClicks;
        public bool PointerOverUi;
    }

    public sealed class RendererCameraSession
    {
        public readonly MirroredCameraHost Host = new MirroredCameraHost();
        public readonly CameraSystem System;
        public readonly LLViewerInput Input;

        private float mScaleX = 1f;
        private float mScaleY = 1f;
        private bool mLibrarySteer;

        private readonly MotionSimulation mMotion;
        private bool mHasLibraryState;
        private uint mAdoptedSerial;
        private CfCameraState mLastSent;
        private bool mHasSent;
        private uint mSerial;
        private float mCameraAngle = -1f;
        private float mNearPlane = -1f;

        public RendererCameraSession(MotionSimulation motion)
        {
            mMotion = motion;
            System = new CameraSystem(Host);
            Host.Attach(System, motion);
            Input = new LLViewerInput(System, Host);
            Host.Pick = OnPick;
        }

        public Action<int, int, uint> PickScaled;


        public unsafe bool OnCameraWorld(byte* data, int size, double now)
        {
            if (!Host.ApplyWorld(data, size, now))
            {
                return false;
            }
            ref readonly CfCameraWorld world = ref Host.World;
            LLAgentCamera cam = System.gAgentCamera;
            if (!cam.isInitialized())
            {
                cam.init();
            }
            if (world.CameraAngle > 0f && world.CameraAngle != mCameraAngle)
            {
                mCameraAngle = world.CameraAngle;
                System.gViewerCamera.setDefaultFOV(world.CameraAngle);
            }
            if (world.NearPlane > 0f && world.NearPlane != mNearPlane)
            {
                mNearPlane = world.NearPlane;
                System.gViewerCamera.setNear(world.NearPlane);
            }
            return true;
        }

        public unsafe bool OnCameraState(byte* data, int size)
        {
            if (size < CfCameraState.Size)
            {
                return false;
            }
            var state = (CfCameraState*)data;
            ulong changed = state->Changed;
            CameraStateMarshal.Adopt(System, *state, changed);
            mHasLibraryState = true;
            mAdoptedSerial = state->Serial;

            CfCameraState current = default;
            CameraStateMarshal.Export(System, ref current);
            if (!mHasSent)
            {
                mLastSent = current;
                mHasSent = true;
            }
            else
            {
                CameraStateMarshal.CopyFields(ref mLastSent, current, changed);
            }

            return true;
        }

        public unsafe bool OnFollowCam(byte* data, int size) => LLFollowCamMirror.Apply(System.gFollowCamMgr, data, size);

        public bool OnKeyBindings(string json) => Input.setBindingsJson(json);

        public void Reset()
        {
            mHasSent = false;
            mHasLibraryState = false;
            mAdoptedSerial = 0;
            mCameraAngle = -1f;
            mNearPlane = -1f;
        }


        public void SetWindow(int width_pixels, int height_pixels, float scale_x, float scale_y)
        {
            if (width_pixels <= 0 || height_pixels <= 0)
            {
                return;
            }
            mScaleX = scale_x > 0f ? scale_x : 1f;
            mScaleY = scale_y > 0f ? scale_y : 1f;
            int w = (int)Math.Round(width_pixels / mScaleX);
            int h = (int)Math.Round(height_pixels / mScaleY);
            Host.WorldRect = new LLRect(0, h, w, 0);
            Host.Aspect = (float)width_pixels / height_pixels;
            System.gViewerCamera.setAspect(Host.Aspect);
            System.gViewerCamera.setViewHeightInPixels(height_pixels);
        }

        private int ScaledX(int pixels) => (int)Math.Round(pixels / mScaleX);
        private int ScaledY(int pixels) => (int)Math.Round(pixels / mScaleY);

        private void OnPick(int x, int y, uint mask) => PickScaled?.Invoke(x, y, mask);


        public void KeyDown(string key_name, double now) => Input.handleTranslatedKeyDown(key_name, now);
        public void KeyUp(string key_name) => Input.handleTranslatedKeyUp(key_name);


        public void Frame(double now, float frame_delta, uint mask, bool app_has_focus, bool keyboard_captured,
                          in RendererMouseInput mouse)
        {
            LLAgentCamera cam = System.gAgentCamera;
            LLToolCamera tool = System.gToolCamera;
            LLToolGun gun = System.gToolGun;

            Host.BeginFrame();
            Host.Mask = mask;
            Host.LeftMouseIsDown = mouse.LeftDown;
            Host.HasAppFocus = app_has_focus;

            bool want_gun = cam.getCameraMode() == ECameraMode.CAMERA_MODE_MOUSELOOK;
            if (want_gun && !gun.mIsSelected)
            {
                gun.handleSelect();
            }
            else if (!want_gun && gun.mIsSelected)
            {
                gun.handleDeselect();
            }

            int x = ScaledX(mouse.X);
            int y = ScaledY(mouse.Y);
            CameraHoverTool current = CurrentTool(mask, mouse.PointerOverUi);
            Host.CameraToolIsCurrent = current == CameraHoverTool.Camera;
            if (current == CameraHoverTool.Camera)
            {
                if (mouse.LeftPressed && !mouse.PointerOverUi && !tool.hasMouseCapture())
                {
                    tool.handleMouseDown(x, y, mask);
                }
                if (mouse.RightPressed)
                {
                    tool.handleRightMouseDown(x, y, mask);
                }
                if (mouse.RightReleased)
                {
                    tool.handleRightMouseUp(x, y, mask);
                }
            }
            bool library_steer = Host.MouseSteerMode;
            if (library_steer && !mLibrarySteer && mouse.LeftDown && !tool.hasMouseCapture() &&
                cam.cameraThirdPerson())
            {
                tool.setMouseCapture(true);
                tool.mClickPickPending = false;
                tool.mValidClickPoint = true;
                tool.mMouseSteering = true;
                tool.mAccumX = 0;
                tool.mAccumY = 0;
                tool.mOutsideSlopX = false;
                tool.mOutsideSlopY = false;
                tool.mMouseDownX = x;
                tool.mMouseDownY = y;
                tool.mMouseUpX = x;
                tool.mMouseUpY = y;
                tool.mMouseUpMask = mask;
                Host.HideCursor();
                Host.MoveCursorToCenter();
                current = CameraHoverTool.Camera;
                Host.CameraToolIsCurrent = true;
            }
            mLibrarySteer = library_steer;
            if (mouse.LeftReleased && tool.hasMouseCapture())
            {
                tool.handleMouseUp(x, y, mask);
            }
            if (mouse.WheelClicks != 0 && !mouse.PointerOverUi && cam.isInitialized())
            {
                cam.handleScrollWheel(mouse.WheelClicks);
            }

            bool keys = app_has_focus && !keyboard_captured && !Host.WorldFlag(CameraWorldFlags.KeyboardFocus);
            Input.scanKeyboard(now, mask, keys);

            current = CurrentTool(mask, mouse.PointerOverUi);
            Host.CameraToolIsCurrent = current == CameraHoverTool.Camera;
            float dt_clamped = Math.Min(Math.Max(frame_delta, 0f), 1.0f);
            var input = new CameraFrameInput
            {
                HoverTool = current,
                MouseX = x,
                MouseY = y,
                MouseDX = mouse.DeltaX,
                MouseDY = mouse.DeltaY,
                Mask = mask,
                AutoPilotYaw = Host.World.AutopilotYawRate * dt_clamped,
            };
            System.Step(now, frame_delta, input);

            MotionSimulationFacing();
        }

        private void MotionSimulationFacing()
        {
            if (mMotion == null)
            {
                return;
            }
            mMotion.SelfFacingOverride = IsLive;
            if (!IsLive)
            {
                return;
            }
            mMotion.SelfAgentAt = System.gAgent.getAtAxis();
            mMotion.SelfAgentUp = System.gAgent.getReferenceUpVector();
            mMotion.SelfCameraAt = System.gViewerCamera.getAtAxis();
        }

        private CameraHoverTool CurrentTool(uint mask, bool pointer_over_ui)
        {
            if (System.gToolGun.mIsSelected && System.gAgentCamera.cameraMouselook())
            {
                return CameraHoverTool.Gun;
            }
            if (System.gToolCamera.hasMouseCapture())
            {
                return CameraHoverTool.Camera;
            }
            if (Host.EnableAltZoom && (mask & CameraConst.MASK_ALT) != 0 && !pointer_over_ui &&
                !System.gAgentCamera.cameraMouselook())
            {
                return CameraHoverTool.Camera;
            }
            return CameraHoverTool.None;
        }

        public CameraPose GetPose() => System.GetPose();

        public bool IsLive => Host.HasWorld && mHasLibraryState && System.gAgentCamera.isInitialized();


        public bool TryExport(out CfCameraState state)
        {
            state = default;
            if (!IsLive)
            {
                return false;
            }
            CameraStateMarshal.Export(System, ref state);
            ulong changed = CameraStateMarshal.Diff(state, mLastSent) & ~CameraStateMarshal.Bit(CameraField.Pick);
            if (changed == 0 && !Host.HasPendingRequests && mAdoptedSerial == mLastSent.AdoptedSerial)
            {
                return false;
            }
            state.Changed = changed;
            state.AdoptedSerial = mAdoptedSerial;
            state.ControlFlags = Host.TakeControlFlags();
            state.Flags |= Host.TakeRequestFlags();
            state.Serial = ++mSerial;
            mLastSent = state;
            mLastSent.Flags &= CameraStateFlags.FieldMask;
            return true;
        }
    }
}
