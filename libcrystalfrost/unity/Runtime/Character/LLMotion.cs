// Part of libcrystalfrost (LGPL 2.1). Translated from Firestorm's indra/llcharacter/llmotion.cpp/.h (LLMotion,

using System;

namespace CrystalFrost.Runtime.Character
{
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
        protected internal bool mStopped;
        protected internal bool mActive;

        protected internal string mName = "";
        protected internal LLUUID mID;

        protected internal float mActivationTimestamp;
        protected internal float mStopTimestamp;
        protected internal float mSendStopTimestamp;
        protected internal float mResidualWeight;
        protected internal float mFadeWeight;
        protected internal readonly byte[][] mJointSignature = new byte[3][];

        private Action<object> mDeactivateCallback;
        private object mDeactivateCallbackUserData;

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

        public virtual LLPose getPose() => mPose;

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

        public abstract bool getLoop();

        public abstract float getDuration();

        public abstract float getEaseInDuration();

        public abstract float getEaseOutDuration();

        public abstract LLJoint.JointPriority getPriority();

        public virtual int getNumJointMotions() => 0;

        public abstract LLMotionBlendType getBlendType();

        public abstract float getMinPixelArea();

        public abstract LLMotionInitStatus onInitialize(LLCharacter character);

        public abstract bool onUpdate(float activeTime, byte[] joint_mask);

        public abstract void onDeactivate();

        public virtual bool canDeprecate() => true;

        public void setDeactivateCallback(Action<object> cb, object userdata)
        {
            mDeactivateCallback = cb;
            mDeactivateCallbackUserData = userdata;
        }

        protected internal abstract bool onActivate();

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

        public float getActivationTimestamp() => mActivationTimestamp;
        public float getSendStopTimestamp() => mSendStopTimestamp;
        public float getResidualWeight() => mResidualWeight;
    }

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

    public static class LLCharacterLog
    {
        public static Action<string> sWarn;
        public static Action<string> sInfo;

        public static void warn(string msg) => sWarn?.Invoke(msg);
        public static void info(string msg) => sInfo?.Invoke(msg);
    }
}
