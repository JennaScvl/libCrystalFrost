// Part of libcrystalfrost (LGPL 2.1). Translated from Firestorm's indra/llcharacter/lljointstate.h and llpose.cpp/.h

using System;
using System.Collections.Generic;

namespace CrystalFrost.Runtime.Character
{
    public class LLJointState
    {
        public enum BlendPhase
        {
            INACTIVE,
            EASE_IN,
            ACTIVE,
            EASE_OUT
        }

        // transform type (bitwise flags can be combined)
        public const uint POS = 1;
        public const uint ROT = 2;
        public const uint SCALE = 4;

        protected LLJoint mJoint;
        protected uint mUsage;
        protected float mWeight;
        protected LLVector3 mPosition;
        protected LLQuaternion mRotation = LLQuaternion.DEFAULT;
        protected LLVector3 mScale;
        protected LLJoint.JointPriority mPriority = LLJoint.JointPriority.USE_MOTION_PRIORITY;

        public LLJointState()
        {
        }

        public LLJointState(LLJoint joint)
        {
            mJoint = joint;
        }

        public LLJoint getJoint() => mJoint;

        public bool setJoint(LLJoint joint)
        {
            mJoint = joint;
            return mJoint != null;
        }

        public uint getUsage() => mUsage;
        public void setUsage(uint usage) => mUsage = usage;
        public float getWeight() => mWeight;
        public void setWeight(float weight) => mWeight = weight;

        public LLVector3 getPosition() => mPosition;
        public void setPosition(LLVector3 pos) => mPosition = pos;

        public LLQuaternion getRotation() => mRotation;
        public void setRotation(LLQuaternion rot) => mRotation = rot;

        public LLVector3 getScale() => mScale;
        public void setScale(LLVector3 scale) => mScale = scale;

        public LLJoint.JointPriority getPriority() => mPriority;
        public void setPriority(LLJoint.JointPriority priority) => mPriority = priority;
    }

    public class LLPose
    {
        private readonly List<string> mNames = new List<string>();
        private readonly List<LLJointState> mStates = new List<LLJointState>();
        private float mWeight;
        private int mListIter;

        public LLPose()
        {
            mWeight = 0f;
        }

        public LLJointState getFirstJointState()
        {
            mListIter = 0;
            return mListIter < mStates.Count ? mStates[mListIter] : null;
        }

        public LLJointState getNextJointState()
        {
            mListIter++;
            return mListIter < mStates.Count ? mStates[mListIter] : null;
        }

        public int getNumJointStates() => mStates.Count;
        public LLJointState getJointStateAt(int i) => mStates[i];

        private int find(string name)
        {
            int lo = 0, hi = mNames.Count - 1;
            while (lo <= hi)
            {
                int mid = (lo + hi) >> 1;
                int c = string.CompareOrdinal(mNames[mid], name);
                if (c == 0)
                {
                    return mid;
                }
                if (c < 0)
                {
                    lo = mid + 1;
                }
                else
                {
                    hi = mid - 1;
                }
            }
            return ~lo;
        }

        public LLJointState findJointState(LLJoint joint)
        {
            int i = find(joint.getName());
            return i >= 0 ? mStates[i] : null;
        }

        public LLJointState findJointState(string name)
        {
            int i = find(name);
            return i >= 0 ? mStates[i] : null;
        }

        public bool addJointState(LLJointState jointState)
        {
            string name = jointState.getJoint().getName();
            int i = find(name);
            if (i < 0)
            {
                mNames.Insert(~i, name);
                mStates.Insert(~i, jointState);
            }
            return true;
        }

        public bool removeJointState(LLJointState jointState)
        {
            int i = find(jointState.getJoint().getName());
            if (i >= 0)
            {
                mNames.RemoveAt(i);
                mStates.RemoveAt(i);
            }
            return true;
        }

        public bool removeAllJointStates()
        {
            mNames.Clear();
            mStates.Clear();
            return true;
        }

        public void setWeight(float weight)
        {
            for (int i = 0; i < mStates.Count; i++)
            {
                mStates[i].setWeight(weight);
            }
            mWeight = weight;
        }

        public float getWeight() => mWeight;
    }

    public sealed class LLJointStateBlender
    {
        public const int JSB_NUM_JOINT_STATES = 6;

        private readonly LLJointState[] mJointStates = new LLJointState[JSB_NUM_JOINT_STATES];
        private readonly int[] mPriorities = new int[JSB_NUM_JOINT_STATES];
        private readonly bool[] mAdditiveBlends = new bool[JSB_NUM_JOINT_STATES];

        public readonly LLJoint mJointCache = new LLJoint();

        internal bool mInActiveList;

        public LLJointStateBlender()
        {
            for (int i = 0; i < JSB_NUM_JOINT_STATES; i++)
            {
                mJointStates[i] = null;
                mPriorities[i] = int.MinValue;
                mAdditiveBlends[i] = false;
            }
        }

        public bool addJointState(LLJointState joint_state, int priority, bool additive_blend)
        {
            if (joint_state.getJoint() == null)
            {
                // this joint state doesn't point to an actual joint, so we don't care about applying it
                return false;
            }

            for (int i = 0; i < JSB_NUM_JOINT_STATES; i++)
            {
                if (mJointStates[i] == null)
                {
                    mJointStates[i] = joint_state;
                    mPriorities[i] = priority;
                    mAdditiveBlends[i] = additive_blend;
                    return true;
                }
                else if (priority > mPriorities[i])
                {
                    // previous joint states (newer motions) with same priority should stay in place
                    for (int j = JSB_NUM_JOINT_STATES - 1; j > i; j--)
                    {
                        mJointStates[j] = mJointStates[j - 1];
                        mPriorities[j] = mPriorities[j - 1];
                        mAdditiveBlends[j] = mAdditiveBlends[j - 1];
                    }
                    mJointStates[i] = joint_state;
                    mPriorities[i] = priority;
                    mAdditiveBlends[i] = additive_blend;
                    return true;
                }
            }

            return false;
        }

        public void blendJointStates(bool apply_now = true)
        {
            if (mJointStates[0] == null)
            {
                return;
            }

            LLJoint target_joint = apply_now ? mJointStates[0].getJoint() : mJointCache;

            const int POS_WEIGHT = 0;
            const int ROT_WEIGHT = 1;
            const int SCALE_WEIGHT = 2;

            Span<float> sum_weights = stackalloc float[3];
            uint sum_usage = 0;

            LLVector3 blended_pos = target_joint.getPosition();
            LLQuaternion blended_rot = target_joint.getRotation();
            LLVector3 blended_scale = target_joint.getScale();

            LLVector3 added_pos = default;
            LLQuaternion added_rot = LLQuaternion.DEFAULT;
            LLVector3 added_scale = default;

            sum_weights[POS_WEIGHT] = 0f;
            sum_weights[ROT_WEIGHT] = 0f;
            sum_weights[SCALE_WEIGHT] = 0f;

            for (int joint_state_index = 0;
                 joint_state_index < JSB_NUM_JOINT_STATES && mJointStates[joint_state_index] != null;
                 joint_state_index++)
            {
                LLJointState jsp = mJointStates[joint_state_index];
                uint current_usage = jsp.getUsage();
                float current_weight = jsp.getWeight();

                if (current_weight == 0f)
                {
                    continue;
                }

                if (mAdditiveBlends[joint_state_index])
                {
                    if ((current_usage & LLJointState.POS) != 0)
                    {
                        float new_weight_sum = LLMathConst.llmin(1f, current_weight + sum_weights[POS_WEIGHT]);

                        // add in pos for this jointstate modulated by weight
                        added_pos = added_pos + jsp.getPosition() * (new_weight_sum - sum_weights[POS_WEIGHT]);
                    }

                    if ((current_usage & LLJointState.SCALE) != 0)
                    {
                        float new_weight_sum = LLMathConst.llmin(1f, current_weight + sum_weights[SCALE_WEIGHT]);

                        // add in scale for this jointstate modulated by weight
                        added_scale = added_scale + jsp.getScale() * (new_weight_sum - sum_weights[SCALE_WEIGHT]);
                    }

                    if ((current_usage & LLJointState.ROT) != 0)
                    {
                        float new_weight_sum = LLMathConst.llmin(1f, current_weight + sum_weights[ROT_WEIGHT]);

                        // add in rotation for this jointstate modulated by weight
                        added_rot = LLQuaternion.nlerp(new_weight_sum - sum_weights[ROT_WEIGHT], added_rot, jsp.getRotation()) * added_rot;
                    }
                }
                else
                {
                    // blend two jointstates together

                    // blend position
                    if ((current_usage & LLJointState.POS) != 0)
                    {
                        if ((sum_usage & LLJointState.POS) != 0)
                        {
                            float new_weight_sum = LLMathConst.llmin(1f, current_weight + sum_weights[POS_WEIGHT]);

                            // blend positions from both
                            blended_pos = LLVector3.lerp(jsp.getPosition(), blended_pos, sum_weights[POS_WEIGHT] / new_weight_sum);
                            sum_weights[POS_WEIGHT] = new_weight_sum;
                        }
                        else
                        {
                            // copy position from current
                            blended_pos = jsp.getPosition();
                            sum_weights[POS_WEIGHT] = current_weight;
                        }
                    }

                    // now do scale
                    if ((current_usage & LLJointState.SCALE) != 0)
                    {
                        if ((sum_usage & LLJointState.SCALE) != 0)
                        {
                            float new_weight_sum = LLMathConst.llmin(1f, current_weight + sum_weights[SCALE_WEIGHT]);

                            // blend scales from both
                            blended_scale = LLVector3.lerp(jsp.getScale(), blended_scale, sum_weights[SCALE_WEIGHT] / new_weight_sum);
                            sum_weights[SCALE_WEIGHT] = new_weight_sum;
                        }
                        else
                        {
                            // copy scale from current
                            blended_scale = jsp.getScale();
                            sum_weights[SCALE_WEIGHT] = current_weight;
                        }
                    }

                    // rotation
                    if ((current_usage & LLJointState.ROT) != 0)
                    {
                        if ((sum_usage & LLJointState.ROT) != 0)
                        {
                            float new_weight_sum = LLMathConst.llmin(1f, current_weight + sum_weights[ROT_WEIGHT]);

                            // blend rotations from both
                            blended_rot = LLQuaternion.nlerp(sum_weights[ROT_WEIGHT] / new_weight_sum, jsp.getRotation(), blended_rot);
                            sum_weights[ROT_WEIGHT] = new_weight_sum;
                        }
                        else
                        {
                            // copy rotation from current
                            blended_rot = jsp.getRotation();
                            sum_weights[ROT_WEIGHT] = current_weight;
                        }
                    }

                    // update resulting usage mask
                    sum_usage = sum_usage | current_usage;
                }
            }

            if (!added_scale.isFinite())
            {
                added_scale.clearVec();
            }

            if (!blended_scale.isFinite())
            {
                blended_scale.setVec(1, 1, 1);
            }

            // apply transforms
            // SL-315
            target_joint.setPosition(blended_pos + added_pos);
            target_joint.setScale(blended_scale + added_scale);
            target_joint.setRotation(added_rot * blended_rot);

            if (apply_now)
            {
                // now clear joint states
                for (int i = 0; i < JSB_NUM_JOINT_STATES; i++)
                {
                    mJointStates[i] = null;
                }
            }
        }

        public void interpolate(float u)
        {
            // only interpolate if we have a joint state
            if (mJointStates[0] == null)
            {
                return;
            }
            LLJoint target_joint = mJointStates[0].getJoint();

            if (target_joint == null)
            {
                return;
            }

            // SL-315
            target_joint.setPosition(LLVector3.lerp(target_joint.getPosition(), mJointCache.getPosition(), u));
            target_joint.setScale(LLVector3.lerp(target_joint.getScale(), mJointCache.getScale(), u));
            target_joint.setRotation(LLQuaternion.nlerp(u, target_joint.getRotation(), mJointCache.getRotation()));
        }

        public void clear()
        {
            for (int i = 0; i < JSB_NUM_JOINT_STATES; i++)
            {
                mJointStates[i] = null;
            }
        }

        public void resetCachedJoint()
        {
            if (mJointStates[0] == null)
            {
                return;
            }
            LLJoint source_joint = mJointStates[0].getJoint();
            // SL-315
            mJointCache.setPosition(source_joint.getPosition());
            mJointCache.setScale(source_joint.getScale());
            mJointCache.setRotation(source_joint.getRotation());
        }

        public LLJointState getJointStateSlot(int i) => mJointStates[i];
        public int getPrioritySlot(int i) => mPriorities[i];
        public bool getAdditiveSlot(int i) => mAdditiveBlends[i];
    }

    public sealed class LLPoseBlender
    {
        private readonly Dictionary<LLJoint, LLJointStateBlender> mJointStateBlenderPool = new Dictionary<LLJoint, LLJointStateBlender>();

        private readonly List<LLJointStateBlender> mActiveBlenders = new List<LLJointStateBlender>();

        private int mNextPoseSlot;
        private readonly LLPose mBlendedPose = new LLPose();

        public LLPoseBlender()
        {
            mNextPoseSlot = 0;
        }

        public bool addMotion(LLMotion motion)
        {
            LLPose pose = motion.getPose();

            for (LLJointState jsp = pose.getFirstJointState(); jsp != null; jsp = pose.getNextJointState())
            {
                LLJoint jointp = jsp.getJoint();
                if (!mJointStateBlenderPool.TryGetValue(jointp, out LLJointStateBlender joint_blender))
                {
                    joint_blender = new LLJointStateBlender();
                    mJointStateBlenderPool[jointp] = joint_blender;
                }

                if (jsp.getPriority() == LLJoint.JointPriority.USE_MOTION_PRIORITY)
                {
                    joint_blender.addJointState(jsp, (int)motion.getPriority(), motion.getBlendType() == LLMotion.LLMotionBlendType.ADDITIVE_BLEND);
                }
                else
                {
                    joint_blender.addJointState(jsp, (int)jsp.getPriority(), motion.getBlendType() == LLMotion.LLMotionBlendType.ADDITIVE_BLEND);
                }

                // add it to our list of active blenders
                if (!joint_blender.mInActiveList)
                {
                    joint_blender.mInActiveList = true;
                    mActiveBlenders.Add(joint_blender);
                }
            }
            return true;
        }

        public void blendAndApply()
        {
            for (int i = mActiveBlenders.Count - 1; i >= 0; i--)
            {
                LLJointStateBlender jsbp = mActiveBlenders[i];
                jsbp.blendJointStates();
            }

            // we're done now so there are no more active blenders for this frame
            clearActiveList();
        }

        public void blendAndCache(bool reset_cached_joints)
        {
            for (int i = mActiveBlenders.Count - 1; i >= 0; i--)
            {
                LLJointStateBlender jsbp = mActiveBlenders[i];
                if (reset_cached_joints)
                {
                    jsbp.resetCachedJoint();
                }
                jsbp.blendJointStates(false);
            }
        }

        public void interpolate(float u)
        {
            for (int i = mActiveBlenders.Count - 1; i >= 0; i--)
            {
                mActiveBlenders[i].interpolate(u);
            }
        }

        public void clearBlenders()
        {
            for (int i = mActiveBlenders.Count - 1; i >= 0; i--)
            {
                mActiveBlenders[i].clear();
            }
            clearActiveList();
        }

        private void clearActiveList()
        {
            for (int i = 0; i < mActiveBlenders.Count; i++)
            {
                mActiveBlenders[i].mInActiveList = false;
            }
            mActiveBlenders.Clear();
        }

        public LLPose getBlendedPose() => mBlendedPose;

        public int getNextPoseSlot() => mNextPoseSlot;

        public LLJointStateBlender findBlender(LLJoint joint) =>
            mJointStateBlenderPool.TryGetValue(joint, out LLJointStateBlender b) ? b : null;
    }
}
