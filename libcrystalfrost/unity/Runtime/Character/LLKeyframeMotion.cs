// Part of libcrystalfrost (LGPL 2.1). Translated from Firestorm's indra/llcharacter/llkeyframemotion.cpp/.h
// (LLKeyframeMotion, its curves, joint constraints and asset deserialization, LLKeyframeDataCache), function by
// function, with the same arithmetic and order of operations.

using System;
using System.Collections.Generic;
using System.Runtime.CompilerServices;

namespace CrystalFrost.Runtime.Character
{
    /// <summary>
    /// llkeyframemotion.h LLKeyframeMotion: plays an animation asset (.anim). Also the base of LLKeyframeStandMotion,
    /// LLKeyframeWalkMotion and LLKeyframeFallMotion, which override the callbacks and call these as base.*.
    /// </summary>
    public class LLKeyframeMotion : LLMotion
    {
        public const float MIN_REQUIRED_PIXEL_AREA_KEYFRAME = 40.0f;
        public const int MAX_CHAIN_LENGTH = 4;
        public const int KEYFRAME_MOTION_VERSION = 1;
        public const int KEYFRAME_MOTION_SUBVERSION = 0;

        // llkeyframemotion.cpp globals
        private const float JOINT_LENGTH_K = 0.7f;
        private const int MAX_ITERATIONS = 20;
        private const int MIN_ITERATIONS = 1;
        private const int MIN_ITERATION_COUNT = 2;
        private const float MAX_PIXEL_AREA_CONSTRAINTS = 80000.0f;
        private const float MIN_PIXEL_AREA_CONSTRAINTS = 1000.0f;
        private const float MIN_ACCELERATION_SQUARED = 0.0005f * 0.0005f;
        private const float MAX_CONSTRAINTS = 10;

        private static readonly LLUUID female_land_anim = new LLUUID("ca1baf4d-0a18-5a1f-0330-e4bd1e71f09e");
        private static readonly LLUUID formal_female_land_anim = new LLUUID("6a9a173b-61fa-3ad5-01fa-a851cfc5f66a");

        public enum AssetStatus { ASSET_LOADED, ASSET_FETCHED, ASSET_NEEDS_FETCH, ASSET_FETCH_FAILED, ASSET_UNDEFINED }

        public enum InterpolationType { IT_STEP, IT_LINEAR, IT_SPLINE }

        //-------------------------------------------------------------------------
        // keys and curves
        //-------------------------------------------------------------------------

        public struct ScaleKey
        {
            public float mTime;
            public LLVector3 mScale;
            public ScaleKey(float time, LLVector3 scale) { mTime = time; mScale = scale; }
        }

        public struct RotationKey
        {
            public float mTime;
            public LLQuaternion mRotation;
            public RotationKey(float time, LLQuaternion rotation) { mTime = time; mRotation = rotation; }
            /// <summary>RotationKey(): mRotation is the identity (LLQuaternion's default constructor).</summary>
            public static RotationKey Default => new RotationKey(0f, LLQuaternion.DEFAULT);
        }

        public struct PositionKey
        {
            public float mTime;
            public LLVector3 mPosition;
            public PositionKey(float time, LLVector3 position) { mTime = time; mPosition = position; }
        }

        /// <summary>
        /// std::map&lt;F32, Key&gt;. CF-DEVIATION: two parallel sorted lists (times, keys) so lower_bound is a binary
        /// search without allocation; insertion with an existing time replaces the key, as operator[] does.
        /// </summary>
        public sealed class KeyMap<T>
        {
            private readonly List<float> mTimes = new List<float>();
            private readonly List<T> mValues = new List<T>();

            public int size() => mTimes.Count;
            public bool empty() => mTimes.Count == 0;
            public float timeAt(int i) => mTimes[i];
            public T valueAt(int i) => mValues[i];

            /// <summary>mKeys[time] = key.</summary>
            public void set(float time, T key)
            {
                int i = lower_bound(time);
                if (i < mTimes.Count && mTimes[i] == time)
                {
                    mValues[i] = key;
                }
                else
                {
                    mTimes.Insert(i, time);
                    mValues.Insert(i, key);
                }
            }

            /// <summary>lower_bound(time): the first index whose time is not less than time (size() if none).</summary>
            public int lower_bound(float time)
            {
                int lo = 0, hi = mTimes.Count;
                while (lo < hi)
                {
                    int mid = (lo + hi) >> 1;
                    if (mTimes[mid] < time)
                    {
                        lo = mid + 1;
                    }
                    else
                    {
                        hi = mid;
                    }
                }
                return lo;
            }

            public void clear()
            {
                mTimes.Clear();
                mValues.Clear();
            }
        }

        public sealed class ScaleCurve
        {
            public InterpolationType mInterpolationType = InterpolationType.IT_LINEAR;
            public int mNumKeys;
            public readonly KeyMap<ScaleKey> mKeys = new KeyMap<ScaleKey>();
            public ScaleKey mLoopInKey;
            public ScaleKey mLoopOutKey;

            /// <summary>getValue(time, duration): step/linear between the keys around time; clamped outside them.</summary>
            public LLVector3 getValue(float time, float duration)
            {
                LLVector3 value;
                if (mKeys.empty())
                {
                    value = default;
                    return value;
                }

                int right = mKeys.lower_bound(time);
                if (right == mKeys.size())
                {
                    // Past last key
                    --right;
                    value = mKeys.valueAt(right).mScale;
                }
                else if (right == 0 || mKeys.timeAt(right) == time)
                {
                    // Before first key or exactly on a key
                    value = mKeys.valueAt(right).mScale;
                }
                else
                {
                    // Between two keys (Firestorm's "right == end -> mLoopInKey" branch here is unreachable)
                    int left = right - 1;
                    float index_before = mKeys.timeAt(left);
                    float index_after = mKeys.timeAt(right);
                    ScaleKey scale_before = mKeys.valueAt(left);
                    ScaleKey scale_after = mKeys.valueAt(right);

                    float u = (time - index_before) / (index_after - index_before);
                    value = interp(u, scale_before, scale_after);
                }
                return value;
            }

            public LLVector3 interp(float u, ScaleKey before, ScaleKey after)
            {
                switch (mInterpolationType)
                {
                    case InterpolationType.IT_STEP:
                        return before.mScale;
                    default:
                        return LLVector3.lerp(before.mScale, after.mScale, u);
                }
            }
        }

        public sealed class RotationCurve
        {
            public InterpolationType mInterpolationType = InterpolationType.IT_LINEAR;
            public int mNumKeys;
            public readonly KeyMap<RotationKey> mKeys = new KeyMap<RotationKey>();
            public RotationKey mLoopInKey = RotationKey.Default;
            public RotationKey mLoopOutKey = RotationKey.Default;

            public LLQuaternion getValue(float time, float duration)
            {
                LLQuaternion value;
                if (mKeys.empty())
                {
                    value = LLQuaternion.DEFAULT;
                    return value;
                }

                int right = mKeys.lower_bound(time);
                if (right == mKeys.size())
                {
                    // Past last key
                    --right;
                    value = mKeys.valueAt(right).mRotation;
                }
                else if (right == 0 || mKeys.timeAt(right) == time)
                {
                    // Before first key or exactly on a key
                    value = mKeys.valueAt(right).mRotation;
                }
                else
                {
                    // Between two keys (Firestorm's "right == end -> mLoopInKey" branch here is unreachable)
                    int left = right - 1;
                    float index_before = mKeys.timeAt(left);
                    float index_after = mKeys.timeAt(right);
                    RotationKey rot_before = mKeys.valueAt(left);
                    RotationKey rot_after = mKeys.valueAt(right);

                    float u = (time - index_before) / (index_after - index_before);
                    value = interp(u, rot_before, rot_after);
                }
                return value;
            }

            public LLQuaternion interp(float u, RotationKey before, RotationKey after)
            {
                switch (mInterpolationType)
                {
                    case InterpolationType.IT_STEP:
                        return before.mRotation;
                    default:
                        return LLQuaternion.nlerp(u, before.mRotation, after.mRotation);
                }
            }
        }

        public sealed class PositionCurve
        {
            public InterpolationType mInterpolationType = InterpolationType.IT_LINEAR;
            public int mNumKeys;
            public readonly KeyMap<PositionKey> mKeys = new KeyMap<PositionKey>();
            public PositionKey mLoopInKey;
            public PositionKey mLoopOutKey;

            public LLVector3 getValue(float time, float duration)
            {
                LLVector3 value;
                if (mKeys.empty())
                {
                    value = default;
                    return value;
                }

                int right = mKeys.lower_bound(time);
                if (right == mKeys.size())
                {
                    // Past last key
                    --right;
                    value = mKeys.valueAt(right).mPosition;
                }
                else if (right == 0 || mKeys.timeAt(right) == time)
                {
                    // Before first key or exactly on a key
                    value = mKeys.valueAt(right).mPosition;
                }
                else
                {
                    // Between two keys (Firestorm's "right == end -> mLoopInKey" branch here is unreachable)
                    int left = right - 1;
                    float index_before = mKeys.timeAt(left);
                    float index_after = mKeys.timeAt(right);
                    PositionKey pos_before = mKeys.valueAt(left);
                    PositionKey pos_after = mKeys.valueAt(right);

                    float u = (time - index_before) / (index_after - index_before);
                    value = interp(u, pos_before, pos_after);
                }
                return value;
            }

            public LLVector3 interp(float u, PositionKey before, PositionKey after)
            {
                switch (mInterpolationType)
                {
                    case InterpolationType.IT_STEP:
                        return before.mPosition;
                    default:
                        return LLVector3.lerp(before.mPosition, after.mPosition, u);
                }
            }
        }

        /// <summary>JointMotion: one joint's curves.</summary>
        public sealed class JointMotion
        {
            public readonly PositionCurve mPositionCurve = new PositionCurve();
            public readonly RotationCurve mRotationCurve = new RotationCurve();
            public readonly ScaleCurve mScaleCurve = new ScaleCurve();
            public string mJointName = "";
            public uint mUsage;
            public LLJoint.JointPriority mPriority;

            /// <summary>update(joint_state, time, duration): the curves' values at time into the joint state.</summary>
            public void update(LLJointState joint_state, float time, float duration)
            {
                // this value being 0 is the cause of https://jira.lindenlab.com/browse/SL-22678
                if (joint_state == null)
                {
                    return;
                }

                uint usage = joint_state.getUsage();

                // update scale component of joint state
                if ((usage & LLJointState.SCALE) != 0 && mScaleCurve.mNumKeys != 0)
                {
                    joint_state.setScale(mScaleCurve.getValue(time, duration));
                }

                // update rotation component of joint state
                if ((usage & LLJointState.ROT) != 0 && mRotationCurve.mNumKeys != 0)
                {
                    joint_state.setRotation(mRotationCurve.getValue(time, duration));
                }

                // update position component of joint state
                if ((usage & LLJointState.POS) != 0 && mPositionCurve.mNumKeys != 0)
                {
                    joint_state.setPosition(mPositionCurve.getValue(time, duration));
                }
            }
        }

        /// <summary>JointConstraintSharedData: one constraint as the asset declares it.</summary>
        public sealed class JointConstraintSharedData
        {
            public int mSourceConstraintVolume;
            public LLVector3 mSourceConstraintOffset;
            public int mTargetConstraintVolume;
            public LLVector3 mTargetConstraintOffset;
            public LLVector3 mTargetConstraintDir;
            public int mChainLength;
            public int[] mJointStateIndices;
            public float mEaseInStartTime;
            public float mEaseInStopTime;
            public float mEaseOutStartTime;
            public float mEaseOutStopTime;
            public bool mUseTargetOffset;
            public LLBVHConsts.EConstraintType mConstraintType = LLBVHConsts.EConstraintType.CONSTRAINT_TYPE_POINT;
            public LLBVHConsts.EConstraintTargetType mConstraintTargetType = LLBVHConsts.EConstraintTargetType.CONSTRAINT_TARGET_TYPE_BODY;
        }

        /// <summary>JointConstraint: a motion instance's running state for one shared constraint.</summary>
        public sealed class JointConstraint
        {
            public readonly JointConstraintSharedData mSharedData;
            public float mWeight;
            public float mTotalLength;
            // CF-DEVIATION: Firestorm's arrays are [MAX_CHAIN_LENGTH] although a chain may be longer (the length comes
            // from a byte and is only checked against the joint count), which overruns them; here they are sized to
            // max(MAX_CHAIN_LENGTH, chain length + 1). Valid assets behave identically.
            public readonly LLVector3[] mPositions;
            public readonly float[] mJointLengths;
            public readonly float[] mJointLengthFractions;
            public bool mActive;
            public LLVector3d mGroundPos;
            public LLVector3 mGroundNorm;
            public LLJoint mSourceVolume;
            public LLJoint mTargetVolume;
            public float mFixupDistanceRMS;

            // CF-DEVIATION: applyConstraint's local arrays, kept here so a per-frame update does not allocate.
            internal readonly LLVector3[] tmpPositions;
            internal readonly LLVector3[] tmpVelocities;
            internal readonly LLQuaternion[] tmpOldRots;

            public JointConstraint(JointConstraintSharedData shared_data)
            {
                mSharedData = shared_data;
                int n = Math.Max(MAX_CHAIN_LENGTH, shared_data.mChainLength + 1);
                mPositions = new LLVector3[n];
                mJointLengths = new float[n];
                mJointLengthFractions = new float[n];
                tmpPositions = new LLVector3[n];
                tmpVelocities = new LLVector3[n];
                tmpOldRots = new LLQuaternion[n];
                mWeight = 0f;
                mTotalLength = 0f;
                mActive = false;
                mSourceVolume = null;
                mTargetVolume = null;
                mFixupDistanceRMS = 0f;
            }
        }

        /// <summary>
        /// JointMotionList: an asset's parsed data, shared by every instance of the animation through
        /// LLKeyframeDataCache. mHandPose / mMaxPriority are boxes because "Hand Pose" / "Hand Pose Priority"
        /// animation data point at them (see LLCharacter.setAnimationData).
        /// </summary>
        public sealed class JointMotionList
        {
            public readonly List<JointMotion> mJointMotionArray = new List<JointMotion>();
            public float mDuration;
            public bool mLoop;
            public float mLoopInPoint;
            public float mLoopOutPoint;
            public float mEaseInDuration;
            public float mEaseOutDuration;
            public LLJoint.JointPriority mBasePriority = LLJoint.JointPriority.LOW_PRIORITY;
            public readonly StrongBox<LLHandMotion.eHandPose> mHandPose = new StrongBox<LLHandMotion.eHandPose>(LLHandMotion.eHandPose.HAND_POSE_SPREAD);
            public readonly StrongBox<LLJoint.JointPriority> mMaxPriority = new StrongBox<LLJoint.JointPriority>(LLJoint.JointPriority.LOW_PRIORITY);
            /// <summary>std::list with push_front: newest (last read) first.</summary>
            public readonly List<JointConstraintSharedData> mConstraints = new List<JointConstraintSharedData>();
            public readonly LLBBoxLocal mPelvisBBox = new LLBBoxLocal();
            /// <summary>mEmoteName is a facial motion, but it's necessary to appear here so that it's cached.</summary>
            public string mEmoteName = "";
            public LLUUID mEmoteID;

            public JointMotion getJointMotion(int index) => mJointMotionArray[index];
            public int getNumJointMotions() => mJointMotionArray.Count;
        }

        //-------------------------------------------------------------------------
        // instance state
        //-------------------------------------------------------------------------

        protected JointMotionList mJointMotionList;
        protected readonly List<LLJointState> mJointStates = new List<LLJointState>();
        protected LLJoint mPelvisp;
        protected LLCharacter mCharacter;
        /// <summary>std::list with push_front.</summary>
        protected readonly List<JointConstraint> mConstraints = new List<JointConstraint>();
        protected uint mLastSkeletonSerialNum;
        protected float mLastUpdateTime;
        protected float mLastLoopedTime;
        protected AssetStatus mAssetStatus;

        public LLKeyframeMotion(LLUUID id) : base(id)
        {
            mJointMotionList = null;
            mPelvisp = null;
            mCharacter = null;
            mLastSkeletonSerialNum = 0;
            mLastUpdateTime = 0f;
            mLastLoopedTime = 0f;
            mAssetStatus = AssetStatus.ASSET_UNDEFINED;
        }

        /// <summary>create(id): the static constructor all subclasses implement and register.</summary>
        public static LLMotion create(LLUUID id) => new LLKeyframeMotion(id);

        protected LLJointState getJointState(int index)
        {
            if (index < 0 || index >= mJointStates.Count)
            {
                throw new IndexOutOfRangeException("llassert_always(index < mJointStates.size())");
            }
            return mJointStates[index];
        }

        protected LLJoint getJoint(int index)
        {
            if (index < 0 || index >= mJointStates.Count)
            {
                throw new IndexOutOfRangeException("llassert_always(index < mJointStates.size())");
            }
            return mJointStates[index].getJoint();
        }

        //-------------------------------------------------------------------------
        // animation callbacks
        //-------------------------------------------------------------------------

        public override bool getLoop() => mJointMotionList != null && mJointMotionList.mLoop;
        public override float getDuration() => mJointMotionList != null ? mJointMotionList.mDuration : 0f;
        public override float getEaseInDuration() => mJointMotionList != null ? mJointMotionList.mEaseInDuration : 0f;
        public override float getEaseOutDuration() => mJointMotionList != null ? mJointMotionList.mEaseOutDuration : 0f;
        public override LLJoint.JointPriority getPriority() => mJointMotionList != null ? mJointMotionList.mBasePriority : LLJoint.JointPriority.LOW_PRIORITY;
        public override int getNumJointMotions() => mJointMotionList != null ? mJointMotionList.getNumJointMotions() : 0;
        public override LLMotionBlendType getBlendType() => LLMotionBlendType.NORMAL_BLEND;
        public override float getMinPixelArea() => MIN_REQUIRED_PIXEL_AREA_KEYFRAME;

        /// <summary>
        /// onInitialize(character): ready when the keyframe data is cached or the asset bytes are at hand; otherwise
        /// STATUS_HOLD while LLAnimationAssetStore fetches them (see its summary for the whole flow).
        /// </summary>
        public override LLMotionInitStatus onInitialize(LLCharacter character)
        {
            mCharacter = character;

            // asset already loaded?
            switch (mAssetStatus)
            {
                case AssetStatus.ASSET_NEEDS_FETCH:
                    // request asset
                    mAssetStatus = AssetStatus.ASSET_FETCHED;

                    if (mID.notNull())
                    {
                        LLAnimationAssetStore.getAssetData(mID, mCharacter);
                    }
                    else
                    {
                        LLCharacterLog.info("Attempted to fetch animation '" + mName + "' with null id for character " + mCharacter.getID());
                    }

                    return LLMotionInitStatus.STATUS_HOLD;
                case AssetStatus.ASSET_FETCHED:
                    return LLMotionInitStatus.STATUS_HOLD;
                case AssetStatus.ASSET_FETCH_FAILED:
                    return LLMotionInitStatus.STATUS_FAILURE;
                case AssetStatus.ASSET_LOADED:
                    return LLMotionInitStatus.STATUS_SUCCESS;
                default:
                    // we don't know what state the asset is in yet, so keep going
                    // check keyframe cache first then file cache then asset request
                    break;
            }

            JointMotionList joint_motion_list = LLKeyframeDataCache.getKeyframeData(getID());

            if (joint_motion_list != null)
            {
                // motion already existed in cache, so grab it
                mJointMotionList = joint_motion_list;

                // don't forget to allocate joint states; set up joint states to point to character joints
                for (int i = 0; i < mJointMotionList.getNumJointMotions(); i++)
                {
                    JointMotion joint_motion = mJointMotionList.getJointMotion(i);
                    LLJoint joint = mCharacter.getJoint(joint_motion.mJointName);
                    if (joint != null)
                    {
                        var joint_state = new LLJointState();
                        mJointStates.Add(joint_state);
                        joint_state.setJoint(joint);
                        joint_state.setUsage(joint_motion.mUsage);
                        joint_state.setPriority(joint_motion.mPriority);
                    }
                    else
                    {
                        // add dummy joint state with no associated joint
                        mJointStates.Add(new LLJointState());
                    }
                }
                mAssetStatus = AssetStatus.ASSET_LOADED;
                setupPose();
                return LLMotionInitStatus.STATUS_SUCCESS;
            }

            // Load the asset from the local cache (LLFileSystem(mID, AT_ANIMATION))
            if (!LLAnimationAssetStore.getAssetBytes(mID, out byte[] anim_data))
            {
                // request asset over network on next call to load
                mAssetStatus = AssetStatus.ASSET_NEEDS_FETCH;
                return LLMotionInitStatus.STATUS_HOLD;
            }

            var dp = new LLDataPackerBinaryBuffer(anim_data, anim_data.Length);

            bool ok;
            try
            {
                ok = deserialize(dp, getID());
            }
            catch (Exception ex) when (ex is IndexOutOfRangeException || ex is ArgumentException || ex is InvalidOperationException)
            {
                // CF-DEVIATION: a malformed asset that would read out of bounds in C++ fails here instead
                LLCharacterLog.warn("Failed to decode asset for animation " + getName() + ":" + getID() + " error: " + ex.Message);
                ok = false;
            }
            if (!ok)
            {
                LLCharacterLog.warn("Failed to decode asset for animation " + getName() + ":" + getID());
                mAssetStatus = AssetStatus.ASSET_FETCH_FAILED;
                return LLMotionInitStatus.STATUS_FAILURE;
            }

            mAssetStatus = AssetStatus.ASSET_LOADED;
            return LLMotionInitStatus.STATUS_SUCCESS;
        }

        /// <summary>setupPose(): valid joint states into the pose, constraints instantiated, loop keys set up.</summary>
        protected bool setupPose()
        {
            // add all valid joint states to the pose
            for (int jm = 0; jm < mJointMotionList.getNumJointMotions(); jm++)
            {
                LLJointState joint_state = getJointState(jm);
                if (joint_state.getJoint() != null)
                {
                    addJointState(joint_state);
                }
            }

            // initialize joint constraints
            foreach (JointConstraintSharedData shared_constraintp in mJointMotionList.mConstraints)
            {
                var constraintp = new JointConstraint(shared_constraintp);
                initializeConstraint(constraintp);
                mConstraints.Insert(0, constraintp);
            }

            if (mJointMotionList.mConstraints.Count != 0)
            {
                mPelvisp = mCharacter.getJoint("mPelvis");
                if (mPelvisp == null)
                {
                    return false;
                }
            }

            // setup loop keys
            setLoopIn(mJointMotionList.mLoopInPoint);
            setLoopOut(mJointMotionList.mLoopOutPoint);

            return true;
        }

        /// <summary>onActivate(): starts the asset's emote (if any, and not already active).</summary>
        protected internal override bool onActivate()
        {
            // If the keyframe anim has an associated emote, trigger it.
            if (mJointMotionList.mEmoteID.notNull())
            {
                // don't start emote if already active to avoid recursion
                if (!mCharacter.isMotionActive(mJointMotionList.mEmoteID))
                {
                    mCharacter.startMotion(mJointMotionList.mEmoteID);
                }
            }

            mLastLoopedTime = 0f;

            return true;
        }

        /// <summary>onUpdate(time, joint_mask): loop wrapping, keyframes, constraints; false once past the duration.</summary>
        public override bool onUpdate(float time, byte[] joint_mask)
        {
            time = LLMathConst.llmax(0f, time);

            if (mJointMotionList.mLoop)
            {
                if (mJointMotionList.mDuration == 0.0f)
                {
                    time = 0f;
                    mLastLoopedTime = 0.0f;
                }
                else if (mStopped)
                {
                    mLastLoopedTime = LLMathConst.llmin(mJointMotionList.mDuration, mLastLoopedTime + time - mLastUpdateTime);
                }
                else if (time > mJointMotionList.mLoopOutPoint)
                {
                    if ((mJointMotionList.mLoopOutPoint - mJointMotionList.mLoopInPoint) == 0f)
                    {
                        mLastLoopedTime = mJointMotionList.mLoopOutPoint;
                    }
                    else
                    {
                        mLastLoopedTime = mJointMotionList.mLoopInPoint +
                            (time - mJointMotionList.mLoopOutPoint) % (mJointMotionList.mLoopOutPoint - mJointMotionList.mLoopInPoint);
                    }
                }
                else
                {
                    mLastLoopedTime = time;
                }
            }
            else
            {
                mLastLoopedTime = time;
            }

            applyKeyframes(mLastLoopedTime);

            applyConstraints(mLastLoopedTime, joint_mask);

            mLastUpdateTime = time;

            return mLastLoopedTime <= mJointMotionList.mDuration;
        }

        /// <summary>applyKeyframes(time): the curves into the joint states, then the hand pose animation data.</summary>
        protected void applyKeyframes(float time)
        {
            for (int i = 0; i < mJointMotionList.getNumJointMotions(); i++)
            {
                mJointMotionList.getJointMotion(i).update(mJointStates[i], time, mJointMotionList.mDuration);
            }

            if (mCharacter.getAnimationData("Hand Pose Priority") is StrongBox<LLJoint.JointPriority> pose_priority)
            {
                if (mJointMotionList.mMaxPriority.Value >= pose_priority.Value)
                {
                    mCharacter.setAnimationData("Hand Pose", mJointMotionList.mHandPose);
                    mCharacter.setAnimationData("Hand Pose Priority", mJointMotionList.mMaxPriority);
                }
            }
            else
            {
                mCharacter.setAnimationData("Hand Pose", mJointMotionList.mHandPose);
                mCharacter.setAnimationData("Hand Pose Priority", mJointMotionList.mMaxPriority);
            }
        }

        /// <summary>applyConstraints(time, joint_mask): re-initialized when the skeleton changed, then each applied.</summary>
        protected void applyConstraints(float time, byte[] joint_mask)
        {
            // re-init constraints if skeleton has changed
            if (mCharacter.getSkeletonSerialNum() != mLastSkeletonSerialNum)
            {
                mLastSkeletonSerialNum = mCharacter.getSkeletonSerialNum();
                foreach (JointConstraint constraintp in mConstraints)
                {
                    initializeConstraint(constraintp);
                }
            }

            // apply constraints
            foreach (JointConstraint constraintp in mConstraints)
            {
                applyConstraint(constraintp, time, joint_mask);
            }
        }

        public override void onDeactivate()
        {
            foreach (JointConstraint constraintp in mConstraints)
            {
                deactivateConstraint(constraintp);
            }
        }

        /// <summary>
        /// setStopTime(time) (time in seconds since character creation): a looping motion with a loop-out point before
        /// its end plays on to the end of the current loop and its tail before easing out.
        /// </summary>
        public override void setStopTime(float time)
        {
            base.setStopTime(time);

            if (mJointMotionList.mLoop && mJointMotionList.mLoopOutPoint != mJointMotionList.mDuration)
            {
                float start_loop_time = mActivationTimestamp + mJointMotionList.mLoopInPoint;
                float loop_fraction_time;
                if (mJointMotionList.mLoopOutPoint == mJointMotionList.mLoopInPoint)
                {
                    loop_fraction_time = 0f;
                }
                else
                {
                    loop_fraction_time = (time - start_loop_time) % (mJointMotionList.mLoopOutPoint - mJointMotionList.mLoopInPoint);
                }
                mStopTimestamp = LLMathConst.llmax(time,
                    (time - loop_fraction_time) + (mJointMotionList.mDuration - mJointMotionList.mLoopInPoint) - getEaseOutDuration());
            }
        }

        protected void initializeConstraint(JointConstraint constraint)
        {
            JointConstraintSharedData shared_data = constraint.mSharedData;

            int joint_num;
            LLVector3 source_pos = mCharacter.getVolumePos(shared_data.mSourceConstraintVolume, shared_data.mSourceConstraintOffset);
            LLJoint cur_joint = getJoint(shared_data.mJointStateIndices[0]);
            if (cur_joint == null)
            {
                return;
            }

            float source_pos_offset = LLVector3.dist_vec(source_pos, cur_joint.getWorldPosition());

            constraint.mTotalLength = constraint.mJointLengths[0] = LLVector3.dist_vec(cur_joint.getParent().getWorldPosition(), source_pos);

            // grab joint lengths
            for (joint_num = 1; joint_num < shared_data.mChainLength; joint_num++)
            {
                cur_joint = getJointState(shared_data.mJointStateIndices[joint_num]).getJoint();
                if (cur_joint == null)
                {
                    return;
                }
                constraint.mJointLengths[joint_num] = LLVector3.dist_vec(cur_joint.getWorldPosition(), cur_joint.getParent().getWorldPosition());
                constraint.mTotalLength += constraint.mJointLengths[joint_num];
            }

            // store fraction of total chain length so we know how to shear the entire chain towards the goal position
            for (joint_num = 1; joint_num < shared_data.mChainLength; joint_num++)
            {
                constraint.mJointLengthFractions[joint_num] = constraint.mJointLengths[joint_num] / constraint.mTotalLength;
            }

            // add last step in chain, from final joint to constraint position
            constraint.mTotalLength += source_pos_offset;

            constraint.mSourceVolume = mCharacter.findCollisionVolume(shared_data.mSourceConstraintVolume);
            constraint.mTargetVolume = mCharacter.findCollisionVolume(shared_data.mTargetConstraintVolume);
        }

        protected void activateConstraint(JointConstraint constraint)
        {
            JointConstraintSharedData shared_data = constraint.mSharedData;
            constraint.mActive = true;
            int joint_num;

            // grab ground position if we need to
            if (shared_data.mConstraintTargetType == LLBVHConsts.EConstraintTargetType.CONSTRAINT_TARGET_TYPE_GROUND)
            {
                LLVector3 source_pos = mCharacter.getVolumePos(shared_data.mSourceConstraintVolume, shared_data.mSourceConstraintOffset);
                mCharacter.getGround(source_pos, out LLVector3 ground_pos_agent, out constraint.mGroundNorm);
                constraint.mGroundPos = mCharacter.getPosGlobalFromAgent(ground_pos_agent + shared_data.mTargetConstraintOffset);
            }

            for (joint_num = 1; joint_num < shared_data.mChainLength; joint_num++)
            {
                LLJoint cur_joint = getJoint(shared_data.mJointStateIndices[joint_num]);
                if (cur_joint == null)
                {
                    return;
                }
                constraint.mPositions[joint_num] = (cur_joint.getWorldPosition() - mPelvisp.getWorldPosition()) * ~mPelvisp.getWorldRotation();
            }

            constraint.mWeight = 1f;
        }

        protected void deactivateConstraint(JointConstraint constraintp)
        {
            if (constraintp.mSourceVolume != null)
            {
                constraintp.mSourceVolume.mUpdateXform = false;
            }

            if (constraintp.mSharedData.mConstraintTargetType != LLBVHConsts.EConstraintTargetType.CONSTRAINT_TARGET_TYPE_GROUND)
            {
                if (constraintp.mTargetVolume != null)
                {
                    constraintp.mTargetVolume.mUpdateXform = false;
                }
            }
            constraintp.mActive = false;
        }

        /// <summary>applyConstraint(constraint, time, joint_mask): the chain solve (or the pelvis-only positional constraint).</summary>
        protected void applyConstraint(JointConstraint constraint, float time, byte[] joint_mask)
        {
            JointConstraintSharedData shared_data = constraint.mSharedData;
            if (shared_data == null)
            {
                return;
            }

            LLVector3[] positions = constraint.tmpPositions;
            float[] joint_lengths = constraint.mJointLengths;
            LLVector3[] velocities = constraint.tmpVelocities;
            LLQuaternion[] old_rots = constraint.tmpOldRots;
            Array.Clear(positions, 0, positions.Length);
            Array.Clear(velocities, 0, velocities.Length);
            for (int i = 0; i < old_rots.Length; i++)
            {
                old_rots[i] = LLQuaternion.DEFAULT;
            }
            int joint_num;

            if (time < shared_data.mEaseInStartTime)
            {
                return;
            }

            if (time > shared_data.mEaseOutStopTime)
            {
                if (constraint.mActive)
                {
                    deactivateConstraint(constraint);
                }
                return;
            }

            if (!constraint.mActive || time < shared_data.mEaseInStopTime)
            {
                activateConstraint(constraint);
            }

            LLJoint root_joint = getJoint(shared_data.mJointStateIndices[shared_data.mChainLength]);
            if (root_joint == null)
            {
                return;
            }

            LLVector3 root_pos = root_joint.getWorldPosition();
            root_joint.getParent().getWorldRotation();

            //apply underlying keyframe animation to get nominal "kinematic" joint positions
            for (joint_num = 0; joint_num <= shared_data.mChainLength; joint_num++)
            {
                LLJoint cur_joint = getJoint(shared_data.mJointStateIndices[joint_num]);
                if (cur_joint == null)
                {
                    return;
                }

                if (joint_mask[cur_joint.getJointNum()] >= (0xff >> (7 - (int)getPriority())))
                {
                    // skip constraint
                    return;
                }
                old_rots[joint_num] = cur_joint.getRotation();
                cur_joint.setRotation(getJointState(shared_data.mJointStateIndices[joint_num]).getRotation());
            }

            LLVector3 keyframe_source_pos = mCharacter.getVolumePos(shared_data.mSourceConstraintVolume, shared_data.mSourceConstraintOffset);
            LLVector3 target_pos = default;

            switch (shared_data.mConstraintTargetType)
            {
                case LLBVHConsts.EConstraintTargetType.CONSTRAINT_TARGET_TYPE_GROUND:
                    target_pos = mCharacter.getPosAgentFromGlobal(constraint.mGroundPos);
                    break;
                case LLBVHConsts.EConstraintTargetType.CONSTRAINT_TARGET_TYPE_BODY:
                    target_pos = mCharacter.getVolumePos(shared_data.mTargetConstraintVolume, shared_data.mTargetConstraintOffset);
                    break;
                default:
                    break;
            }

            LLVector3 norm = default;
            LLJoint source_jointp;
            LLJoint target_jointp;

            if (shared_data.mConstraintType == LLBVHConsts.EConstraintType.CONSTRAINT_TYPE_PLANE)
            {
                switch (shared_data.mConstraintTargetType)
                {
                    case LLBVHConsts.EConstraintTargetType.CONSTRAINT_TARGET_TYPE_GROUND:
                        norm = constraint.mGroundNorm;
                        break;
                    case LLBVHConsts.EConstraintTargetType.CONSTRAINT_TARGET_TYPE_BODY:
                        target_jointp = mCharacter.findCollisionVolume(shared_data.mTargetConstraintVolume);
                        if (target_jointp != null)
                        {
                            // *FIX: do proper normal calculation for stretched spheres (inverse transpose)
                            norm = target_pos - target_jointp.getWorldPosition();
                        }

                        if (norm.isExactlyZero())
                        {
                            source_jointp = mCharacter.findCollisionVolume(shared_data.mSourceConstraintVolume);
                            norm = -1f * shared_data.mSourceConstraintOffset;
                            if (source_jointp != null)
                            {
                                norm = norm * source_jointp.getWorldRotation();
                            }
                        }
                        norm.normVec();
                        break;
                    default:
                        norm.clearVec();
                        break;
                }

                target_pos = keyframe_source_pos + (norm * LLVector3.Dot(target_pos - keyframe_source_pos, norm));
            }

            LLSmoothInterpolation smooth = mCharacter.getSmoothInterpolation();

            if (constraint.mSharedData.mChainLength != 0 &&
                LLVector3.dist_vec_squared(root_pos, target_pos) * 0.95f > constraint.mTotalLength * constraint.mTotalLength)
            {
                constraint.mWeight = smooth.lerp(constraint.mWeight, 0f, 0.1f);
            }
            else
            {
                constraint.mWeight = smooth.lerp(constraint.mWeight, 1f, 0.3f);
            }

            float weight = constraint.mWeight * ((shared_data.mEaseOutStopTime == 0f) ? 1f :
                LLMathConst.llmin(LLMathConst.clamp_rescale(time, shared_data.mEaseInStartTime, shared_data.mEaseInStopTime, 0f, 1f),
                                  LLMathConst.clamp_rescale(time, shared_data.mEaseOutStartTime, shared_data.mEaseOutStopTime, 1f, 0f)));

            LLVector3 source_to_target = target_pos - keyframe_source_pos;

            int max_iteration_count = LLMathConst.ll_round(LLMathConst.clamp_rescale(
                mCharacter.getPixelArea(),
                MAX_PIXEL_AREA_CONSTRAINTS,
                MIN_PIXEL_AREA_CONSTRAINTS,
                (float)MAX_ITERATIONS,
                (float)MIN_ITERATIONS));

            if (shared_data.mChainLength != 0)
            {
                LLJoint end_joint = getJoint(shared_data.mJointStateIndices[0]);

                if (end_joint == null)
                {
                    return;
                }

                LLQuaternion end_rot = end_joint.getWorldRotation();

                // slam start and end of chain to the proper positions (rest of chain stays put)
                positions[0] = LLVector3.lerp(keyframe_source_pos, target_pos, weight);
                positions[shared_data.mChainLength] = root_pos;

                // grab keyframe-specified positions of joints
                for (joint_num = 1; joint_num < shared_data.mChainLength; joint_num++)
                {
                    LLJoint cur_joint = getJoint(shared_data.mJointStateIndices[joint_num]);

                    if (cur_joint == null)
                    {
                        return;
                    }

                    LLVector3 kinematic_position = cur_joint.getWorldPosition() +
                        (source_to_target * constraint.mJointLengthFractions[joint_num]);

                    // convert intermediate joint positions to world coordinates
                    positions[joint_num] = (constraint.mPositions[joint_num] * mPelvisp.getWorldRotation()) + mPelvisp.getWorldPosition();
                    float time_constant = 1f / LLMathConst.clamp_rescale(constraint.mFixupDistanceRMS, 0f, 0.5f, 0.2f, 8f);
                    positions[joint_num] = LLVector3.lerp(positions[joint_num], kinematic_position,
                        smooth.getInterpolant(time_constant, false));
                }

                int iteration_count;
                for (iteration_count = 0; iteration_count < max_iteration_count; iteration_count++)
                {
                    int num_joints_finished = 0;
                    for (joint_num = 1; joint_num < shared_data.mChainLength; joint_num++)
                    {
                        // constraint to child
                        LLVector3 acceleration = (positions[joint_num - 1] - positions[joint_num]) *
                            (LLVector3.dist_vec(positions[joint_num], positions[joint_num - 1]) - joint_lengths[joint_num - 1]) * JOINT_LENGTH_K;
                        // constraint to parent
                        acceleration = acceleration + (positions[joint_num + 1] - positions[joint_num]) *
                            (LLVector3.dist_vec(positions[joint_num + 1], positions[joint_num]) - joint_lengths[joint_num]) * JOINT_LENGTH_K;

                        if (acceleration.magVecSquared() < MIN_ACCELERATION_SQUARED)
                        {
                            num_joints_finished++;
                        }

                        velocities[joint_num - 1] = velocities[joint_num - 1] * 0.7f;
                        positions[joint_num] = positions[joint_num] + (velocities[joint_num - 1] + (acceleration * 0.5f));
                        velocities[joint_num - 1] = velocities[joint_num - 1] + acceleration;
                    }

                    if ((iteration_count >= MIN_ITERATION_COUNT) &&
                        (num_joints_finished == shared_data.mChainLength - 1))
                    {
                        break;
                    }
                }

                for (joint_num = shared_data.mChainLength; joint_num > 0; joint_num--)
                {
                    LLJoint cur_joint = getJoint(shared_data.mJointStateIndices[joint_num]);

                    if (cur_joint == null)
                    {
                        return;
                    }
                    LLJoint child_joint = getJoint(shared_data.mJointStateIndices[joint_num - 1]);
                    if (child_joint == null)
                    {
                        return;
                    }

                    LLQuaternion parent_rot = cur_joint.getParent().getWorldRotation();

                    LLQuaternion cur_rot = cur_joint.getWorldRotation();
                    LLQuaternion fixup_rot;

                    LLVector3 target_at = positions[joint_num - 1] - positions[joint_num];
                    LLVector3 current_at;

                    // at bottom of chain, use point on collision volume, not joint position
                    if (joint_num == 1)
                    {
                        current_at = mCharacter.getVolumePos(shared_data.mSourceConstraintVolume, shared_data.mSourceConstraintOffset) -
                            cur_joint.getWorldPosition();
                    }
                    else
                    {
                        current_at = child_joint.getPosition() * cur_rot;
                    }
                    fixup_rot = LLQuaternion.shortestArc(current_at, target_at);

                    LLQuaternion target_rot = cur_rot * fixup_rot;
                    target_rot = target_rot * ~parent_rot;

                    if (weight != 1f)
                    {
                        LLQuaternion cur_rot2 = getJointState(shared_data.mJointStateIndices[joint_num]).getRotation();
                        target_rot = LLQuaternion.nlerp(weight, cur_rot2, target_rot);
                    }

                    getJointState(shared_data.mJointStateIndices[joint_num]).setRotation(target_rot);
                    cur_joint.setRotation(target_rot);
                }

                LLQuaternion end_local_rot = end_rot * ~end_joint.getParent().getWorldRotation();

                if (weight == 1f)
                {
                    getJointState(shared_data.mJointStateIndices[0]).setRotation(end_local_rot);
                }
                else
                {
                    LLQuaternion cur_rot = getJointState(shared_data.mJointStateIndices[0]).getRotation();
                    getJointState(shared_data.mJointStateIndices[0]).setRotation(LLQuaternion.nlerp(weight, cur_rot, end_local_rot));
                }

                // save simulated positions in pelvis-space and calculate total fixup distance
                constraint.mFixupDistanceRMS = 0f;
                float delta_time = LLMathConst.llmax(0.02f, LLMathConst.llabs(time - mLastUpdateTime));
                for (joint_num = 1; joint_num < shared_data.mChainLength; joint_num++)
                {
                    LLVector3 new_pos = (positions[joint_num] - mPelvisp.getWorldPosition()) * ~mPelvisp.getWorldRotation();
                    constraint.mFixupDistanceRMS += LLVector3.dist_vec_squared(new_pos, constraint.mPositions[joint_num]) / delta_time;
                    constraint.mPositions[joint_num] = new_pos;
                }
                constraint.mFixupDistanceRMS *= 1f / (constraint.mTotalLength * (float)(shared_data.mChainLength - 1));
                constraint.mFixupDistanceRMS = (float)Math.Sqrt(constraint.mFixupDistanceRMS);

                //reset old joint rots
                for (joint_num = 0; joint_num <= shared_data.mChainLength; joint_num++)
                {
                    LLJoint cur_joint = getJoint(shared_data.mJointStateIndices[joint_num]);
                    if (cur_joint == null)
                    {
                        return;
                    }

                    cur_joint.setRotation(old_rots[joint_num]);
                }
            }
            // simple positional constraint (pelvis only)
            else if ((getJointState(shared_data.mJointStateIndices[0]).getUsage() & LLJointState.POS) != 0)
            {
                LLVector3 delta = source_to_target * weight;
                LLJointState current_joint_state = getJointState(shared_data.mJointStateIndices[0]);
                LLQuaternion parent_rot = current_joint_state.getJoint().getParent().getWorldRotation();
                delta = delta * ~parent_rot;
                current_joint_state.setPosition(current_joint_state.getJoint().getPosition() + delta);
            }
        }

        /// <summary>
        /// deserialize(dp, asset_id, allow_invalid_joints): parse and validate a .anim asset (version 1.0, or the old
        /// 0.1 float format), resolving joint names through the character; on success the data is cached by UUID and
        /// the pose set up.
        /// </summary>
        public bool deserialize(LLDataPackerBinaryBuffer dp, LLUUID asset_id, bool allow_invalid_joints = true)
        {
            bool old_version = false;
            var joint_motion_list = new JointMotionList();

            string asset() => asset_id.asString() + ", char " + mCharacter.getID().asString();

            if (!dp.unpackU16(out ushort version, "version"))
            {
                LLCharacterLog.warn("can't read version number for animation " + asset());
                return false;
            }

            if (!dp.unpackU16(out ushort sub_version, "sub_version"))
            {
                LLCharacterLog.warn("can't read sub version number for animation " + asset());
                return false;
            }

            if (version == 0 && sub_version == 1)
            {
                old_version = true;
            }
            else if (version != KEYFRAME_MOTION_VERSION || sub_version != KEYFRAME_MOTION_SUBVERSION)
            {
                // LL_RELEASE build behaviour (a development build LL_ERRS here)
                LLCharacterLog.warn("Bad animation version " + version + "." + sub_version + " for animation " + asset());
                return false;
            }

            if (!dp.unpackS32(out int temp_priority, "base_priority"))
            {
                LLCharacterLog.warn("can't read animation base_priority for animation " + asset());
                return false;
            }
            joint_motion_list.mBasePriority = (LLJoint.JointPriority)temp_priority;

            if (joint_motion_list.mBasePriority >= LLJoint.JointPriority.ADDITIVE_PRIORITY)
            {
                joint_motion_list.mBasePriority = (LLJoint.JointPriority)((int)LLJoint.JointPriority.ADDITIVE_PRIORITY - 1);
                joint_motion_list.mMaxPriority.Value = joint_motion_list.mBasePriority;
            }
            else if (joint_motion_list.mBasePriority < LLJoint.JointPriority.USE_MOTION_PRIORITY)
            {
                LLCharacterLog.warn("bad animation base_priority " + (int)joint_motion_list.mBasePriority + " for animation " + asset());
                return false;
            }

            // get duration
            if (!dp.unpackF32(out joint_motion_list.mDuration, "duration"))
            {
                LLCharacterLog.warn("can't read duration for animation " + asset());
                return false;
            }

            if (joint_motion_list.mDuration > LLBVHConsts.MAX_ANIM_DURATION ||
                !LLMathConst.llfinite(joint_motion_list.mDuration))
            {
                LLCharacterLog.warn("invalid animation duration for animation " + asset());
                return false;
            }

            // get emote (optional)
            if (!dp.unpackString(out joint_motion_list.mEmoteName, "emote_name"))
            {
                LLCharacterLog.warn("can't read emote_name for animation " + asset());
                return false;
            }

            if (joint_motion_list.mEmoteName.Length != 0)
            {
                if (joint_motion_list.mEmoteName == mID.asString())
                {
                    LLCharacterLog.warn("Malformed animation mEmoteName==mID for animation " + asset());
                    return false;
                }
                // "Closed_Mouth" is a very popular emote name we should ignore
                if (joint_motion_list.mEmoteName == "Closed_Mouth")
                {
                    joint_motion_list.mEmoteName = "";
                }
                else
                {
                    joint_motion_list.mEmoteID = LLAnimationLibrary.gAnimLibrary.stringToAnimState(joint_motion_list.mEmoteName);
                    if (joint_motion_list.mEmoteID.isNull())
                    {
                        LLCharacterLog.warn("unknown emote_name '" + joint_motion_list.mEmoteName + "' for animation " + asset());
                        joint_motion_list.mEmoteName = "";
                    }
                }
            }

            // get loop
            if (!dp.unpackF32(out joint_motion_list.mLoopInPoint, "loop_in_point") ||
                !LLMathConst.llfinite(joint_motion_list.mLoopInPoint))
            {
                LLCharacterLog.warn("can't read loop point for animation " + asset());
                return false;
            }

            if (!dp.unpackF32(out joint_motion_list.mLoopOutPoint, "loop_out_point") ||
                !LLMathConst.llfinite(joint_motion_list.mLoopOutPoint))
            {
                LLCharacterLog.warn("can't read loop point for animation " + asset());
                return false;
            }

            if (!dp.unpackS32(out int loop, "loop"))
            {
                LLCharacterLog.warn("can't read loop for animation " + asset());
                return false;
            }
            joint_motion_list.mLoop = loop != 0;

            //SL-17206 hack to alter Female_land loop setting, while current behavior won't be changed serverside
            if (female_land_anim == asset_id || formal_female_land_anim == asset_id)
            {
                LLCharacterLog.warn("Animation " + asset() + " won't be looped.");
                joint_motion_list.mLoop = false;
            }

            // get easeIn and easeOut
            if (!dp.unpackF32(out joint_motion_list.mEaseInDuration, "ease_in_duration") ||
                !LLMathConst.llfinite(joint_motion_list.mEaseInDuration))
            {
                LLCharacterLog.warn("can't read easeIn for animation " + asset());
                return false;
            }

            if (!dp.unpackF32(out joint_motion_list.mEaseOutDuration, "ease_out_duration") ||
                !LLMathConst.llfinite(joint_motion_list.mEaseOutDuration))
            {
                LLCharacterLog.warn("can't read easeOut for animation " + asset());
                return false;
            }

            // get hand pose
            if (!dp.unpackU32(out uint word, "hand_pose"))
            {
                LLCharacterLog.warn("can't read hand pose for animation " + asset());
                return false;
            }

            if (word > (uint)LLHandMotion.eHandPose.NUM_HAND_POSES)
            {
                LLCharacterLog.warn("invalid LLHandMotion::eHandPose index: " + word + " for animation " + asset());
                return false;
            }

            joint_motion_list.mHandPose.Value = (LLHandMotion.eHandPose)word;

            // get number of joint motions
            int rotation_duplicates = 0;
            int position_duplicates = 0;
            if (!dp.unpackU32(out uint num_motions, "num_joints"))
            {
                LLCharacterLog.warn("can't read number of joints for animation " + asset());
                return false;
            }

            if (num_motions == 0)
            {
                LLCharacterLog.warn("no joints for animation " + asset());
                return false;
            }
            else if (num_motions > LLJointConst.LL_CHARACTER_MAX_ANIMATED_JOINTS)
            {
                LLCharacterLog.warn("too many joints for animation " + asset());
                return false;
            }

            joint_motion_list.mJointMotionArray.Clear();
            mJointStates.Clear();

            // initialize joint motions
            for (uint i = 0; i < num_motions; ++i)
            {
                var joint_motion = new JointMotion();
                joint_motion_list.mJointMotionArray.Add(joint_motion);

                if (!dp.unpackString(out string joint_name, "joint_name"))
                {
                    LLCharacterLog.warn("can't read joint name for animation " + asset());
                    return false;
                }

                if (joint_name == "mScreen" || joint_name == "mRoot")
                {
                    LLCharacterLog.warn("attempted to animate special " + joint_name + " joint for animation " + asset());
                    return false;
                }

                // find the corresponding joint
                LLJoint joint = mCharacter.getJoint(joint_name);
                if (joint != null)
                {
                    int joint_num = joint.getJointNum();
                    joint_name = joint.getName(); // canonical name in case this is an alias.
                    if ((joint_num >= LLJointConst.LL_CHARACTER_MAX_ANIMATED_JOINTS) || (joint_num < 0))
                    {
                        LLCharacterLog.warn("Joint will be omitted from animation: joint_num " + joint_num +
                                            " is outside of legal range [0-" + LLJointConst.LL_CHARACTER_MAX_ANIMATED_JOINTS +
                                            ") for joint " + joint.getName() + " for animation " + asset());
                        joint = null;
                    }
                }
                else
                {
                    LLCharacterLog.warn("invalid joint name: " + joint_name + " for animation " + asset());
                    if (!allow_invalid_joints)
                    {
                        return false;
                    }
                }

                joint_motion.mJointName = joint_name;

                var joint_state = new LLJointState();
                mJointStates.Add(joint_state);
                joint_state.setJoint(joint); // note: can accept NULL
                joint_state.setUsage(0);

                // get joint priority
                if (!dp.unpackS32(out int joint_priority, "joint_priority"))
                {
                    LLCharacterLog.warn("can't read joint priority. for animation " + asset());
                    return false;
                }

                if (joint_priority < (int)LLJoint.JointPriority.USE_MOTION_PRIORITY)
                {
                    LLCharacterLog.warn("joint priority unknown - too low. for animation " + asset());
                    return false;
                }

                joint_motion.mPriority = (LLJoint.JointPriority)joint_priority;
                if (joint_priority != (int)LLJoint.JointPriority.USE_MOTION_PRIORITY &&
                    joint_priority > (int)joint_motion_list.mMaxPriority.Value)
                {
                    joint_motion_list.mMaxPriority.Value = (LLJoint.JointPriority)joint_priority;
                }

                joint_state.setPriority((LLJoint.JointPriority)joint_priority);

                // scan rotation curve header
                if (!dp.unpackS32(out joint_motion.mRotationCurve.mNumKeys, "num_rot_keys") || joint_motion.mRotationCurve.mNumKeys < 0)
                {
                    LLCharacterLog.warn("can't read number of rotation keys for animation " + asset());
                    return false;
                }

                joint_motion.mRotationCurve.mInterpolationType = InterpolationType.IT_LINEAR;
                if (joint_motion.mRotationCurve.mNumKeys != 0)
                {
                    joint_state.setUsage(joint_state.getUsage() | LLJointState.ROT);
                }

                // scan rotation curve keys
                RotationCurve rCurve = joint_motion.mRotationCurve;

                for (int k = 0; k < joint_motion.mRotationCurve.mNumKeys; k++)
                {
                    float time;

                    if (old_version)
                    {
                        if (!dp.unpackF32(out time, "time") || !LLMathConst.llfinite(time))
                        {
                            LLCharacterLog.warn("can't read rotation key (" + k + ") for animation " + asset());
                            return false;
                        }
                    }
                    else
                    {
                        if (!dp.unpackU16(out ushort time_short, "time"))
                        {
                            LLCharacterLog.warn("can't read rotation key (" + k + ") for animation " + asset());
                            return false;
                        }

                        time = LLQuantize.U16_to_F32(time_short, 0f, joint_motion_list.mDuration);

                        if (time < 0 || time > joint_motion_list.mDuration)
                        {
                            LLCharacterLog.warn("invalid frame time for animation " + asset());
                            return false;
                        }
                    }

                    RotationKey rot_key = RotationKey.Default;
                    rot_key.mTime = time;

                    if (old_version)
                    {
                        if (!dp.unpackVector3(out LLVector3 rot_angles, "rot_angles"))
                        {
                            LLCharacterLog.warn("can't read rot_angles in rotation key (" + k + ") for animation " + asset());
                            return false;
                        }
                        if (!rot_angles.isFinite())
                        {
                            LLCharacterLog.warn("non-finite angle in rotation key (" + k + ") for animation " + asset());
                            return false;
                        }

                        LLQuaternion.Order ro = LLQuaternion.StringToOrder("ZYX");
                        rot_key.mRotation = LLQuaternion.mayaQ(rot_angles.X, rot_angles.Y, rot_angles.Z, ro);
                    }
                    else
                    {
                        if (!dp.unpackU16(out ushort x, "rot_angle_x"))
                        {
                            LLCharacterLog.warn("can't read rot_angle_x in rotation key (" + k + ") for animation " + asset());
                            return false;
                        }
                        if (!dp.unpackU16(out ushort y, "rot_angle_y"))
                        {
                            LLCharacterLog.warn("can't read rot_angle_y in rotation key (" + k + ") for animation " + asset());
                            return false;
                        }
                        if (!dp.unpackU16(out ushort z, "rot_angle_z"))
                        {
                            LLCharacterLog.warn("can't read rot_angle_z in rotation key (" + k + ") for animation " + asset());
                            return false;
                        }

                        LLVector3 rot_vec;
                        rot_vec.X = LLQuantize.U16_to_F32(x, -1f, 1f);
                        rot_vec.Y = LLQuantize.U16_to_F32(y, -1f, 1f);
                        rot_vec.Z = LLQuantize.U16_to_F32(z, -1f, 1f);

                        if (!rot_vec.isFinite())
                        {
                            LLCharacterLog.warn("non-finite angle in rotation key (" + k + ") for animation " + asset());
                            return false;
                        }
                        rot_key.mRotation.unpackFromVector3(rot_vec);
                    }

                    if (!rot_key.mRotation.isFinite())
                    {
                        LLCharacterLog.warn("non-finite angle in rotation key (" + k + ") for animation " + asset());
                        return false;
                    }

                    rCurve.mKeys.set(time, rot_key);
                }

                if (joint_motion.mRotationCurve.mNumKeys > joint_motion.mRotationCurve.mKeys.size())
                {
                    rotation_duplicates++;
                    LLCharacterLog.info("Motion " + asset() + " had duplicated rotation keys that were removed: " +
                                        joint_motion.mRotationCurve.mNumKeys + " > " + joint_motion.mRotationCurve.mKeys.size() +
                                        " (" + rotation_duplicates + ")");
                }

                // scan position curve header
                if (!dp.unpackS32(out joint_motion.mPositionCurve.mNumKeys, "num_pos_keys") || joint_motion.mPositionCurve.mNumKeys < 0)
                {
                    LLCharacterLog.warn("can't read number of position keys for animation " + asset());
                    return false;
                }

                joint_motion.mPositionCurve.mInterpolationType = InterpolationType.IT_LINEAR;
                if (joint_motion.mPositionCurve.mNumKeys != 0)
                {
                    joint_state.setUsage(joint_state.getUsage() | LLJointState.POS);
                }

                // scan position curve keys
                PositionCurve pCurve = joint_motion.mPositionCurve;
                bool is_pelvis = joint_motion.mJointName == "mPelvis";
                for (int k = 0; k < joint_motion.mPositionCurve.mNumKeys; k++)
                {
                    PositionKey pos_key = default;

                    if (old_version)
                    {
                        if (!dp.unpackF32(out pos_key.mTime, "time") || !LLMathConst.llfinite(pos_key.mTime))
                        {
                            LLCharacterLog.warn("can't read position key (" + k + ") for animation " + asset());
                            return false;
                        }
                    }
                    else
                    {
                        if (!dp.unpackU16(out ushort time_short, "time"))
                        {
                            LLCharacterLog.warn("can't read position key (" + k + ") for animation " + asset());
                            return false;
                        }

                        pos_key.mTime = LLQuantize.U16_to_F32(time_short, 0f, joint_motion_list.mDuration);
                    }

                    if (old_version)
                    {
                        if (!dp.unpackVector3(out pos_key.mPosition, "pos"))
                        {
                            LLCharacterLog.warn("can't read pos in position key (" + k + ") for animation " + asset());
                            return false;
                        }

                        //MAINT-6162
                        pos_key.mPosition.X = LLMathConst.llclamp(pos_key.mPosition.X, -LLJointConst.LL_MAX_PELVIS_OFFSET, LLJointConst.LL_MAX_PELVIS_OFFSET);
                        pos_key.mPosition.Y = LLMathConst.llclamp(pos_key.mPosition.Y, -LLJointConst.LL_MAX_PELVIS_OFFSET, LLJointConst.LL_MAX_PELVIS_OFFSET);
                        pos_key.mPosition.Z = LLMathConst.llclamp(pos_key.mPosition.Z, -LLJointConst.LL_MAX_PELVIS_OFFSET, LLJointConst.LL_MAX_PELVIS_OFFSET);
                    }
                    else
                    {
                        if (!dp.unpackU16(out ushort x, "pos_x"))
                        {
                            LLCharacterLog.warn("can't read pos_x in position key (" + k + ") for animation " + asset());
                            return false;
                        }
                        if (!dp.unpackU16(out ushort y, "pos_y"))
                        {
                            LLCharacterLog.warn("can't read pos_y in position key (" + k + ") for animation " + asset());
                            return false;
                        }
                        if (!dp.unpackU16(out ushort z, "pos_z"))
                        {
                            LLCharacterLog.warn("can't read pos_z in position key (" + k + ") for animation " + asset());
                            return false;
                        }

                        pos_key.mPosition.X = LLQuantize.U16_to_F32(x, -LLJointConst.LL_MAX_PELVIS_OFFSET, LLJointConst.LL_MAX_PELVIS_OFFSET);
                        pos_key.mPosition.Y = LLQuantize.U16_to_F32(y, -LLJointConst.LL_MAX_PELVIS_OFFSET, LLJointConst.LL_MAX_PELVIS_OFFSET);
                        pos_key.mPosition.Z = LLQuantize.U16_to_F32(z, -LLJointConst.LL_MAX_PELVIS_OFFSET, LLJointConst.LL_MAX_PELVIS_OFFSET);
                    }

                    if (!pos_key.mPosition.isFinite())
                    {
                        LLCharacterLog.warn("non-finite position in key for animation " + asset());
                        return false;
                    }

                    pCurve.mKeys.set(pos_key.mTime, pos_key);

                    if (is_pelvis)
                    {
                        joint_motion_list.mPelvisBBox.addPoint(pos_key.mPosition);
                    }
                }

                if (joint_motion.mPositionCurve.mNumKeys > joint_motion.mPositionCurve.mKeys.size())
                {
                    position_duplicates++;
                    LLCharacterLog.info("Motion " + asset() + " had duplicated position keys that were removed: " +
                                        joint_motion.mPositionCurve.mNumKeys + " > " + joint_motion.mPositionCurve.mKeys.size() +
                                        " (" + position_duplicates + ")");
                }

                joint_motion.mUsage = joint_state.getUsage();
            }

            // get number of constraints
            if (!dp.unpackS32(out int num_constraints, "num_constraints"))
            {
                LLCharacterLog.warn("can't read number of constraints for animation " + asset());
                return false;
            }

            if (num_constraints > MAX_CONSTRAINTS || num_constraints < 0)
            {
                LLCharacterLog.warn("Bad number of constraints... ignoring: " + num_constraints + " for animation " + asset());
            }
            else
            {
                // get constraints
                const int BIN_DATA_LENGTH = 16;
                var bin_data = new byte[BIN_DATA_LENGTH];
                for (int i = 0; i < num_constraints; ++i)
                {
                    // read in constraint data
                    var constraintp = new JointConstraintSharedData();

                    if (!dp.unpackU8(out byte b, "chain_length"))
                    {
                        LLCharacterLog.warn("can't read constraint chain length for animation " + asset());
                        return false;
                    }
                    constraintp.mChainLength = b;

                    if ((uint)constraintp.mChainLength > (uint)joint_motion_list.getNumJointMotions())
                    {
                        LLCharacterLog.warn("invalid constraint chain length for animation " + asset());
                        return false;
                    }

                    if (!dp.unpackU8(out b, "constraint_type"))
                    {
                        LLCharacterLog.warn("can't read constraint type for animation " + asset());
                        return false;
                    }

                    if (b >= (byte)LLBVHConsts.EConstraintType.NUM_CONSTRAINT_TYPES)
                    {
                        LLCharacterLog.warn("invalid constraint type for animation " + asset());
                        return false;
                    }
                    constraintp.mConstraintType = (LLBVHConsts.EConstraintType)b;

                    if (!dp.unpackBinaryDataFixed(bin_data, BIN_DATA_LENGTH, "source_volume"))
                    {
                        LLCharacterLog.warn("can't read source volume name for animation " + asset());
                        return false;
                    }

                    string str = cString(bin_data); // Ensure null termination
                    constraintp.mSourceConstraintVolume = mCharacter.getCollisionVolumeID(str);
                    if (constraintp.mSourceConstraintVolume == -1)
                    {
                        LLCharacterLog.warn("not a valid source constraint volume " + str + " for animation " + asset());
                        return false;
                    }

                    if (!dp.unpackVector3(out constraintp.mSourceConstraintOffset, "source_offset"))
                    {
                        LLCharacterLog.warn("can't read constraint source offset for animation " + asset());
                        return false;
                    }

                    if (!constraintp.mSourceConstraintOffset.isFinite())
                    {
                        LLCharacterLog.warn("non-finite constraint source offset for animation " + asset());
                        return false;
                    }

                    if (!dp.unpackBinaryDataFixed(bin_data, BIN_DATA_LENGTH, "target_volume"))
                    {
                        LLCharacterLog.warn("can't read target volume name for animation " + asset());
                        return false;
                    }

                    str = cString(bin_data);
                    if (str == "GROUND")
                    {
                        // constrain to ground
                        constraintp.mConstraintTargetType = LLBVHConsts.EConstraintTargetType.CONSTRAINT_TARGET_TYPE_GROUND;
                    }
                    else
                    {
                        constraintp.mConstraintTargetType = LLBVHConsts.EConstraintTargetType.CONSTRAINT_TARGET_TYPE_BODY;
                        constraintp.mTargetConstraintVolume = mCharacter.getCollisionVolumeID(str);
                        if (constraintp.mTargetConstraintVolume == -1)
                        {
                            LLCharacterLog.warn("not a valid target constraint volume " + str + " for animation " + asset());
                            return false;
                        }
                    }

                    if (!dp.unpackVector3(out constraintp.mTargetConstraintOffset, "target_offset"))
                    {
                        LLCharacterLog.warn("can't read constraint target offset for animation " + asset());
                        return false;
                    }

                    if (!constraintp.mTargetConstraintOffset.isFinite())
                    {
                        LLCharacterLog.warn("non-finite constraint target offset for animation " + asset());
                        return false;
                    }

                    if (!dp.unpackVector3(out constraintp.mTargetConstraintDir, "target_dir"))
                    {
                        LLCharacterLog.warn("can't read constraint target direction for animation " + asset());
                        return false;
                    }

                    if (!constraintp.mTargetConstraintDir.isFinite())
                    {
                        LLCharacterLog.warn("non-finite constraint target direction for animation " + asset());
                        return false;
                    }

                    if (!constraintp.mTargetConstraintDir.isExactlyZero())
                    {
                        constraintp.mUseTargetOffset = true;
                    }

                    if (!dp.unpackF32(out constraintp.mEaseInStartTime, "ease_in_start") || !LLMathConst.llfinite(constraintp.mEaseInStartTime))
                    {
                        LLCharacterLog.warn("can't read constraint ease in start time for animation " + asset());
                        return false;
                    }

                    if (!dp.unpackF32(out constraintp.mEaseInStopTime, "ease_in_stop") || !LLMathConst.llfinite(constraintp.mEaseInStopTime))
                    {
                        LLCharacterLog.warn("can't read constraint ease in stop time for animation " + asset());
                        return false;
                    }

                    if (!dp.unpackF32(out constraintp.mEaseOutStartTime, "ease_out_start") || !LLMathConst.llfinite(constraintp.mEaseOutStartTime))
                    {
                        LLCharacterLog.warn("can't read constraint ease out start time for animation " + asset());
                        return false;
                    }

                    if (!dp.unpackF32(out constraintp.mEaseOutStopTime, "ease_out_stop") || !LLMathConst.llfinite(constraintp.mEaseOutStopTime))
                    {
                        LLCharacterLog.warn("can't read constraint ease out stop time for animation " + asset());
                        return false;
                    }

                    LLJoint joint = mCharacter.findCollisionVolume(constraintp.mSourceConstraintVolume);
                    // get joint to which this collision volume is attached
                    if (joint == null)
                    {
                        return false;
                    }

                    constraintp.mJointStateIndices = new int[constraintp.mChainLength + 1]; // note: mChainLength is size-limited - comes from a byte

                    for (int ci = 0; ci < constraintp.mChainLength + 1; ci++)
                    {
                        LLJoint parent = joint.getParent();
                        if (parent == null)
                        {
                            LLCharacterLog.warn("Joint with no parent: " + joint.getName() + " Emote: " + joint_motion_list.mEmoteName +
                                                " for animation " + asset());
                            return false;
                        }
                        joint = parent;
                        constraintp.mJointStateIndices[ci] = -1;
                        for (int j = 0; j < joint_motion_list.getNumJointMotions(); j++)
                        {
                            LLJoint constraint_joint = getJoint(j);

                            if (constraint_joint == null)
                            {
                                LLCharacterLog.warn("Invalid joint " + j + " for animation " + asset());
                                return false;
                            }

                            if (constraint_joint == joint)
                            {
                                constraintp.mJointStateIndices[ci] = j;
                                break;
                            }
                        }
                        if (constraintp.mJointStateIndices[ci] < 0)
                        {
                            LLCharacterLog.warn("No joint index for constraint " + ci + " for animation " + asset());
                            return false;
                        }
                    }

                    joint_motion_list.mConstraints.Insert(0, constraintp);
                }
            }

            // *FIX: support cleanup of old keyframe data
            mJointMotionList = joint_motion_list;
            LLKeyframeDataCache.addKeyframeData(getID(), mJointMotionList);
            mAssetStatus = AssetStatus.ASSET_LOADED;

            setupPose();

            return true;
        }

        /// <summary>(char*)bin_data after bin_data[16] = 0: the bytes up to the first NUL.</summary>
        private static string cString(byte[] bin_data)
        {
            int n = 0;
            while (n < bin_data.Length && bin_data[n] != 0)
            {
                n++;
            }
            var chars = new char[n];
            for (int i = 0; i < n; i++)
            {
                chars[i] = (char)bin_data[i];
            }
            return new string(chars);
        }

        public bool isLoaded() => mJointMotionList != null;

        /// <summary>setLoop(loop) (a shared-data change, as in Firestorm).</summary>
        public void setLoop(bool loop)
        {
            if (mJointMotionList != null)
            {
                mJointMotionList.mLoop = loop;
                mSendStopTimestamp = LLMathConst.F32_MAX;
            }
        }

        public float getLoopIn() => mJointMotionList != null ? mJointMotionList.mLoopInPoint : 0f;
        public float getLoopOut() => mJointMotionList != null ? mJointMotionList.mLoopOutPoint : 0f;

        public void setHandPose(LLHandMotion.eHandPose pose)
        {
            if (mJointMotionList != null)
            {
                mJointMotionList.mHandPose.Value = pose;
            }
        }

        public LLHandMotion.eHandPose getHandPose() =>
            mJointMotionList != null ? mJointMotionList.mHandPose.Value : LLHandMotion.eHandPose.HAND_POSE_RELAXED;

        public float getLastUpdateTime() => mLastLoopedTime;

        public LLBBoxLocal getPelvisBBox() => mJointMotionList.mPelvisBBox;

        /// <summary>setPriority(priority): shifts every joint's priority by the same delta (clamped LOW..HIGHEST).</summary>
        public void setPriority(int priority)
        {
            if (mJointMotionList != null)
            {
                int priority_delta = priority - (int)mJointMotionList.mBasePriority;
                mJointMotionList.mBasePriority = (LLJoint.JointPriority)priority;
                mJointMotionList.mMaxPriority.Value = mJointMotionList.mBasePriority;

                for (int i = 0; i < mJointMotionList.getNumJointMotions(); i++)
                {
                    JointMotion joint_motion = mJointMotionList.getJointMotion(i);
                    joint_motion.mPriority = (LLJoint.JointPriority)LLMathConst.llclamp(
                        (int)joint_motion.mPriority + priority_delta,
                        (int)LLJoint.JointPriority.LOW_PRIORITY,
                        (int)LLJoint.JointPriority.HIGHEST_PRIORITY);
                    getJointState(i).setPriority(joint_motion.mPriority);
                }
            }
        }

        public void setEmote(LLUUID emote_id)
        {
            string emote_name = LLAnimationLibrary.gAnimLibrary.animStateToString(emote_id);
            if (emote_name != null)
            {
                mJointMotionList.mEmoteName = emote_name;
                mJointMotionList.mEmoteID = emote_id;
            }
            else
            {
                mJointMotionList.mEmoteName = "";
                mJointMotionList.mEmoteID = LLUUID.Null;
            }
        }

        public void setEaseIn(float ease_in)
        {
            if (mJointMotionList != null)
            {
                mJointMotionList.mEaseInDuration = LLMathConst.llmax(ease_in, 0f);
            }
        }

        public void setEaseOut(float ease_in)
        {
            if (mJointMotionList != null)
            {
                mJointMotionList.mEaseOutDuration = LLMathConst.llmax(ease_in, 0f);
            }
        }

        /// <summary>flushKeyframeCache(): a no-op in Firestorm ("TODO: Make this safe to do").</summary>
        public static void flushKeyframeCache()
        {
        }

        /// <summary>setLoopIn(in_point): each curve's loop-in key is its value there.</summary>
        public void setLoopIn(float in_point)
        {
            if (mJointMotionList != null)
            {
                mJointMotionList.mLoopInPoint = in_point;

                // set up loop keys
                for (int i = 0; i < mJointMotionList.getNumJointMotions(); i++)
                {
                    JointMotion joint_motion = mJointMotionList.getJointMotion(i);

                    PositionCurve pos_curve = joint_motion.mPositionCurve;
                    RotationCurve rot_curve = joint_motion.mRotationCurve;
                    ScaleCurve scale_curve = joint_motion.mScaleCurve;

                    pos_curve.mLoopInKey.mTime = mJointMotionList.mLoopInPoint;
                    rot_curve.mLoopInKey.mTime = mJointMotionList.mLoopInPoint;
                    scale_curve.mLoopInKey.mTime = mJointMotionList.mLoopInPoint;

                    pos_curve.mLoopInKey.mPosition = pos_curve.getValue(mJointMotionList.mLoopInPoint, mJointMotionList.mDuration);
                    rot_curve.mLoopInKey.mRotation = rot_curve.getValue(mJointMotionList.mLoopInPoint, mJointMotionList.mDuration);
                    scale_curve.mLoopInKey.mScale = scale_curve.getValue(mJointMotionList.mLoopInPoint, mJointMotionList.mDuration);
                }
            }
        }

        /// <summary>setLoopOut(out_point): each curve's loop-out key is its value there.</summary>
        public void setLoopOut(float out_point)
        {
            if (mJointMotionList != null)
            {
                mJointMotionList.mLoopOutPoint = out_point;

                // set up loop keys
                for (int i = 0; i < mJointMotionList.getNumJointMotions(); i++)
                {
                    JointMotion joint_motion = mJointMotionList.getJointMotion(i);

                    PositionCurve pos_curve = joint_motion.mPositionCurve;
                    RotationCurve rot_curve = joint_motion.mRotationCurve;
                    ScaleCurve scale_curve = joint_motion.mScaleCurve;

                    pos_curve.mLoopOutKey.mTime = mJointMotionList.mLoopOutPoint;
                    rot_curve.mLoopOutKey.mTime = mJointMotionList.mLoopOutPoint;
                    scale_curve.mLoopOutKey.mTime = mJointMotionList.mLoopOutPoint;

                    pos_curve.mLoopOutKey.mPosition = pos_curve.getValue(mJointMotionList.mLoopOutPoint, mJointMotionList.mDuration);
                    rot_curve.mLoopOutKey.mRotation = rot_curve.getValue(mJointMotionList.mLoopOutPoint, mJointMotionList.mDuration);
                    scale_curve.mLoopOutKey.mScale = scale_curve.getValue(mJointMotionList.mLoopOutPoint, mJointMotionList.mDuration);
                }
            }
        }

        /// <summary>
        /// onLoadComplete(asset_uuid, type, user_data = character id, status): the asset system's callback. Finds the
        /// character (LLCharacter::sInstances) and its canonical instance of the motion, and deserializes the bytes
        /// (status 0) or marks the fetch failed. CF-DEVIATION: the bytes come from LLAnimationAssetStore instead of
        /// LLFileSystem; the &lt;FS:ND&gt; xran catch is a catch of the C# out-of-range exceptions.
        /// </summary>
        public static void onLoadComplete(LLUUID asset_uuid, LLUUID character_id, int status)
        {
            LLCharacter character = null;
            foreach (LLCharacter c in LLCharacter.sInstances)
            {
                if (c.getID() == character_id)
                {
                    character = c;
                    break;
                }
            }

            if (character == null)
            {
                return;
            }

            // look for an existing instance of this motion
            LLMotion asset = character.findMotion(asset_uuid);
            if (asset != null)
            {
                if (!(asset is LLKeyframeMotion motionp))
                {
                    // This motion is not LLKeyframeMotion (e.g., LLEmote)
                    return;
                }

                if (0 == status)
                {
                    if (motionp.mAssetStatus == AssetStatus.ASSET_LOADED)
                    {
                        // asset already loaded
                        return;
                    }
                    LLAnimationAssetStore.getAssetBytes(asset_uuid, out byte[] buffer);
                    buffer ??= Array.Empty<byte>();

                    try
                    {
                        var dp = new LLDataPackerBinaryBuffer(buffer, buffer.Length);
                        if (motionp.deserialize(dp, asset_uuid))
                        {
                            motionp.mAssetStatus = AssetStatus.ASSET_LOADED;
                        }
                        else
                        {
                            LLCharacterLog.warn("Failed to decode asset for animation " + motionp.getName() + ":" + motionp.getID());
                            motionp.mAssetStatus = AssetStatus.ASSET_FETCH_FAILED;
                        }
                    }
                    catch (Exception ex) when (ex is IndexOutOfRangeException || ex is ArgumentException || ex is InvalidOperationException)
                    {
                        LLCharacterLog.warn("Failed to decode asset for animation " + motionp.getName() + ":" + motionp.getID() + " error: " + ex.Message);
                        motionp.mAssetStatus = AssetStatus.ASSET_FETCH_FAILED;
                    }
                }
                else
                {
                    LLCharacterLog.warn("Failed to load asset for animation " + motionp.getName() + ":" + motionp.getID());
                    motionp.mAssetStatus = AssetStatus.ASSET_FETCH_FAILED;
                }
            }
            else
            {
                LLCharacterLog.warn("No existing motion for asset data. UUID: " + asset_uuid);
            }
        }

        public AssetStatus getAssetStatus() => mAssetStatus;
        public JointMotionList getJointMotionList() => mJointMotionList;
        public void setCharacter(LLCharacter character) => mCharacter = character;
    }

    /// <summary>
    /// llkeyframemotion.h LLKeyframeDataCache: parsed keyframe data by animation UUID, shared by every character and
    /// instance (the joint names are canonical; each instance binds them to its own character's joints).
    /// </summary>
    public static class LLKeyframeDataCache
    {
        private static readonly Dictionary<LLUUID, LLKeyframeMotion.JointMotionList> sKeyframeDataMap =
            new Dictionary<LLUUID, LLKeyframeMotion.JointMotionList>();

        public static void addKeyframeData(LLUUID id, LLKeyframeMotion.JointMotionList joint_motion_listp) =>
            sKeyframeDataMap[id] = joint_motion_listp;

        public static LLKeyframeMotion.JointMotionList getKeyframeData(LLUUID id) =>
            sKeyframeDataMap.TryGetValue(id, out LLKeyframeMotion.JointMotionList l) ? l : null;

        public static void removeKeyframeData(LLUUID id) => sKeyframeDataMap.Remove(id);

        public static void clear() => sKeyframeDataMap.Clear();

        public static int count() => sKeyframeDataMap.Count;
    }
}
