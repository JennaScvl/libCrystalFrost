// Part of libcrystalfrost (LGPL 2.1). The camera's per-frame driver: the parts of LLAppViewer::idle()

namespace CrystalFrost.Runtime.Camera
{
    public enum CameraHoverTool
    {
        None,
        Camera,
        Gun,
        PieSteer,
    }

    public struct CameraFrameInput
    {
        public CameraHoverTool HoverTool;
        public int MouseX;
        public int MouseY;
        public int MouseDX;
        public int MouseDY;
        public uint Mask;
        public float AutoPilotYaw;
    }

    public struct CameraPose
    {
        public LLVector3 Origin;
        public LLVector3 At;
        public LLVector3 Left;
        public LLVector3 Up;
        public float VerticalFov;
        public float Near;
        public float Far;
        public ECameraMode Mode;
        public bool ShowAvatar;
    }

    public sealed class CameraSystem
    {
        public readonly ICameraHost Host;

        public readonly LLSmoothInterpolation gSmoothInterpolation = new LLSmoothInterpolation();
        public readonly LLAgent gAgent;
        public readonly LLAgentCamera gAgentCamera;
        public readonly LLViewerCamera gViewerCamera;
        public readonly LLFollowCamMgr gFollowCamMgr = new LLFollowCamMgr();
        public readonly LLToolCamera gToolCamera;
        public readonly LLToolGun gToolGun;
        public readonly LLToolPieSteering gToolPieSteering;

        public double gFrameTimeSeconds;
        public float gFrameDTClamped;
        public float gFPSClamped = 10.0f;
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


            if (Host.IsDisconnected || Host.TeleportDisplay)
            {
                return;
            }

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

            gAgentCamera.updateCamera();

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
