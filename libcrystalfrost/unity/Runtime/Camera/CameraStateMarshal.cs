// Part of libcrystalfrost (LGPL 2.1). cf_camera_state <-> the C# camera port (LLAgentCamera's fields, gAgent.mFrameAgent,
// LLViewerCamera's frame): Export() writes every field, Adopt() applies exactly the fields whose bit is set in
// `changed` (CF_EVENT_CAMERA_STATE: what library code changed during a tick), Diff() gives the bits that differ.

namespace CrystalFrost.Runtime.Camera
{
    public static unsafe class CameraStateMarshal
    {
        public static ulong Bit(CameraField field) => 1UL << (int)field;

        /// <summary>Every field bit (CF_CAMERA_FIELD_COUNT of them).</summary>
        public static readonly ulong AllFields = (1UL << (int)CameraField.Count) - 1UL;

        // ---- export ---------------------------------------------------------------------------------------------------

        /// <summary>The camera's whole state. Serial and Changed are the caller's.</summary>
        public static void Export(CameraSystem sys, ref CfCameraState s)
        {
            LLAgentCamera c = sys.gAgentCamera;
            fixed (CfCameraState* p = &s)
            {
                Put(p->CameraFocusOffset, c.mCameraFocusOffset);
                Put(p->CameraFocusOffsetTarget, c.mCameraFocusOffsetTarget);
                Put(p->FocusGlobal, c.mFocusGlobal);
                Put(p->FocusTargetGlobal, c.mFocusTargetGlobal);
                Put(p->CameraSmoothingLastPositionGlobal, c.mCameraSmoothingLastPositionGlobal);
                Put(p->CameraSmoothingLastPositionAgent, c.mCameraSmoothingLastPositionAgent);
                Put(p->AnimationCameraStartGlobal, c.mAnimationCameraStartGlobal);
                Put(p->AnimationFocusStartGlobal, c.mAnimationFocusStartGlobal);
                Put(p->PanFocusDiff, c.mPanFocusDiff);
                Put(p->RlvRefGlobal, c.m_posRlvRefGlobal);
                p->AnimationTimerStart = c.mAnimationTimerStart;
                p->FocusObject = c.mFocusObject;
                p->SitCameraReferenceObject = c.mSitCameraReferenceObject;
                Put(p->CameraCollidePlane, c.mCameraCollidePlane);
                Put(p->InitSitRot, c.mInitSitRot);
                Put(p->ThirdPersonHeadOffset, c.mThirdPersonHeadOffset);
                Put(p->CameraVirtualPositionAgent, c.mCameraVirtualPositionAgent);
                Put(p->CameraLag, c.mCameraLag);
                Put(p->CameraUpVector, c.mCameraUpVector);
                Put(p->SitCameraPos, c.mSitCameraPos);
                Put(p->SitCameraFocus, c.mSitCameraFocus);
                Put(p->FocusObjectOffset, c.mFocusObjectOffset);
                p->DrawDistance = c.mDrawDistance;
                p->HudTargetZoom = c.mHUDTargetZoom;
                p->HudCurZoom = c.mHUDCurZoom;
                p->AnimationDuration = c.mAnimationDuration;
                p->CameraFovZoomFactor = c.mCameraFOVZoomFactor;
                p->CameraCurrentFovZoomFactor = c.mCameraCurrentFOVZoomFactor;
                p->CurrentCameraDistance = c.mCurrentCameraDistance;
                p->TargetCameraDistance = c.mTargetCameraDistance;
                p->CameraZoomFraction = c.mCameraZoomFraction;
                p->FocusObjectDist = c.mFocusObjectDist;
                p->OrbitAroundRadians = c.mOrbitAroundRadians;
                p->OrbitOverAngle = c.mOrbitOverAngle;
                p->RollAngle = c.mRollAngle;
                p->CameraMode = (int)c.mCameraMode;
                p->LastCameraMode = (int)c.mLastCameraMode;
                p->CameraPreset = (int)c.mCameraPreset;
                p->Flags = ExportFlags(sys);

                LLCoordFrame agent = sys.gAgent.mFrameAgent;
                Put(p->FrameAgentOrigin, agent.mOrigin);
                Put(p->FrameAgentAt, agent.mXAxis);
                Put(p->FrameAgentLeft, agent.mYAxis);
                Put(p->FrameAgentUp, agent.mZAxis);

                LLViewerCamera v = sys.gViewerCamera;
                Put(p->CameraOrigin, v.mFrame.mOrigin);
                Put(p->CameraAt, v.mFrame.mXAxis);
                Put(p->CameraUp, v.mFrame.mZAxis);
                p->CameraView = v.mView;
                p->CameraNear = v.mNearPlane;
                p->CameraFar = v.mFarPlane;

                // the CameraOffsetRearView / FocusOffsetRearView settings as the camera reads them (shift / ctrl +
                // scroll wheel writes them through the host)
                Put(p->CameraOffsetRearView, sys.Host.CameraOffsetRearView);
                LLVector3d focus_rear = sys.Host.FocusOffsetRearView;
                p->FocusOffsetRearView[0] = (float)focus_rear.X;
                p->FocusOffsetRearView[1] = (float)focus_rear.Y;
                p->FocusOffsetRearView[2] = (float)focus_rear.Z;

                // the caller's: AdoptedSerial, ControlFlags; the library's: the pick fields
                p->AdoptedSerial = 0;
                p->ControlFlags = 0;
                p->PickSerial = 0;
                p->PickValid = 0;
                p->PickObject = 0;
                p->Reserved1 = 0;
            }
        }

        private static uint ExportFlags(CameraSystem sys)
        {
            LLAgentCamera c = sys.gAgentCamera;
            uint f = 0;
            if (c.mInitialized) f |= CameraStateFlags.Initialized;
            if (c.mForceMouselook) f |= CameraStateFlags.ForceMouselook;
            if (c.mCameraAnimating) f |= CameraStateFlags.Animating;
            if (c.mCameraSmoothingStop) f |= CameraStateFlags.SmoothingStop;
            if (c.mSitCameraEnabled) f |= CameraStateFlags.SitCameraEnabled;
            if (c.mFocusOnAvatar) f |= CameraStateFlags.FocusOnAvatar;
            if (c.mAllowChangeToFollow) f |= CameraStateFlags.AllowChangeToFollow;
            if (c.mTrackFocusObject) f |= CameraStateFlags.TrackFocusObject;
            if (c.m_fRlvMaxDist) f |= CameraStateFlags.RlvMaxDist;
            if (c.m_fRlvMinDist) f |= CameraStateFlags.RlvMinDist;
            if (sys.gAgent.mShowAvatar) f |= CameraStateFlags.ShowAvatar;
            return f;
        }

        // ---- adopt ----------------------------------------------------------------------------------------------------

        /// <summary>Applies the fields whose bit is set in <paramref name="changed"/> (s.Changed for CF_EVENT_CAMERA_STATE).</summary>
        public static void Adopt(CameraSystem sys, in CfCameraState s, ulong changed)
        {
            LLAgentCamera c = sys.gAgentCamera;
            fixed (CfCameraState* p = &s)
            {
                if (Has(changed, CameraField.FocusOffset)) c.mCameraFocusOffset = V3d(p->CameraFocusOffset);
                if (Has(changed, CameraField.FocusOffsetTarget)) c.mCameraFocusOffsetTarget = V3d(p->CameraFocusOffsetTarget);
                if (Has(changed, CameraField.FocusGlobal)) c.mFocusGlobal = V3d(p->FocusGlobal);
                if (Has(changed, CameraField.FocusTargetGlobal)) c.mFocusTargetGlobal = V3d(p->FocusTargetGlobal);
                if (Has(changed, CameraField.SmoothingGlobal)) c.mCameraSmoothingLastPositionGlobal = V3d(p->CameraSmoothingLastPositionGlobal);
                if (Has(changed, CameraField.SmoothingAgent)) c.mCameraSmoothingLastPositionAgent = V3d(p->CameraSmoothingLastPositionAgent);
                if (Has(changed, CameraField.AnimationCameraStart)) c.mAnimationCameraStartGlobal = V3d(p->AnimationCameraStartGlobal);
                if (Has(changed, CameraField.AnimationFocusStart)) c.mAnimationFocusStartGlobal = V3d(p->AnimationFocusStartGlobal);
                if (Has(changed, CameraField.PanFocusDiff)) c.mPanFocusDiff = V3d(p->PanFocusDiff);
                if (Has(changed, CameraField.RlvRefGlobal)) c.m_posRlvRefGlobal = V3d(p->RlvRefGlobal);
                if (Has(changed, CameraField.AnimationTimerStart)) c.mAnimationTimerStart = p->AnimationTimerStart;
                if (Has(changed, CameraField.FocusObject)) c.mFocusObject = p->FocusObject;
                if (Has(changed, CameraField.SitCameraReference)) c.mSitCameraReferenceObject = p->SitCameraReferenceObject;
                if (Has(changed, CameraField.CollidePlane)) c.mCameraCollidePlane = V4(p->CameraCollidePlane);
                if (Has(changed, CameraField.InitSitRot)) c.mInitSitRot = Q(p->InitSitRot);
                if (Has(changed, CameraField.ThirdPersonHeadOffset)) c.mThirdPersonHeadOffset = V3(p->ThirdPersonHeadOffset);
                if (Has(changed, CameraField.VirtualPosition)) c.mCameraVirtualPositionAgent = V3(p->CameraVirtualPositionAgent);
                if (Has(changed, CameraField.Lag)) c.mCameraLag = V3(p->CameraLag);
                if (Has(changed, CameraField.UpVector)) c.mCameraUpVector = V3(p->CameraUpVector);
                if (Has(changed, CameraField.SitCameraPos)) c.mSitCameraPos = V3(p->SitCameraPos);
                if (Has(changed, CameraField.SitCameraFocus)) c.mSitCameraFocus = V3(p->SitCameraFocus);
                if (Has(changed, CameraField.FocusObjectOffset)) c.mFocusObjectOffset = V3(p->FocusObjectOffset);
                if (Has(changed, CameraField.DrawDistance)) c.mDrawDistance = p->DrawDistance;
                if (Has(changed, CameraField.HudTargetZoom)) c.mHUDTargetZoom = p->HudTargetZoom;
                if (Has(changed, CameraField.HudCurZoom)) c.mHUDCurZoom = p->HudCurZoom;
                if (Has(changed, CameraField.AnimationDuration)) c.mAnimationDuration = p->AnimationDuration;
                if (Has(changed, CameraField.FovZoomFactor)) c.mCameraFOVZoomFactor = p->CameraFovZoomFactor;
                if (Has(changed, CameraField.CurrentFovZoomFactor)) c.mCameraCurrentFOVZoomFactor = p->CameraCurrentFovZoomFactor;
                if (Has(changed, CameraField.CurrentDistance)) c.mCurrentCameraDistance = p->CurrentCameraDistance;
                if (Has(changed, CameraField.TargetDistance)) c.mTargetCameraDistance = p->TargetCameraDistance;
                if (Has(changed, CameraField.ZoomFraction)) c.mCameraZoomFraction = p->CameraZoomFraction;
                if (Has(changed, CameraField.FocusObjectDist)) c.mFocusObjectDist = p->FocusObjectDist;
                if (Has(changed, CameraField.OrbitAround)) c.mOrbitAroundRadians = p->OrbitAroundRadians;
                if (Has(changed, CameraField.OrbitOver)) c.mOrbitOverAngle = p->OrbitOverAngle;
                if (Has(changed, CameraField.RollAngle)) c.mRollAngle = p->RollAngle;
                if (Has(changed, CameraField.CameraMode)) c.mCameraMode = (ECameraMode)p->CameraMode;
                if (Has(changed, CameraField.LastCameraMode)) c.mLastCameraMode = (ECameraMode)p->LastCameraMode;
                if (Has(changed, CameraField.CameraPreset)) c.mCameraPreset = (ECameraPreset)p->CameraPreset;
                if (Has(changed, CameraField.Flags)) AdoptFlags(sys, p->Flags & CameraStateFlags.FieldMask);
                if (Has(changed, CameraField.RearViewOffsets))
                {
                    // the library changed the settings: the camera reads them from here on
                    sys.Host.SetCameraOffsetRearView(V3(p->CameraOffsetRearView));
                    sys.Host.SetFocusOffsetRearView(new LLVector3d(p->FocusOffsetRearView[0], p->FocusOffsetRearView[1],
                                                                   p->FocusOffsetRearView[2]));
                }
                // CF_CAMERA_FIELD_PICK is the caller's (LLToolCamera's renderer side of pickCallback)

                if (Has(changed, CameraField.FrameAgent))
                {
                    sys.gAgent.mFrameAgent.setOrigin(V3(p->FrameAgentOrigin));
                    sys.gAgent.mFrameAgent.setAxes(V3(p->FrameAgentAt), V3(p->FrameAgentLeft), V3(p->FrameAgentUp));
                }

                if (Has(changed, CameraField.View))
                {
                    LLViewerCamera v = sys.gViewerCamera;
                    LLVector3 at = V3(p->CameraAt);
                    LLVector3 up = V3(p->CameraUp);
                    // cf_camera_state has no left axis: LLCoordFrame's y = z x x
                    LLVector3 left = LLVector3.Cross(up, at);
                    v.mFrame.setOrigin(V3(p->CameraOrigin));
                    v.mFrame.setAxes(at, left, up);
                    v.mView = p->CameraView;
                    v.mNearPlane = p->CameraNear;
                    v.mFarPlane = p->CameraFar;
                }
            }
        }

        private static void AdoptFlags(CameraSystem sys, uint f)
        {
            LLAgentCamera c = sys.gAgentCamera;
            c.mInitialized = (f & CameraStateFlags.Initialized) != 0;
            c.mForceMouselook = (f & CameraStateFlags.ForceMouselook) != 0;
            c.mCameraAnimating = (f & CameraStateFlags.Animating) != 0;
            c.mCameraSmoothingStop = (f & CameraStateFlags.SmoothingStop) != 0;
            c.mSitCameraEnabled = (f & CameraStateFlags.SitCameraEnabled) != 0;
            c.mFocusOnAvatar = (f & CameraStateFlags.FocusOnAvatar) != 0;
            c.mAllowChangeToFollow = (f & CameraStateFlags.AllowChangeToFollow) != 0;
            c.mTrackFocusObject = (f & CameraStateFlags.TrackFocusObject) != 0;
            c.m_fRlvMaxDist = (f & CameraStateFlags.RlvMaxDist) != 0;
            c.m_fRlvMinDist = (f & CameraStateFlags.RlvMinDist) != 0;
            // setShowAvatar()'s own state only: the library already has its side
            sys.gAgent.mShowAvatar = (f & CameraStateFlags.ShowAvatar) != 0;
        }

        // ---- diff -----------------------------------------------------------------------------------------------------

        /// <summary>The field bits whose values differ between a and b (bitwise: a NaN that stays NaN is no change).</summary>
        public static ulong Diff(in CfCameraState a, in CfCameraState b)
        {
            ulong d = 0;
            fixed (CfCameraState* x = &a)
            fixed (CfCameraState* y = &b)
            {
                byte* px = (byte*)x;
                byte* py = (byte*)y;
                for (int i = 0; i < Ranges.Length; ++i)
                {
                    (int offset, int length) = Ranges[i];
                    if (!Same(px + offset, py + offset, length))
                    {
                        d |= 1UL << i;
                    }
                }
            }
            return d;
        }

        /// <summary>Copies the fields whose bits are set from src into dst (the rest of dst is untouched).</summary>
        public static void CopyFields(ref CfCameraState dst, in CfCameraState src, ulong bits)
        {
            fixed (CfCameraState* d = &dst)
            fixed (CfCameraState* s = &src)
            {
                for (int i = 0; i < Ranges.Length; ++i)
                {
                    if ((bits & (1UL << i)) == 0)
                    {
                        continue;
                    }
                    (int offset, int length) = Ranges[i];
                    for (int b = 0; b < length; ++b)
                    {
                        ((byte*)d)[offset + b] = ((byte*)s)[offset + b];
                    }
                }
            }
        }

        private static bool Same(byte* a, byte* b, int length)
        {
            for (int i = 0; i < length; ++i)
            {
                if (a[i] != b[i])
                {
                    return false;
                }
            }
            return true;
        }

        // Byte range of each cf_camera_field, in enum order (offsets from the layout in CameraRecords.cs).
        private static readonly (int offset, int length)[] Ranges = BuildRanges();

        private static (int, int)[] BuildRanges()
        {
            CfCameraState s = default;
            byte* b = (byte*)&s;
            var r = new (int, int)[(int)CameraField.Count];
            int O(void* field) => (int)((byte*)field - b);
            r[(int)CameraField.FocusOffset] = (O(s.CameraFocusOffset), 24);
            r[(int)CameraField.FocusOffsetTarget] = (O(s.CameraFocusOffsetTarget), 24);
            r[(int)CameraField.FocusGlobal] = (O(s.FocusGlobal), 24);
            r[(int)CameraField.FocusTargetGlobal] = (O(s.FocusTargetGlobal), 24);
            r[(int)CameraField.SmoothingGlobal] = (O(s.CameraSmoothingLastPositionGlobal), 24);
            r[(int)CameraField.SmoothingAgent] = (O(s.CameraSmoothingLastPositionAgent), 24);
            r[(int)CameraField.AnimationCameraStart] = (O(s.AnimationCameraStartGlobal), 24);
            r[(int)CameraField.AnimationFocusStart] = (O(s.AnimationFocusStartGlobal), 24);
            r[(int)CameraField.PanFocusDiff] = (O(s.PanFocusDiff), 24);
            r[(int)CameraField.RlvRefGlobal] = (O(s.RlvRefGlobal), 24);
            r[(int)CameraField.AnimationTimerStart] = (O(&s.AnimationTimerStart), 8);
            r[(int)CameraField.FocusObject] = (O(&s.FocusObject), 8);
            r[(int)CameraField.SitCameraReference] = (O(&s.SitCameraReferenceObject), 8);
            r[(int)CameraField.CollidePlane] = (O(s.CameraCollidePlane), 16);
            r[(int)CameraField.InitSitRot] = (O(s.InitSitRot), 16);
            r[(int)CameraField.ThirdPersonHeadOffset] = (O(s.ThirdPersonHeadOffset), 12);
            r[(int)CameraField.VirtualPosition] = (O(s.CameraVirtualPositionAgent), 12);
            r[(int)CameraField.Lag] = (O(s.CameraLag), 12);
            r[(int)CameraField.UpVector] = (O(s.CameraUpVector), 12);
            r[(int)CameraField.SitCameraPos] = (O(s.SitCameraPos), 12);
            r[(int)CameraField.SitCameraFocus] = (O(s.SitCameraFocus), 12);
            r[(int)CameraField.FocusObjectOffset] = (O(s.FocusObjectOffset), 12);
            r[(int)CameraField.DrawDistance] = (O(&s.DrawDistance), 4);
            r[(int)CameraField.HudTargetZoom] = (O(&s.HudTargetZoom), 4);
            r[(int)CameraField.HudCurZoom] = (O(&s.HudCurZoom), 4);
            r[(int)CameraField.AnimationDuration] = (O(&s.AnimationDuration), 4);
            r[(int)CameraField.FovZoomFactor] = (O(&s.CameraFovZoomFactor), 4);
            r[(int)CameraField.CurrentFovZoomFactor] = (O(&s.CameraCurrentFovZoomFactor), 4);
            r[(int)CameraField.CurrentDistance] = (O(&s.CurrentCameraDistance), 4);
            r[(int)CameraField.TargetDistance] = (O(&s.TargetCameraDistance), 4);
            r[(int)CameraField.ZoomFraction] = (O(&s.CameraZoomFraction), 4);
            r[(int)CameraField.FocusObjectDist] = (O(&s.FocusObjectDist), 4);
            r[(int)CameraField.OrbitAround] = (O(&s.OrbitAroundRadians), 4);
            r[(int)CameraField.OrbitOver] = (O(&s.OrbitOverAngle), 4);
            r[(int)CameraField.RollAngle] = (O(&s.RollAngle), 4);
            r[(int)CameraField.CameraMode] = (O(&s.CameraMode), 4);
            r[(int)CameraField.LastCameraMode] = (O(&s.LastCameraMode), 4);
            r[(int)CameraField.CameraPreset] = (O(&s.CameraPreset), 4);
            r[(int)CameraField.Flags] = (O(&s.Flags), 4);
            r[(int)CameraField.FrameAgent] = (O(s.FrameAgentOrigin), 48);
            r[(int)CameraField.View] = (O(s.CameraOrigin), 48);    // origin, at, up, view, near, far
            r[(int)CameraField.RearViewOffsets] = (O(s.CameraOffsetRearView), 24);
            r[(int)CameraField.Pick] = (O(&s.PickSerial), 20);    // pick_serial, pick_valid, reserved1, pick_object
            return r;
        }

        // ---- helpers --------------------------------------------------------------------------------------------------

        private static bool Has(ulong changed, CameraField field) => (changed & Bit(field)) != 0;

        private static void Put(double* d, LLVector3d v) { d[0] = v.X; d[1] = v.Y; d[2] = v.Z; }
        private static void Put(float* d, LLVector3 v) { d[0] = v.X; d[1] = v.Y; d[2] = v.Z; }
        private static void Put(float* d, LLVector4 v) { d[0] = v.X; d[1] = v.Y; d[2] = v.Z; d[3] = v.W; }
        private static void Put(float* d, LLQuaternion q) { d[0] = q.X; d[1] = q.Y; d[2] = q.Z; d[3] = q.W; }

        internal static LLVector3d V3d(double* d) => new LLVector3d(d[0], d[1], d[2]);
        internal static LLVector3 V3(float* d) => new LLVector3(d[0], d[1], d[2]);
        internal static LLVector4 V4(float* d) => new LLVector4(d[0], d[1], d[2], d[3]);
        internal static LLQuaternion Q(float* d) => new LLQuaternion(d[0], d[1], d[2], d[3]);
    }
}
