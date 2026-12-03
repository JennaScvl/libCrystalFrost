// Part of libcrystalfrost (LGPL 2.1). Translated from Firestorm's indra/llcharacter/llcharacter.cpp/.h, with the skeleton

using System;
using System.Collections.Generic;

namespace CrystalFrost.Runtime.Character
{
    public sealed class LLAnimPauseRequest : IDisposable
    {
        private LLPauseRequestHandle mHandle;

        internal LLAnimPauseRequest(LLPauseRequestHandle handle)
        {
            mHandle = handle;
            mHandle.mNumRefs++;
        }

        public void release()
        {
            if (mHandle != null)
            {
                mHandle.mNumRefs--;
                mHandle = null;
            }
        }

        public void Dispose() => release();
    }

    public sealed class LLPauseRequestHandle
    {
        internal int mNumRefs = 1;

        public int getNumRefs() => mNumRefs;
    }

    public sealed class LLAvatarBoneInfo
    {
        public string mName = "";
        public bool mIsJoint;
        public LLVector3 mPos;
        public LLVector3 mEnd;
        public LLVector3 mRot;
        public LLVector3 mScale;
        public LLVector3 mPivot;
        public string mSupport = "base";
        public string mAliases = "";
        public readonly List<LLAvatarBoneInfo> mChildren = new List<LLAvatarBoneInfo>();
    }

    public class LLCharacter
    {
        public enum e_update_t
        {
            NORMAL_UPDATE,
            HIDDEN_UPDATE,
            FORCE_UPDATE
        }

        public static readonly List<LLCharacter> sInstances = new List<LLCharacter>();

        protected readonly ICharacterHost mHost;
        protected readonly LLMotionController mMotionController = new LLMotionController();

        protected readonly Dictionary<string, object> mAnimationData = new Dictionary<string, object>();

        protected ESex mSex = ESex.SEX_FEMALE;
        protected uint mAppearanceSerialNum;
        protected uint mSkeletonSerialNum;
        protected readonly LLPauseRequestHandle mPauseRequest = new LLPauseRequestHandle();
        protected LLVector3 mHoverOffset;

        protected LLJoint mRoot;
        protected readonly List<LLJoint> mSkeleton = new List<LLJoint>();
        protected LLAvatarJointCollisionVolume[] mCollisionVolumes = Array.Empty<LLAvatarJointCollisionVolume>();
        protected int mNumBones;
        protected int mNumCollisionVolumes;
        protected readonly Dictionary<string, string> mJointAliasMap = new Dictionary<string, string>();
        protected readonly Dictionary<string, LLJoint> mJointMap = new Dictionary<string, LLJoint>();

        public enum ESex
        {
            SEX_FEMALE = 0x01,
            SEX_MALE = 0x02,
            SEX_BOTH = 0x03
        }

        public LLCharacter(ICharacterHost host)
        {
            mHost = host;
            mMotionController.setCharacter(this);
            sInstances.Add(this);
        }

        public virtual void destroy()
        {
            mMotionController.deleteAllMotionsInternal();
            sInstances.Remove(this);
        }

        public ICharacterHost getHost() => mHost;

        //-------------------------------------------------------------------------
        //-------------------------------------------------------------------------

        public virtual LLJoint getRootJoint() => mRoot;

        public virtual LLJoint getJoint(string name)
        {
            if (!mJointMap.TryGetValue(name, out LLJoint jointp) || jointp == null)
            {
                // search for joint and cache found joint in lookup table
                string canonical_name = mJointAliasMap.TryGetValue(name, out string alias) ? alias : name;
                jointp = mRoot?.findJoint(canonical_name);
                mJointMap[name] = jointp;
            }
            return jointp;
        }

        public LLJoint getJoint(int joint_num)
        {
            LLJoint pJoint = null;
            if (joint_num >= 0)
            {
                if (joint_num < mNumBones)
                {
                    pJoint = mSkeleton[joint_num];
                }
                else if (joint_num < mNumBones + mNumCollisionVolumes)
                {
                    int collision_id = joint_num - mNumBones;
                    pJoint = mCollisionVolumes[collision_id];
                }
            }
            return pJoint;
        }

        public LLVector3 getCharacterPosition() => mHost.getCharacterPosition();
        public LLQuaternion getCharacterRotation() => mHost.getCharacterRotation();
        public LLVector3 getCharacterVelocity() => mHost.getCharacterVelocity();
        public LLVector3 getCharacterAngularVelocity() => mHost.getCharacterAngularVelocity();
        public void getGround(LLVector3 inPos, out LLVector3 outPos, out LLVector3 outNorm) => mHost.getGround(inPos, out outPos, out outNorm);

        public LLJoint getCharacterJoint(uint num)
        {
            if ((int)num >= mSkeleton.Count || (int)num < 0)
            {
                return null;
            }
            return mSkeleton[(int)num];
        }

        public float getTimeDilation() => mHost.getTimeDilation();
        public float getPixelArea() => mHost.getPixelArea();
        public LLVector3d getPosGlobalFromAgent(LLVector3 position) => mHost.getPosGlobalFromAgent(position);
        public LLVector3 getPosAgentFromGlobal(LLVector3d position) => mHost.getPosAgentFromGlobal(position);
        public virtual void updateVisualParams() => mHost.updateVisualParams();
        public LLUUID getID() => mHost.getID();
        public string getDebugName() => getID().asString();
        public LLSmoothInterpolation getSmoothInterpolation() => mHost.getSmoothInterpolation();


        public bool hasUpperBodyMesh() => mHost.hasUpperBodyMesh();

        public bool isSelf() => mHost.isSelf();

        //-------------------------------------------------------------------------
        // End Interface
        //-------------------------------------------------------------------------

        public bool registerMotion(LLUUID id, LLMotionConstructor create) => mMotionController.registerMotion(id, create);

        public void removeMotion(LLUUID id) => mMotionController.removeMotion(id);

        public LLMotion createMotion(LLUUID id) => mMotionController.createMotion(id);

        public LLMotion findMotion(LLUUID id) => mMotionController.findMotion(id);

        public virtual bool startMotion(LLUUID id, float start_offset = 0f)
        {
            LLUUID remap_id = mHost.remapMotionID(id);
            return mMotionController.startMotion(remap_id, start_offset);
        }

        public virtual bool stopMotion(LLUUID id, bool stop_immediate = false)
        {
            LLUUID remap_id = mHost.remapMotionID(id);
            return mMotionController.stopMotionLocally(remap_id, stop_immediate);
        }

        public bool isMotionActive(LLUUID id)
        {
            LLMotion motionp = mMotionController.findMotion(id);
            if (motionp != null)
            {
                return mMotionController.isMotionActive(motionp);
            }
            return false;
        }

        public virtual void requestStopMotion(LLMotion motion) => mHost.requestStopMotion(motion);

        public void updateMotions(e_update_t update_type)
        {
            if (update_type == e_update_t.HIDDEN_UPDATE)
            {
                mMotionController.updateMotionsMinimal();
            }
            else
            {
                // unpause if the number of outstanding pause requests has dropped to the initial one
                if (mMotionController.isPaused() && mPauseRequest.getNumRefs() == 1)
                {
                    mMotionController.unpauseAllMotions();
                }
                bool force_update = (update_type == e_update_t.FORCE_UPDATE);
                mMotionController.updateMotions(force_update);
            }
        }

        public LLAnimPauseRequest requestPause()
        {
            mMotionController.pauseAllMotions();
            return new LLAnimPauseRequest(mPauseRequest);
        }

        public bool areAnimationsPaused() => mMotionController.isPaused();
        public void setAnimTimeFactor(float factor) => mMotionController.setTimeFactor(factor);
        public void setTimeStep(float time_step) => mMotionController.setTimeStep(time_step);
        public LLMotionController getMotionController() => mMotionController;

        public virtual void flushAllMotions() => mMotionController.flushAllMotions();

        public virtual void deactivateAllMotions() => mMotionController.deactivateAllMotions();

        public virtual float getPreferredPelvisHeight() => mHost.getPreferredPelvisHeight();

        public virtual LLVector3 getVolumePos(int joint_index, LLVector3 volume_offset)
        {
            if (joint_index >= mNumCollisionVolumes || joint_index < 0)
            {
                return LLVector3.zero;
            }
            return mCollisionVolumes[joint_index].getVolumePos(volume_offset);
        }

        public virtual LLJoint findCollisionVolume(int volume_id)
        {
            if ((volume_id < 0) || (volume_id >= mNumCollisionVolumes))
            {
                return null;
            }
            return mCollisionVolumes[volume_id];
        }

        public virtual int getCollisionVolumeID(string name)
        {
            for (int i = 0; i < mNumCollisionVolumes; i++)
            {
                if (mCollisionVolumes[i].getName() == name)
                {
                    return i;
                }
            }
            return -1;
        }

        public void setAnimationData(string name, object data) => mAnimationData[name] = data;

        public object getAnimationData(string name) => mAnimationData.TryGetValue(name, out object v) ? v : null;

        public void removeAnimationData(string name) => mAnimationData.Remove(name);

        public bool setVisualParamWeight(string param_name, float weight, bool upload_bake = false) =>
            mHost.setVisualParamWeight(param_name, weight, upload_bake);
        public bool setVisualParamWeight(int index, float weight, bool upload_bake = false) =>
            mHost.setVisualParamWeight(index, weight, upload_bake);
        public float getVisualParamWeight(string param_name) => mHost.getVisualParamWeight(param_name);
        public float getVisualParamWeight(int index) => mHost.getVisualParamWeight(index);

        public ILLVisualParamInfo getVisualParam(string param_name) => mHost.getVisualParam(param_name);

        public bool setVisualParamWeight(ILLVisualParamInfo which_param, float weight, bool upload_bake = false) =>
            mHost.setVisualParamWeight(which_param.getID(), weight, upload_bake);

        public float getVisualParamWeight(ILLVisualParamInfo which_param) => mHost.getVisualParamWeight(which_param.getID());

        public ESex getSex() => mSex;
        public void setSex(ESex sex) => mSex = sex;
        public uint getAppearanceSerialNum() => mAppearanceSerialNum;
        public void setAppearanceSerialNum(uint num) => mAppearanceSerialNum = num;

        public uint getSkeletonSerialNum() => mSkeletonSerialNum;
        public void setSkeletonSerialNum(uint num) => mSkeletonSerialNum = num;

        public virtual void setHoverOffset(LLVector3 hover_offset) => mHoverOffset = hover_offset;
        public LLVector3 getHoverOffset() => mHoverOffset;

        //-------------------------------------------------------------------------
        //-------------------------------------------------------------------------

        public int getNumBones() => mNumBones;
        public int getNumCollisionVolumes() => mNumCollisionVolumes;
        public LLAvatarJointCollisionVolume getCollisionVolume(int i) => mCollisionVolumes[i];
        public IReadOnlyDictionary<string, string> getJointAliases() => mJointAliasMap;

        public bool buildSkeleton(IList<LLAvatarBoneInfo> bone_info_list, int num_bones, int num_collision_volumes)
        {
            mRoot = new LLJoint();
            mRoot.setName("mRoot");

            mSkeleton.Clear();
            for (int i = 0; i < num_bones; i++)
            {
                mSkeleton.Add(new LLJoint());
            }
            mNumBones = num_bones;
            mCollisionVolumes = new LLAvatarJointCollisionVolume[num_collision_volumes];
            for (int i = 0; i < num_collision_volumes; i++)
            {
                mCollisionVolumes[i] = new LLAvatarJointCollisionVolume();
            }
            mNumCollisionVolumes = num_collision_volumes;
            mJointMap.Clear();
            mJointAliasMap.Clear();

            int current_joint_num = 0;
            int current_volume_num = 0;
            foreach (LLAvatarBoneInfo bone_info in bone_info_list)
            {
                if (!setupBone(bone_info, null, ref current_volume_num, ref current_joint_num))
                {
                    LLCharacterLog.warn("Error parsing bone in skeleton file");
                    return false;
                }
            }

            if (mSkeleton.Count > 0)
            {
                mRoot.addChild(mSkeleton[0]);
            }

            foreach (LLAvatarBoneInfo bone_info in bone_info_list)
            {
                makeJointAliases(bone_info);
            }
            return true;
        }

        protected bool setupBone(LLAvatarBoneInfo info, LLJoint parent, ref int volume_num, ref int joint_num)
        {
            LLJoint joint;
            if (info.mIsJoint)
            {
                joint = getCharacterJoint((uint)joint_num);
                if (joint == null)
                {
                    LLCharacterLog.warn("Too many bones");
                    return false;
                }
                joint.setName(info.mName);
            }
            else // collision volume
            {
                if (volume_num >= mNumCollisionVolumes)
                {
                    LLCharacterLog.warn("Too many collision volumes");
                    return false;
                }
                joint = mCollisionVolumes[volume_num];
                joint.setName(info.mName);
            }

            // add to parent
            if (parent != null && (joint.getParent() != parent))
            {
                parent.addChild(joint);
            }

            // SL-315
            joint.setPosition(info.mPos);
            joint.setDefaultPosition(info.mPos);
            joint.setRotation(LLQuaternion.mayaQ(info.mRot.X, info.mRot.Y, info.mRot.Z, LLQuaternion.Order.XYZ));
            joint.setScale(info.mScale);
            joint.setDefaultScale(info.mScale);
            joint.setSupport(info.mSupport);
            joint.setEnd(info.mEnd);

            if (info.mIsJoint)
            {
                joint.setSkinOffset(info.mPivot);
                joint.setJointNum(joint_num);
                joint_num++;
            }
            else // collision volume
            {
                joint.setJointNum(mNumBones + volume_num);
                volume_num++;
            }

            // setup children
            foreach (LLAvatarBoneInfo child_info in info.mChildren)
            {
                if (!setupBone(child_info, joint, ref volume_num, ref joint_num))
                {
                    return false;
                }
            }

            return true;
        }

        protected void makeJointAliases(LLAvatarBoneInfo bone_info)
        {
            if (!bone_info.mIsJoint)
            {
                return;
            }

            string bone_name = bone_info.mName;
            mJointAliasMap[bone_name] = bone_name; // Actual name is a valid alias.

            foreach (string i in bone_info.mAliases.Split(' ', StringSplitOptions.RemoveEmptyEntries))
            {
                if (mJointAliasMap.TryGetValue(i, out string prev))
                {
                    LLCharacterLog.warn("avatar skeleton:  Joint alias \"" + i + "\" remapped from " + prev + " to " + bone_name);
                }
                mJointAliasMap[i] = bone_name;
            }

            foreach (LLAvatarBoneInfo bone in bone_info.mChildren)
            {
                makeJointAliases(bone);
            }
        }

        public void setSkeleton(LLJoint root, IList<LLJoint> bones, IList<LLAvatarJointCollisionVolume> volumes,
                                IDictionary<string, string> aliases)
        {
            mRoot = root;
            mSkeleton.Clear();
            mSkeleton.AddRange(bones);
            mNumBones = bones.Count;
            mCollisionVolumes = new LLAvatarJointCollisionVolume[volumes.Count];
            volumes.CopyTo(mCollisionVolumes, 0);
            mNumCollisionVolumes = volumes.Count;
            mJointMap.Clear();
            mJointAliasMap.Clear();
            if (aliases != null)
            {
                foreach (KeyValuePair<string, string> kv in aliases)
                {
                    mJointAliasMap[kv.Key] = kv.Value;
                }
            }
        }
    }
}
