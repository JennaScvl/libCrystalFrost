// Part of libcrystalfrost (LGPL 2.1). The renderer camera (cf_set_camera_control(2)) in one place: the camera port
// (CameraSystem) on a MirroredCameraHost, the camera key actions (LLViewerInput) and the mouse routing to the camera
// tools that Firestorm's LLViewerWindow / LLToolMgr do (llviewerwindow.cpp handleAnyMouseClick / handleScrollWheel,
// lltoolmgr.cpp getCurrentTool, lltool.cpp getOverrideTool, the mouselook toolset's LLToolGun selection), in Firestorm's
// frame order: window events (buttons, wheel), scanKeyboard(), then idle()'s hover / agent / camera update (Step).
// The renderer feeds raw input and draws GetPose(); Export() is what it sends back with cf_set_camera_state().

using System;
using CrystalFrost.Runtime.Motion;

namespace CrystalFrost.Runtime.Camera
{
    /// <summary>One renderer frame's raw mouse input. Positions are window pixels, origin bottom-left (GL).</summary>
    public struct RendererMouseInput
    {
        public int X;                   // pointer position (window pixels)
        public int Y;
        public int DeltaX;              // pointer motion since the last frame (window pixels; also while the cursor is locked)
        public int DeltaY;
        public bool LeftDown;           // held now
        public bool LeftPressed;        // went down / up this frame
        public bool LeftReleased;
        public bool RightPressed;
        public bool RightReleased;
        public int WheelClicks;         // LLWindow scroll clicks (positive = towards the user)
        public bool PointerOverUi;      // a view of the library's UI (or its mouse captor) has the mouse
    }

    public sealed class RendererCameraSession
    {
        public readonly MirroredCameraHost Host = new MirroredCameraHost();
        public readonly CameraSystem System;
        public readonly LLViewerInput Input;

        private float mScaleX = 1f;
        private float mScaleY = 1f;
        private bool mLibrarySteer;   // the last frame's CF_CAMERA_WORLD_MOUSE_STEER (the library's LLToolCamera)

        private readonly MotionSimulation mMotion;
        private bool mHasLibraryState;
        private uint mAdoptedSerial;
        private CfCameraState mLastSent;   // the camera as the library has it: what was sent, plus what was adopted
        private bool mHasSent;
        private uint mSerial;
        private float mCameraAngle = -1f;
        private float mNearPlane = -1f;

        /// <param name="motion">The render-clock motion the host reads poses from (it also gets the agent's facing for
        /// the self avatar's orientation); null without one.</param>
        public RendererCameraSession(MotionSimulation motion)
        {
            mMotion = motion;
            System = new CameraSystem(Host);
            Host.Attach(System, motion);
            Input = new LLViewerInput(System, Host);
            Host.Pick = OnPick;
        }

        /// <summary>
        /// LLToolCamera's focus pick (pickAsync): x, y in scaled UI coordinates (origin bottom-left) and the mask. The
        /// renderer sends it with this frame's LLViewerCamera (cf_camera_pick) and hands the one answer to
        /// System.gToolCamera.pickCallback().
        /// </summary>
        public Action<int, int, uint> PickScaled;

        // ---- library events -------------------------------------------------------------------------------------------

        /// <summary>CF_EVENT_CAMERA_WORLD.</summary>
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
                // LLAgentCamera::init() once the settings it reads are known (the library's state then overrides it)
                cam.init();
            }
            // the CameraAngle setting's listener (LLViewerCamera::setDefaultFOV), with RLVa's clamp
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

        /// <summary>CF_EVENT_CAMERA_STATE: adopts the fields the library changed.</summary>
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
            // acknowledged with the next state (adopted_serial): until then the library keeps its values of these fields
            mAdoptedSerial = state->Serial;

            // The library has what it changed: those fields are not the renderer's changes (no echo). The first state
            // (the library's whole camera) is the baseline everything after it is compared with.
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

        /// <summary>CF_EVENT_FOLLOW_CAM.</summary>
        public unsafe bool OnFollowCam(byte* data, int size) => LLFollowCamMirror.Apply(System.gFollowCamMgr, data, size);

        /// <summary>CF_EVENT_KEY_BINDINGS.</summary>
        public bool OnKeyBindings(string json) => Input.setBindingsJson(json);

        /// <summary>The session ended: the camera starts over (a new one is mirrored at the next login).</summary>
        public void Reset()
        {
            mHasSent = false;
            mHasLibraryState = false;
            mAdoptedSerial = 0;
            mCameraAngle = -1f;
            mNearPlane = -1f;
        }

        // ---- window ----------------------------------------------------------------------------------------------------

        /// <summary>
        /// LLViewerWindow::reshape (the camera's aspect and view height) and the display scale (window pixels per scaled
        /// UI unit, the library's UI draw state "scale").
        /// </summary>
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
            // CF-DEVIATION: the world view is the whole window (Firestorm's can be narrowed by docked side panels)
            Host.WorldRect = new LLRect(0, h, w, 0);
            Host.Aspect = (float)width_pixels / height_pixels;
            System.gViewerCamera.setAspect(Host.Aspect);
            System.gViewerCamera.setViewHeightInPixels(height_pixels);
        }

        private int ScaledX(int pixels) => (int)Math.Round(pixels / mScaleX);
        private int ScaledY(int pixels) => (int)Math.Round(pixels / mScaleY);

        private void OnPick(int x, int y, uint mask) => PickScaled?.Invoke(x, y, mask);

        // ---- keys ------------------------------------------------------------------------------------------------------

        public void KeyDown(string key_name, double now) => Input.handleTranslatedKeyDown(key_name, now);
        public void KeyUp(string key_name) => Input.handleTranslatedKeyUp(key_name);

        // ---- the frame -------------------------------------------------------------------------------------------------

        /// <summary>
        /// One renderer frame: the window's mouse events, scanKeyboard() (the keys given since the last frame through
        /// KeyDown / KeyUp), then the hover, agent and camera update. keyboard_captured: the library's UI has keyboard
        /// focus (mKeyHandledByUI; CF_CAMERA_WORLD_KEYBOARD_FOCUS is checked here too).
        /// </summary>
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

            // the mouselook toolset (gMouselookToolset's LLToolCompGun -> LLToolGun) is selected with the mouselook mode
            bool want_gun = cam.getCameraMode() == ECameraMode.CAMERA_MODE_MOUSELOOK;
            if (want_gun && !gun.mIsSelected)
            {
                gun.handleSelect();
            }
            else if (!want_gun && gun.mIsSelected)
            {
                gun.handleDeselect();
            }

            // ---- window events: buttons and the wheel (LLViewerWindow::handleAnyMouseClick / handleScrollWheel)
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
            // lltoolpie.cpp handleLeftClickPick() on the own avatar: setTransientTool(LLToolCamera), hideCursor(),
            // setMouseCapture(true), pickCallback(mPick). The pie tool and its pick are the library's, which leaves its
            // LLToolCamera in mouse-steer mode (CF_CAMERA_WORLD_MOUSE_STEER); the renderer's tool takes the drag from
            // there, so its hover orbits the camera and yaws / pitches the agent (cameraOrbitAround / Over).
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

            // ---- scanKeyboard(): only while the window is active, not while a UI control takes the keys
            bool keys = app_has_focus && !keyboard_captured && !Host.WorldFlag(CameraWorldFlags.KeyboardFocus);
            Input.scanKeyboard(now, mask, keys);

            // ---- idle()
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
                // CF-DEVIATION: the library's autopilot sends its turn rate; this frame's turn is rate x frame time
                AutoPilotYaw = Host.World.AutopilotYawRate * dt_clamped,
            };
            System.Step(now, frame_delta, input);

            // the self avatar's orientation (render-clock motion) follows the facing drawn, not the library's copy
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

        /// <summary>
        /// LLToolMgr::getCurrentTool() as far as the camera is concerned: the mouselook gun; LLToolCamera while it holds
        /// the mouse (the transient tool); LLTool::getOverrideTool(mask): with EnableAltZoom, ALT over the world gives
        /// LLToolCamera. LLToolPie's click on the own avatar reaches it through the library's mouse-steer flag (Frame).
        /// </summary>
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

        /// <summary>
        /// The camera is the library's mirrored one: its world and a first state (the library sends its whole camera when
        /// the renderer takes it) have arrived. Before that nothing is drawn from it or sent back, so the library's camera
        /// and agent facing are not overwritten by defaults.
        /// </summary>
        public bool IsLive => Host.HasWorld && mHasLibraryState && System.gAgentCamera.isInitialized();

        // ---- back to the library ----------------------------------------------------------------------------------------

        /// <summary>
        /// The camera's state when something must go to the library (else false): Changed holds every field the
        /// renderer's camera changed since the library last had it (its own changes adopted here are not), control_flags
        /// the AGENT_CONTROL_* bits set since the last state, the CF_CAMERA_RESET_VIEW* requests in flags, adopted_serial
        /// the newest CF_EVENT_CAMERA_STATE adopted; Serial counts the states sent. Call after Frame; send it with
        /// cf_set_camera_state.
        /// </summary>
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
