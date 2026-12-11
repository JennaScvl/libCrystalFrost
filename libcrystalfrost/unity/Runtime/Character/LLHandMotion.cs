// Part of libcrystalfrost (LGPL 2.1). Translated from Firestorm's indra/llcharacter/llhandmotion.h: only the hand pose
// enumeration, which LLKeyframeMotion's asset format and "Hand Pose" animation data use.
//
// The procedural LLHandMotion itself is the other part of this partial class, in Character/Motions/LLHandMotion.cs
// (that part names the base class, LLMotion).

namespace CrystalFrost.Runtime.Character
{
    public partial class LLHandMotion
    {
        /// <summary>LLHandMotion::eHandPose.</summary>
        public enum eHandPose
        {
            HAND_POSE_SPREAD,
            HAND_POSE_RELAXED,
            HAND_POSE_POINT,
            HAND_POSE_FIST,
            HAND_POSE_RELAXED_L,
            HAND_POSE_POINT_L,
            HAND_POSE_FIST_L,
            HAND_POSE_RELAXED_R,
            HAND_POSE_POINT_R,
            HAND_POSE_FIST_R,
            HAND_POSE_SALUTE_R,
            HAND_POSE_TYPING,
            HAND_POSE_PEACE_R,
            HAND_POSE_PALM_R,
            NUM_HAND_POSES
        }
    }

    /// <summary>llbvhconsts.h.</summary>
    public static class LLBVHConsts
    {
        public const float MAX_ANIM_DURATION = 60.0f;

        public enum EConstraintType
        {
            CONSTRAINT_TYPE_POINT,
            CONSTRAINT_TYPE_PLANE,
            NUM_CONSTRAINT_TYPES
        }

        public enum EConstraintTargetType
        {
            CONSTRAINT_TARGET_TYPE_BODY,
            CONSTRAINT_TARGET_TYPE_GROUND,
            NUM_CONSTRAINT_TARGET_TYPES
        }
    }
}
