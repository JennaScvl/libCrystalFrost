// Part of libcrystalfrost (LGPL 2.1). Translated from Firestorm's indra/llcharacter/llmotion.cpp/.h (LLMotion,
// LLTestMotion, LLNullMotion), with the same arithmetic and order of operations.

using System;

namespace CrystalFrost.Runtime.Character
{
    /// <summary>
    /// llmotion.h LLMotion: the base of every motion (keyframe and procedural). Subclasses implement the abstract
    /// callbacks exactly as their Firestorm counterparts and are registered by UUID with
    /// <see cref="LLMotionController.registerMotion"/> (or LLCharacter.registerMotion) and a create function.
    /// The joint masks Firestorm passes as U8* are byte[] of LL_CHARACTER_MAX_ANIMATED_JOINTS entries, indexed by
    /// LLJoint::getJointNum().
    /// </summary>
    public abstract class LLMotion
    {
        public enum LLMotionBlendType
        {
            NORMAL_BLEND,
            ADDITIVE_BLEND
        }

        public enum LLMotionInitStatus
        {
            STATUS_FAILURE,
            STATUS_SUCCESS,
            STATUS_HOLD
        }

        protected internal readonly LLPose mPose = new LLPose();
        /// <summary>motion has been stopped</summary>
        protected internal bool mStopped;
        /// <summary>motion is on active list (can be stopped or not stopped)</summary>
        protected internal bool mActive;

        // set implicitly by the motion controller and may be referenced (read only) in the handlers
        /// <summary>instance name assigned by motion controller</summary>
        protected internal string mName = "";
        protected internal LLUUID mID;

        /// <summary>time when motion was activated</summary>
        protected internal float mActivationTimestamp;
        /// <summary>time when motion was told to stop</summary>
        protected internal float mStopTimestamp;
        /// <summary>time when simulator should be told to stop this motion</summary>
        protected internal float mSendStopTimestamp;
        /// <summary>blend weight at beginning of stop motion phase</summary>
        protected internal float mResidualWeight;
        /// <summary>for fading in and out based on LOD</summary>
        protected internal float mFadeWeight;
        /// <summary>signature of which joints are animated at what priority: [0] pos, [1] rot, [2] scale.</summary>
        protected internal readonly byte[][] mJointSignature = new byte[3][];

        private Action<object> mDeactivateCallback;
        private object mDeactivateCallbackUserData;

        /// <summary>
        /// The character whose controller owns this instance, set by LLMotionController before onInitialize.
        /// CF-DEVIATION: Firestorm's LLMotion has no character pointer (subclasses keep the one onInitialize receives);
        /// the base needs it for fadeIn/fadeOut, whose LLSmoothInterpolation is per-host here instead of a static.
        /// </summary>
        protected internal LLCharacter mControllerCharacter;

        protected LLMotion(LLUUID id)
        {
            mStopped = true;
            mActive = false;
            mID = id;
            mActivationTimestamp = 0f;
            mStopTimestamp = 0f;
            mSendStopTimestamp = LLMathConst.F32_MAX;
            mResidualWeight = 0f;
            mFadeWeight = 1f;
            mDeactivateCallback = null;
            mDeactivateCallbackUserData = null;
            for (int i = 0; i < 3; ++i)
            {
                mJointSignature[i] = new byte[LLJointConst.LL_CHARACTER_MAX_ANIMATED_JOINTS];
            }
        }

        //-------------------------------------------------------------------------
        // functions to support MotionController and MotionRegistry
        //-------------------------------------------------------------------------

        public string getName() => mName;
        public void setName(string name) => mName = name;
        public LLUUID getID() => mID;

        /// <summary>getPose(): the pose associated with the current state of this motion.</summary>
        public virtual LLPose getPose() => mPose;

        /// <summary>fadeOut(): LOD fade (LLSmoothInterpolation, time constant 0.15).</summary>
        public void fadeOut()
        {
            if (mFadeWeight > 0.01f)
            {
                mFadeWeight = LLMathConst.lerp(mFadeWeight, 0f, getInterpolant(0.15f));
            }
            else
            {
                mFadeWeight = 0f;
            }
        }

        /// <summary>fadeIn(): LOD fade (LLSmoothInterpolation, time constant 0.15).</summary>
        public void fadeIn()
        {
            if (mFadeWeight < 0.99f)
            {
                mFadeWeight = LLMathConst.lerp(mFadeWeight, 1f, getInterpolant(0.15f));
            }
            else
            {
                mFadeWeight = 1f;
            }
        }

        private float getInterpolant(float time_constant)
        {
            LLSmoothInterpolation interp = mControllerCharacter?.getSmoothInterpolation();
            return interp != null ? interp.getInterpolant(time_constant) : 1f;
        }

        public float getFadeWeight() => mFadeWeight;
        public float getStopTime() => mStopTimestamp;

        public virtual void setStopTime(float time)
        {
            mStopTimestamp = time;
            mStopped = true;
        }

        public bool isStopped() => mStopped;
        public void setStopped(bool stopped) => mStopped = stopped;

        public bool isBlending() => mPose.getWeight() < 1f;

        // Activation functions. It is OK for other classes to activate a motion, but only the controller can
        // deactivate it. If mActive == true, the motion *may* be on the controller's active list, but if
        // mActive == false, the motion is guaranteed not to be on the active list.

        /// <summary>deactivate() (used by LLMotionController only).</summary>
        protected internal void deactivate()
        {
            mActive = false;
            mPose.setWeight(0f);

            if (mDeactivateCallback != null)
            {
                Action<object> cb = mDeactivateCallback;
                object ud = mDeactivateCallbackUserData;
                mDeactivateCallback = null; // only call callback once
                mDeactivateCallbackUserData = null;
                cb(ud);
            }

            onDeactivate();
        }

        protected internal bool isActive() => mActive;

        public void activate(float time)
        {
            mActivationTimestamp = time;
            mStopped = false;
            mActive = true;
            onActivate();
        }

        //-------------------------------------------------------------------------
        // animation callbacks to be implemented by subclasses
        //-------------------------------------------------------------------------

        /// <summary>motions must specify whether or not they loop</summary>
        public abstract bool getLoop();

        /// <summary>motions must report their total duration</summary>
        public abstract float getDuration();

        /// <summary>motions must report their "ease in" duration</summary>
        public abstract float getEaseInDuration();

        /// <summary>motions must report their "ease out" duration.</summary>
        public abstract float getEaseOutDuration();

        /// <summary>motions must report their priority level</summary>
        public abstract LLJoint.JointPriority getPriority();

        /// <summary>amount of affected joints</summary>
        public virtual int getNumJointMotions() => 0;

        /// <summary>motions must report their blend type</summary>
        public abstract LLMotionBlendType getBlendType();

        /// <summary>called to determine when a motion should be activated/deactivated based on avatar pixel coverage</summary>
        public abstract float getMinPixelArea();

        /// <summary>
        /// run-time (post constructor) initialization, called after parameters have been set; must return
        /// STATUS_SUCCESS to be available for activation, STATUS_HOLD while waiting for data (called again every
        /// controller update from updateLoadingMotions), STATUS_FAILURE to be discarded.
        /// </summary>
        public abstract LLMotionInitStatus onInitialize(LLCharacter character);

        /// <summary>
        /// called per time step; must return true while it is active, and false when the motion is completed.
        /// joint_mask: per joint number, the bits of the priorities already applied by motions updated before it
        /// (see LLMotionController::updateMotionsByType).
        /// </summary>
        public abstract bool onUpdate(float activeTime, byte[] joint_mask);

        /// <summary>called when a motion is deactivated</summary>
        public abstract void onDeactivate();

        /// <summary>
        /// can we crossfade this motion with a new instance when restarted? should ultimately always be true, but
        /// lack of emote blending, etc requires this
        /// </summary>
        public virtual bool canDeprecate() => true;

        /// <summary>optional callback routine called when animation deactivated.</summary>
        public void setDeactivateCallback(Action<object> cb, object userdata)
        {
            mDeactivateCallback = cb;
            mDeactivateCallbackUserData = userdata;
        }

        /// <summary>called when a motion is activated; must return true to indicate success, or else it will be deactivated</summary>
        protected internal abstract bool onActivate();

        /// <summary>addJointState(jointState): into the pose, and into the joint signature at the state's priority.</summary>
        protected void addJointState(LLJointState jointState)
        {
            mPose.addJointState(jointState);
            int priority = (int)jointState.getPriority();
            if (priority == (int)LLJoint.JointPriority.USE_MOTION_PRIORITY)
            {
                priority = (int)getPriority();
            }

            uint usage = jointState.getUsage();

            // for now, usage is everything
            int joint_num = jointState.getJoint().getJointNum();
            if ((joint_num >= LLJointConst.LL_CHARACTER_MAX_ANIMATED_JOINTS) || (joint_num < 0))
            {
                LLCharacterLog.warn("joint_num " + joint_num + " is outside of legal range [0-" +
                                    LLJointConst.LL_CHARACTER_MAX_ANIMATED_JOINTS + ") for joint " + jointState.getJoint().getName());
                return;
            }
            mJointSignature[0][joint_num] = (usage & LLJointState.POS) != 0 ? (byte)(0xff >> (7 - priority)) : (byte)0;
            mJointSignature[1][joint_num] = (usage & LLJointState.ROT) != 0 ? (byte)(0xff >> (7 - priority)) : (byte)0;
            mJointSignature[2][joint_num] = (usage & LLJointState.SCALE) != 0 ? (byte)(0xff >> (7 - priority)) : (byte)0;
        }

        // test/diagnostic access
        public float getActivationTimestamp() => mActivationTimestamp;
        public float getSendStopTimestamp() => mSendStopTimestamp;
        public float getResidualWeight() => mResidualWeight;
    }

    /// <summary>llmotion.h LLTestMotion. CF-CUT(MISC): its LL_INFOS tracing.</summary>
    public sealed class LLTestMotion : LLMotion
    {
        public LLTestMotion(LLUUID id) : base(id) { }
        public static LLMotion create(LLUUID id) => new LLTestMotion(id);
        public override bool getLoop() => false;
        public override float getDuration() => 0.0f;
        public override float getEaseInDuration() => 0.0f;
        public override float getEaseOutDuration() => 0.0f;
        public override LLJoint.JointPriority getPriority() => LLJoint.JointPriority.HIGH_PRIORITY;
        public override LLMotionBlendType getBlendType() => LLMotionBlendType.NORMAL_BLEND;
        public override float getMinPixelArea() => 0f;
        public override LLMotionInitStatus onInitialize(LLCharacter character) => LLMotionInitStatus.STATUS_SUCCESS;
        protected internal override bool onActivate() => true;
        public override bool onUpdate(float time, byte[] joint_mask) => true;
        public override void onDeactivate() { }
    }

    /// <summary>llmotion.h LLNullMotion (e.g. ANIM_AGENT_DO_NOT_DISTURB).</summary>
    public sealed class LLNullMotion : LLMotion
    {
        public LLNullMotion(LLUUID id) : base(id) { }
        public static LLMotion create(LLUUID id) => new LLNullMotion(id);
        public override bool getLoop() => true;
        public override float getDuration() => 1f;
        public override float getEaseInDuration() => 0f;
        public override float getEaseOutDuration() => 0f;
        public override LLJoint.JointPriority getPriority() => LLJoint.JointPriority.HIGH_PRIORITY;
        public override LLMotionBlendType getBlendType() => LLMotionBlendType.NORMAL_BLEND;
        public override float getMinPixelArea() => 0f;
        public override LLMotionInitStatus onInitialize(LLCharacter character) => LLMotionInitStatus.STATUS_SUCCESS;
        protected internal override bool onActivate() => true;
        public override bool onUpdate(float activeTime, byte[] joint_mask) => true;
        public override void onDeactivate() { }
    }

    /// <summary>
    /// LL_WARNS / LL_INFOS sink for the character ports. CF-DEVIATION: Firestorm logs to its log file; here a hook the
    /// embedding code may set (null = discard).
    /// </summary>
    public static class LLCharacterLog
    {
        public static Action<string> sWarn;
        public static Action<string> sInfo;

        public static void warn(string msg) => sWarn?.Invoke(msg);
        public static void info(string msg) => sInfo?.Invoke(msg);
    }
}
