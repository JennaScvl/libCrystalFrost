// Part of libcrystalfrost (LGPL 2.1). Scripted follow camera (Ventrella), translated from port/llfollowcam.cpp/.h:
// LLFollowCamParams, LLFollowCam and the part of LLFollowCamMgr LLAgentCamera::updateCamera() uses (the active
// parameters). The parameters themselves are set by the library (scripts' llSetCameraParams via
// process_set_follow_cam_properties) and arrive here through LLFollowCamMgr's setters.

using System;
using System.Collections.Generic;

namespace CrystalFrost.Runtime.Camera
{
    /// <summary>llfollowcam.h LLFollowCamParams.</summary>
    public class LLFollowCamParams
    {
        //-------------------------------------------------------
        // constants
        //-------------------------------------------------------
        public const float FOLLOW_CAM_ZOOM_FACTOR = 0.1f;
        public const float FOLLOW_CAM_MIN_ZOOM_AMOUNT = 0.1f;
        public const float DISTANCE_EPSILON = 0.0001f;
        public const float DEFAULT_MAX_DISTANCE_FROM_SUBJECT = 1000.0f;   // this will be correctly set on me by my caller

        public const float FOLLOW_CAM_MIN_POSITION_LAG = 0.0f;
        public const float FOLLOW_CAM_DEFAULT_POSITION_LAG = 0.1f;
        public const float FOLLOW_CAM_MAX_POSITION_LAG = 3.0f;

        public const float FOLLOW_CAM_MIN_FOCUS_LAG = 0.0f;
        public const float FOLLOW_CAM_DEFAULT_FOCUS_LAG = 0.1f;
        public const float FOLLOW_CAM_MAX_FOCUS_LAG = 3.0f;

        public const float FOLLOW_CAM_MIN_POSITION_THRESHOLD = 0.0f;
        public const float FOLLOW_CAM_DEFAULT_POSITION_THRESHOLD = 1.0f;
        public const float FOLLOW_CAM_MAX_POSITION_THRESHOLD = 4.0f;

        public const float FOLLOW_CAM_MIN_FOCUS_THRESHOLD = 0.0f;
        public const float FOLLOW_CAM_DEFAULT_FOCUS_THRESHOLD = 1.0f;
        public const float FOLLOW_CAM_MAX_FOCUS_THRESHOLD = 4.0f;

        public const float FOLLOW_CAM_MIN_DISTANCE = 0.5f;
        public const float FOLLOW_CAM_DEFAULT_DISTANCE = 3.0f;

        public const float FOLLOW_CAM_MIN_PITCH = -45.0f;
        public const float FOLLOW_CAM_DEFAULT_PITCH = 0.0f;
        public const float FOLLOW_CAM_MAX_PITCH = 80.0f;    // keep under 90 degrees - avoid gimble lock!

        public const float FOLLOW_CAM_MIN_FOCUS_OFFSET = -10.0f;
        public static readonly LLVector3 FOLLOW_CAM_DEFAULT_FOCUS_OFFSET = new LLVector3(1.0f, 0.0f, 0.0f);
        public const float FOLLOW_CAM_MAX_FOCUS_OFFSET = 10.0f;

        public const float FOLLOW_CAM_MIN_BEHINDNESS_LAG = 0.0f;
        public const float FOLLOW_CAM_DEFAULT_BEHINDNESS_LAG = 0.0f;
        public const float FOLLOW_CAM_MAX_BEHINDNESS_LAG = 3.0f;

        public const float FOLLOW_CAM_MIN_BEHINDNESS_ANGLE = 0.0f;
        public const float FOLLOW_CAM_DEFAULT_BEHINDNESS_ANGLE = 10.0f;
        public const float FOLLOW_CAM_MAX_BEHINDNESS_ANGLE = 180.0f;
        public const float FOLLOW_CAM_BEHINDNESS_EPSILON = 1.0f;

        public float mPositionLag;
        public float mFocusLag;
        public float mFocusThreshold;
        public float mPositionThreshold;
        public float mDistance;
        public float mPitch;
        public LLVector3 mFocusOffset;
        public float mBehindnessMaxAngle;
        public float mBehindnessLag;
        public float mMaxCameraDistantFromSubject;

        public bool mPositionLocked;
        public bool mFocusLocked;
        public bool mUsePosition;           // specific camera point specified by script
        public bool mUseFocus;              // specific focus point specified by script
        public LLVector3 mPosition;         // where the camera is (in world-space)
        public LLVector3 mFocus;            // what the camera is aimed at (in world-space)

        public LLFollowCamParams()
        {
            mMaxCameraDistantFromSubject = DEFAULT_MAX_DISTANCE_FROM_SUBJECT;
            mPositionLocked = false;
            mFocusLocked = false;
            mUsePosition = false;
            mUseFocus = false;

            //------------------------------------------------------
            // setting the attributes to their defaults
            //------------------------------------------------------
            // C++ reaches the base-class setters here even for an LLFollowCam (no virtual dispatch in a constructor);
            // C# would dispatch to the overrides, so the base versions are called by name.
            baseSetPositionLag(FOLLOW_CAM_DEFAULT_POSITION_LAG);
            baseSetFocusLag(FOLLOW_CAM_DEFAULT_FOCUS_LAG);
            baseSetPositionThreshold(FOLLOW_CAM_DEFAULT_POSITION_THRESHOLD);
            baseSetFocusThreshold(FOLLOW_CAM_DEFAULT_FOCUS_THRESHOLD);
            baseSetBehindnessLag(FOLLOW_CAM_DEFAULT_BEHINDNESS_LAG);
            baseSetDistance(FOLLOW_CAM_DEFAULT_DISTANCE);
            baseSetPitch(FOLLOW_CAM_DEFAULT_PITCH);
            baseSetFocusOffset(FOLLOW_CAM_DEFAULT_FOCUS_OFFSET);
            baseSetBehindnessAngle(FOLLOW_CAM_DEFAULT_BEHINDNESS_ANGLE);
            baseSetPositionThreshold(FOLLOW_CAM_DEFAULT_POSITION_THRESHOLD);
            baseSetFocusThreshold(FOLLOW_CAM_DEFAULT_FOCUS_THRESHOLD);
        }

        private void baseSetPositionLag(float p) => mPositionLag = LLMathConst.llclamp(p, FOLLOW_CAM_MIN_POSITION_LAG, FOLLOW_CAM_MAX_POSITION_LAG);
        private void baseSetFocusLag(float f) => mFocusLag = LLMathConst.llclamp(f, FOLLOW_CAM_MIN_FOCUS_LAG, FOLLOW_CAM_MAX_FOCUS_LAG);
        private void baseSetPositionThreshold(float p) => mPositionThreshold = LLMathConst.llclamp(p, FOLLOW_CAM_MIN_POSITION_THRESHOLD, FOLLOW_CAM_MAX_POSITION_THRESHOLD);
        private void baseSetFocusThreshold(float f) => mFocusThreshold = LLMathConst.llclamp(f, FOLLOW_CAM_MIN_FOCUS_THRESHOLD, FOLLOW_CAM_MAX_FOCUS_THRESHOLD);
        private void baseSetPitch(float p) => mPitch = LLMathConst.llclamp(p, FOLLOW_CAM_MIN_PITCH, FOLLOW_CAM_MAX_PITCH);
        private void baseSetBehindnessLag(float b) => mBehindnessLag = LLMathConst.llclamp(b, FOLLOW_CAM_MIN_BEHINDNESS_LAG, FOLLOW_CAM_MAX_BEHINDNESS_LAG);
        private void baseSetBehindnessAngle(float b) => mBehindnessMaxAngle = LLMathConst.llclamp(b, FOLLOW_CAM_MIN_BEHINDNESS_ANGLE, FOLLOW_CAM_MAX_BEHINDNESS_ANGLE);
        private void baseSetDistance(float d) => mDistance = LLMathConst.llclamp(d, FOLLOW_CAM_MIN_DISTANCE, mMaxCameraDistantFromSubject);

        private void baseSetFocusOffset(LLVector3 v)
        {
            mFocusOffset = v;
            mFocusOffset.clamp(FOLLOW_CAM_MIN_FOCUS_OFFSET, FOLLOW_CAM_MAX_FOCUS_OFFSET);
        }

        //---------------------------------------------------------
        // buncho set methods
        //---------------------------------------------------------
        public virtual void setPositionLag(float p) => baseSetPositionLag(p);
        public virtual void setFocusLag(float f) => baseSetFocusLag(f);
        public virtual void setPositionThreshold(float p) => baseSetPositionThreshold(p);
        public virtual void setFocusThreshold(float f) => baseSetFocusThreshold(f);
        public virtual void setPitch(float p) => baseSetPitch(p);
        public virtual void setBehindnessLag(float b) => baseSetBehindnessLag(b);
        public virtual void setBehindnessAngle(float b) => baseSetBehindnessAngle(b);
        public virtual void setDistance(float d) => baseSetDistance(d);
        public virtual void setPositionLocked(bool l) => mPositionLocked = l;
        public virtual void setFocusLocked(bool l) => mFocusLocked = l;
        public virtual void setFocusOffset(LLVector3 v) => baseSetFocusOffset(v);

        public virtual void setPosition(LLVector3 p)
        {
            mUsePosition = true;
            mPosition = p;
        }

        public virtual void setFocus(LLVector3 f)
        {
            mUseFocus = true;
            mFocus = f;
        }

        //---------------------------------------------------------
        // buncho get methods
        //---------------------------------------------------------
        public float getPositionLag() => mPositionLag;
        public float getFocusLag() => mFocusLag;
        public float getPositionThreshold() => mPositionThreshold;
        public float getFocusThreshold() => mFocusThreshold;
        public float getDistance() => mDistance;
        public float getPitch() => mPitch;
        public LLVector3 getFocusOffset() => mFocusOffset;
        public float getBehindnessAngle() => mBehindnessMaxAngle;
        public float getBehindnessLag() => mBehindnessLag;
        public LLVector3 getPosition() => mPosition;
        public LLVector3 getFocus() => mFocus;
        public bool getPositionLocked() => mPositionLocked;
        public bool getFocusLocked() => mFocusLocked;
        public bool getUseFocus() => mUseFocus;
        public bool getUsePosition() => mUsePosition;
    }

    /// <summary>llfollowcam.h LLFollowCam (the camera's own follow-cam simulation: LLAgentCamera::mFollowCam).</summary>
    public sealed class LLFollowCam : LLFollowCamParams
    {
        private readonly CameraSystem sys;

        public float mPitchCos;                         // derived from mPitch
        public float mPitchSin;                         // derived from mPitch
        public LLVector3d mSimulatedPositionGlobal;     // where the camera is (global coordinates), simulated
        public LLVector3d mSimulatedFocusGlobal;        // what the camera is aimed at (global coordinates), simulated
        public float mSimulatedDistance;

        //---------------------
        // dynamic variables
        //---------------------
        public bool mZoomedToMinimumDistance;
        // CF-CUT: LLFrameTimer mTimer (never read)
        public LLVector3 mSubjectPosition;              // this is the position of what I'm looking at
        public LLQuaternion mSubjectRotation;           // this is the rotation of what I'm looking at
        public LLVector3 mUpVector;                     // the camera's up vector in world-space (determines roll)
        public LLVector3 mRelativeFocus;
        public LLVector3 mRelativePos;

        public bool mPitchSineAndCosineNeedToBeUpdated;

        public LLFollowCam(CameraSystem system)
        {
            sys = system;
            mUpVector = LLVector3.z_axis;
            mSubjectPosition = LLVector3.zero;
            mSubjectRotation = LLQuaternion.DEFAULT;

            mZoomedToMinimumDistance = false;
            mPitchCos = mPitchSin = 0.0f;
            mPitchSineAndCosineNeedToBeUpdated = true;

            mSimulatedDistance = mDistance;
        }

        public void copyParams(LLFollowCamParams p)
        {
            setPositionLag(p.getPositionLag());
            setFocusLag(p.getFocusLag());
            setFocusThreshold(p.getFocusThreshold());
            setPositionThreshold(p.getPositionThreshold());
            setPitch(p.getPitch());
            setFocusOffset(p.getFocusOffset());
            setBehindnessAngle(p.getBehindnessAngle());
            setBehindnessLag(p.getBehindnessLag());

            setPositionLocked(p.getPositionLocked());
            setFocusLocked(p.getFocusLocked());

            setDistance(p.getDistance());
            if (p.getUsePosition())
            {
                setPosition(p.getPosition());
            }
            if (p.getUseFocus())
            {
                setFocus(p.getFocus());
            }
        }

        //---------------------------------------------------------------------------------------------------------
        public void update()
        {
            LLAgent gAgent = sys.gAgent;
            LLSmoothInterpolation interp = sys.gSmoothInterpolation;

            //####################################################################################
            // update Focus
            //####################################################################################
            LLVector3 offsetSubjectPosition = mSubjectPosition + (mFocusOffset * mSubjectRotation);

            LLVector3 simulated_pos_agent = gAgent.getPosAgentFromGlobal(mSimulatedPositionGlobal);
            LLVector3 vectorFromCameraToSubject = offsetSubjectPosition - simulated_pos_agent;
            float distanceFromCameraToSubject = vectorFromCameraToSubject.magVec();

            LLVector3 whereFocusWantsToBe = mFocus;
            LLVector3 focus_pt_agent = gAgent.getPosAgentFromGlobal(mSimulatedFocusGlobal);
            if (mFocusLocked) // if focus is locked, only relative focus needs to be updated
            {
                mRelativeFocus = (focus_pt_agent - mSubjectPosition) * ~mSubjectRotation;
            }
            else
            {
                LLVector3 focusOffset = offsetSubjectPosition - focus_pt_agent;
                float focusOffsetDistance = focusOffset.magVec();

                LLVector3 focusOffsetDirection = focusOffset / focusOffsetDistance;
                whereFocusWantsToBe = focus_pt_agent +
                    (focusOffsetDirection * (focusOffsetDistance - mFocusThreshold));
                if (focusOffsetDistance > mFocusThreshold)
                {
                    float focusLagLerp = interp.getInterpolant(mFocusLag);
                    focus_pt_agent = LLVector3.lerp(focus_pt_agent, whereFocusWantsToBe, focusLagLerp);
                    mSimulatedFocusGlobal = gAgent.getPosGlobalFromAgent(focus_pt_agent);
                }
                mRelativeFocus = LLVector3.lerp(mRelativeFocus, (focus_pt_agent - mSubjectPosition) * ~mSubjectRotation, interp.getInterpolant(0.05f));
            }// if focus is not locked ---------------------------------------------

            LLVector3 whereCameraPositionWantsToBe = gAgent.getPosAgentFromGlobal(mSimulatedPositionGlobal);
            if (mPositionLocked)
            {
                mRelativePos = (whereCameraPositionWantsToBe - mSubjectPosition) * ~mSubjectRotation;
            }
            else
            {
                //####################################################################################
                // update Position
                //####################################################################################
                LLVector3 horizontalVectorFromCameraToSubject = vectorFromCameraToSubject;
                horizontalVectorFromCameraToSubject.Z = 0.0f;

                float horizontalDistanceFromCameraToSubject = horizontalVectorFromCameraToSubject.magVec();

                LLVector3 horizontalDirectionFromCameraToSubject;
                if (horizontalDistanceFromCameraToSubject < DISTANCE_EPSILON)
                {
                    // make sure we still have a normalized vector if distance is really small
                    // (this case is rare and fleeting)
                    horizontalDirectionFromCameraToSubject = LLVector3.z_axis;
                }
                else
                {
                    horizontalDirectionFromCameraToSubject = horizontalVectorFromCameraToSubject / horizontalDistanceFromCameraToSubject;
                }

                if (mPitchSineAndCosineNeedToBeUpdated)
                {
                    calculatePitchSineAndCosine();
                    mPitchSineAndCosineNeedToBeUpdated = false;
                }

                var positionOffsetFromSubject = new LLVector3(
                    horizontalDirectionFromCameraToSubject.X * mPitchCos,
                    horizontalDirectionFromCameraToSubject.Y * mPitchCos,
                    -mPitchSin);

                positionOffsetFromSubject *= mSimulatedDistance;

                LLVector3 idealCameraPosition = offsetSubjectPosition - positionOffsetFromSubject;

                LLVector3 vectorFromPositionToIdealPosition = idealCameraPosition - simulated_pos_agent;
                float distanceFromPositionToIdealPosition = vectorFromPositionToIdealPosition.magVec();

                //put this inside of the block?
                LLVector3 normalFromPositionToIdealPosition = vectorFromPositionToIdealPosition / distanceFromPositionToIdealPosition;

                whereCameraPositionWantsToBe = simulated_pos_agent +
                    (normalFromPositionToIdealPosition * (distanceFromPositionToIdealPosition - mPositionThreshold));
                if (distanceFromPositionToIdealPosition > mPositionThreshold)
                {
                    float positionPullLerp = interp.getInterpolant(mPositionLag);
                    simulated_pos_agent = LLVector3.lerp(simulated_pos_agent, whereCameraPositionWantsToBe, positionPullLerp);
                }

                //--------------------------------------------------------------------
                // don't let the camera get farther than its official max distance
                //--------------------------------------------------------------------
                if (distanceFromCameraToSubject > mMaxCameraDistantFromSubject)
                {
                    LLVector3 directionFromCameraToSubject = vectorFromCameraToSubject / distanceFromCameraToSubject;
                    simulated_pos_agent = offsetSubjectPosition - directionFromCameraToSubject * mMaxCameraDistantFromSubject;
                }

                updateBehindnessConstraint(gAgent.getPosAgentFromGlobal(mSimulatedFocusGlobal), ref simulated_pos_agent);
                mSimulatedPositionGlobal = gAgent.getPosGlobalFromAgent(simulated_pos_agent);

                mRelativePos = LLVector3.lerp(mRelativePos, (simulated_pos_agent - mSubjectPosition) * ~mSubjectRotation, interp.getInterpolant(0.05f));
            } // if position is not locked -----------------------------------------------------------

            //####################################################################################
            // update UpVector
            //####################################################################################
            mUpVector = LLVector3.z_axis;
        }

        //-------------------------------------------------------------------------------------
        public bool updateBehindnessConstraint(LLVector3 focus, ref LLVector3 cam_position)
        {
            bool constraint_active = false;
            // only apply this stuff if the behindness angle is something other than opened up all the way
            if (mBehindnessMaxAngle < FOLLOW_CAM_MAX_BEHINDNESS_ANGLE - FOLLOW_CAM_BEHINDNESS_EPSILON)
            {
                LLVector3 horizontalVectorFromFocusToCamera = cam_position - focus;
                horizontalVectorFromFocusToCamera.Z = 0.0f;
                float cameraZ = cam_position.Z;

                float horizontalDistance = horizontalVectorFromFocusToCamera.magVec();

                var horizontalSubjectBack = new LLVector3(-1.0f, 0.0f, 0.0f);
                horizontalSubjectBack = horizontalSubjectBack * mSubjectRotation;
                horizontalSubjectBack.Z = 0.0f;
                horizontalSubjectBack.normalize(); // because horizontalizing might make it shorter than 1
                horizontalSubjectBack *= horizontalDistance;

                LLQuaternion camera_offset_rotation = LLQuaternion.shortestArc(horizontalSubjectBack, horizontalVectorFromFocusToCamera);
                camera_offset_rotation.getAngleAxis(out float cameraOffsetAngle, out LLVector3 cameraOffsetRotationAxis);
                cameraOffsetAngle *= LLMathConst.RAD_TO_DEG;

                if (cameraOffsetAngle > mBehindnessMaxAngle)
                {
                    float fraction = ((cameraOffsetAngle - mBehindnessMaxAngle) / cameraOffsetAngle) * sys.gSmoothInterpolation.getInterpolant(mBehindnessLag);
                    cam_position = focus + horizontalSubjectBack * (LLQuaternion.slerp(fraction, camera_offset_rotation, LLQuaternion.DEFAULT));
                    cam_position.Z = cameraZ; // clamp z value back to what it was before we started messing with it
                    constraint_active = true;
                }
            }
            return constraint_active;
        }

        //---------------------------------------------------------
        public void calculatePitchSineAndCosine()
        {
            float radian = mPitch * LLMathConst.DEG_TO_RAD;
            mPitchCos = MathF.Cos(radian);
            mPitchSin = MathF.Sin(radian);
        }

        //---------------------------------------------------------
        public void setSubjectPositionAndRotation(LLVector3 p, LLQuaternion r)
        {
            mSubjectPosition = p;
            mSubjectRotation = r;
        }

        //---------------------------------------------------------
        public void zoom(int z)
        {
            float zoomAmount = z * mSimulatedDistance * FOLLOW_CAM_ZOOM_FACTOR;

            if ((zoomAmount < FOLLOW_CAM_MIN_ZOOM_AMOUNT)
            && (zoomAmount > -FOLLOW_CAM_MIN_ZOOM_AMOUNT))
            {
                if (zoomAmount < 0.0f)
                {
                    zoomAmount = -FOLLOW_CAM_MIN_ZOOM_AMOUNT;
                }
                else
                {
                    zoomAmount = FOLLOW_CAM_MIN_ZOOM_AMOUNT;
                }
            }

            mSimulatedDistance += zoomAmount;

            mZoomedToMinimumDistance = false;
            if (mSimulatedDistance < FOLLOW_CAM_MIN_DISTANCE)
            {
                mSimulatedDistance = FOLLOW_CAM_MIN_DISTANCE;

                // if zoomAmount is negative (i.e., getting closer), then
                // this signifies having hit the minimum:
                if (zoomAmount < 0.0f)
                {
                    mZoomedToMinimumDistance = true;
                }
            }
            else if (mSimulatedDistance > mMaxCameraDistantFromSubject)
            {
                mSimulatedDistance = mMaxCameraDistantFromSubject;
            }
        }

        public bool isZoomedToMinimumDistance() => mZoomedToMinimumDistance;

        //---------------------------------------------------------
        public void reset(LLVector3 p, LLVector3 f, LLVector3 u)
        {
            setPosition(p);
            setFocus(f);
            mUpVector = u;
        }

        public void setMaxCameraDistantFromSubject(float m) => mMaxCameraDistantFromSubject = m;

        public override void setPitch(float p)
        {
            base.setPitch(p);
            mPitchSineAndCosineNeedToBeUpdated = true; // important
        }

        public override void setDistance(float d)
        {
            if (d != mDistance)
            {
                base.setDistance(d);
                mSimulatedDistance = d;
                mZoomedToMinimumDistance = false;
            }
        }

        public override void setPosition(LLVector3 p)
        {
            if (p != mPosition)
            {
                base.setPosition(p);
                mSimulatedPositionGlobal = sys.gAgent.getPosGlobalFromAgent(mPosition);
                if (mPositionLocked)
                {
                    mRelativePos = (mPosition - mSubjectPosition) * ~mSubjectRotation;
                }
            }
        }

        public override void setFocus(LLVector3 f)
        {
            if (f != mFocus)
            {
                base.setFocus(f);
                mSimulatedFocusGlobal = sys.gAgent.getPosGlobalFromAgent(f);
                if (mFocusLocked)
                {
                    mRelativeFocus = (mFocus - mSubjectPosition) * ~mSubjectRotation;
                }
            }
        }

        public override void setPositionLocked(bool locked)
        {
            base.setPositionLocked(locked);
            if (locked)
            {
                // propagate set position to relative position
                mRelativePos = (sys.gAgent.getPosAgentFromGlobal(mSimulatedPositionGlobal) - mSubjectPosition) * ~mSubjectRotation;
            }
        }

        public override void setFocusLocked(bool locked)
        {
            base.setFocusLocked(locked);
            if (locked)
            {
                // propagate set position to relative position
                mRelativeFocus = (sys.gAgent.getPosAgentFromGlobal(mSimulatedFocusGlobal) - mSubjectPosition) * ~mSubjectRotation;
            }
        }

        public LLVector3 getSimulatedPosition() => mSubjectPosition + (mRelativePos * mSubjectRotation);

        public LLVector3 getSimulatedFocus() => mSubjectPosition + (mRelativeFocus * mSubjectRotation);

        public LLVector3 getUpVector() => mUpVector;
    }

    /// <summary>
    /// llfollowcam.h LLFollowCamMgr: scripted camera parameters per source object, and the stack of active ones. The
    /// library (which receives the scripts' camera messages) drives it through these setters.
    /// CF-DEVIATION: sources are the library's object keys, not UUIDs. CF-CUT(UI): the permissions tracker entries.
    /// </summary>
    public sealed class LLFollowCamMgr
    {
        private readonly Dictionary<ulong, LLFollowCamParams> mParamMap = new Dictionary<ulong, LLFollowCamParams>();
        private readonly List<LLFollowCamParams> mParamStack = new List<LLFollowCamParams>();

        public void setPositionLag(ulong source, float lag) => getParamsForID(source)?.setPositionLag(lag);
        public void setFocusLag(ulong source, float lag) => getParamsForID(source)?.setFocusLag(lag);
        public void setFocusThreshold(ulong source, float threshold) => getParamsForID(source)?.setFocusThreshold(threshold);
        public void setPositionThreshold(ulong source, float threshold) => getParamsForID(source)?.setPositionThreshold(threshold);
        public void setDistance(ulong source, float distance) => getParamsForID(source)?.setDistance(distance);
        public void setPitch(ulong source, float pitch) => getParamsForID(source)?.setPitch(pitch);
        public void setFocusOffset(ulong source, LLVector3 offset) => getParamsForID(source)?.setFocusOffset(offset);
        public void setBehindnessAngle(ulong source, float angle) => getParamsForID(source)?.setBehindnessAngle(angle);
        public void setBehindnessLag(ulong source, float force) => getParamsForID(source)?.setBehindnessLag(force);
        public void setPosition(ulong source, LLVector3 position) => getParamsForID(source)?.setPosition(position);
        public void setFocus(ulong source, LLVector3 focus) => getParamsForID(source)?.setFocus(focus);
        public void setPositionLocked(ulong source, bool locked) => getParamsForID(source)?.setPositionLocked(locked);
        public void setFocusLocked(ulong source, bool locked) => getParamsForID(source)?.setFocusLocked(locked);

        public LLFollowCamParams getParamsForID(ulong source)
        {
            if (!mParamMap.TryGetValue(source, out LLFollowCamParams p))
            {
                p = new LLFollowCamParams();
                mParamMap[source] = p;
            }
            return p;
        }

        public LLFollowCamParams getActiveFollowCamParams()
        {
            if (mParamStack.Count == 0)
            {
                return null;
            }
            return mParamStack[mParamStack.Count - 1];
        }

        public void setCameraActive(ulong source, bool active)
        {
            LLFollowCamParams p = getParamsForID(source);
            mParamStack.Remove(p);
            // put on top of stack
            if (active)
            {
                mParamStack.Add(p);
            }
        }

        public void removeFollowCamParams(ulong source)
        {
            setCameraActive(source, false);
            mParamMap.Remove(source);
        }

        public bool isScriptedCameraSource(ulong source) => mParamMap.ContainsKey(source);

        /// <summary>Not Firestorm: drops every source (a library snapshot replaces them all).</summary>
        public void clear()
        {
            mParamMap.Clear();
            mParamStack.Clear();
        }
    }
}
