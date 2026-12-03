// Part of libcrystalfrost (LGPL 2.1). Translated from Firestorm's indra/llcharacter/llmotioncontroller.cpp/.h

using System;
using System.Collections.Generic;

namespace CrystalFrost.Runtime.Character
{
    public delegate LLMotion LLMotionConstructor(LLUUID id);

    public sealed class LLMotionRegistry
    {
        private readonly Dictionary<LLUUID, LLMotionConstructor> mMotionTable = new Dictionary<LLUUID, LLMotionConstructor>();

        public bool registerMotion(LLUUID id, LLMotionConstructor constructor)
        {
            if (!mMotionTable.ContainsKey(id))
            {
                mMotionTable[id] = constructor;
                return true;
            }
            return false;
        }

        public void markBad(LLUUID id)
        {
            mMotionTable[id] = null;
        }

        public LLMotion createMotion(LLUUID id)
        {
            mMotionTable.TryGetValue(id, out LLMotionConstructor constructor);
            LLMotion motion;
            if (constructor == null)
            {
                // *FIX: need to replace with a better default scheme. RN
                motion = LLKeyframeMotion.create(id);
            }
            else
            {
                motion = constructor(id);
            }
            return motion;
        }

        public void clear() => mMotionTable.Clear();
    }

    internal sealed class LLMotionSet
    {
        private readonly List<LLMotion> mList = new List<LLMotion>();
        private readonly HashSet<LLMotion> mSet = new HashSet<LLMotion>();

        public int Count => mList.Count;
        public LLMotion this[int i] => mList[i];
        public bool contains(LLMotion m) => m != null && mSet.Contains(m);

        public void insert(LLMotion m)
        {
            if (mSet.Add(m))
            {
                mList.Add(m);
            }
        }

        public bool erase(LLMotion m)
        {
            if (m != null && mSet.Remove(m))
            {
                mList.Remove(m);
                return true;
            }
            return false;
        }

        public void clear()
        {
            mList.Clear();
            mSet.Clear();
        }
    }

    public sealed class LLMotionController
    {
        // This is why LL_CHARACTER_MAX_ANIMATED_JOINTS needs to be a multiple of 4.
        private const int NUM_JOINT_SIGNATURE_STRIDES = LLJointConst.LL_CHARACTER_MAX_ANIMATED_JOINTS / 4;
        private const int MAX_MOTION_INSTANCES = 32;

        public bool mIsSelf;

        private float mTimeFactor;
        private static float sCurrentTimeFactor = 1f;
        private float mUpdateFactor;
        private static readonly LLMotionRegistry sRegistry = new LLMotionRegistry();
        private readonly LLPoseBlender mPoseBlender = new LLPoseBlender();

        private LLCharacter mCharacter;

        // Life cycle of an animation:
        // Animations are instantiated and immediately put in the mAllMotions map for their entire lifetime.
        // If the animations depend on any asset data, the appropriate data is fetched from the data server,
        // and the animation is put on the mLoadingMotions list.
        // Once an animations is loaded, it will be initialized and put on the mLoadedMotions list.
        // Any animation that is currently playing also sits in the mActiveMotions list.

        private readonly SortedDictionary<LLUUID, LLMotion> mAllMotions = new SortedDictionary<LLUUID, LLMotion>();
        private readonly LLMotionSet mLoadingMotions = new LLMotionSet();
        private readonly LLMotionSet mLoadedMotions = new LLMotionSet();
        private readonly LinkedList<LLMotion> mActiveMotions = new LinkedList<LLMotion>();
        private readonly LLMotionSet mDeprecatedMotions = new LLMotionSet();

        private double mTimerStart;
        private float mPrevTimerElapsed;
        private float mAnimTime;
        private float mLastTime;
        private bool mHasRunOnce;
        private bool mPaused;
        private int mPausedFrame;
        private float mTimeStep;
        private int mTimeStepCount;
        private float mLastInterp;

        private readonly byte[][] mJointSignature = new byte[2][];
        private readonly byte[] mLastJointSignature = new byte[LLJointConst.LL_CHARACTER_MAX_ANIMATED_JOINTS];
        private uint mLastCountAfterPurge; // for logging and debugging purposes

        public LLMotionController()
        {
            mTimeFactor = sCurrentTimeFactor;
            mUpdateFactor = 1f;
            mCharacter = null;
            mAnimTime = 0f;
            mPrevTimerElapsed = 0f;
            mLastTime = 0.0f;
            mHasRunOnce = false;
            mPaused = false;
            mPausedFrame = 0;
            mTimeStep = 0f;
            mTimeStepCount = 0;
            mLastInterp = 0f;
            mIsSelf = false;
            mLastCountAfterPurge = 0;
            mJointSignature[0] = new byte[LLJointConst.LL_CHARACTER_MAX_ANIMATED_JOINTS];
            mJointSignature[1] = new byte[LLJointConst.LL_CHARACTER_MAX_ANIMATED_JOINTS];
        }

        public static LLMotionRegistry getRegistry() => sRegistry;

        public void incMotionCounts(ref int num_motions, ref int num_loading_motions, ref int num_loaded_motions,
                                    ref int num_active_motions, ref int num_deprecated_motions)
        {
            num_motions += mAllMotions.Count;
            num_loading_motions += mLoadingMotions.Count;
            num_loaded_motions += mLoadedMotions.Count;
            num_active_motions += mActiveMotions.Count;
            num_deprecated_motions += mDeprecatedMotions.Count;
        }

        internal void deleteAllMotionsInternal() => deleteAllMotions();

        private void deleteAllMotions()
        {
            mLoadingMotions.clear();
            mLoadedMotions.clear();
            mActiveMotions.Clear();
            mAllMotions.Clear();
            mDeprecatedMotions.clear();
        }

        private void purgeExcessMotions()
        {
            if (mLoadedMotions.Count > MAX_MOTION_INSTANCES)
            {
                // clean up deprecated motions
                for (int i = 0; i < mDeprecatedMotions.Count;)
                {
                    LLMotion cur_motionp = mDeprecatedMotions[i];
                    if (!isMotionActive(cur_motionp))
                    {
                        removeMotionInstance(cur_motionp);
                        mDeprecatedMotions.erase(cur_motionp);
                    }
                    else
                    {
                        i++;
                    }
                }
            }

            List<LLUUID> motions_to_kill = null;
            if (mLoadedMotions.Count > MAX_MOTION_INSTANCES)
            {
                // too many motions active this frame, kill all blenders
                mPoseBlender.clearBlenders();
                motions_to_kill = new List<LLUUID>();
                for (int i = 0; i < mLoadedMotions.Count; i++)
                {
                    LLMotion cur_motionp = mLoadedMotions[i];
                    // motion isn't playing, delete it
                    if (!isMotionActive(cur_motionp) && !motions_to_kill.Contains(cur_motionp.getID()))
                    {
                        motions_to_kill.Add(cur_motionp.getID());
                    }
                }
                motions_to_kill.Sort();
            }

            // clean up all inactive, loaded motions
            if (motions_to_kill != null)
            {
                foreach (LLUUID motion_id in motions_to_kill)
                {
                    LLMotion motionp = findMotion(motion_id);
                    if (motionp != null && !isMotionActive(motionp))
                    {
                        removeMotion(motion_id);
                    }
                }
            }

            uint loaded_count = (uint)mLoadedMotions.Count;
            // <FS:Ansariel> Can't do anything about it anyway - stop spamming the log
            mLastCountAfterPurge = loaded_count;
        }

        private void deactivateStoppedMotions()
        {
            for (LinkedListNode<LLMotion> node = mActiveMotions.First; node != null;)
            {
                LinkedListNode<LLMotion> next = node.Next;
                LLMotion motionp = node.Value;
                if (motionp.isStopped())
                {
                    deactivateMotionInstance(motionp);
                }
                node = next;
            }
        }

        public void setTimeStep(float step)
        {
            mTimeStep = step;

            if (step != 0f)
            {
                // make sure timestamps conform to new quantum
                for (LinkedListNode<LLMotion> node = mActiveMotions.First; node != null; node = node.Next)
                {
                    LLMotion motionp = node.Value;
                    float activation_time = motionp.mActivationTimestamp;
                    motionp.mActivationTimestamp = (float)LLMathConst.llfloor(activation_time / step) * step;
                    bool stopped = motionp.isStopped();
                    motionp.setStopTime((float)LLMathConst.llfloor(motionp.getStopTime() / step) * step);
                    motionp.setStopped(stopped);
                    motionp.mSendStopTimestamp = (float)LLMathConst.llfloor(motionp.mSendStopTimestamp / step) * step;
                }
            }
        }

        public float getTimeStep() => mTimeStep;

        public void setTimeFactor(float time_factor) => mTimeFactor = time_factor;
        public float getTimeFactor() => mTimeFactor;
        public float getAnimTime() => mAnimTime;

        public void setUpdateFactor(float update_factor) => mUpdateFactor = update_factor;

        public static float getCurrentTimeFactor() => sCurrentTimeFactor;
        public static void setCurrentTimeFactor(float factor) => sCurrentTimeFactor = factor;

        public void setCharacter(LLCharacter character)
        {
            mCharacter = character;
            mTimerStart = character.getHost().getFrameTimeSeconds();
        }

        private float getTimerElapsedTimeF32() => (float)(mCharacter.getHost().getFrameTimeSeconds() - mTimerStart);

        public bool registerMotion(LLUUID id, LLMotionConstructor constructor) => sRegistry.registerMotion(id, constructor);

        public void removeMotion(LLUUID id)
        {
            LLMotion motionp = findMotion(id);
            mAllMotions.Remove(id);
            removeMotionInstance(motionp);
        }

        private void removeMotionInstance(LLMotion motionp)
        {
            if (motionp != null)
            {
                if (motionp.isActive())
                {
                    motionp.deactivate();
                }
                mLoadingMotions.erase(motionp);
                mLoadedMotions.erase(motionp);
                mActiveMotions.Remove(motionp);
            }
        }

        public LLMotion createMotion(LLUUID id)
        {
            // <FS:Ansariel> Don't try to create invalid motions
            if (id.isNull())
            {
                return null;
            }

            // do we have an instance of this motion for this character?
            LLMotion motion = findMotion(id);

            // if not, we need to create one
            if (motion == null)
            {
                // look up constructor and create it
                motion = sRegistry.createMotion(id);
                if (motion == null)
                {
                    return null;
                }
                motion.mControllerCharacter = mCharacter;

                // look up name for default motions
                string motion_name = LLAnimationLibrary.gAnimLibrary.animStateToString(id);
                if (motion_name != null)
                {
                    motion.setName(motion_name);
                }

                // initialize the new instance
                LLMotion.LLMotionInitStatus stat = motion.onInitialize(mCharacter);
                switch (stat)
                {
                    case LLMotion.LLMotionInitStatus.STATUS_FAILURE:
                        LLCharacterLog.info("Motion " + id + " init failed.");
                        sRegistry.markBad(id);
                        return null;
                    case LLMotion.LLMotionInitStatus.STATUS_HOLD:
                        mLoadingMotions.insert(motion);
                        break;
                    case LLMotion.LLMotionInitStatus.STATUS_SUCCESS:
                        // add motion to our list
                        mLoadedMotions.insert(motion);
                        break;
                }

                mAllMotions[id] = motion;
            }
            return motion;
        }

        public bool startMotion(LLUUID id, float start_offset)
        {
            // do we have an instance of this motion for this character?
            LLMotion motion = findMotion(id);

            if (motion != null
                && !mPaused
                && motion.canDeprecate()
                && motion.getFadeWeight() > 0.01f // not LOD-ed out
                && (motion.isBlending() || motion.getStopTime() != 0f))
            {
                deprecateMotionInstance(motion);
                // force creation of new instance
                motion = null;
            }

            // create new motion instance
            if (motion == null)
            {
                motion = createMotion(id);
            }

            if (motion == null)
            {
                return false;
            }
            // if the motion is already active and allows deprecation, then let it keep playing
            else if (motion.canDeprecate() && isMotionActive(motion))
            {
                return true;
            }

            return activateMotionInstance(motion, mAnimTime - start_offset);
        }

        public bool stopMotionLocally(LLUUID id, bool stop_immediate)
        {
            // if already inactive, return false
            LLMotion motion = findMotion(id);
            // SL-1290: always stop immediate if paused
            return stopMotionInstance(motion, stop_immediate || mPaused);
        }

        private bool stopMotionInstance(LLMotion motion, bool stop_immediate)
        {
            if (motion == null)
            {
                return false;
            }

            // If on active list, stop it
            if (isMotionActive(motion) && !motion.isStopped())
            {
                motion.setStopTime(mAnimTime);
                if (stop_immediate)
                {
                    deactivateMotionInstance(motion);
                }
                return true;
            }
            else if (isMotionLoading(motion))
            {
                motion.setStopped(true);
                return true;
            }

            return false;
        }

        private void updateRegularMotions() => updateMotionsByType(LLMotion.LLMotionBlendType.NORMAL_BLEND);

        private void updateAdditiveMotions() => updateMotionsByType(LLMotion.LLMotionBlendType.ADDITIVE_BLEND);

        private void resetJointSignatures()
        {
            Array.Clear(mJointSignature[0], 0, LLJointConst.LL_CHARACTER_MAX_ANIMATED_JOINTS);
            Array.Clear(mJointSignature[1], 0, LLJointConst.LL_CHARACTER_MAX_ANIMATED_JOINTS);
        }

        private void updateIdleMotion(LLMotion motionp)
        {
            if (motionp.isStopped() && mAnimTime > motionp.getStopTime() + motionp.getEaseOutDuration())
            {
                deactivateMotionInstance(motionp);
            }
            else if (motionp.isStopped() && mAnimTime > motionp.getStopTime())
            {
                // is this the first iteration in the ease out phase?
                if (mLastTime <= motionp.getStopTime())
                {
                    // store residual weight for this motion
                    motionp.mResidualWeight = motionp.getPose().getWeight();
                }
            }
            else if (mAnimTime > motionp.mSendStopTimestamp)
            {
                // notify character of timed stop event on first iteration past sendstoptimestamp
                // this will only be called when an animation stops itself (runs out of time)
                if (mLastTime <= motionp.mSendStopTimestamp)
                {
                    mCharacter.requestStopMotion(motionp);
                    stopMotionInstance(motionp, false);
                }
            }
            else if (mAnimTime >= motionp.mActivationTimestamp)
            {
                if (mLastTime < motionp.mActivationTimestamp)
                {
                    motionp.mResidualWeight = motionp.getPose().getWeight();
                }
            }
        }

        private void updateIdleActiveMotions()
        {
            for (LinkedListNode<LLMotion> node = mActiveMotions.First; node != null;)
            {
                LinkedListNode<LLMotion> next = node.Next;
                updateIdleMotion(node.Value);
                node = next;
            }
        }

        private static uint readU32(byte[] a, int i) =>
            (uint)(a[i] | (a[i + 1] << 8) | (a[i + 2] << 16) | (a[i + 3] << 24));

        private static void writeU32(byte[] a, int i, uint v)
        {
            a[i] = (byte)v;
            a[i + 1] = (byte)(v >> 8);
            a[i + 2] = (byte)(v >> 16);
            a[i + 3] = (byte)(v >> 24);
        }

        private void updateMotionsByType(LLMotion.LLMotionBlendType anim_type)
        {
            bool update_result = true;
            byte[] last_joint_signature = mLastJointSignature;
            Array.Clear(last_joint_signature, 0, LLJointConst.LL_CHARACTER_MAX_ANIMATED_JOINTS);

            // iterate through active motions in chronological order
            for (LinkedListNode<LLMotion> node = mActiveMotions.First; node != null;)
            {
                LinkedListNode<LLMotion> next = node.Next;
                LLMotion motionp = node.Value;
                node = next;
                if (motionp == null || motionp.getBlendType() != anim_type) // <FS:Beq/> FIRE-34767 - null pointer dereference
                {
                    continue;
                }

                bool update_motion = false;

                if (motionp.getPose().getWeight() < 1f)
                {
                    update_motion = true;
                }
                else
                {
                    for (int i = 0; i < NUM_JOINT_SIGNATURE_STRIDES; i++)
                    {
                        uint current_signature = readU32(mJointSignature[0], i * 4);
                        uint test_signature = readU32(motionp.mJointSignature[0], i * 4);

                        if ((current_signature | test_signature) > current_signature)
                        {
                            current_signature |= test_signature;
                            writeU32(mJointSignature[0], i * 4, current_signature);
                            update_motion = true;
                        }

                        writeU32(last_joint_signature, i * 4, readU32(mJointSignature[1], i * 4));
                        current_signature = readU32(mJointSignature[1], i * 4);
                        test_signature = readU32(motionp.mJointSignature[1], i * 4);

                        if ((current_signature | test_signature) > current_signature)
                        {
                            current_signature |= test_signature;
                            writeU32(mJointSignature[1], i * 4, current_signature);
                            update_motion = true;
                        }
                    }
                }

                if (!update_motion)
                {
                    updateIdleMotion(motionp);
                    continue;
                }

                LLPose posep = motionp.getPose();

                // only filter by LOD after running every animation at least once (to prime the avatar state)
                if (mHasRunOnce && motionp.getMinPixelArea() > mCharacter.getPixelArea())
                {
                    motionp.fadeOut();

                    //should we notify the simulator that this motion should be stopped (check even if skipped by LOD logic)
                    if (mAnimTime > motionp.mSendStopTimestamp)
                    {
                        // notify character of timed stop event on first iteration past sendstoptimestamp
                        // this will only be called when an animation stops itself (runs out of time)
                        if (mLastTime <= motionp.mSendStopTimestamp)
                        {
                            mCharacter.requestStopMotion(motionp);
                            stopMotionInstance(motionp, false);
                        }
                    }

                    if (motionp.getFadeWeight() < 0.01f)
                    {
                        if (motionp.isStopped() && mAnimTime > motionp.getStopTime() + motionp.getEaseOutDuration())
                        {
                            posep.setWeight(0f);
                            deactivateMotionInstance(motionp);
                        }
                        continue;
                    }
                }
                else
                {
                    motionp.fadeIn();
                }

                // MOTION INACTIVE
                if (motionp.isStopped() && mAnimTime > motionp.getStopTime() + motionp.getEaseOutDuration())
                {
                    // this motion has gone on too long, deactivate it
                    // did we have a chance to stop it?
                    if (mLastTime <= motionp.getStopTime())
                    {
                        // if not, let's stop it this time through and deactivate it the next
                        posep.setWeight(motionp.getFadeWeight());
                        motionp.onUpdate(motionp.getStopTime() - motionp.mActivationTimestamp, last_joint_signature);
                    }
                    else
                    {
                        posep.setWeight(0f);
                        deactivateMotionInstance(motionp);
                        continue;
                    }
                }

                // MOTION EASE OUT
                else if (motionp.isStopped() && mAnimTime > motionp.getStopTime())
                {
                    // is this the first iteration in the ease out phase?
                    if (mLastTime <= motionp.getStopTime())
                    {
                        // store residual weight for this motion
                        motionp.mResidualWeight = motionp.getPose().getWeight();
                    }

                    if (motionp.getEaseOutDuration() == 0f)
                    {
                        posep.setWeight(0f);
                    }
                    else
                    {
                        posep.setWeight(motionp.getFadeWeight() * motionp.mResidualWeight *
                                        LLMathConst.cubic_step(1f - ((mAnimTime - motionp.getStopTime()) / motionp.getEaseOutDuration())));
                    }

                    // perform motion update
                    update_result = motionp.onUpdate(mAnimTime - motionp.mActivationTimestamp, last_joint_signature);
                }

                // MOTION ACTIVE
                else if (mAnimTime > motionp.mActivationTimestamp + motionp.getEaseInDuration())
                {
                    posep.setWeight(motionp.getFadeWeight());

                    //should we notify the simulator that this motion should be stopped?
                    if (mAnimTime > motionp.mSendStopTimestamp)
                    {
                        // notify character of timed stop event on first iteration past sendstoptimestamp
                        // this will only be called when an animation stops itself (runs out of time)
                        if (mLastTime <= motionp.mSendStopTimestamp)
                        {
                            mCharacter.requestStopMotion(motionp);
                            stopMotionInstance(motionp, false);
                        }
                    }

                    // perform motion update
                    update_result = motionp.onUpdate(mAnimTime - motionp.mActivationTimestamp, last_joint_signature);
                }

                // MOTION EASE IN
                else if (mAnimTime >= motionp.mActivationTimestamp)
                {
                    if (mLastTime < motionp.mActivationTimestamp)
                    {
                        motionp.mResidualWeight = motionp.getPose().getWeight();
                    }
                    if (motionp.getEaseInDuration() == 0f)
                    {
                        posep.setWeight(motionp.getFadeWeight());
                    }
                    else
                    {
                        // perform motion update
                        posep.setWeight(motionp.getFadeWeight() * motionp.mResidualWeight + (1f - motionp.mResidualWeight) *
                                        LLMathConst.cubic_step((mAnimTime - motionp.mActivationTimestamp) / motionp.getEaseInDuration()));
                    }
                    // perform motion update
                    update_result = motionp.onUpdate(mAnimTime - motionp.mActivationTimestamp, last_joint_signature);
                }
                else
                {
                    posep.setWeight(0f);
                    update_result = motionp.onUpdate(0f, last_joint_signature);
                }

                // allow motions to deactivate themselves
                if (!update_result)
                {
                    if (!motionp.isStopped() || motionp.getStopTime() > mAnimTime)
                    {
                        // as not all viewers are guaranteed to have access to the same logic
                        mCharacter.requestStopMotion(motionp);
                        stopMotionInstance(motionp, false);
                    }
                }

                // even if onupdate returns false, add this motion in to the blend one last time
                mPoseBlender.addMotion(motionp);
            }
        }

        public void updateLoadingMotions()
        {
            for (int i = 0; i < mLoadingMotions.Count;)
            {
                LLMotion motionp = mLoadingMotions[i];
                if (motionp == null)
                {
                    i++;
                    continue; // maybe shouldn't happen but i've seen it -MG
                }
                LLMotion.LLMotionInitStatus status = motionp.onInitialize(mCharacter);
                if (status == LLMotion.LLMotionInitStatus.STATUS_SUCCESS)
                {
                    mLoadingMotions.erase(motionp);
                    // add motion to our loaded motion list
                    mLoadedMotions.insert(motionp);
                    // this motion should be playing
                    if (!motionp.isStopped())
                    {
                        activateMotionInstance(motionp, mAnimTime);
                    }
                }
                else if (status == LLMotion.LLMotionInitStatus.STATUS_FAILURE)
                {
                    LLCharacterLog.info("Motion " + motionp.getID() + " init failed.");
                    sRegistry.markBad(motionp.getID());
                    mLoadingMotions.erase(motionp);
                    mDeprecatedMotions.erase(motionp);
                    mAllMotions.Remove(motionp.getID());
                }
                else
                {
                    i++;
                }
            }
        }

        public void updateMotions(bool force_update = false)
        {
            // SL-763: "Distant animated objects run at super fast speed"
            // The use_quantum optimization or possibly the associated code in setTimeStamp()
            // does not work as implemented.
            // Currently setting mTimeStep to nonzero is disabled elsewhere.
            bool use_quantum = (mTimeStep != 0f);

            // Always update mPrevTimerElapsed
            float cur_time = getTimerElapsedTimeF32();
            float delta_time = cur_time - mPrevTimerElapsed;
            mPrevTimerElapsed = cur_time;
            mLastTime = mAnimTime;

            // Always cap the number of loaded motions
            purgeExcessMotions();

            // Update timing info for this time step.
            if (!mPaused)
            {
                // <FS:Ansariel> Fix impostered animation speed based on a fix by Henri Beauchamp
                float update_time = mAnimTime + delta_time * mTimeFactor * mUpdateFactor;
                if (use_quantum)
                {
                    float time_interval = update_time % mTimeStep;

                    // always animate *ahead* of actual time
                    int quantum_count = LLMathConst.llmax(0, LLMathConst.llfloor((update_time - time_interval) / mTimeStep)) + 1;
                    if (quantum_count == mTimeStepCount)
                    {
                        // we're still in same time quantum as before, so just interpolate and exit
                        if (!mPaused)
                        {
                            float interp = time_interval / mTimeStep;
                            mPoseBlender.interpolate(interp - mLastInterp);
                            mLastInterp = interp;
                        }

                        updateLoadingMotions();

                        return;
                    }

                    // is calculating a new keyframe pose, make sure the last one gets applied
                    mPoseBlender.interpolate(1f);
                    clearBlenders();

                    mTimeStepCount = quantum_count;
                    mAnimTime = (float)quantum_count * mTimeStep;
                    mLastInterp = 0f;
                }
                else
                {
                    mAnimTime = update_time;
                }
            }

            updateLoadingMotions();

            resetJointSignatures();

            if (mPaused && !force_update)
            {
                updateIdleActiveMotions();
            }
            else
            {
                // update additive motions
                updateAdditiveMotions();

                resetJointSignatures();

                // update all regular motions
                updateRegularMotions();

                if (use_quantum)
                {
                    mPoseBlender.blendAndCache(true);
                }
                else
                {
                    mPoseBlender.blendAndApply();
                }
            }

            mHasRunOnce = true;
        }

        public void updateMotionsMinimal()
        {
            // Keep the animation clock moving while the pose work is skipped, otherwise
            // the avatar resumes from its old animation state once it is updated again.
            float cur_time = getTimerElapsedTimeF32();
            float delta_time = cur_time - mPrevTimerElapsed;
            mPrevTimerElapsed = cur_time;
            mLastTime = mAnimTime;
            if (!mPaused)
            {
                mAnimTime += delta_time * mTimeFactor;
            }

            purgeExcessMotions();
            updateLoadingMotions();
            resetJointSignatures();

            if (mPaused)
            {
                // The clock is stopped, so stopped motions would never finish easing out
                deactivateStoppedMotions();
            }
            else
            {
                // Catch non-looping anims that stop in this frame, stopped motions are
                // deactivated once their ease out is over
                updateIdleActiveMotions();
            }

            mHasRunOnce = true;
        }

        public void clearBlenders() => mPoseBlender.clearBlenders();

        private bool activateMotionInstance(LLMotion motion, float time)
        {
            if (motion == null || motion.getPose() == null)
            {
                return false;
            }

            if (mLoadingMotions.contains(motion))
            {
                // we want to start this motion, but we can't yet, so flag it as started
                motion.setStopped(false);
                // report pending animations as activated
                return true;
            }

            motion.mResidualWeight = motion.getPose().getWeight();

            // set stop time based on given duration and ease out time
            if (motion.getDuration() != 0f && !motion.getLoop())
            {
                float ease_out_time;
                float motion_duration;

                // should we stop at the end of motion duration, or a bit earlier
                // to allow it to ease out while moving?
                ease_out_time = motion.getEaseOutDuration();

                // is the clock running when the motion is easing in?
                // if not (POSTURE_EASE) then we need to wait that much longer before triggering the stop
                motion_duration = LLMathConst.llmax(motion.getDuration() - ease_out_time, 0f);
                motion.mSendStopTimestamp = time + motion_duration;
            }
            else
            {
                motion.mSendStopTimestamp = LLMathConst.F32_MAX;
            }

            if (motion.isActive())
            {
                mActiveMotions.Remove(motion);
            }
            mActiveMotions.AddFirst(motion);

            motion.activate(time);
            motion.onUpdate(0f, mJointSignature[1]);

            if (mAnimTime >= motion.mSendStopTimestamp)
            {
                motion.setStopTime(motion.mSendStopTimestamp);
                if (motion.mResidualWeight == 0.0f)
                {
                    // bit of a hack; if newly activating a motion while easing out, weight should = 1
                    motion.mResidualWeight = 1f;
                }
            }

            return true;
        }

        private bool deactivateMotionInstance(LLMotion motion)
        {
            motion.deactivate();

            if (mDeprecatedMotions.contains(motion))
            {
                // deprecated motions need to be completely excised
                removeMotionInstance(motion);
                mDeprecatedMotions.erase(motion);
            }
            else
            {
                // for motions that we are keeping, simply remove from active queue
                mActiveMotions.Remove(motion);
            }

            return true;
        }

        private void deprecateMotionInstance(LLMotion motion)
        {
            mDeprecatedMotions.insert(motion);

            //fade out deprecated motion
            stopMotionInstance(motion, false);
            //no longer canonical
            mAllMotions.Remove(motion.getID());
        }

        public bool isMotionActive(LLMotion motion) => motion != null && motion.isActive();

        public bool isMotionLoading(LLMotion motion) => mLoadingMotions.contains(motion);

        public LLMotion findMotion(LLUUID id) => mAllMotions.TryGetValue(id, out LLMotion m) ? m : null;

        public LinkedList<LLMotion> getActiveMotions() => mActiveMotions;

        public string dumpMotions()
        {
            var sb = new System.Text.StringBuilder();
            foreach (KeyValuePair<LLUUID, LLMotion> motion_pair in mAllMotions)
            {
                LLMotion motion = motion_pair.Value;
                string state_string = "";
                if (mLoadingMotions.contains(motion)) state_string += "l";
                if (mLoadedMotions.contains(motion)) state_string += "L";
                if (mActiveMotions.Contains(motion)) state_string += "A";
                if (mDeprecatedMotions.contains(motion)) state_string += "D";
                sb.Append(LLAnimationLibrary.gAnimLibrary.animationName(motion_pair.Key)).Append(' ').Append(state_string).Append('\n');
            }
            return sb.ToString();
        }

        public void deactivateAllMotions()
        {
            var motions = new List<LLMotion>(mAllMotions.Values);
            foreach (LLMotion motionp in motions)
            {
                deactivateMotionInstance(motionp);
            }
        }

        public void flushAllMotions()
        {
            var active_motions = new List<KeyValuePair<LLUUID, float>>(mActiveMotions.Count);
            for (LinkedListNode<LLMotion> node = mActiveMotions.First; node != null;)
            {
                LinkedListNode<LLMotion> next = node.Next;
                LLMotion motionp = node.Value;
                float dtime = mAnimTime - motionp.mActivationTimestamp;
                active_motions.Add(new KeyValuePair<LLUUID, float>(motionp.getID(), dtime));
                motionp.deactivate(); // don't call deactivateMotionInstance() because we are going to reactivate it
                node = next;
            }
            mActiveMotions.Clear();

            // delete all motion instances
            deleteAllMotions();

            mCharacter.removeAnimationData("Hand Pose");

            // restart motions
            foreach (KeyValuePair<LLUUID, float> motion_pair in active_motions)
            {
                startMotion(motion_pair.Key, motion_pair.Value);
            }
        }

        public void pauseAllMotions()
        {
            if (!mPaused)
            {
                mPaused = true;
                mPausedFrame = mCharacter.getHost().getFrameCount();
            }
        }

        public void unpauseAllMotions()
        {
            if (mPaused)
            {
                mPaused = false;
            }
        }

        public bool isPaused() => mPaused;
        public int getPausedFrame() => mPausedFrame;

        public LLPoseBlender getPoseBlender() => mPoseBlender;

        public bool isMotionLoaded(LLMotion motion) => mLoadedMotions.contains(motion);
    }
}
