// Part of libcrystalfrost (LGPL 2.1). Translated from Firestorm's indra/newview/llphysicsmotion.cpp/.h
// (LLPhysicsMotionController and its private LLPhysicsMotion), with the same arithmetic and order of operations.
//
// Visual params (through the host, see ILLVisualParamInfo): each part's driver param ("..._Controller", an
// LLDriverParam) is read (weight, min, max, group, driven params) and its driven params written; the behaviour
// params ("Breast_Physics_Mass", ...) are read. Settings: "AvatarPhysics" and LLVOAvatar::sPhysicsLODFactor via
// the host.

using System;
using System.Collections.Generic;

namespace CrystalFrost.Runtime.Character
{
    /// <summary>
    /// llphysicsmotion.cpp LLPhysicsMotion: one spring-damper body part (breast in/out, up/down, left/right; butt
    /// up/down, left/right; belly up/down), simulated in its driver param's normalized [0, 1] space and written to
    /// the driver's driven params.
    /// </summary>
    public sealed class LLPhysicsMotion
    {
        public enum eParamName
        {
            SMOOTHING = 0,
            MASS,
            GRAVITY,
            SPRING,
            GAIN,
            DAMPING,
            DRAG,
            MAX_EFFECT,
            NUM_PARAMS
        }

        // we use TIME_ITERATION_STEP_MAX in division operation, make sure this is a simple
        // value and devision result won't end with repeated/recurring tail like 1.333(3)
        private const float TIME_ITERATION_STEP_MAX = 0.05f; // minimal step size will end up as 0.025

        private static readonly string[] controller_key =
        {
            "Smoothing",
            "Mass",
            "Gravity",
            "Spring",
            "Gain",
            "Damping",
            "Drag",
            "MaxEffect"
        };

        /// <summary>sDefaultController (initDefaultController()). "Smoothing" is absent: std::map::operator[] yields 0.</summary>
        private static readonly Dictionary<string, float> sDefaultController = new Dictionary<string, float>
        {
            ["Mass"] = 0.2f,
            ["Gravity"] = 0.0f,
            ["Damping"] = .05f,
            ["Drag"] = 0.15f,
            ["MaxEffect"] = 0.1f,
            ["Spring"] = 0.1f,
            ["Gain"] = 10.0f,
        };

        private readonly string mParamDriverName;
        private readonly LLVector3 mMotionDirectionVec;
        private readonly string mJointName;

        private float mPosition_local;
        private float mVelocityJoint_local; // How fast the joint is moving
        // CF-DEVIATION: mAccelerationJoint_local and mVelocity_local are left uninitialized by Firestorm's constructor;
        // here they start at 0 (Firestorm's NaN check resets them to 0 if they come up garbage).
        private float mAccelerationJoint_local; // Acceleration on the joint

        private float mVelocity_local; // How fast the param is moving
        private float mPositionLastUpdate_local;
        private LLVector3 mPosition_world;

        private ILLVisualParamInfo mParamDriver;
        private readonly Dictionary<string, string> mParamControllers;

        private readonly LLJointState mJointState;
        private readonly LLCharacter mCharacter;

        private float mLastTime;

        private readonly ILLVisualParamInfo[] mParamCache = new ILLVisualParamInfo[(int)eParamName.NUM_PARAMS];

        /// <summary>
        /// param_driver_name: the param that controls the params affected by the physics. joint_name: the joint the
        /// body part is attached to (its orientation). motion_direction_vec: the joint-local direction whose motion
        /// drives this part. controllers: behaviour key ("Mass", ...) -&gt; visual param name.
        /// </summary>
        public LLPhysicsMotion(string param_driver_name, string joint_name, LLCharacter character,
                               LLVector3 motion_direction_vec, Dictionary<string, string> controllers)
        {
            mParamDriverName = param_driver_name;
            mJointName = joint_name;
            mMotionDirectionVec = motion_direction_vec;
            mParamDriver = null;
            mParamControllers = controllers;
            mCharacter = character;
            mLastTime = 0;
            mPosition_local = 0;
            mVelocityJoint_local = 0;
            mPositionLastUpdate_local = 0;

            mJointState = new LLJointState();

            for (int i = 0; i < (int)eParamName.NUM_PARAMS; ++i)
            {
                mParamCache[i] = null;
            }
        }

        public LLJointState getJointState() => mJointState;

        private float getParamValue(eParamName param)
        {
            string key = controller_key[(int)param];
            if (mParamCache[(int)param] == null)
            {
                if (!mParamControllers.TryGetValue(key, out string param_name))
                {
                    return sDefaultController.TryGetValue(key, out float d) ? d : 0f;
                }
                mParamCache[(int)param] = mCharacter.getVisualParam(param_name);
            }

            if (mParamCache[(int)param] != null)
            {
                return mCharacter.getVisualParamWeight(mParamCache[(int)param]);
            }
            else
            {
                return sDefaultController.TryGetValue(key, out float d) ? d : 0f;
            }
        }

        /// <summary>initialize(): the joint (rotation usage) and the driver param must exist.</summary>
        public bool initialize()
        {
            if (!mJointState.setJoint(mCharacter.getJoint(mJointName)))
            {
                return false;
            }
            mJointState.setUsage(LLJointState.ROT);

            mParamDriver = mCharacter.getVisualParam(mParamDriverName);
            if (mParamDriver == null)
            {
                LLCharacterLog.info("Failure reading in  [ " + mParamDriverName + " ]");
                return false;
            }

            return true;
        }

        /// <summary>toLocal(world): local space means "parameter space".</summary>
        private float toLocal(LLVector3 world)
        {
            LLJoint joint = mJointState.getJoint();
            LLQuaternion rotation_world = joint.getWorldRotation();

            LLVector3 dir_world = mMotionDirectionVec * rotation_world;
            dir_world.normalize();
            return LLVector3.Dot(world, dir_world);
        }

        private float calculateVelocity_local(float time_delta)
        {
            const float world_to_model_scale = 100.0f;
            LLJoint joint = mJointState.getJoint();
            LLVector3 position_world = joint.getWorldPosition();
            LLVector3 last_position_world = mPosition_world;
            LLVector3 positionchange_world = (position_world - last_position_world) * world_to_model_scale;
            float velocity_local = toLocal(positionchange_world) / time_delta;
            return velocity_local;
        }

        private float calculateAcceleration_local(float velocity_local, float time_delta)
        {
            const float smoothing = 3.0f; // Removed smoothing param since it's probably not necessary
            float acceleration_local = (velocity_local - mVelocityJoint_local) / time_delta;

            float smoothed_acceleration_local =
                acceleration_local * 1.0f / smoothing +
                mAccelerationJoint_local * (smoothing - 1.0f) / smoothing;

            return smoothed_acceleration_local;
        }

        private static double llsgn(double a)
        {
            if (a >= 0)
            {
                return 1;
            }
            return -1;
        }

        /// <summary>onUpdate(time): returns true if the character has to update its visual params.</summary>
        public bool onUpdate(float time)
        {
            if (mParamDriver == null)
            {
                return false;
            }

            if (mLastTime == 0f || mLastTime >= time)
            {
                mLastTime = time;
                return false;
            }

            ////////////////////////////////////////////////////////////////////////////////
            // Get all parameters and settings
            //

            float time_delta = time - mLastTime;

            // If less than 1FPS, we don't want to be spending time updating physics at all.
            if (time_delta > 1.0)
            {
                mLastTime = time;
                return false;
            }

            // Higher LOD is better.  This controls the granularity
            // and frequency of updates for the motions.
            float lod_factor = mCharacter.getHost().getPhysicsLODFactor();
            if (lod_factor == 0)
            {
                return true;
            }

            LLJoint joint = mJointState.getJoint();

            float behavior_mass = getParamValue(eParamName.MASS);
            float behavior_gravity = getParamValue(eParamName.GRAVITY);
            float behavior_spring = getParamValue(eParamName.SPRING);
            float behavior_gain = getParamValue(eParamName.GAIN);
            float behavior_damping = getParamValue(eParamName.DAMPING);
            float behavior_drag = getParamValue(eParamName.DRAG);
            float behavior_maxeffect = getParamValue(eParamName.MAX_EFFECT);

            // CF-CUT(MISC): physics_test (a constant false debugging switch).

            // Normalize the param position to be from [0,1].
            // We have to use normalized values because there may be more than one driven param,
            // and each of these driven params may have its own range.
            // This means we'll do all our calculations in normalized [0,1] local coordinates.
            float position_user_local = (mCharacter.getVisualParamWeight(mParamDriver) - mParamDriver.getMinWeight()) /
                                        (mParamDriver.getMaxWeight() - mParamDriver.getMinWeight());

            ////////////////////////////////////////////////////////////////////////////////
            // Calculate velocity and acceleration in parameter space.
            //

            const float joint_local_factor = 30.0f;
            float velocity_joint_local = calculateVelocity_local(time_delta * joint_local_factor);
            float acceleration_joint_local = calculateAcceleration_local(velocity_joint_local, time_delta * joint_local_factor);

            bool update_visuals = false;

            // Break up the physics into a bunch of iterations so that differing framerates will show
            // roughly the same behavior.
            uint steps = (uint)(time_delta / TIME_ITERATION_STEP_MAX) + 1;
            float time_iteration_step = time_delta / (float)steps; //minimal step size ends up as 0.025
            for (uint i = 0; i < steps; i++)
            {
                // mPositon_local should be in normalized 0,1 range already.  Just making sure...
                float position_current_local = LLMathConst.llclamp(mPosition_local, 0.0f, 1.0f);
                // If the effect is turned off then don't process unless we need one more update
                // to set the position to the default (i.e. user) position.
                if ((behavior_maxeffect == 0) && (position_current_local == position_user_local))
                {
                    return update_visuals;
                }

                ////////////////////////////////////////////////////////////////////////////////
                // Calculate the total force
                //

                // Spring force is a restoring force towards the original user-set breast position.
                // F = kx
                float spring_length = position_current_local - position_user_local;
                float force_spring = -spring_length * behavior_spring;

                // Acceleration is the force that comes from the change in velocity of the torso.
                // F = ma
                float force_accel = behavior_gain * (acceleration_joint_local * behavior_mass);

                // Gravity always points downward in world space.
                // F = mg
                var gravity_world = new LLVector3(0, 0, 1);
                float force_gravity = (toLocal(gravity_world) * behavior_gravity * behavior_mass);

                // Damping is a restoring force that opposes the current velocity.
                // F = -kv
                float force_damping = -behavior_damping * mVelocity_local;

                // Drag is a force imparted by velocity (intuitively it is similar to wind resistance)
                // F = .5kv^2
                float force_drag = (float)(.5 * behavior_drag * velocity_joint_local * velocity_joint_local * llsgn(velocity_joint_local));

                float force_net = (force_accel +
                                   force_gravity +
                                   force_spring +
                                   force_damping +
                                   force_drag);

                ////////////////////////////////////////////////////////////////////////////////
                // Calculate new params
                //

                // Calculate the new acceleration based on the net force.
                // a = F/m
                float acceleration_new_local = force_net / behavior_mass;
                const float max_velocity = 100.0f; // magic number, used to be customizable.
                float velocity_new_local = mVelocity_local + acceleration_new_local * time_iteration_step;
                velocity_new_local = LLMathConst.llclamp(velocity_new_local, -max_velocity, max_velocity);

                // Calculate the new parameters, or remain unchanged if max speed is 0.
                float position_new_local = position_current_local + velocity_new_local * time_iteration_step;
                if (behavior_maxeffect == 0)
                {
                    position_new_local = position_user_local;
                }

                // Zero out the velocity if the param is being pushed beyond its limits.
                if ((position_new_local < 0 && velocity_new_local < 0) ||
                    (position_new_local > 1 && velocity_new_local > 0))
                {
                    velocity_new_local = 0;
                }

                // Check for NaN values. If NaN, then reset everything.
                if (float.IsNaN(mPosition_local) ||
                    float.IsNaN(mVelocity_local) ||
                    float.IsNaN(position_new_local))
                {
                    position_new_local = 0f;
                    mVelocity_local = 0f;
                    mVelocityJoint_local = 0f;
                    mAccelerationJoint_local = 0f;
                    mPosition_local = 0f;
                    mPosition_world = new LLVector3(0f, 0f, 0f);
                }

                float position_new_local_clamped = LLMathConst.llclamp(position_new_local, 0.0f, 1.0f);

                // LLDriverParam *driver_param = dynamic_cast<LLDriverParam *>(mParamDriver);
                ILLVisualParamInfo driver_param = mParamDriver;
                if (driver_param != null)
                {
                    // If this is one of our "hidden" driver params, then make sure it's
                    // the default value.
                    if ((driver_param.getGroup() != EVisualParamGroup.VISUAL_PARAM_GROUP_TWEAKABLE) &&
                        (driver_param.getGroup() != EVisualParamGroup.VISUAL_PARAM_GROUP_TWEAKABLE_NO_TRANSMIT))
                    {
                        // <FS:Ansariel> [Legacy Bake]
                        mCharacter.setVisualParamWeight(driver_param, 0, false);
                    }
                    int num_driven = driver_param.getDrivenParamsCount();
                    for (int d = 0; d < num_driven; ++d)
                    {
                        ILLVisualParamInfo driven_param = driver_param.getDrivenParam(d);
                        setParamValue(driven_param, position_new_local_clamped, behavior_maxeffect);
                    }
                }

                ////////////////////////////////////////////////////////////////////////////////
                // Conditionally update the visual params
                //

                // Updating the visual params (i.e. what the user sees) is fairly expensive.
                // So only update if the params have changed enough, and also take into account
                // the graphics LOD settings.

                // For non-self, if the avatar is small enough visually, then don't update.
                const float area_for_max_settings = 0.0f;
                const float area_for_min_settings = 1400.0f;
                float area_for_this_setting = area_for_max_settings + (area_for_min_settings - area_for_max_settings) * (1.0f - lod_factor);
                float pixel_area = MathF.Sqrt(mCharacter.getPixelArea());

                bool is_self = mCharacter.isSelf();
                if ((pixel_area > area_for_this_setting) || is_self)
                {
                    float position_diff_local = LLMathConst.llabs(mPositionLastUpdate_local - position_new_local_clamped);
                    float min_delta = (1.0001f - lod_factor) * 0.4f;
                    if (LLMathConst.llabs(position_diff_local) > min_delta)
                    {
                        update_visuals = true;
                        mPositionLastUpdate_local = position_new_local;
                    }
                }

                mVelocity_local = velocity_new_local;
                mAccelerationJoint_local = acceleration_joint_local;
                mPosition_local = position_new_local;
            }
            mLastTime = time;
            mPosition_world = joint.getWorldPosition();
            mVelocityJoint_local = velocity_joint_local;

            return update_visuals;
        }

        /// <summary>setParamValue(param, new_value_normalized, behavior_maxeffect): range of new_value is [0, 1].</summary>
        private void setParamValue(ILLVisualParamInfo param, float new_value_normalized, float behavior_maxeffect)
        {
            float value_min_local = param.getMinWeight();
            float value_max_local = param.getMaxWeight();
            float min_val = 0.5f - behavior_maxeffect / 2.0f;
            float max_val = 0.5f + behavior_maxeffect / 2.0f;

            // Scale from [0,1] to [min_val,max_val]
            float new_value_rescaled = min_val + (max_val - min_val) * new_value_normalized;

            // Scale from [0,1] to [value_min_local,value_max_local]
            float new_value_local = value_min_local + (value_max_local - value_min_local) * new_value_rescaled;

            // <FS:Ansariel> [Legacy Bake]
            mCharacter.setVisualParamWeight(param, new_value_local, false);
        }

        // test/diagnostic access
        public float getPositionLocal() => mPosition_local;
        public float getVelocityLocal() => mVelocity_local;
    }

    /// <summary>llphysicsmotion.h LLPhysicsMotionController ("breast_motion"): runs every LLPhysicsMotion part.</summary>
    public class LLPhysicsMotionController : LLMotion
    {
        public const float PHYSICS_MOTION_FADEIN_TIME = 1.0f;
        public const float PHYSICS_MOTION_FADEOUT_TIME = 1.0f;
        public const float MIN_REQUIRED_PIXEL_AREA_AVATAR_PHYSICS_MOTION = 0f;

        private LLCharacter mCharacter;
        private readonly List<LLPhysicsMotion> mMotions = new List<LLPhysicsMotion>();

        public LLPhysicsMotionController(LLUUID id) : base(id)
        {
            mCharacter = null;
            mName = "breast_motion";
        }

        public static LLMotion create(LLUUID id) => new LLPhysicsMotionController(id);

        public override bool getLoop() => true;
        public override float getDuration() => 0.0f;
        public override float getEaseInDuration() => PHYSICS_MOTION_FADEIN_TIME;
        public override float getEaseOutDuration() => PHYSICS_MOTION_FADEOUT_TIME;
        public override float getMinPixelArea() => MIN_REQUIRED_PIXEL_AREA_AVATAR_PHYSICS_MOTION;
        public override LLJoint.JointPriority getPriority() => LLJoint.JointPriority.MEDIUM_PRIORITY;
        public override LLMotionBlendType getBlendType() => LLMotionBlendType.ADDITIVE_BLEND;

        public LLCharacter getCharacter() => mCharacter;

        protected internal override bool onActivate() => true;

        public override void onDeactivate()
        {
        }

        /// <summary>
        /// One of onInitialize's six identical blocks (controller map, new LLPhysicsMotion, initialize, addMotion).
        /// CF-DEVIATION: folded into a helper; same order and values.
        /// </summary>
        private bool addPart(string driver, string joint, LLVector3 dir, string mass, string gravity, string drag,
                             string damping, string max_effect, string spring, string gain)
        {
            var controller = new Dictionary<string, string>
            {
                ["Mass"] = mass,
                ["Gravity"] = gravity,
                ["Drag"] = drag,
                ["Damping"] = damping,
                ["MaxEffect"] = max_effect,
                ["Spring"] = spring,
                ["Gain"] = gain,
            };
            var motion = new LLPhysicsMotion(driver, joint, mCharacter, dir, controller);
            if (!motion.initialize())
            {
                // CF-DEVIATION: llassert_always(false) (a crash) becomes a logged STATUS_FAILURE.
                LLCharacterLog.warn("LLPhysicsMotionController: can't initialize " + driver);
                return false;
            }
            addMotion(motion);
            return true;
        }

        public override LLMotionInitStatus onInitialize(LLCharacter character)
        {
            mCharacter = character;

            mMotions.Clear();

            // Breast Cleavage
            if (!addPart("Breast_Physics_InOut_Controller", "mChest", new LLVector3(-1, 0, 0),
                         "Breast_Physics_Mass", "Breast_Physics_Gravity", "Breast_Physics_Drag",
                         "Breast_Physics_InOut_Damping", "Breast_Physics_InOut_Max_Effect",
                         "Breast_Physics_InOut_Spring", "Breast_Physics_InOut_Gain"))
            {
                return LLMotionInitStatus.STATUS_FAILURE;
            }

            // Breast Bounce
            if (!addPart("Breast_Physics_UpDown_Controller", "mChest", new LLVector3(0, 0, 1),
                         "Breast_Physics_Mass", "Breast_Physics_Gravity", "Breast_Physics_Drag",
                         "Breast_Physics_UpDown_Damping", "Breast_Physics_UpDown_Max_Effect",
                         "Breast_Physics_UpDown_Spring", "Breast_Physics_UpDown_Gain"))
            {
                return LLMotionInitStatus.STATUS_FAILURE;
            }

            // Breast Sway
            if (!addPart("Breast_Physics_LeftRight_Controller", "mChest", new LLVector3(0, -1, 0),
                         "Breast_Physics_Mass", "Breast_Physics_Gravity", "Breast_Physics_Drag",
                         "Breast_Physics_LeftRight_Damping", "Breast_Physics_LeftRight_Max_Effect",
                         "Breast_Physics_LeftRight_Spring", "Breast_Physics_LeftRight_Gain"))
            {
                return LLMotionInitStatus.STATUS_FAILURE;
            }

            // Butt Bounce
            if (!addPart("Butt_Physics_UpDown_Controller", "mPelvis", new LLVector3(0, 0, -1),
                         "Butt_Physics_Mass", "Butt_Physics_Gravity", "Butt_Physics_Drag",
                         "Butt_Physics_UpDown_Damping", "Butt_Physics_UpDown_Max_Effect",
                         "Butt_Physics_UpDown_Spring", "Butt_Physics_UpDown_Gain"))
            {
                return LLMotionInitStatus.STATUS_FAILURE;
            }

            // Butt LeftRight
            if (!addPart("Butt_Physics_LeftRight_Controller", "mPelvis", new LLVector3(0, -1, 0),
                         "Butt_Physics_Mass", "Butt_Physics_Gravity", "Butt_Physics_Drag",
                         "Butt_Physics_LeftRight_Damping", "Butt_Physics_LeftRight_Max_Effect",
                         "Butt_Physics_LeftRight_Spring", "Butt_Physics_LeftRight_Gain"))
            {
                return LLMotionInitStatus.STATUS_FAILURE;
            }

            // Belly Bounce
            if (!addPart("Belly_Physics_UpDown_Controller", "mPelvis", new LLVector3(0, 0, -1),
                         "Belly_Physics_Mass", "Belly_Physics_Gravity", "Belly_Physics_Drag",
                         "Belly_Physics_UpDown_Damping", "Belly_Physics_UpDown_Max_Effect",
                         "Belly_Physics_UpDown_Spring", "Belly_Physics_UpDown_Gain"))
            {
                return LLMotionInitStatus.STATUS_FAILURE;
            }

            return LLMotionInitStatus.STATUS_SUCCESS;
        }

        protected void addMotion(LLPhysicsMotion motion)
        {
            addJointState(motion.getJointState());
            mMotions.Add(motion);
        }

        public override bool onUpdate(float time, byte[] joint_mask)
        {
            // Skip if disabled globally.
            if (!mCharacter.getHost().getAvatarPhysics())
            {
                return true;
            }

            bool update_visuals = false;
            for (int i = 0; i < mMotions.Count; i++)
            {
                LLPhysicsMotion motion = mMotions[i];
                update_visuals |= motion.onUpdate(time);
            }

            if (update_visuals)
            {
                mCharacter.updateVisualParams();
            }

            return true;
        }

        // test/diagnostic access
        public int getNumParts() => mMotions.Count;
        public LLPhysicsMotion getPart(int i) => mMotions[i];
    }
}
