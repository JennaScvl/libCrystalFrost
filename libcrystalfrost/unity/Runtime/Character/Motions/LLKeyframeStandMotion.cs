// Part of libcrystalfrost (LGPL 2.1). Translated from Firestorm's indra/llcharacter/llkeyframestandmotion.cpp/.h, with
// the same arithmetic and order of operations.

namespace CrystalFrost.Runtime.Character
{
    /// <summary>
    /// llkeyframestandmotion.h LLKeyframeStandMotion: a keyframe stand whose legs are re-solved (IK) each frame so
    /// the ankles rest on the ground (ICharacterHost.getGround) and the feet conform to its normal.
    /// CF-DEVIATION: Firestorm's subclass keeps its own mCharacter next to LLKeyframeMotion's; here the inherited one.
    /// </summary>
    public class LLKeyframeStandMotion : LLKeyframeMotion
    {
        private const bool GO_TO_KEY_POSE = true; // #define GO_TO_KEY_POSE 1
        private const float ROTATION_THRESHOLD = 0.6f;
        private const float POSITION_THRESHOLD = 0.1f;

        // kinematic hierarchy
        public readonly LLJoint mPelvisJoint = new LLJoint();

        public readonly LLJoint mHipLeftJoint = new LLJoint();
        public readonly LLJoint mKneeLeftJoint = new LLJoint();
        public readonly LLJoint mAnkleLeftJoint = new LLJoint();
        public readonly LLJoint mTargetLeft = new LLJoint();

        public readonly LLJoint mHipRightJoint = new LLJoint();
        public readonly LLJoint mKneeRightJoint = new LLJoint();
        public readonly LLJoint mAnkleRightJoint = new LLJoint();
        public readonly LLJoint mTargetRight = new LLJoint();

        public bool mFlipFeet;

        public LLJointState mPelvisState;

        public LLJointState mHipLeftState;
        public LLJointState mKneeLeftState;
        public LLJointState mAnkleLeftState;

        public LLJointState mHipRightState;
        public LLJointState mKneeRightState;
        public LLJointState mAnkleRightState;

        public readonly LLJointSolverRP3 mIKLeft = new LLJointSolverRP3();
        public readonly LLJointSolverRP3 mIKRight = new LLJointSolverRP3();

        public LLVector3 mPositionLeft;
        public LLVector3 mPositionRight;
        public LLVector3 mNormalLeft;
        public LLVector3 mNormalRight;
        // CF-DEVIATION: Firestorm's LLQuaternion default constructor is the identity; explicit here.
        public LLQuaternion mRotationLeft = LLQuaternion.DEFAULT;
        public LLQuaternion mRotationRight = LLQuaternion.DEFAULT;

        public LLQuaternion mLastGoodPelvisRotation = LLQuaternion.DEFAULT;
        public LLVector3 mLastGoodPosition;
        public bool mTrackAnkles;

        public int mFrameNum;

        public LLKeyframeStandMotion(LLUUID id) : base(id)
        {
            mFlipFeet = false;
            mCharacter = null;

            // create kinematic hierarchy
            mPelvisJoint.addChild(mHipLeftJoint);
            mHipLeftJoint.addChild(mKneeLeftJoint);
            mKneeLeftJoint.addChild(mAnkleLeftJoint);
            mPelvisJoint.addChild(mHipRightJoint);
            mHipRightJoint.addChild(mKneeRightJoint);
            mKneeRightJoint.addChild(mAnkleRightJoint);

            mPelvisState = null;

            mHipLeftState = null;
            mKneeLeftState = null;
            mAnkleLeftState = null;

            mHipRightState = null;
            mKneeRightState = null;
            mAnkleRightState = null;

            mTrackAnkles = true;

            mFrameNum = 0;
        }

        public static new LLMotion create(LLUUID id) => new LLKeyframeStandMotion(id);

        /// <summary>
        /// onInitialize(character). As in Firestorm, a STATUS_HOLD from the keyframe base (asset not yet loaded) finds
        /// no joint states and so fails; the registry then marks the id bad and later instances are plain keyframe
        /// motions (LLMotionRegistry::markBad).
        /// </summary>
        public override LLMotionInitStatus onInitialize(LLCharacter character)
        {
            // save character pointer for later use
            mCharacter = character;

            mFlipFeet = false;

            // load keyframe data, setup pose and joint states
            LLMotionInitStatus status = base.onInitialize(character);
            if (status == LLMotionInitStatus.STATUS_FAILURE)
            {
                return status;
            }

            // find the necessary joint states
            LLPose pose = getPose();
            mPelvisState = pose.findJointState("mPelvis");

            mHipLeftState = pose.findJointState("mHipLeft");
            mKneeLeftState = pose.findJointState("mKneeLeft");
            mAnkleLeftState = pose.findJointState("mAnkleLeft");

            mHipRightState = pose.findJointState("mHipRight");
            mKneeRightState = pose.findJointState("mKneeRight");
            mAnkleRightState = pose.findJointState("mAnkleRight");

            if (mPelvisState == null ||
                mHipLeftState == null ||
                mKneeLeftState == null ||
                mAnkleLeftState == null ||
                mHipRightState == null ||
                mKneeRightState == null ||
                mAnkleRightState == null)
            {
                LLCharacterLog.info(getName() + ": Can't find necessary joint states");
                return LLMotionInitStatus.STATUS_FAILURE;
            }

            return LLMotionInitStatus.STATUS_SUCCESS;
        }

        protected internal override bool onActivate()
        {
            //-------------------------------------------------------------------------
            // setup the IK solvers
            //-------------------------------------------------------------------------
            mIKLeft.setPoleVector(new LLVector3(1.0f, 0.0f, 0.0f));
            mIKRight.setPoleVector(new LLVector3(1.0f, 0.0f, 0.0f));
            mIKLeft.setBAxis(new LLVector3(0.05f, 1.0f, 0.0f));
            mIKRight.setBAxis(new LLVector3(-0.05f, 1.0f, 0.0f));

            mLastGoodPelvisRotation.loadIdentity();
            mLastGoodPosition.clearVec();

            mFrameNum = 0;

            return base.onActivate();
        }

        public override void onDeactivate()
        {
            base.onDeactivate();
        }

        public override bool onUpdate(float time, byte[] joint_mask)
        {
            //-------------------------------------------------------------------------
            // let the base class update the cycle
            //-------------------------------------------------------------------------
            bool status = base.onUpdate(time, joint_mask);
            if (!status)
            {
                return false;
            }

            LLVector3 root_world_pos = mPelvisState.getJoint().getParent().getWorldPosition();

            // have we received a valid world position for this avatar?
            if (root_world_pos.isExactlyZero())
            {
                return true;
            }

            //-------------------------------------------------------------------------
            // Stop tracking (start locking) ankles once ease in is done.
            // Setting this here ensures we track until we get valid foot position.
            //-------------------------------------------------------------------------
            if (LLQuaternion.dot(mPelvisState.getJoint().getWorldRotation(), mLastGoodPelvisRotation) < ROTATION_THRESHOLD)
            {
                mLastGoodPelvisRotation = mPelvisState.getJoint().getWorldRotation();
                mLastGoodPelvisRotation.normalize();
                mTrackAnkles = true;
            }
            else if ((mCharacter.getCharacterPosition() - mLastGoodPosition).magVecSquared() > POSITION_THRESHOLD)
            {
                mLastGoodPosition = mCharacter.getCharacterPosition();
                mTrackAnkles = true;
            }
            else if (mPose.getWeight() < 1f)
            {
                mTrackAnkles = true;
            }

            //-------------------------------------------------------------------------
            // propagate joint positions to internal versions
            //-------------------------------------------------------------------------
            // SL-315
            mPelvisJoint.setPosition(
                root_world_pos +
                mPelvisState.getPosition());

            // SL-315
            mHipLeftJoint.setPosition(mHipLeftState.getJoint().getPosition());
            mKneeLeftJoint.setPosition(mKneeLeftState.getJoint().getPosition());
            mAnkleLeftJoint.setPosition(mAnkleLeftState.getJoint().getPosition());

            mHipLeftJoint.setScale(mHipLeftState.getJoint().getScale());
            mKneeLeftJoint.setScale(mKneeLeftState.getJoint().getScale());
            mAnkleLeftJoint.setScale(mAnkleLeftState.getJoint().getScale());

            // SL-315
            mHipRightJoint.setPosition(mHipRightState.getJoint().getPosition());
            mKneeRightJoint.setPosition(mKneeRightState.getJoint().getPosition());
            mAnkleRightJoint.setPosition(mAnkleRightState.getJoint().getPosition());

            mHipRightJoint.setScale(mHipRightState.getJoint().getScale());
            mKneeRightJoint.setScale(mKneeRightState.getJoint().getScale());
            mAnkleRightJoint.setScale(mAnkleRightState.getJoint().getScale());
            //-------------------------------------------------------------------------
            // propagate joint rotations to internal versions
            //-------------------------------------------------------------------------
            mPelvisJoint.setRotation(mPelvisState.getJoint().getWorldRotation());

            if (GO_TO_KEY_POSE)
            {
                mHipLeftJoint.setRotation(mHipLeftState.getRotation());
                mKneeLeftJoint.setRotation(mKneeLeftState.getRotation());
                mAnkleLeftJoint.setRotation(mAnkleLeftState.getRotation());

                mHipRightJoint.setRotation(mHipRightState.getRotation());
                mKneeRightJoint.setRotation(mKneeRightState.getRotation());
                mAnkleRightJoint.setRotation(mAnkleRightState.getRotation());
            }
            // CF-CUT(MISC): the #else (GO_TO_KEY_POSE 0) branch, compiled out in Firestorm.

            // need to wait for underlying keyframe motion to affect the skeleton
            if (mFrameNum == 2)
            {
                mIKLeft.setupJoints(mHipLeftJoint, mKneeLeftJoint, mAnkleLeftJoint, mTargetLeft);
                mIKRight.setupJoints(mHipRightJoint, mKneeRightJoint, mAnkleRightJoint, mTargetRight);
            }
            else if (mFrameNum < 2)
            {
                mFrameNum++;
                return true;
            }

            mFrameNum++;

            //-------------------------------------------------------------------------
            // compute target position by projecting ankles to the ground
            //-------------------------------------------------------------------------
            if (mTrackAnkles)
            {
                mCharacter.getGround(mAnkleLeftJoint.getWorldPosition(), out mPositionLeft, out mNormalLeft);
                mCharacter.getGround(mAnkleRightJoint.getWorldPosition(), out mPositionRight, out mNormalRight);

                // SL-315
                mTargetLeft.setPosition(mPositionLeft);
                mTargetRight.setPosition(mPositionRight);
            }

            //-------------------------------------------------------------------------
            // update solvers
            //-------------------------------------------------------------------------
            mIKLeft.solve();
            mIKRight.solve();

            //-------------------------------------------------------------------------
            // make ankle rotation conform to the ground
            //-------------------------------------------------------------------------
            if (mTrackAnkles)
            {
                LLVector4 dirLeft4 = mAnkleLeftJoint.getWorldMatrix().getFwdRow4();
                LLVector4 dirRight4 = mAnkleRightJoint.getWorldMatrix().getFwdRow4();
                LLVector3 dirLeft = LLMotionMath.vec4to3(dirLeft4);
                LLVector3 dirRight = LLMotionMath.vec4to3(dirRight4);

                LLVector3 up;
                LLVector3 dir;
                LLVector3 left;

                up = mNormalLeft;
                up.normVec();
                if (mFlipFeet)
                {
                    up = up * -1.0f;
                }
                dir = dirLeft;
                dir.normVec();
                left = LLVector3.Cross(up, dir);
                left.normVec();
                dir = LLVector3.Cross(left, up);
                mRotationLeft = LLQuaternion.FromAxes(dir, left, up);

                up = mNormalRight;
                up.normVec();
                if (mFlipFeet)
                {
                    up = up * -1.0f;
                }
                dir = dirRight;
                dir.normVec();
                left = LLVector3.Cross(up, dir);
                left.normVec();
                dir = LLVector3.Cross(left, up);
                mRotationRight = LLQuaternion.FromAxes(dir, left, up);
            }
            mAnkleLeftJoint.setWorldRotation(mRotationLeft);
            mAnkleRightJoint.setWorldRotation(mRotationRight);

            //-------------------------------------------------------------------------
            // propagate joint rotations to joint states
            //-------------------------------------------------------------------------
            mHipLeftState.setRotation(mHipLeftJoint.getRotation());
            mKneeLeftState.setRotation(mKneeLeftJoint.getRotation());
            mAnkleLeftState.setRotation(mAnkleLeftJoint.getRotation());

            mHipRightState.setRotation(mHipRightJoint.getRotation());
            mKneeRightState.setRotation(mKneeRightJoint.getRotation());
            mAnkleRightState.setRotation(mAnkleRightJoint.getRotation());

            return true;
        }
    }
}
