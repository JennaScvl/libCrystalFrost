// Part of libcrystalfrost (LGPL 2.1). Translated from Firestorm's indra/llcharacter/lljointsolverrp3.cpp/.h, with the
// same arithmetic and order of operations.

namespace CrystalFrost.Runtime.Character
{
    /// <summary>
    /// lljointsolverrp3.h LLJointSolverRP3: a "Rotate-Plane" IK solver for a 3-joint chain (A -&gt; B -&gt; C) and a
    /// goal G, the chain's plane oriented by a pole vector (in the space of A's parent), plus a twist about A-&gt;G.
    /// CF-CUT(MISC): the DEBUG_JOINT_SOLVER LL_DEBUGS tracing; mFirstTime / mSavedJointAMat / mSavedInvPlaneMat
    /// (never read).
    /// </summary>
    public class LLJointSolverRP3
    {
        protected LLJoint mJointA;
        protected LLJoint mJointB;
        protected LLJoint mJointC;
        protected LLJoint mJointGoal;

        protected float mLengthAB;
        protected float mLengthBC;

        protected LLVector3 mPoleVector;
        protected LLVector3 mBAxis;
        protected bool mbUseBAxis;

        protected float mTwist;

        protected LLQuaternion mJointABaseRotation = LLQuaternion.DEFAULT;
        protected LLQuaternion mJointBBaseRotation = LLQuaternion.DEFAULT;

        public LLJointSolverRP3()
        {
            mJointA = null;
            mJointB = null;
            mJointC = null;
            mJointGoal = null;
            mLengthAB = 1.0f;
            mLengthBC = 1.0f;
            mPoleVector.setVec(1.0f, 0.0f, 0.0f);
            mbUseBAxis = false;
            mTwist = 0.0f;
        }

        /// <summary>
        /// setupJoints(jointA, jointB, jointC, jointGoal): the chain (A must be B's parent, B C's parent) and the goal
        /// (any joint; its world position is the target). Captures the lengths and A's and B's current rotations as
        /// the base rotations each solve() starts from.
        /// </summary>
        public void setupJoints(LLJoint jointA, LLJoint jointB, LLJoint jointC, LLJoint jointGoal)
        {
            mJointA = jointA;
            mJointB = jointB;
            mJointC = jointC;
            mJointGoal = jointGoal;

            mLengthAB = mJointB.getPosition().magVec();
            mLengthBC = mJointC.getPosition().magVec();

            mJointABaseRotation = jointA.getRotation();
            mJointBBaseRotation = jointB.getRotation();
        }

        public LLVector3 getPoleVector() => mPoleVector;

        /// <summary>setPoleVector(poleVector): normalized; in the local space of joint A's parent.</summary>
        public void setPoleVector(LLVector3 poleVector)
        {
            mPoleVector = poleVector;
            mPoleVector.normVec();
        }

        /// <summary>setBAxis(bAxis): joint B's rotation axis (normalized, B-local); used instead of the ABC plane normal.</summary>
        public void setBAxis(LLVector3 bAxis)
        {
            mBAxis = bAxis;
            mBAxis.normVec();
            mbUseBAxis = true;
        }

        public float getTwist() => mTwist;
        public void setTwist(float twist) => mTwist = twist;

        /// <summary>solve(): sets joint A's and B's rotations so that C reaches for the goal.</summary>
        public void solve()
        {
            //-------------------------------------------------------------------------
            // setup joints in their base rotations
            //-------------------------------------------------------------------------
            mJointA.setRotation(mJointABaseRotation);
            mJointB.setRotation(mJointBBaseRotation);

            //-------------------------------------------------------------------------
            // get joint positions in world space
            //-------------------------------------------------------------------------
            LLVector3 aPos = mJointA.getWorldPosition();
            LLVector3 bPos = mJointB.getWorldPosition();
            LLVector3 cPos = mJointC.getWorldPosition();
            LLVector3 gPos = mJointGoal.getWorldPosition();

            //-------------------------------------------------------------------------
            // get the poleVector in world space
            //-------------------------------------------------------------------------
            // CF-DEVIATION: Firestorm's LLMatrix4 default constructor is the identity; explicit here.
            LLMatrix4 worldJointAParentMat = LLMatrix4.Identity;
            if (mJointA.getParent() != null)
            {
                worldJointAParentMat = mJointA.getParent().getWorldMatrix();
            }
            LLVector3 poleVec = LLMotionMath.rotate_vector(mPoleVector, worldJointAParentMat);

            //-------------------------------------------------------------------------
            // compute the following:
            // vector from A to B
            // vector from B to C
            // vector from A to C
            // vector from A to G (goal)
            //-------------------------------------------------------------------------
            LLVector3 abVec = bPos - aPos;
            LLVector3 bcVec = cPos - bPos;
            LLVector3 acVec = cPos - aPos;
            LLVector3 agVec = gPos - aPos;

            //-------------------------------------------------------------------------
            // compute needed lengths of those vectors
            //-------------------------------------------------------------------------
            float abLen = abVec.magVec();
            float bcLen = bcVec.magVec();
            float agLen = agVec.magVec();

            //-------------------------------------------------------------------------
            // compute component vector of (A->B) orthogonal to (A->C)
            //-------------------------------------------------------------------------
            LLVector3 abacCompOrthoVec = abVec - acVec * ((LLVector3.Dot(abVec, acVec)) / (LLVector3.Dot(acVec, acVec)));

            //-------------------------------------------------------------------------
            // compute the normal of the original ABC plane (and store for later)
            //-------------------------------------------------------------------------
            LLVector3 abcNorm;
            if (!mbUseBAxis)
            {
                if (LLMotionMath.are_parallel(abVec, bcVec, 0.001f))
                {
                    // the current solution is maxed out, so we use the axis that is
                    // orthogonal to both poleVec and A->B
                    if (LLMotionMath.are_parallel(poleVec, abVec, 0.001f))
                    {
                        // ACK! the problem is singular
                        if (LLMotionMath.are_parallel(poleVec, agVec, 0.001f))
                        {
                            // the solutions is also singular
                            return;
                        }
                        else
                        {
                            abcNorm = LLVector3.Cross(poleVec, agVec);
                        }
                    }
                    else
                    {
                        abcNorm = LLVector3.Cross(poleVec, abVec);
                    }
                }
                else
                {
                    abcNorm = LLVector3.Cross(abVec, bcVec);
                }
            }
            else
            {
                abcNorm = mBAxis * mJointB.getWorldRotation();
            }

            //-------------------------------------------------------------------------
            // compute rotation of B
            //-------------------------------------------------------------------------
            // angle between A->B and B->C
            float abbcAng = LLVector3.angle_between(abVec, bcVec);

            // vector orthogonal to A->B and B->C
            LLVector3 abbcOrthoVec = LLVector3.Cross(abVec, bcVec);
            if (abbcOrthoVec.magVecSquared() < 0.001f)
            {
                abbcOrthoVec = LLVector3.Cross(poleVec, abVec);
                abacCompOrthoVec = poleVec;
            }
            abbcOrthoVec.normVec();

            float agLenSq = agLen * agLen;

            // angle arm for extension
            float cosTheta = (agLenSq - abLen * abLen - bcLen * bcLen) / (2.0f * abLen * bcLen);
            if (cosTheta > 1.0f)
            {
                cosTheta = 1.0f;
            }
            else if (cosTheta < -1.0f)
            {
                cosTheta = -1.0f;
            }

            float theta = System.MathF.Acos(cosTheta);

            LLQuaternion bRot = LLQuaternion.AngleAxis(theta - abbcAng, abbcOrthoVec);

            //-------------------------------------------------------------------------
            // compute rotation that rotates new A->C to A->G
            //-------------------------------------------------------------------------
            // rotate B->C by bRot
            bcVec = bcVec * bRot;

            // update A->C
            acVec = abVec + bcVec;

            LLQuaternion cgRot = LLQuaternion.shortestArc(acVec, agVec);

            // update A->B and B->C with rotation from C to G
            abVec = abVec * cgRot;
            bcVec = bcVec * cgRot;
            abcNorm = abcNorm * cgRot;
            acVec = abVec + bcVec;

            //-------------------------------------------------------------------------
            // compute the normal of the APG plane
            //-------------------------------------------------------------------------
            if (LLMotionMath.are_parallel(agVec, poleVec, 0.001f))
            {
                // the solution plane is undefined ==> we're done
                return;
            }
            LLVector3 apgNorm = LLVector3.Cross(poleVec, agVec);
            apgNorm.normVec();

            if (!mbUseBAxis)
            {
                //---------------------------------------------------------------------
                // compute the normal of the new ABC plane
                // (only necessary if we're NOT using mBAxis)
                //---------------------------------------------------------------------
                if (LLMotionMath.are_parallel(abVec, bcVec, 0.001f))
                {
                    // G is either too close or too far away
                    // we'll use the old ABCnormal
                }
                else
                {
                    abcNorm = LLVector3.Cross(abVec, bcVec);
                }
                abcNorm.normVec();
            }

            //-------------------------------------------------------------------------
            // calcuate plane rotation
            //-------------------------------------------------------------------------
            LLQuaternion pRot = LLQuaternion.DEFAULT;
            if (LLMotionMath.are_parallel(abcNorm, apgNorm, 0.001f))
            {
                if (LLVector3.Dot(abcNorm, apgNorm) < 0.0f)
                {
                    // we must be PI radians off ==> rotate by PI around agVec
                    pRot = LLQuaternion.AngleAxis(LLMathConst.F_PI, agVec);
                }
                else
                {
                    // we're done
                }
            }
            else
            {
                pRot = LLQuaternion.shortestArc(abcNorm, apgNorm);
            }

            //-------------------------------------------------------------------------
            // compute twist rotation
            //-------------------------------------------------------------------------
            LLQuaternion twistRot = LLQuaternion.AngleAxis(mTwist, agVec);

            //-------------------------------------------------------------------------
            // compute rotation of A
            //-------------------------------------------------------------------------
            LLQuaternion aRot = cgRot * pRot * twistRot;

            //-------------------------------------------------------------------------
            // apply the rotations
            //-------------------------------------------------------------------------
            mJointB.setWorldRotation(mJointB.getWorldRotation() * bRot);
            mJointA.setWorldRotation(mJointA.getWorldRotation() * aRot);
        }
    }
}
