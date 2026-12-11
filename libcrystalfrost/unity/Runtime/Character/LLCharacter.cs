// Part of libcrystalfrost (LGPL 2.1). Translated from Firestorm's indra/llcharacter/llcharacter.cpp/.h, with the skeleton
// parts of indra/llappearance/llavatarappearance.cpp (buildSkeleton, setupBone, makeJointAliases, getCharacterJoint,
// getVolumePos, findCollisionVolume, getCollisionVolumeID) and indra/newview/llvoavatar.cpp (getJoint, startMotion,
// stopMotion) that the motions call through LLCharacter.

using System;
using System.Collections.Generic;

namespace CrystalFrost.Runtime.Character
{
    /// <summary>
    /// llcharacter.h LLPauseRequestHandle / LLAnimPauseRequest. CF-DEVIATION: Firestorm counts LLPointer references
    /// (pause lasts while anyone holds the pointer); here the holder calls release() (or Dispose) when done.
    /// </summary>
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
        /// <summary>getNumRefs(): 1 while only the character holds it.</summary>
        internal int mNumRefs = 1;

        public int getNumRefs() => mNumRefs;
    }

    /// <summary>
    /// llavatarappearance.h LLAvatarBoneInfo: one bone or collision volume of the skeleton definition
    /// (avatar_skeleton.xml), for buildSkeleton. CF-CUT(MISC): the XML parsing (LLAvatarBoneInfo::parseXml) is the
    /// caller's; the fields are the parsed values.
    /// </summary>
    public sealed class LLAvatarBoneInfo
    {
        public string mName = "";
        public bool mIsJoint;
        public LLVector3 mPos;
        public LLVector3 mEnd;
        /// <summary>Euler degrees (mayaQ XYZ).</summary>
        public LLVector3 mRot;
        public LLVector3 mScale;
        public LLVector3 mPivot;
        public string mSupport = "base";
        public string mAliases = "";
        public readonly List<LLAvatarBoneInfo> mChildren = new List<LLAvatarBoneInfo>();
    }

    /// <summary>
    /// llcharacter.h LLCharacter, as LLVOAvatar implements it: the character a motion controller animates. External
    /// state goes through <see cref="ICharacterHost"/>; the skeleton (joints and collision volumes) lives here.
    /// </summary>
    public class LLCharacter
    {
        public enum e_update_t
        {
            NORMAL_UPDATE,
            HIDDEN_UPDATE,
            FORCE_UPDATE
        }

        /// <summary>LLCharacter::sInstances: every live character (LLKeyframeMotion::onLoadComplete finds its character here).</summary>
        public static readonly List<LLCharacter> sInstances = new List<LLCharacter>();

        protected readonly ICharacterHost mHost;
        protected readonly LLMotionController mMotionController = new LLMotionController();

        /// <summary>
        /// mAnimationData: named values motions share (e.g. "Hand Pose", "Hand Pose Priority", "Walk Speed",
        /// "LookAtPoint", "PointAtPoint", "Speed"). CF-DEVIATION: Firestorm stores void* pointers that readers
        /// dereference later, seeing later writes through them; here a value that must be a reference
        /// (System.Runtime.CompilerServices.StrongBox&lt;T&gt; for a pointed-to scalar or vector) to keep that.
        /// </summary>
        protected readonly Dictionary<string, object> mAnimationData = new Dictionary<string, object>();

        protected ESex mSex = ESex.SEX_FEMALE;
        protected uint mAppearanceSerialNum;
        protected uint mSkeletonSerialNum;
        protected readonly LLPauseRequestHandle mPauseRequest = new LLPauseRequestHandle();
        protected LLVector3 mHoverOffset;

        // ---- skeleton (LLAvatarAppearance) ---------------------------------------------------------------------------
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

        /// <summary>~LLCharacter(). CF-DEVIATION: explicit; removes the character from sInstances.</summary>
        public virtual void destroy()
        {
            mMotionController.deleteAllMotionsInternal();
            sInstances.Remove(this);
        }

        public ICharacterHost getHost() => mHost;

        //-------------------------------------------------------------------------
        // LLCharacter interface (the LLVOAvatar implementation)
        //-------------------------------------------------------------------------

        /// <summary>getRootJoint(): mRoot.</summary>
        public virtual LLJoint getRootJoint() => mRoot;

        /// <summary>
        /// getJoint(name): LLVOAvatar::getJoint: the cached lookup, resolving aliases (avatar_skeleton.xml "aliases",
        /// e.g. "hip" for mPelvis) to the canonical joint. CF-CUT(UI): LLVOAvatarSelf's mScreenp HUD joint search.
        /// </summary>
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

        /// <summary>LLVOAvatar::getJoint(S32 joint_num): bones, then collision volumes.</summary>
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
                // CF-CUT(LIBRARY): attachment points (their joints are the library's)
            }
            return pJoint;
        }

        public LLVector3 getCharacterPosition() => mHost.getCharacterPosition();
        public LLQuaternion getCharacterRotation() => mHost.getCharacterRotation();
        public LLVector3 getCharacterVelocity() => mHost.getCharacterVelocity();
        public LLVector3 getCharacterAngularVelocity() => mHost.getCharacterAngularVelocity();
        public void getGround(LLVector3 inPos, out LLVector3 outPos, out LLVector3 outNorm) => mHost.getGround(inPos, out outPos, out outNorm);

        /// <summary>getCharacterJoint(i) (LLAvatarAppearance): mSkeleton[i], null out of range.</summary>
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

        // CF-CUT(MISC): getAnimationPrefix (unused), addDebugText (debug overlay).
        // CF-CUT(LIBRARY): getHeadMesh (LLPolyMesh; unused by the motions).

        /// <summary>getUpperBodyMesh() != NULL (LLHandMotion's only use of it), through the host.</summary>
        public bool hasUpperBodyMesh() => mHost.hasUpperBodyMesh();

        /// <summary>dynamic_cast&lt;LLVOAvatarSelf*&gt;(this) != NULL, through the host.</summary>
        public bool isSelf() => mHost.isSelf();

        //-------------------------------------------------------------------------
        // End Interface
        //-------------------------------------------------------------------------

        /// <summary>registerMotion(id, create): into the (static) motion registry.</summary>
        public bool registerMotion(LLUUID id, LLMotionConstructor create) => mMotionController.registerMotion(id, create);

        public void removeMotion(LLUUID id) => mMotionController.removeMotion(id);

        /// <summary>createMotion(id): an instance of a registered motion, created if necessary.</summary>
        public LLMotion createMotion(LLUUID id) => mMotionController.createMotion(id);

        /// <summary>findMotion(id): an existing instance.</summary>
        public LLMotion findMotion(LLUUID id) => mMotionController.findMotion(id);

        /// <summary>
        /// startMotion(id, start_offset) as LLVOAvatar overrides it: remapMotionID, then LLCharacter::startMotion
        /// (mMotionController.startMotion). CF-CUT(LIBRARY): the Animation Overrider and gAgent.setAFK.
        /// </summary>
        public virtual bool startMotion(LLUUID id, float start_offset = 0f)
        {
            LLUUID remap_id = mHost.remapMotionID(id);
            return mMotionController.startMotion(remap_id, start_offset);
        }

        /// <summary>
        /// stopMotion(id, stop_immediate) as LLVOAvatar overrides it: remapMotionID, then
        /// mMotionController.stopMotionLocally. CF-CUT(LIBRARY): the Animation Overrider and gAgent.onAnimStop.
        /// </summary>
        public virtual bool stopMotion(LLUUID id, bool stop_immediate = false)
        {
            LLUUID remap_id = mHost.remapMotionID(id);
            return mMotionController.stopMotionLocally(remap_id, stop_immediate);
        }

        /// <summary>isMotionActive(id).</summary>
        public bool isMotionActive(LLUUID id)
        {
            LLMotion motionp = mMotionController.findMotion(id);
            if (motionp != null)
            {
                return mMotionController.isMotionActive(motionp);
            }
            return false;
        }

        /// <summary>requestStopMotion(motion): the LLVOAvatar(Self) override, through the host.</summary>
        public virtual void requestStopMotion(LLMotion motion) => mHost.requestStopMotion(motion);

        /// <summary>updateMotions(update_type): steps the motion controller (call once per frame).</summary>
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

        /// <summary>requestPause(): pauses all motions until every returned request is released.</summary>
        public LLAnimPauseRequest requestPause()
        {
            mMotionController.pauseAllMotions();
            return new LLAnimPauseRequest(mPauseRequest);
        }

        public bool areAnimationsPaused() => mMotionController.isPaused();
        public void setAnimTimeFactor(float factor) => mMotionController.setTimeFactor(factor);
        public void setTimeStep(float time_step) => mMotionController.setTimeStep(time_step);
        public LLMotionController getMotionController() => mMotionController;

        /// <summary>flushAllMotions(): release all motion instances (restarting the active ones).</summary>
        public virtual void flushAllMotions() => mMotionController.flushAllMotions();

        /// <summary>deactivateAllMotions(): only wipes active animations.</summary>
        public virtual void deactivateAllMotions() => mMotionController.deactivateAllMotions();

        public virtual float getPreferredPelvisHeight() => mHost.getPreferredPelvisHeight();

        /// <summary>
        /// getVolumePos(joint_index, volume_offset) (LLAvatarAppearance). CF-DEVIATION: Firestorm's guard is
        /// joint_index &gt; mNumCollisionVolumes (an index equal to the count reads past the array); here &gt;=.
        /// </summary>
        public virtual LLVector3 getVolumePos(int joint_index, LLVector3 volume_offset)
        {
            if (joint_index >= mNumCollisionVolumes || joint_index < 0)
            {
                return LLVector3.zero;
            }
            return mCollisionVolumes[joint_index].getVolumePos(volume_offset);
        }

        /// <summary>findCollisionVolume(volume_id) (LLAvatarAppearance).</summary>
        public virtual LLJoint findCollisionVolume(int volume_id)
        {
            if ((volume_id < 0) || (volume_id >= mNumCollisionVolumes))
            {
                return null;
            }
            return mCollisionVolumes[volume_id];
        }

        /// <summary>getCollisionVolumeID(name) (LLAvatarAppearance): -1 if none.</summary>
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

        /// <summary>setAnimationData(name, data). See mAnimationData for the pointer convention.</summary>
        public void setAnimationData(string name, object data) => mAnimationData[name] = data;

        /// <summary>getAnimationData(name): null if absent.</summary>
        public object getAnimationData(string name) => mAnimationData.TryGetValue(name, out object v) ? v : null;

        public void removeAnimationData(string name) => mAnimationData.Remove(name);

        // ---- visual parameters (through the host) ----
        public bool setVisualParamWeight(string param_name, float weight, bool upload_bake = false) =>
            mHost.setVisualParamWeight(param_name, weight, upload_bake);
        public bool setVisualParamWeight(int index, float weight, bool upload_bake = false) =>
            mHost.setVisualParamWeight(index, weight, upload_bake);
        public float getVisualParamWeight(string param_name) => mHost.getVisualParamWeight(param_name);
        public float getVisualParamWeight(int index) => mHost.getVisualParamWeight(index);

        /// <summary>getVisualParam(param_name): the param's description (case-insensitive name), null if none.</summary>
        public ILLVisualParamInfo getVisualParam(string param_name) => mHost.getVisualParam(param_name);

        /// <summary>setVisualParamWeight(const LLVisualParam* which_param, weight, upload_bake): by the param's id.</summary>
        public bool setVisualParamWeight(ILLVisualParamInfo which_param, float weight, bool upload_bake = false) =>
            mHost.setVisualParamWeight(which_param.getID(), weight, upload_bake);

        /// <summary>getVisualParamWeight(LLVisualParam* which_param): by the param's id.</summary>
        public float getVisualParamWeight(ILLVisualParamInfo which_param) => mHost.getVisualParamWeight(which_param.getID());

        public ESex getSex() => mSex;
        public void setSex(ESex sex) => mSex = sex;
        public uint getAppearanceSerialNum() => mAppearanceSerialNum;
        public void setAppearanceSerialNum(uint num) => mAppearanceSerialNum = num;

        /// <summary>getSkeletonSerialNum(): bump with setSkeletonSerialNum when the skeleton's rest pose changes
        /// (LLKeyframeMotion re-initializes its constraints).</summary>
        public uint getSkeletonSerialNum() => mSkeletonSerialNum;
        public void setSkeletonSerialNum(uint num) => mSkeletonSerialNum = num;

        public virtual void setHoverOffset(LLVector3 hover_offset) => mHoverOffset = hover_offset;
        public LLVector3 getHoverOffset() => mHoverOffset;

        //-------------------------------------------------------------------------
        // skeleton construction (LLAvatarAppearance)
        //-------------------------------------------------------------------------

        public int getNumBones() => mNumBones;
        public int getNumCollisionVolumes() => mNumCollisionVolumes;
        public LLAvatarJointCollisionVolume getCollisionVolume(int i) => mCollisionVolumes[i];
        public IReadOnlyDictionary<string, string> getJointAliases() => mJointAliasMap;

        /// <summary>
        /// LLAvatarAppearance::buildSkeleton(info) + initInstance's mRoot + loadSkeletonNode's mRoot-&gt;addChild(
        /// mSkeleton[0]) + getJointAliases (makeJointAliases): bones are numbered 0.. in definition order, collision
        /// volumes num_bones.. . CF-CUT(LIBRARY): meshes, attachment points and skeletal distortions.
        /// </summary>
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

        /// <summary>LLAvatarAppearance::setupBone(info, parent, volume_num, joint_num).</summary>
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

        /// <summary>LLAvatarAppearance::makeJointAliases(bone_info). CF-CUT(LIBRARY): attachment point name aliases.</summary>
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

        /// <summary>
        /// Adopt a skeleton built elsewhere (e.g. from the library's joint list): root, bones in joint-number order,
        /// collision volumes in volume order, alias -> canonical name. Bumps nothing; call setSkeletonSerialNum.
        /// </summary>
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
