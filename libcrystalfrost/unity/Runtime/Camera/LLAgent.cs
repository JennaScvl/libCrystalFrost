// Part of libcrystalfrost (LGPL 2.1). The agent's facing (LLAgent::mFrameAgent) and what turns it, translated from
// port/seams/llagent.cpp (verbatim llagent.cpp functions) and newview/llmoveview.cpp (LLFloaterMove::getYawRate):
//   getPosAgentFromGlobal, getPosGlobalFromAgent, getPositionGlobal, getPositionAgent, getVelocity, resetAxes,
//   getReferenceUpVector, rotate, pitch (with its clamp against the camera-to-focus direction), roll, yaw, getQuat,
//   moveYaw, movePitch, the rotation part of propagate() and updateAgentPosition().
// Everything else of LLAgent (position, movement keys, control flags, flying, autopilot, the server update) stays in
// the library and is read or told through ICameraHost.

using System;

namespace CrystalFrost.Runtime.Camera
{
    public sealed class LLAgent
    {
        private readonly CameraSystem sys;

        /// <summary>
        /// mFrameAgent: agent position and view, agent-region-relative. The axes are the agent's facing (C#-owned);
        /// the origin follows the avatar (getPositionAgent()) or the library's setPositionAgent() (see CameraSystem).
        /// </summary>
        public LLCoordFrame mFrameAgent = LLCoordFrame.Create();

        /// <summary>mShowAvatar (setShowAvatar(): the camera decides it every frame; also handed to the host).</summary>
        public bool mShowAvatar = true;

        /// <summary>mPositionGlobal: the cache getPositionGlobal() refreshes.</summary>
        public LLVector3d mPositionGlobal;

        public LLAgent(CameraSystem system)
        {
            sys = system;
        }

        private ICameraHost host => sys.Host;

        public LLCoordFrame getFrameAgent() => mFrameAgent;
        public LLVector3 getAtAxis() => mFrameAgent.getAtAxis();
        public LLVector3 getUpAxis() => mFrameAgent.getUpAxis();
        public LLVector3 getLeftAxis() => mFrameAgent.getLeftAxis();
        public LLQuaternion getQuat() => mFrameAgent.getQuaternion();

        /// <summary>getID() (gAgentID). CF-DEVIATION: the library's object key of the agent's avatar.</summary>
        public ulong getID() => host.AgentAvatarId;

        public bool isGodlike() => host.IsGodlike;

        public void setShowAvatar(bool show)
        {
            mShowAvatar = show;
            host.SetShowAvatar(show);
        }

        /// <summary>
        /// llagent.cpp LLAgent::endAnimationUpdateUI(): the end of a camera mode transition. The camera's parts are
        /// here (clearing the lag, the seated mouselook facing, updateLastCamera()); the UI, toolsets, animations,
        /// look-at clears and attachment visibility are the host's (ICameraHost.EndAnimationUpdateUI, called while the
        /// last mode is still the one being left).
        /// </summary>
        public void endAnimationUpdateUI()
        {
            // CF-CUT(UI): LLApp::isExiting() / no viewer window, menu bar or tool bar view: return
            LLAgentCamera cam = sys.gAgentCamera;
            if (cam.getCameraMode() == cam.getLastCameraMode())
            {
                // We're already done endAnimationUpdateUI for this transition.
                return;
            }

            // clean up UI from mode we're leaving, set up UI for mode we're entering: the library's
            host.EndAnimationUpdateUI();

            if (cam.getCameraMode() == ECameraMode.CAMERA_MODE_MOUSELOOK)
            {
                cam.clearCameraLag();

                if (host.IsAgentAvatarValid)
                {
                    ulong parent = host.AvatarGetParent;
                    if (parent != 0)
                    {
                        LLVector3 at_axis = sys.gViewerCamera.getAtAxis();
                        if (host.ObjectFlagCameraDecoupled(host.AvatarGetRoot))
                        {
                            resetAxes(at_axis);
                        }
                        else
                        {
                            resetAxes(at_axis * ~host.ObjectGetRenderRotation(parent));
                        }
                    }
                }
            }

            // Don't let this be called more than once if the camera
            // mode hasn't changed.  --JC
            cam.updateLastCamera();
        }

        // verbatim
        public LLVector3 getPosAgentFromGlobal(LLVector3d pos_global) => new LLVector3(pos_global - host.AgentOriginGlobal);

        // verbatim
        public LLVector3d getPosGlobalFromAgent(LLVector3 pos_agent) => new LLVector3d(pos_agent) + host.AgentOriginGlobal;

        // verbatim
        public LLVector3d getPositionGlobal()
        {
            if (host.IsAgentAvatarValid && host.AvatarHasDrawable)
            {
                mPositionGlobal = getPosGlobalFromAgent(host.AvatarGetRenderPosition);
            }
            else
            {
                mPositionGlobal = getPosGlobalFromAgent(mFrameAgent.getOrigin());
            }
            return mPositionGlobal;
        }

        // verbatim
        public LLVector3 getPositionAgent()
        {
            if (host.IsAgentAvatarValid)
            {
                if (!host.AvatarHasDrawable)
                {
                    mFrameAgent.setOrigin(host.AvatarGetPositionAgent);
                }
                else
                {
                    mFrameAgent.setOrigin(host.AvatarGetRenderPosition);
                }
            }
            return mFrameAgent.getOrigin();
        }

        // verbatim
        public LLVector3 getVelocity()
        {
            if (host.IsAgentAvatarValid)
            {
                return host.AvatarGetVelocity;
            }
            return LLVector3.zero;
        }

        // verbatim
        public void resetAxes() => mFrameAgent.resetAxes();

        // verbatim
        public void resetAxes(LLVector3 look_at)
        {
            LLVector3 skyward = getReferenceUpVector();

            // if look_at has zero length, fail
            // if look_at and skyward are parallel, fail
            //
            // Test both of these conditions with a cross product.
            LLVector3 cross = LLVector3.Cross(look_at, skyward);
            if (cross.isNull())
            {
                // LL_INFOS: "LLAgent::resetAxes cross-product is zero"
                return;
            }

            // Make sure look_at and skyward are not parallel
            // and neither are zero length
            LLVector3 left = LLVector3.Cross(skyward, look_at);
            LLVector3 up = LLVector3.Cross(look_at, left);

            mFrameAgent.setAxes(look_at, left, up);
        }

        // verbatim
        public LLVector3 getReferenceUpVector()
        {
            // this vector is in the coordinate frame of the avatar's parent object, or the world if none
            LLVector3 up_vector = LLVector3.z_axis;
            if (host.IsAgentAvatarValid &&
                host.AvatarGetParent != 0 &&
                host.AvatarHasDrawable)
            {
                LLAgentCamera cam = sys.gAgentCamera;
                ECameraMode camera_mode = cam.getCameraAnimating() ? cam.getLastCameraMode() : cam.getCameraMode();
                // and in third person...
                if (camera_mode == ECameraMode.CAMERA_MODE_THIRD_PERSON)
                {
                    // make the up vector point to the absolute +z axis
                    up_vector = up_vector * ~host.ObjectGetRenderRotation(host.AvatarGetParent);
                }
                else if (camera_mode == ECameraMode.CAMERA_MODE_MOUSELOOK)
                {
                    // make the up vector point to the avatar's +z axis
                    up_vector = up_vector * host.AvatarDrawableGetRotation;
                }
            }

            return up_vector;
        }

        // verbatim
        public void rotate(float angle, LLVector3 axis) => mFrameAgent.rotate(angle, axis);

        // verbatim
        public void rotate(float angle, float x, float y, float z) => mFrameAgent.rotate(angle, x, y, z);

        // verbatim
        public void rotate(LLMatrix3 matrix) => mFrameAgent.rotate(matrix);

        // verbatim
        public void rotate(LLQuaternion quaternion) => mFrameAgent.rotate(quaternion);

        // verbatim
        public void pitch(float angle)
        {
            // don't let user pitch if pointed almost all the way down or up

            // A dot B = mag(A) * mag(B) * cos(angle between A and B)
            // so... cos(angle between A and B) = A dot B / mag(A) / mag(B)
            //                                  = A dot B for unit vectors

            LLVector3 skyward = getReferenceUpVector();

            // clamp pitch to limits
            if (angle >= 0.0f)
            {
                const float look_down_limit = 179.0f * LLMathConst.DEG_TO_RAD;
                float angle_from_skyward = MathF.Acos(LLVector3.Dot(mFrameAgent.getAtAxis(), skyward));
                if (angle_from_skyward + angle > look_down_limit)
                {
                    angle = look_down_limit - angle_from_skyward;
                }
            }
            else if (angle < 0.0f)
            {
                const float look_up_limit = 5.0f * LLMathConst.DEG_TO_RAD;
                LLVector3 viewer_camera_pos = sys.gViewerCamera.getOrigin();
                LLVector3 agent_focus_pos = getPosAgentFromGlobal(sys.gAgentCamera.calcFocusPositionTargetGlobal());
                LLVector3 look_dir = agent_focus_pos - viewer_camera_pos;
                float angle_from_skyward = LLVector3.angle_between(look_dir, skyward);
                if (angle_from_skyward + angle < look_up_limit)
                {
                    angle = look_up_limit - angle_from_skyward;
                }
            }

            if (Math.Abs(angle) > 1e-4)
            {
                mFrameAgent.pitch(angle);
            }
        }

        // verbatim
        public void roll(float angle) => mFrameAgent.roll(angle);

        // verbatim
        public void yaw(float angle)
        {
            if (!host.RotateGrabbed)
            {
                mFrameAgent.rotate(angle, getReferenceUpVector());
            }
        }

        /// <summary>llmoveview.cpp LLFloaterMove::getYawRate(time): the turn ramp for a held turn key or button.</summary>
        public static float getYawRate(float time)
        {
            const float YAW_NUDGE_RATE = 0.05f;    // fraction of normal speed
            const float NUDGE_TIME = 0.25f;        // in seconds
            if (time < NUDGE_TIME)
            {
                float rate = YAW_NUDGE_RATE + time * (1 - YAW_NUDGE_RATE) / NUDGE_TIME;
                return rate;
            }
            return 1.0f;
        }

        // llagent.cpp, verbatim (the control flags are the library's)
        public void moveYaw(float mag, bool reset_view = true)
        {
            sys.gAgentCamera.setYawKey(mag);

            if (mag > 0)
            {
                host.SetControlFlags(CameraConst.AGENT_CONTROL_YAW_POS);
            }
            else if (mag < 0)
            {
                host.SetControlFlags(CameraConst.AGENT_CONTROL_YAW_NEG);
            }

            uint mask = CameraConst.AGENT_CONTROL_YAW_POS | CameraConst.AGENT_CONTROL_YAW_NEG;
            if ((host.GetControlFlags() & mask) == mask)
            {
                // Rotation into both directions should cancel out
                // But keep sending controls to simulator,
                // it's needed for script based controls
                sys.gAgentCamera.setYawKey(0);
            }

            if (reset_view)
            {
                // <FS:CR> FIRE-8798: Option to prevent camera reset on movement
                sys.gAgentCamera.resetView(true, false, true);
                // </FS:CR>
            }
        }

        // llagent.cpp, verbatim
        public void movePitch(float mag)
        {
            sys.gAgentCamera.setPitchKey(mag);

            if (mag > 0)
            {
                host.SetControlFlags(CameraConst.AGENT_CONTROL_PITCH_POS);
            }
            else if (mag < 0)
            {
                host.SetControlFlags(CameraConst.AGENT_CONTROL_PITCH_NEG);
            }
        }

        /// <summary>llagent.cpp LLAgent::propagate(dt): its rotation part.</summary>
        public void propagate(float dt)
        {
            // CF-CUT(UI): the move floater's button toggle states

            // handle rotation based on keyboard levels
            if (Math.Abs(dt) > 1e-6)
            {
                LLAgentCamera cam = sys.gAgentCamera;
                if (Math.Abs(cam.getYawKey()) > 1e-6)
                {
                    const float YAW_RATE = 90.0f * LLMathConst.DEG_TO_RAD;   // radians per second
                    yaw(YAW_RATE * cam.getYawKey() * dt);
                }

                if (Math.Abs(cam.getPitchKey()) > 1e-6)
                {
                    const float PITCH_RATE = 90.0f * LLMathConst.DEG_TO_RAD; // radians per second
                    pitch(PITCH_RATE * cam.getPitchKey() * dt);
                }
            }

            // CF-CUT(LIBRARY): auto-land (setFlying(false) when down is held on the ground): the library's propagate()

            sys.gAgentCamera.clearGeneralKeys();
        }

        /// <summary>
        /// llagent.cpp LLAgent::updateAgentPosition(dt, yaw_radians, mouse_x, mouse_y): its rotation part.
        /// yaw_radians is what LLAgent::autoPilot() turned the agent this frame (the library's autopilot).
        /// </summary>
        public void updateAgentPosition(float dt, float yaw_radians, int mouse_x, int mouse_y)
        {
            // CF-CUT(UI): the "not moving" first-use hint

            propagate(dt);

            rotate(yaw_radians, 0, 0, 1);

            // Check for water and land collision, set underwater flag

            // updateLookAt() stays in the library (the look-at HUD effect): hook
            host.UpdateLookAt(mouse_x, mouse_y);

            // CF-CUT(LIBRARY): mOnPositionChanged for a seated agent whose parent moves (EEP sky track selection)
        }
    }
}
