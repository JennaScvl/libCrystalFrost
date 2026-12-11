// Part of libcrystalfrost (LGPL 2.1). Translated from Firestorm's indra/llcharacter/llhandmotion.cpp/.h (the procedural
// motion; the eHandPose enumeration is the other part of this class, in Character/LLHandMotion.cs), with the same
// arithmetic and order of operations.
//
// Animation data read (and removed every update): "Hand Pose" (StrongBox<LLHandMotion.eHandPose>), "Hand Pose
// Priority" (StrongBox<LLJoint.JointPriority>), as LLKeyframeMotion and LLEditingMotion write them.
// Visual params written (through the host): the "Hands_*" hand morphs below.

using System.Runtime.CompilerServices;

namespace CrystalFrost.Runtime.Character
{
    /// <summary>llhandmotion.h LLHandMotion: blends the hand morphs towards the requested "Hand Pose".</summary>
    public partial class LLHandMotion : LLMotion
    {
        public const float MIN_REQUIRED_PIXEL_AREA_HAND = 10000f;

        /// <summary>gHandPoseNames: the hand morph (visual param) of each pose; HAND_POSE_SPREAD has none.</summary>
        public static readonly string[] gHandPoseNames =
        {
            "",
            "Hands_Relaxed",
            "Hands_Point",
            "Hands_Fist",
            "Hands_Relaxed_L",
            "Hands_Point_L",
            "Hands_Fist_L",
            "Hands_Relaxed_R",
            "Hands_Point_R",
            "Hands_Fist_R",
            "Hands_Salute_R",
            "Hands_Typing",
            "Hands_Peace_R",
            "Hands_Spread_R"
        };

        private const float HAND_MORPH_BLEND_TIME = 0.2f;

        public LLCharacter mCharacter;
        public float mLastTime;
        public eHandPose mCurrentPose;
        public eHandPose mNewPose;

        public LLHandMotion(LLUUID id) : base(id)
        {
            mCharacter = null;
            mLastTime = 0f;
            mCurrentPose = eHandPose.HAND_POSE_RELAXED;
            mNewPose = eHandPose.HAND_POSE_RELAXED;
            mName = "hand_motion";

            //RN: flag hand joint as highest priority for now, until we implement a proper animation track
            mJointSignature[0][LLJointConst.LL_HAND_JOINT_NUM] = 0xff;
            mJointSignature[1][LLJointConst.LL_HAND_JOINT_NUM] = 0xff;
            mJointSignature[2][LLJointConst.LL_HAND_JOINT_NUM] = 0xff;
        }

        public static LLMotion create(LLUUID id) => new LLHandMotion(id);

        public override bool getLoop() => true;
        public override float getDuration() => 0.0f;
        public override float getEaseInDuration() => 0.0f;
        public override float getEaseOutDuration() => 0.0f;
        public override float getMinPixelArea() => MIN_REQUIRED_PIXEL_AREA_HAND;
        public override LLJoint.JointPriority getPriority() => LLJoint.JointPriority.MEDIUM_PRIORITY;
        public override LLMotionBlendType getBlendType() => LLMotionBlendType.NORMAL_BLEND;
        public override bool canDeprecate() => false;

        public override LLMotionInitStatus onInitialize(LLCharacter character)
        {
            mCharacter = character;

            return LLMotionInitStatus.STATUS_SUCCESS;
        }

        protected internal override bool onActivate()
        {
            // LLPolyMesh *upperBodyMesh = mCharacter->getUpperBodyMesh(); if (upperBodyMesh) ...
            if (mCharacter.hasUpperBodyMesh())
            {
                // Note: 0 is the default
                for (int i = 1; i < (int)eHandPose.NUM_HAND_POSES; i++)
                {
                    mCharacter.setVisualParamWeight(gHandPoseNames[i], 0f);
                }
                mCharacter.setVisualParamWeight(gHandPoseNames[(int)mCurrentPose], 1f);
                mCharacter.updateVisualParams();
            }
            return true;
        }

        public override bool onUpdate(float time, byte[] joint_mask)
        {
            float timeDelta = time - mLastTime;
            mLastTime = time;

            var requestedHandPose = mCharacter.getAnimationData("Hand Pose") as StrongBox<eHandPose>;
            // check to see if requested pose has changed
            if (requestedHandPose == null)
            {
                if (mNewPose != eHandPose.HAND_POSE_RELAXED && mNewPose != mCurrentPose)
                {
                    // Only set param weight for poses other than
                    // default (HAND_POSE_SPREAD); HAND_POSE_SPREAD
                    // is not an animatable morph!
                    if (mNewPose != eHandPose.HAND_POSE_SPREAD)
                    {
                        mCharacter.setVisualParamWeight(gHandPoseNames[(int)mNewPose], 0f);
                    }

                    // Reset morph weight for current pose back to its
                    // full extend or it might be stuck somewhere in the middle if a
                    // pose is requested and the old pose is requested again shortly
                    // after while still blending to the other pose!
                    if (mCurrentPose != eHandPose.HAND_POSE_SPREAD)
                    {
                        mCharacter.setVisualParamWeight(gHandPoseNames[(int)mCurrentPose], 1f);
                    }

                    // Update visual params now if we won't blend
                    if (mCurrentPose == eHandPose.HAND_POSE_RELAXED)
                    {
                        mCharacter.updateVisualParams();
                    }
                }
                mNewPose = eHandPose.HAND_POSE_RELAXED;
            }
            else
            {
                // Sometimes we seem to get garbage here, with poses that are out of bounds.
                // So check for a valid pose first.
                if (requestedHandPose.Value >= 0 && requestedHandPose.Value < eHandPose.NUM_HAND_POSES)
                {
                    // This is a new morph we didn't know about before:
                    // Reset morph weight for both current and new pose
                    // back their starting values while still blending.
                    if (requestedHandPose.Value != mNewPose && mNewPose != mCurrentPose)
                    {
                        if (mNewPose != eHandPose.HAND_POSE_SPREAD)
                        {
                            mCharacter.setVisualParamWeight(gHandPoseNames[(int)mNewPose], 0f);
                        }

                        // Reset morph weight for current pose back to its full extend
                        // or it might be stuck somewhere in the middle if a pose is
                        // requested and the old pose is requested again shortly after
                        // while still blending to the other pose!
                        if (mCurrentPose != eHandPose.HAND_POSE_SPREAD)
                        {
                            mCharacter.setVisualParamWeight(gHandPoseNames[(int)mCurrentPose], 1f);
                        }

                        // Update visual params now if we won't blend
                        if (mCurrentPose == requestedHandPose.Value)
                        {
                            mCharacter.updateVisualParams();
                        }
                    }
                    mNewPose = requestedHandPose.Value;
                }
                else
                {
                    LLCharacterLog.warn("Requested hand pose out of range. Ignoring requested pose.");
                }
            }

            mCharacter.removeAnimationData("Hand Pose");
            mCharacter.removeAnimationData("Hand Pose Priority");

            // if we are still blending...
            if (mCurrentPose != mNewPose)
            {
                float incomingWeight = 1f;
                float outgoingWeight = 0f;

                if (mNewPose != eHandPose.HAND_POSE_SPREAD)
                {
                    incomingWeight = mCharacter.getVisualParamWeight(gHandPoseNames[(int)mNewPose]);
                    incomingWeight += (timeDelta / HAND_MORPH_BLEND_TIME);
                    incomingWeight = LLMathConst.llclamp(incomingWeight, 0f, 1f);
                    mCharacter.setVisualParamWeight(gHandPoseNames[(int)mNewPose], incomingWeight);
                }

                if (mCurrentPose != eHandPose.HAND_POSE_SPREAD)
                {
                    outgoingWeight = mCharacter.getVisualParamWeight(gHandPoseNames[(int)mCurrentPose]);
                    outgoingWeight -= (timeDelta / HAND_MORPH_BLEND_TIME);
                    outgoingWeight = LLMathConst.llclamp(outgoingWeight, 0f, 1f);
                    mCharacter.setVisualParamWeight(gHandPoseNames[(int)mCurrentPose], outgoingWeight);
                }

                mCharacter.updateVisualParams();

                if (incomingWeight == 1f && outgoingWeight == 0f)
                {
                    mCurrentPose = mNewPose;
                }
            }

            return true;
        }

        public override void onDeactivate()
        {
        }

        /// <summary>getHandPoseName(pose): "" out of range.</summary>
        public static string getHandPoseName(eHandPose pose)
        {
            if ((int)pose < (int)eHandPose.NUM_HAND_POSES && (int)pose >= 0)
            {
                return gHandPoseNames[(int)pose];
            }
            return "";
        }

        /// <summary>getHandPose(posename): HAND_POSE_SPREAD (0) if unknown.</summary>
        public static eHandPose getHandPose(string posename)
        {
            for (int pose = 0; pose < (int)eHandPose.NUM_HAND_POSES; ++pose)
            {
                if (gHandPoseNames[pose] == posename)
                {
                    return (eHandPose)pose;
                }
            }
            return 0;
        }
    }
}
