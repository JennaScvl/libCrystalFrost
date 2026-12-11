// Part of libcrystalfrost (LGPL 2.1). The camera's per-frame driver: the parts of LLAppViewer::idle()
// (newview/llappviewer.cpp, as libcrystalfrost's Session::Impl::idle() runs them) that move the agent's facing and the
// camera, in Firestorm's order, on the renderer's frames:
//   LLSmoothInterpolation::updateInterpolants(), gFrameDTClamped / gFPSClamped
//   gViewerWindow->updateUI() -> handlePerFrameHover() -> the active tool's handleHover()
//   gAgent.updateAgentPosition(gFrameDTClamped, yaw, mouse)   (yaw / pitch keys, the autopilot's yaw)
//   gAgentCamera.updateCamera()
//   display_update_camera() (llviewerdisplay.cpp: the far clip)
// Input events that Firestorm handles before idle() (window messages: buttons, scroll wheel; scanKeyboard(): the
// key levels through LLAgent.moveYaw / movePitch and LLAgentCamera's set*Key) are the caller's, before Step().

namespace CrystalFrost.Runtime.Camera
{
    /// <summary>Which tool's handleHover() LLViewerWindow::handlePerFrameHover() reaches this frame.</summary>
    public enum CameraHoverTool
    {
        None,       // another tool (the library's): no camera hover
        Camera,     // LLToolCamera (alt-zoom / orbit / pan, the camera toolset, mouse steering on self)
        Gun,        // LLToolGun (mouselook)
        PieSteer,   // LLToolPie while inCameraSteerMode(): steerCameraWithMouse(x, y)
    }

    /// <summary>One frame's mouse input as LLViewerWindow holds it, plus the autopilot's turn.</summary>
    public struct CameraFrameInput
    {
        public CameraHoverTool HoverTool;
        public int MouseX;          // getCurrentMouse() (scaled UI coordinates, origin bottom-left)
        public int MouseY;
        public int MouseDX;         // getCurrentMouseDX()
        public int MouseDY;         // getCurrentMouseDY()
        public uint Mask;           // gKeyboard->currentMask(true)
        public float AutoPilotYaw;  // LLAgent::autoPilot(&yaw): radians this frame (the library's autopilot)
    }

    /// <summary>The camera pose after Step(): LLViewerCamera's frame, view and clip planes.</summary>
    public struct CameraPose
    {
        public LLVector3 Origin;    // agent frame
        public LLVector3 At;        // mXAxis
        public LLVector3 Left;      // mYAxis
        public LLVector3 Up;        // mZAxis
        public float VerticalFov;   // radians (getView(): the default FOV / (1 + FOV zoom))
        public float Near;
        public float Far;
        public ECameraMode Mode;
        public bool ShowAvatar;
    }

    public sealed class CameraSystem
    {
        public readonly ICameraHost Host;

        // Firestorm's globals and singletons, by their Firestorm names
        public readonly LLSmoothInterpolation gSmoothInterpolation = new LLSmoothInterpolation();
        public readonly LLAgent gAgent;
        public readonly LLAgentCamera gAgentCamera;
        public readonly LLViewerCamera gViewerCamera;        // LLViewerCamera::getInstance()
        public readonly LLFollowCamMgr gFollowCamMgr = new LLFollowCamMgr();
        public readonly LLToolCamera gToolCamera;            // LLToolCamera::getInstance()
        public readonly LLToolGun gToolGun;                  // the mouselook toolset's gun tool
        public readonly LLToolPieSteering gToolPieSteering;  // LLToolPie's camera steering

        /// <summary>LLFrameTimer::getFrameTimeSeconds() of the current frame (the timers' clock).</summary>
        public double gFrameTimeSeconds;
        /// <summary>gFrameDTClamped.</summary>
        public float gFrameDTClamped;
        /// <summary>gFPSClamped ("Pretend we start at target rate").</summary>
        public float gFPSClamped = 10.0f;
        /// <summary>gViewerWindow->getCurrentMouseDX() / DY() of the current frame.</summary>
        public int mCurrentMouseDX;
        public int mCurrentMouseDY;

        public CameraSystem(ICameraHost host)
        {
            Host = host;
            gViewerCamera = new LLViewerCamera(this);
            gAgent = new LLAgent(this);
            gAgentCamera = new LLAgentCamera(this);
            gToolCamera = new LLToolCamera(this);
            gToolGun = new LLToolGun(this);
            gToolPieSteering = new LLToolPieSteering(this);
        }

        /// <summary>
        /// One render frame. frame_time_seconds: the frame's time (LLFrameTimer's frame time, which the camera
        /// animation timer reads); frame_delta_seconds: since the previous frame (LLSmoothInterpolation's sTimeDelta and
        /// idle()'s dt_raw).
        /// </summary>
        public void Step(double frame_time_seconds, float frame_delta_seconds, in CameraFrameInput input)
        {
            // Update frame timers
            gFrameTimeSeconds = frame_time_seconds;
            gSmoothInterpolation.updateInterpolants(frame_delta_seconds);
            float dt_raw = frame_delta_seconds;

            // Cap out-of-control frame times
            const float MIN_FRAME_RATE = 1.0f;
            const float MAX_FRAME_RATE = 200.0f;
            float frame_rate_clamped = dt_raw > 0.0f ? 1.0f / dt_raw : MAX_FRAME_RATE;
            frame_rate_clamped = LLMathConst.llclamp(frame_rate_clamped, MIN_FRAME_RATE, MAX_FRAME_RATE);
            gFrameDTClamped = 1.0f / frame_rate_clamped;
            // Global frame timer
            // Smoothly weight toward current frame
            gFPSClamped = (frame_rate_clamped + (4.0f * gFPSClamped)) / 5.0f;

            // CF-CUT(LIBRARY): the RotateRight debug setting's moveYaw(-1) (the caller's input)

            if (Host.IsDisconnected || Host.TeleportDisplay)
            {
                // idle() returns before the agent and camera movement
                return;
            }

            // gViewerWindow->updateUI(): handlePerFrameHover() -> the tool's handleHover()
            mCurrentMouseDX = input.MouseDX;
            mCurrentMouseDY = input.MouseDY;
            switch (input.HoverTool)
            {
                case CameraHoverTool.Camera:
                    gToolCamera.handleHover(input.MouseX, input.MouseY, input.Mask);
                    break;
                case CameraHoverTool.Gun:
                    gToolGun.handleHover(input.MouseX, input.MouseY, input.Mask);
                    break;
                case CameraHoverTool.PieSteer:
                    if (gToolPieSteering.inCameraSteerMode())
                    {
                        gToolPieSteering.steerCameraWithMouse(input.MouseX, input.MouseY);
                        Host.SetCursor(ECursorType.UI_CURSOR_TOOLGRAB);
                    }
                    break;
            }

            // Agent and camera movement
            gAgent.updateAgentPosition(gFrameDTClamped, input.AutoPilotYaw, input.MouseX, input.MouseY);

            // CF-CUT(JOYSTICK): LLViewerJoystick::moveFlycam(); CF-CUT(MISC): gAgentPilot's camera
            gAgentCamera.updateCamera();

            // llviewerdisplay.cpp display() -> display_update_camera()
            gViewerCamera.display_update_camera();
        }

        public CameraPose GetPose()
        {
            LLViewerCamera c = gViewerCamera;
            return new CameraPose
            {
                Origin = c.getOrigin(),
                At = c.getAtAxis(),
                Left = c.getLeftAxis(),
                Up = c.getUpAxis(),
                VerticalFov = c.getView(),
                Near = c.getNear(),
                Far = c.getFar(),
                Mode = gAgentCamera.getCameraMode(),
                ShowAvatar = gAgent.mShowAvatar,
            };
        }
    }
}
