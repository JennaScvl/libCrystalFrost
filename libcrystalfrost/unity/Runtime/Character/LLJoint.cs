// Part of libcrystalfrost (LGPL 2.1). Translated from Firestorm's indra/llcharacter/lljoint.cpp/.h, indra/llmath/xform.cpp/.h
// (LLXform, LLXformMatrix) and indra/llappearance/llavatarjoint.cpp/.h (LLAvatarJointCollisionVolume), with the same
// arithmetic and order of operations.

using System.Collections.Generic;

namespace CrystalFrost.Runtime.Character
{
    /// <summary>lljoint.h constants.</summary>
    public static class LLJointConst
    {
        public const int LL_CHARACTER_MAX_JOINTS_PER_MESH = 15;
        /// <summary>#bones + #collision_volumes + #attachments + 2, rounded to a multiple of 4.</summary>
        public const int LL_CHARACTER_MAX_ANIMATED_JOINTS = 216;
        public const int LL_MAX_JOINTS_PER_MESH_OBJECT = 110;
        public const int LL_HAND_JOINT_NUM = LL_CHARACTER_MAX_ANIMATED_JOINTS - 1;
        public const int LL_FACE_JOINT_NUM = LL_CHARACTER_MAX_ANIMATED_JOINTS - 2;
        public const int LL_CHARACTER_MAX_PRIORITY = 7;
        public const float LL_MAX_PELVIS_OFFSET = 5.0f;
        public const float LL_JOINT_TRESHOLD_POS_OFFSET = 0.0001f;
    }

    /// <summary>
    /// xform.h LLXform + LLXformMatrix (only the joint's use: no bounds). CF-DEVIATION: one class; Firestorm's
    /// LLXform base is never used on its own by the joint code. The non-finite warnings (LLXform::warn) are cut.
    /// </summary>
    public sealed class LLXformMatrix
    {
        public const uint UNCHANGED = 0x00;
        public const uint TRANSLATED = 0x01;
        public const uint ROTATED = 0x02;
        public const uint SCALED = 0x04;
        public const uint MOVED = TRANSLATED | ROTATED | SCALED;

        private LLVector3 mPosition;
        private LLQuaternion mRotation = LLQuaternion.DEFAULT;
        private LLVector3 mScale = new LLVector3(1f, 1f, 1f);
        private LLVector3 mWorldPosition;
        private LLQuaternion mWorldRotation = LLQuaternion.DEFAULT;
        private LLXformMatrix mParent;
        private uint mChanged;
        private bool mScaleChildOffset;
        private LLMatrix4 mWorldMatrix = LLMatrix4.Identity;

        /// <summary>LLXform::setParent(parent): refuses (false) to create a loop.</summary>
        public bool setParent(LLXformMatrix parent)
        {
            if (parent == mParent)
            {
                return true;
            }
            if (parent != null)
            {
                LLXformMatrix cur_par = parent.mParent;
                while (cur_par != null)
                {
                    if (cur_par == this)
                    {
                        return false;
                    }
                    cur_par = cur_par.mParent;
                }
            }
            mParent = parent;
            return true;
        }

        public LLXformMatrix getParent() => mParent;

        public void setPosition(LLVector3 pos)
        {
            setChanged(TRANSLATED);
            if (pos.isFinite())
            {
                mPosition = pos;
            }
            else
            {
                mPosition.clearVec();
            }
        }

        public void setScale(LLVector3 scale)
        {
            setChanged(SCALED);
            if (scale.isFinite())
            {
                mScale = scale;
            }
            else
            {
                mScale.setVec(1f, 1f, 1f);
            }
        }

        public void setRotation(LLQuaternion rot)
        {
            setChanged(ROTATED);
            if (rot.isFinite())
            {
                mRotation = rot;
            }
            else
            {
                mRotation.loadIdentity();
            }
        }

        public void setChanged(uint bits) => mChanged |= bits;
        public bool isChanged(uint bits) => (mChanged & bits) != 0;
        public void clearChanged() => mChanged = 0;
        public void setScaleChildOffset(bool scale) => mScaleChildOffset = scale;
        public bool getScaleChildOffset() => mScaleChildOffset;

        public LLVector3 getPosition() => mPosition;
        public LLVector3 getScale() => mScale;
        public LLQuaternion getRotation() => mRotation;
        public LLVector3 getPositionW() => mWorldPosition;
        public LLQuaternion getWorldRotation() => mWorldRotation;
        public LLVector3 getWorldPosition() => mWorldPosition;
        public ref readonly LLMatrix4 getWorldMatrix() => ref mWorldMatrix;
        public void setWorldMatrix(in LLMatrix4 mat) => mWorldMatrix = mat;

        /// <summary>LLXformMatrix::update() (xform.cpp).</summary>
        public void update()
        {
            if (mParent != null)
            {
                mWorldPosition = mPosition;
                if (mParent.getScaleChildOffset())
                {
                    mWorldPosition.scaleVec(mParent.getScale());
                }
                mWorldPosition = mWorldPosition * mParent.getWorldRotation();
                mWorldPosition = mWorldPosition + mParent.getWorldPosition();
                mWorldRotation = mRotation * mParent.getWorldRotation();
            }
            else
            {
                mWorldPosition = mPosition;
                mWorldRotation = mRotation;
            }
        }

        /// <summary>
        /// LLXformMatrix::updateMatrix(update_bounds). CF-CUT(MISC): the bounds (mMin/mMax): joints call it with
        /// update_bounds false.
        /// </summary>
        public void updateMatrix(bool update_bounds = true)
        {
            update();
            mWorldMatrix.initAll(mScale, mWorldRotation, mWorldPosition);
        }
    }

    /// <summary>
    /// lljoint.h LLVector3OverrideMap: overrides keyed by mesh id; the active one is the largest key
    /// (std::max_element on the map).
    /// </summary>
    public sealed class LLVector3OverrideMap
    {
        private readonly SortedDictionary<LLUUID, LLVector3> m_map = new SortedDictionary<LLUUID, LLVector3>();

        public bool findActiveOverride(out LLUUID mesh_id, out LLVector3 pos)
        {
            pos = new LLVector3(0, 0, 0);
            mesh_id = LLUUID.Null;
            bool found = false;
            foreach (KeyValuePair<LLUUID, LLVector3> kv in m_map)
            {
                // ascending order: the last one is std::max_element's (largest key)
                found = true;
                pos = kv.Value;
                mesh_id = kv.Key;
            }
            return found;
        }

        public uint count() => (uint)m_map.Count;
        public void add(LLUUID mesh_id, LLVector3 pos) => m_map[mesh_id] = pos;
        public bool remove(LLUUID mesh_id) => m_map.Remove(mesh_id);
        public void clear() => m_map.Clear();
        public IReadOnlyDictionary<LLUUID, LLVector3> getMap() => m_map;
    }

    /// <summary>lljoint.h LLJoint.</summary>
    public class LLJoint
    {
        /// <summary>LLJoint::JointPriority: priority levels, from highest to lowest.</summary>
        public enum JointPriority
        {
            USE_MOTION_PRIORITY = -1,
            LOW_PRIORITY = 0,
            MEDIUM_PRIORITY,
            HIGH_PRIORITY,
            HIGHER_PRIORITY,
            HIGHEST_PRIORITY,
            ADDITIVE_PRIORITY = LLJointConst.LL_CHARACTER_MAX_PRIORITY
        }

        public const uint MATRIX_DIRTY = 0x1 << 0;
        public const uint ROTATION_DIRTY = 0x1 << 1;
        public const uint POSITION_DIRTY = 0x1 << 2;
        public const uint ALL_DIRTY = 0x7;

        public enum SupportCategory
        {
            SUPPORT_BASE,
            SUPPORT_EXTENDED
        }

        // explicit transformation members
        /// <summary>mWorldMatrix (LLMatrix4a in Firestorm: a copy of mXform's world matrix).</summary>
        protected LLMatrix4 mWorldMatrix = LLMatrix4.Identity;
        protected readonly LLXformMatrix mXform = new LLXformMatrix();
        protected string mName;
        protected SupportCategory mSupport;
        protected LLJoint mParent;
        protected LLVector3 mDefaultPosition;
        protected LLVector3 mDefaultScale;

        public uint mDirtyFlags;
        public bool mUpdateXform;

        /// <summary>describes the skin binding pose</summary>
        public LLVector3 mSkinOffset;
        /// <summary>Endpoint of the bone, if applicable.</summary>
        public LLVector3 mEnd;
        public int mJointNum;
        public readonly List<LLJoint> mChildren = new List<LLJoint>();

        // debug statics
        public static int sNumTouches;
        public static int sNumUpdates;

        // Position overrides
        public readonly LLVector3OverrideMap m_attachmentPosOverrides = new LLVector3OverrideMap();
        public LLVector3 m_posBeforeOverrides;
        // Scale overrides
        public readonly LLVector3OverrideMap m_attachmentScaleOverrides = new LLVector3OverrideMap();
        public LLVector3 m_scaleBeforeOverrides;

        /// <summary>LLJoint::init().</summary>
        private void init()
        {
            mName = "unnamed";
            mParent = null;
            mXform.setScaleChildOffset(true);
            mXform.setScale(new LLVector3(1.0f, 1.0f, 1.0f));
            mDirtyFlags = MATRIX_DIRTY | ROTATION_DIRTY | POSITION_DIRTY;
            mUpdateXform = true;
            mSupport = SupportCategory.SUPPORT_BASE;
            mEnd = new LLVector3(0.0f, 0.0f, 0.0f);
        }

        /// <summary>LLJoint().</summary>
        public LLJoint()
        {
            mJointNum = -1;
            init();
            touch();
        }

        /// <summary>LLJoint(S32 joint_num).</summary>
        public LLJoint(int joint_num)
        {
            mJointNum = joint_num;
            init();
            touch();
        }

        /// <summary>LLJoint(const std::string&amp; name, LLJoint* parent): mUpdateXform false, mJointNum -2.</summary>
        public LLJoint(string name, LLJoint parent = null)
        {
            mJointNum = -2;
            init();
            mUpdateXform = false;
            setName(name);
            if (parent != null)
            {
                parent.addChild(this);
            }
            touch();
        }

        /// <summary>
        /// ~LLJoint(): detaches from the parent and children. CF-DEVIATION: an explicit call (no destructors in C#).
        /// </summary>
        public void destroy()
        {
            if (mParent != null)
            {
                mParent.removeChild(this);
            }
            removeAllChildren();
        }

        /// <summary>setup(name, parent).</summary>
        public void setup(string name, LLJoint parent = null)
        {
            setName(name);
            if (parent != null)
            {
                parent.addChild(this);
            }
        }

        /// <summary>touch(flags): sets dirty flags for this joint and all children, recursively.</summary>
        public void touch(uint flags = ALL_DIRTY)
        {
            if ((flags | mDirtyFlags) != mDirtyFlags)
            {
                sNumTouches++;
                mDirtyFlags |= flags;
                uint child_flags = flags;
                if ((flags & ROTATION_DIRTY) != 0)
                {
                    child_flags |= POSITION_DIRTY;
                }

                for (int i = 0; i < mChildren.Count; i++)
                {
                    mChildren[i].touch(child_flags);
                }
            }
        }

        public string getName() => mName;
        public void setName(string name) => mName = name;

        public int getJointNum() => mJointNum;

        /// <summary>setJointNum(joint_num). CF-DEVIATION: LL_ERRS (a crash) for an out-of-range number becomes an exception.</summary>
        public void setJointNum(int joint_num)
        {
            mJointNum = joint_num;
            if (mJointNum + 2 >= LLJointConst.LL_CHARACTER_MAX_ANIMATED_JOINTS)
            {
                throw new System.InvalidOperationException(
                    "joint_num " + joint_num + " + 2 is too large for " + LLJointConst.LL_CHARACTER_MAX_ANIMATED_JOINTS);
            }
        }

        public SupportCategory getSupport() => mSupport;
        public void setSupport(SupportCategory support) => mSupport = support;

        /// <summary>setSupport(const std::string&amp;): "extended" or "base" (anything else is base).</summary>
        public void setSupport(string support_name)
        {
            if (support_name == "extended")
            {
                setSupport(SupportCategory.SUPPORT_EXTENDED);
            }
            else
            {
                setSupport(SupportCategory.SUPPORT_BASE);
            }
        }

        public void setEnd(LLVector3 end) => mEnd = end;
        public LLVector3 getEnd() => mEnd;

        public LLJoint getParent() => mParent;

        public LLJoint getRoot()
        {
            if (getParent() == null)
            {
                return this;
            }
            return getParent().getRoot();
        }

        /// <summary>findJoint(name): depth-first search by name.</summary>
        public LLJoint findJoint(string name)
        {
            if (name == getName())
            {
                return this;
            }

            for (int i = 0; i < mChildren.Count; i++)
            {
                LLJoint joint = mChildren[i];
                if (joint != null)
                {
                    LLJoint found = joint.findJoint(name);
                    if (found != null)
                    {
                        return found;
                    }
                }
            }
            return null;
        }

        public void addChild(LLJoint joint)
        {
            if (joint.mParent != null)
            {
                joint.mParent.removeChild(joint);
            }

            mChildren.Add(joint);
            joint.mXform.setParent(mXform);
            joint.mParent = this;
            joint.touch();
        }

        public void removeChild(LLJoint joint)
        {
            int index = mChildren.IndexOf(joint);
            if (index >= 0)
            {
                mChildren.RemoveAt(index);

                joint.mXform.setParent(null);
                joint.mParent = null;
                joint.touch();
            }
        }

        public void removeAllChildren()
        {
            for (int i = 0; i < mChildren.Count; i++)
            {
                LLJoint joint = mChildren[i];
                if (joint != null)
                {
                    joint.mXform.setParent(null);
                    joint.mParent = null;
                    joint.touch();
                }
            }
            mChildren.Clear();
        }

        public LLVector3 getPosition() => mXform.getPosition();

        /// <summary>
        /// setPosition(requested_pos, apply_attachment_overrides). CF-CUT(MISC): the debug-joint logging.
        /// </summary>
        public void setPosition(LLVector3 requested_pos, bool apply_attachment_overrides = false)
        {
            LLVector3 pos = requested_pos;

            if (apply_attachment_overrides && m_attachmentPosOverrides.findActiveOverride(out _, out LLVector3 active_override))
            {
                pos = active_override;
            }
            if (pos != getPosition())
            {
                mXform.setPosition(pos);
                touch(MATRIX_DIRTY | POSITION_DIRTY);
            }
        }

        public void setDefaultPosition(LLVector3 pos) => mDefaultPosition = pos;
        public LLVector3 getDefaultPosition() => mDefaultPosition;
        public void setDefaultScale(LLVector3 scale) => mDefaultScale = scale;
        public LLVector3 getDefaultScale() => mDefaultScale;

        public bool aboveJointPosThreshold(LLVector3 pos)
        {
            LLVector3 diff = pos - getDefaultPosition();
            const float max_joint_pos_offset = LLJointConst.LL_JOINT_TRESHOLD_POS_OFFSET;
            return diff.lengthSquared() > max_joint_pos_offset * max_joint_pos_offset;
        }

        public bool aboveJointScaleThreshold(LLVector3 scale)
        {
            LLVector3 diff = scale - getDefaultScale();
            const float max_joint_scale_offset = 0.0001f;
            return diff.lengthSquared() > max_joint_scale_offset * max_joint_scale_offset;
        }

        /// <summary>addAttachmentPosOverride(pos, mesh_id, av_info, active_override_changed). CF-CUT(MISC): av_info logging.</summary>
        public void addAttachmentPosOverride(LLVector3 pos, LLUUID mesh_id, out bool active_override_changed)
        {
            active_override_changed = false;
            if (mesh_id.isNull())
            {
                return;
            }
            bool has_active_override_before = hasAttachmentPosOverride(out LLVector3 before_pos, out _);
            if (m_attachmentPosOverrides.count() == 0)
            {
                m_posBeforeOverrides = getPosition();
            }
            m_attachmentPosOverrides.add(mesh_id, pos);
            hasAttachmentPosOverride(out LLVector3 after_pos, out _);
            if (!has_active_override_before || (after_pos != before_pos))
            {
                active_override_changed = true;
                updatePos();
            }
        }

        public void removeAttachmentPosOverride(LLUUID mesh_id, out bool active_override_changed)
        {
            active_override_changed = false;
            if (mesh_id.isNull())
            {
                return;
            }
            hasAttachmentPosOverride(out LLVector3 before_pos, out _);
            if (m_attachmentPosOverrides.remove(mesh_id))
            {
                bool has_active_override_after = hasAttachmentPosOverride(out LLVector3 after_pos, out _);
                if (!has_active_override_after || (after_pos != before_pos))
                {
                    active_override_changed = true;
                    updatePos();
                }
            }
        }

        public bool hasAttachmentPosOverride(out LLVector3 pos, out LLUUID mesh_id) =>
            m_attachmentPosOverrides.findActiveOverride(out mesh_id, out pos);

        public void clearAttachmentPosOverrides()
        {
            if (m_attachmentPosOverrides.count() != 0)
            {
                m_attachmentPosOverrides.clear();
                setPosition(m_posBeforeOverrides);
            }
        }

        /// <summary>updatePos(av_info).</summary>
        public void updatePos()
        {
            LLVector3 pos;
            if (m_attachmentPosOverrides.findActiveOverride(out _, out LLVector3 found_pos))
            {
                pos = found_pos;
            }
            else
            {
                pos = m_posBeforeOverrides;
            }
            setPosition(pos);
        }

        /// <summary>updateScale(av_info).</summary>
        public void updateScale()
        {
            LLVector3 scale;
            if (m_attachmentScaleOverrides.findActiveOverride(out _, out LLVector3 found_scale))
            {
                scale = found_scale;
            }
            else
            {
                scale = m_scaleBeforeOverrides;
            }
            setScale(scale);
        }

        public void addAttachmentScaleOverride(LLVector3 scale, LLUUID mesh_id)
        {
            if (mesh_id.isNull())
            {
                return;
            }
            if (m_attachmentScaleOverrides.count() == 0)
            {
                m_scaleBeforeOverrides = getScale();
            }
            m_attachmentScaleOverrides.add(mesh_id, scale);
            updateScale();
        }

        public void removeAttachmentScaleOverride(LLUUID mesh_id)
        {
            if (mesh_id.isNull())
            {
                return;
            }
            if (m_attachmentScaleOverrides.remove(mesh_id))
            {
                updateScale();
            }
        }

        public bool hasAttachmentScaleOverride(out LLVector3 scale, out LLUUID mesh_id) =>
            m_attachmentScaleOverrides.findActiveOverride(out mesh_id, out scale);

        public void clearAttachmentScaleOverrides()
        {
            if (m_attachmentScaleOverrides.count() != 0)
            {
                m_attachmentScaleOverrides.clear();
                setScale(m_scaleBeforeOverrides);
            }
        }

        public LLVector3 getWorldPosition()
        {
            updateWorldPRSParent();
            return mXform.getWorldPosition();
        }

        public LLVector3 getLastWorldPosition() => mXform.getWorldPosition();

        public void setWorldPosition(LLVector3 pos)
        {
            if (mParent == null)
            {
                setPosition(pos);
                return;
            }

            LLMatrix4 temp_matrix = getWorldMatrix();
            temp_matrix.M30 = pos.X;
            temp_matrix.M31 = pos.Y;
            temp_matrix.M32 = pos.Z;

            LLMatrix4 parentWorldMatrix = mParent.getWorldMatrix();
            LLMatrix4 invParentWorldMatrix = parentWorldMatrix;
            invParentWorldMatrix.invert();

            temp_matrix = temp_matrix * invParentWorldMatrix;

            var localPos = new LLVector3(temp_matrix.M30, temp_matrix.M31, temp_matrix.M32);

            setPosition(localPos);
        }

        public LLQuaternion getRotation() => mXform.getRotation();

        public void setRotation(LLQuaternion rot)
        {
            if (rot.isFinite())
            {
                mXform.setRotation(rot);
                touch(MATRIX_DIRTY | ROTATION_DIRTY);
            }
        }

        public LLQuaternion getWorldRotation()
        {
            updateWorldPRSParent();
            return mXform.getWorldRotation();
        }

        public LLQuaternion getLastWorldRotation() => mXform.getWorldRotation();

        public void setWorldRotation(LLQuaternion rot)
        {
            if (mParent == null)
            {
                setRotation(rot);
                return;
            }

            LLMatrix4 temp_mat = LLMatrix4.FromQuaternion(rot);

            LLMatrix4 parentWorldMatrix = mParent.getWorldMatrix();
            parentWorldMatrix.M30 = 0;
            parentWorldMatrix.M31 = 0;
            parentWorldMatrix.M32 = 0;

            LLMatrix4 invParentWorldMatrix = parentWorldMatrix;
            invParentWorldMatrix.invert();

            temp_mat = temp_mat * invParentWorldMatrix;

            setRotation(LLQuaternion.FromMatrix(temp_mat));
        }

        public LLVector3 getScale() => mXform.getScale();

        /// <summary>setScale(requested_scale, apply_attachment_overrides). CF-CUT(MISC): the debug-joint logging.</summary>
        public void setScale(LLVector3 requested_scale, bool apply_attachment_overrides = false)
        {
            LLVector3 scale = requested_scale;
            if (apply_attachment_overrides && m_attachmentScaleOverrides.findActiveOverride(out _, out LLVector3 active_override))
            {
                scale = active_override;
            }
            mXform.setScale(scale);
            touch();
        }

        public LLMatrix4 getWorldMatrix()
        {
            updateWorldMatrixParent();
            return mXform.getWorldMatrix();
        }

        /// <summary>getWorldMatrix4a(): the copy kept in mWorldMatrix.</summary>
        public ref readonly LLMatrix4 getWorldMatrix4a()
        {
            updateWorldMatrixParent();
            return ref mWorldMatrix;
        }

        /// <summary>setWorldMatrix(mat) ("not correctly implemented yet" in Firestorm too).</summary>
        public void setWorldMatrix(LLMatrix4 mat)
        {
            var trans = new LLVector3(mat.M30, mat.M31, mat.M32);
            LLQuaternion rot = LLQuaternion.FromMatrix(mat);
            setWorldPosition(trans);
            setWorldRotation(rot);
        }

        public void updateWorldMatrixParent()
        {
            if ((mDirtyFlags & MATRIX_DIRTY) != 0)
            {
                LLJoint parent = getParent();
                if (parent != null)
                {
                    parent.updateWorldMatrixParent();
                }
                updateWorldMatrix();
            }
        }

        public void updateWorldPRSParent()
        {
            if ((mDirtyFlags & (ROTATION_DIRTY | POSITION_DIRTY)) != 0)
            {
                LLJoint parent = getParent();
                if (parent != null)
                {
                    parent.updateWorldPRSParent();
                }

                mXform.update();
                mDirtyFlags &= ~(ROTATION_DIRTY | POSITION_DIRTY);
            }
        }

        public void updateWorldMatrixChildren()
        {
            if (!mUpdateXform)
            {
                return;
            }

            if ((mDirtyFlags & MATRIX_DIRTY) != 0)
            {
                updateWorldMatrix();
            }
            for (int i = 0; i < mChildren.Count; i++)
            {
                mChildren[i].updateWorldMatrixChildren();
            }
        }

        public void updateWorldMatrix()
        {
            if ((mDirtyFlags & MATRIX_DIRTY) != 0)
            {
                sNumUpdates++;
                mXform.updateMatrix(false);
                mWorldMatrix = mXform.getWorldMatrix();
                mDirtyFlags = 0x0;
            }
        }

        public LLVector3 getSkinOffset() => mSkinOffset;
        public void setSkinOffset(LLVector3 offset) => mSkinOffset = offset;

        public LLXformMatrix getXform() => mXform;

        /// <summary>clampRotation(old_rot, new_rot): computes main_axis and does nothing with it, as in Firestorm.</summary>
        public void clampRotation(LLQuaternion old_rot, LLQuaternion new_rot)
        {
            var main_axis = new LLVector3(1f, 0f, 0f);
            for (int i = 0; i < mChildren.Count; i++)
            {
                LLJoint joint = mChildren[i];
                if (joint.isAnimatable())
                {
                    main_axis = joint.getPosition();
                    main_axis.normVec();
                    break;
                }
            }
        }

        public virtual bool isAnimatable() => true;

        public override string ToString() => mName;
    }

    /// <summary>
    /// llavatarjoint.h LLAvatarJointCollisionVolume: a collision volume joint (mUpdateXform false until a volume
    /// position is read). CF-CUT(GL): render() / renderCollision().
    /// </summary>
    public class LLAvatarJointCollisionVolume : LLJoint
    {
        public LLAvatarJointCollisionVolume()
        {
            mUpdateXform = false;
        }

        /// <summary>getVolumePos(offset) (llavatarjoint.cpp): offset scaled, rotated and placed by this volume.</summary>
        public LLVector3 getVolumePos(LLVector3 offset)
        {
            mUpdateXform = true;

            LLVector3 result = offset;
            result.scaleVec(getScale());
            result.rotVec(getWorldRotation());
            result = result + getWorldPosition();

            return result;
        }
    }
}
