// Part of libcrystalfrost (LGPL 2.1). The camera port's host when the renderer runs Firestorm's camera

using System;
using System.Collections.Generic;
using CrystalFrost.Runtime.Motion;

namespace CrystalFrost.Runtime.Camera
{
    public sealed class MirroredCameraHost : ICameraHost, IViewerInputHost
    {
        private sealed class CameraObject
        {
            public ulong Key;
            public ulong Parent;
            public ulong MotionKey;
            public uint Flags;
            public LLVector3d PositionGlobal;
            public LLVector3 PositionAgent;
            public LLVector3 RenderPosition;
            public LLQuaternion RenderRotation;
            public LLVector3 Scale;
            public LLVector3 LocalPosition;
            public LLQuaternion LocalRotation;

            public bool Is(uint flag) => (Flags & flag) != 0;
        }

        private CameraSystem sys;
        private MotionSimulation motion;

        private CfCameraWorld mWorld;
        private bool mHasWorld;
        private double mWorldTime;
        private readonly Dictionary<ulong, CameraObject> mObjects = new Dictionary<ulong, CameraObject>();

        private uint mControlFlags;
        private uint mPendingControlFlags;
        private uint mRequestFlags;

        private bool mFocusOffsetRearViewSet;
        private LLVector3d mFocusOffsetRearView;
        private LLVector3d mFocusOffsetRearViewBase;
        private bool mCameraOffsetRearViewSet;
        private LLVector3 mCameraOffsetRearView;
        private LLVector3 mCameraOffsetRearViewBase;


        public uint Mask;
        public bool LeftMouseIsDown;
        public bool HasAppFocus = true;
        public LLRect WorldRect = new LLRect(0, 768, 1024, 0);
        public float Aspect = 1024f / 768f;
        public bool CameraToolIsCurrent;


        public Action<int, int, uint> Pick;
        public Action HideCursorHook;
        public Action ShowCursorHook;
        public Action MoveCursorToCenterHook;
        public Action<int, int> SetMousePositionHook;
        public Action<ECursorType> SetCursorHook;
        public Action<bool> SetMouseClippingHook;
        public Action<ECameraMode, bool> ChangeCameraModeHook;
        public Action<bool, bool, bool> ResetViewHook;
        public Action EndAnimationUpdateUIHook;

        public void Attach(CameraSystem system, MotionSimulation simulation)
        {
            sys = system;
            motion = simulation;
        }

        public bool HasWorld => mHasWorld;
        public ref readonly CfCameraWorld World => ref mWorld;

        public bool WorldFlag(uint flag) => (mWorld.Flags & flag) != 0;
        private bool SettingFlag(uint flag) => (mWorld.SettingFlags & flag) != 0;

        public void BeginFrame() => mControlFlags = 0;

        public uint TakeControlFlags()
        {
            uint flags = mPendingControlFlags;
            mPendingControlFlags = 0;
            return flags;
        }

        public uint TakeRequestFlags()
        {
            uint flags = mRequestFlags;
            mRequestFlags = 0;
            return flags;
        }

        public bool HasPendingRequests => mPendingControlFlags != 0 || mRequestFlags != 0;


        public unsafe bool ApplyWorld(byte* data, int size, double now)
        {
            if (size < CfCameraWorld.Size)
            {
                return false;
            }
            var world = (CfCameraWorld*)data;
            if (world->ObjectCount < 0 || size != CfCameraWorld.Size + (long)world->ObjectCount * CfCameraObject.Size)
            {
                return false;
            }
            mWorld = *world;
            mHasWorld = true;
            mWorldTime = now;

            if (mFocusOffsetRearViewSet && !Same(FocusOffsetRearViewWorld, mFocusOffsetRearViewBase))
            {
                mFocusOffsetRearViewSet = false;
            }
            if (mCameraOffsetRearViewSet && !Same(CameraOffsetRearViewWorld, mCameraOffsetRearViewBase))
            {
                mCameraOffsetRearViewSet = false;
            }

            mObjects.Clear();
            var records = (CfCameraObject*)(data + CfCameraWorld.Size);
            for (int i = 0; i < world->ObjectCount; ++i)
            {
                CfCameraObject* r = records + i;
                mObjects[r->Key] = new CameraObject
                {
                    Key = r->Key,
                    Parent = r->Parent,
                    MotionKey = r->MotionKey,
                    Flags = r->Flags,
                    PositionGlobal = CameraStateMarshal.V3d(r->PositionGlobal),
                    PositionAgent = CameraStateMarshal.V3(r->PositionAgent),
                    RenderPosition = CameraStateMarshal.V3(r->RenderPosition),
                    RenderRotation = CameraStateMarshal.Q(r->RenderRotation),
                    Scale = CameraStateMarshal.V3(r->Scale),
                    LocalPosition = CameraStateMarshal.V3(r->LocalPosition),
                    LocalRotation = CameraStateMarshal.Q(r->LocalRotation),
                };
            }
            return true;
        }

        private static bool Same(LLVector3d a, LLVector3d b) => a.X == b.X && a.Y == b.Y && a.Z == b.Z;
        private static bool Same(LLVector3 a, LLVector3 b) => a.X == b.X && a.Y == b.Y && a.Z == b.Z;

        private unsafe LLVector3d FocusOffsetRearViewWorld
        {
            get
            {
                fixed (float* v = mWorld.FocusOffsetRearView)
                {
                    return new LLVector3d(v[0], v[1], v[2]);
                }
            }
        }

        private unsafe LLVector3 CameraOffsetRearViewWorld
        {
            get
            {
                fixed (float* v = mWorld.CameraOffsetRearView)
                {
                    return CameraStateMarshal.V3(v);
                }
            }
        }

        private unsafe LLVector3 WorldV3(float* v) => CameraStateMarshal.V3(v);


        private bool IsSelf(ulong id) => id != 0 && id == mWorld.AgentAvatar;

        private CameraObject Find(ulong id) => id != 0 && mObjects.TryGetValue(id, out CameraObject o) ? o : null;

        private bool TryRender(CameraObject o, out LLVector3 position, out LLQuaternion rotation)
        {
            if (motion != null && o.MotionKey != 0 &&
                (motion.TryGetObjectRender(o.MotionKey, out LLVector3 root_pos, out LLQuaternion root_rot) ||
                 motion.TryGetAvatarRender(o.MotionKey, out root_pos, out root_rot)))
            {
                position = root_pos + o.LocalPosition * root_rot;
                rotation = o.LocalRotation * root_rot;
                return true;
            }
            position = o.RenderPosition;
            rotation = o.RenderRotation;
            return false;
        }

        private LLVector3 Moved(CameraObject o)
        {
            if (TryRender(o, out LLVector3 position, out _))
            {
                return position - o.RenderPosition;
            }
            return LLVector3.zero;
        }


        public bool IsDisconnected => !mHasWorld || WorldFlag(CameraWorldFlags.Disconnected);
        public bool TeleportDisplay => WorldFlag(CameraWorldFlags.TeleportDisplay);
        public bool IsGodlike => WorldFlag(CameraWorldFlags.Godlike);

        public unsafe LLVector3d AgentOriginGlobal
        {
            get
            {
                fixed (double* v = mWorld.AgentOriginGlobal)
                {
                    return CameraStateMarshal.V3d(v);
                }
            }
        }

        public ulong AgentAvatarId => mWorld.AgentAvatar;
        public bool RotateGrabbed => WorldFlag(CameraWorldFlags.RotateGrabbed);

        public uint GetControlFlags() => mControlFlags;
        public void SetControlFlags(uint mask)
        {
            mControlFlags |= mask;
            mPendingControlFlags |= mask;
        }

        public float ResolveLandHeightGlobal(LLVector3d pos_global) =>
            motion != null ? motion.World.resolveLandHeightGlobal(pos_global) : 0.0f;

        public float WaterHeightAtPosAgent(LLVector3 pos_agent) => mWorld.WaterHeight;

        public float RegionWidthInMeters => mWorld.RegionWidth > 0f ? mWorld.RegionWidth : 256f;

        public bool RegionCanManageEstateAtGlobal(LLVector3d pos_global)
        {
            if (!WorldFlag(CameraWorldFlags.CanManageEstate))
            {
                return false;
            }
            if (motion == null)
            {
                return true;
            }
            MotionRegion region = motion.World.getRegionFromPosGlobal(pos_global);
            return region == null || region.Handle == motion.World.AgentRegionHandle;
        }

        public bool LockedDrawDistance => mWorld.LockedDrawDistance != 0f;
        public float SystemMemoryBudgetFactor => mWorld.MemoryBudgetFactor;


        public bool IsAgentAvatarValid => WorldFlag(CameraWorldFlags.AvatarValid);
        public bool AvatarHasDrawable => WorldFlag(CameraWorldFlags.AvatarHasDrawable);
        public bool AvatarIsSitting => WorldFlag(CameraWorldFlags.AvatarSitting);
        public ulong AvatarGetParent => mWorld.AvatarParent;

        public ulong AvatarGetRoot
        {
            get
            {
                ulong id = mWorld.AvatarParent;
                if (id == 0)
                {
                    return mWorld.AgentAvatar;
                }
                for (int guard = 0; guard < 256; ++guard)
                {
                    CameraObject o = Find(id);
                    if (o == null || o.Parent == 0)
                    {
                        break;
                    }
                    id = o.Parent;
                }
                return id;
            }
        }

        private bool TrySelf(out MotionObject obj)
        {
            obj = null;
            return motion != null && motion.SelfKey != 0 && motion.TryGetObject(motion.SelfKey, out obj);
        }

        public LLVector3 AvatarGetRenderPosition
        {
            get
            {
                if (motion != null && motion.SelfKey != 0 && motion.TryGetAvatarRender(motion.SelfKey, out LLVector3 p, out _))
                {
                    return p;
                }
                CameraObject o = Find(mWorld.AgentAvatar);
                return o != null ? o.RenderPosition : sys.gAgent.mFrameAgent.mOrigin;
            }
        }

        public LLQuaternion AvatarGetRenderRotation
        {
            get
            {
                if (motion != null && motion.SelfKey != 0 && motion.TryGetAvatarRender(motion.SelfKey, out _, out LLQuaternion q))
                {
                    return q;
                }
                CameraObject o = Find(mWorld.AgentAvatar);
                return o != null ? o.RenderRotation : sys.gAgent.getQuat();
            }
        }

        public LLVector3 AvatarGetPositionAgent
        {
            get
            {
                if (TrySelf(out MotionObject obj) && !obj.Is(MotionFlags.Child))
                {
                    MotionRegion region = motion.World.GetRegion(obj.RegionHandle);
                    if (region != null)
                    {
                        return motion.World.getPosAgentFromGlobal(region.getPosGlobalFromRegion(obj.Position));
                    }
                }
                CameraObject o = Find(mWorld.AgentAvatar);
                return o != null ? o.PositionAgent + Moved(o) : AvatarGetRenderPosition;
            }
        }

        public LLVector3 AvatarGetPosition => TrySelf(out MotionObject obj) ? obj.Position : AvatarGetPositionAgent;
        public LLQuaternion AvatarGetRotation => TrySelf(out MotionObject obj) ? obj.Rotation : AvatarGetRenderRotation;
        public LLQuaternion AvatarDrawableGetRotation => TrySelf(out MotionObject obj) ? obj.DrawableRotation : AvatarGetRenderRotation;
        public LLVector3 AvatarGetVelocity => TrySelf(out MotionObject obj) ? obj.Velocity : LLVector3.zero;

        private bool TryRoot(out LLVector3 position, out LLQuaternion rotation)
        {
            position = default;
            rotation = LLQuaternion.DEFAULT;
            return motion != null && motion.SelfKey != 0 && motion.TryGetAvatarRoot(motion.SelfKey, out position, out rotation);
        }

        public LLVector3 AvatarRootWorldPosition => TryRoot(out LLVector3 p, out _) ? p : AvatarGetRenderPosition;

        public unsafe LLVector3 AvatarGetHoverOffset
        {
            get
            {
                fixed (float* v = mWorld.AvatarHoverOffset)
                {
                    return WorldV3(v);
                }
            }
        }

        public unsafe LLVector3 AvatarHeadWorldPosition
        {
            get
            {
                LLVector3 head_from_root;
                fixed (float* v = mWorld.AvatarHeadFromRoot)
                {
                    head_from_root = WorldV3(v);
                }
                if (TryRoot(out LLVector3 root_pos, out LLQuaternion root_rot))
                {
                    return root_pos + head_from_root * root_rot;
                }
                return AvatarGetRenderPosition + head_from_root * AvatarGetRenderRotation;
            }
        }

        public unsafe LLVector3 AvatarHeadOffset
        {
            get
            {
                fixed (float* v = mWorld.AvatarHeadOffset)
                {
                    return WorldV3(v);
                }
            }
        }

        public LLVector3 AvatarUpdateHeadOffset() => AvatarHeadOffset;

        public bool AvatarHasPelvisFixup(out float fixup)
        {
            fixup = mWorld.AvatarPelvisFixup;
            return fixup != 0f;
        }

        public bool AvatarInAir => WorldFlag(CameraWorldFlags.AvatarInAir);

        public float AvatarTimeInAir => mWorld.AvatarTimeInAir +
            (AvatarInAir && sys != null ? (float)Math.Max(0.0, sys.gFrameTimeSeconds - mWorldTime) : 0f);

        public bool VisibleInFirstPerson => WorldFlag(CameraWorldFlags.VisibleInFirstPerson);


        public bool ObjectFind(ulong id) => IsSelf(id) ? IsAgentAvatarValid : Find(id) != null;
        public bool ObjectIsDead(ulong id)
        {
            if (IsSelf(id))
            {
                return !IsAgentAvatarValid;
            }
            CameraObject o = Find(id);
            return o == null || o.Is(CameraObjectFlags.Dead);
        }
        public bool ObjectIsMesh(ulong id) => Find(id)?.Is(CameraObjectFlags.Mesh) ?? false;
        public bool ObjectHasDrawable(ulong id) => IsSelf(id) ? AvatarHasDrawable : Find(id)?.Is(CameraObjectFlags.HasDrawable) ?? false;
        public bool ObjectDrawableIsActive(ulong id) => IsSelf(id) || (Find(id)?.Is(CameraObjectFlags.Active) ?? false);
        public bool ObjectIsAvatar(ulong id) => IsSelf(id) || (Find(id)?.Is(CameraObjectFlags.Avatar) ?? false);
        public bool ObjectIsAttachment(ulong id) => Find(id)?.Is(CameraObjectFlags.Attachment) ?? false;
        public bool ObjectIsHUDAttachment(ulong id) => Find(id)?.Is(CameraObjectFlags.HudAttachment) ?? false;
        public bool ObjectPermYouOwner(ulong id) => IsSelf(id) || (Find(id)?.Is(CameraObjectFlags.YouOwn) ?? false);
        public bool ObjectIsSelfAttachment(ulong id) => Find(id)?.Is(CameraObjectFlags.SelfAttachment) ?? false;
        public ulong ObjectGetParent(ulong id) => IsSelf(id) ? mWorld.AvatarParent : Find(id)?.Parent ?? 0;
        public bool ObjectFlagCameraDecoupled(ulong id) => Find(id)?.Is(CameraObjectFlags.CameraDecoupled) ?? false;

        public LLVector3 ObjectGetRenderPosition(ulong id)
        {
            if (IsSelf(id))
            {
                return AvatarGetRenderPosition;
            }
            CameraObject o = Find(id);
            if (o == null)
            {
                return LLVector3.zero;
            }
            TryRender(o, out LLVector3 position, out _);
            return position;
        }

        public LLQuaternion ObjectGetRenderRotation(ulong id)
        {
            if (IsSelf(id))
            {
                return AvatarGetRenderRotation;
            }
            CameraObject o = Find(id);
            if (o == null)
            {
                return LLQuaternion.DEFAULT;
            }
            TryRender(o, out _, out LLQuaternion rotation);
            return rotation;
        }

        public LLVector3 ObjectGetScale(ulong id) => Find(id)?.Scale ?? new LLVector3(1f, 1f, 1f);

        public LLVector3 ObjectGetPositionAgent(ulong id)
        {
            if (IsSelf(id))
            {
                return AvatarGetPositionAgent;
            }
            CameraObject o = Find(id);
            return o != null ? o.PositionAgent + Moved(o) : LLVector3.zero;
        }

        public LLVector3d ObjectGetPositionGlobal(ulong id)
        {
            if (IsSelf(id))
            {
                return new LLVector3d(AvatarGetPositionAgent) + AgentOriginGlobal;
            }
            CameraObject o = Find(id);
            return o != null ? o.PositionGlobal + new LLVector3d(Moved(o)) : LLVector3d.zero;
        }


        public bool IsHudSelection => WorldFlag(CameraWorldFlags.HudSelection);
        public bool InBuildMode => WorldFlag(CameraWorldFlags.BuildMode);
        public bool CurrentToolIsCamera => CameraToolIsCurrent;
        public bool BaseToolIsCamera => WorldFlag(CameraWorldFlags.BaseToolIsCamera);
        public bool LeftMouseDown => LeftMouseIsDown;
        public ulong LastPickObjectId => mWorld.LastPickObject;
        public uint KeyboardCurrentMask => Mask;
        public LLRect WorldViewRectScaled => WorldRect;
        public float WorldViewAspectRatio => Aspect;
        public bool AppHasFocus => HasAppFocus;


        public bool DisableCameraConstraints => SettingFlag(CameraSettingFlags.DisableConstraints);
        public bool FSResetCameraOnMovement => SettingFlag(CameraSettingFlags.ResetOnMovement);
        public bool FreezeTime => SettingFlag(CameraSettingFlags.FreezeTime);
        public float CameraPositionSmoothing => mWorld.CameraPositionSmoothing;
        public float DynamicCameraStrength => mWorld.DynamicCameraStrength;
        public bool HoverHeightAffectsCamera => SettingFlag(CameraSettingFlags.HoverAffectsCamera);
        public bool FSDisableMouseWheelCameraZoom => SettingFlag(CameraSettingFlags.NoWheelZoom);
        public bool EnableMouselook => SettingFlag(CameraSettingFlags.EnableMouselook);
        public float ZoomTime => mWorld.ZoomTime;
        public LLVector3 CameraOffsetRearView => mCameraOffsetRearViewSet ? mCameraOffsetRearView : CameraOffsetRearViewWorld;
        public LLVector3d FocusOffsetRearView => mFocusOffsetRearViewSet ? mFocusOffsetRearView : FocusOffsetRearViewWorld;
        public float CameraOffsetScale => mWorld.CameraOffsetScale;

        public unsafe LLVector3 CameraOffsetRLVaView
        {
            get
            {
                fixed (float* v = mWorld.RlvCameraOffset)
                {
                    return WorldV3(v);
                }
            }
        }

        public unsafe LLVector3d FocusOffsetRLVaView
        {
            get
            {
                fixed (float* v = mWorld.RlvFocusOffset)
                {
                    return new LLVector3d(v[0], v[1], v[2]);
                }
            }
        }

        public float CameraOffsetScaleRLVa => mWorld.RlvCameraOffsetScale;

        public unsafe LLVector3 CameraOffsetBuild
        {
            get
            {
                fixed (float* v = mWorld.CameraOffsetBuild)
                {
                    return WorldV3(v);
                }
            }
        }

        public ECameraPreset CameraPresetType => (ECameraPreset)mWorld.CameraPresetType;
        public bool TrackFocusObject => SettingFlag(CameraSettingFlags.TrackFocusObject);
        public float RenderFarClip => mWorld.RenderFarClip;
        public float HUDScaleFactor => mWorld.HudScaleFactor;
        public float MouseSensitivity => mWorld.MouseSensitivity;
        public bool InvertMouse => SettingFlag(CameraSettingFlags.InvertMouse);
        public bool FSDrawDistanceVRAMOptimization => SettingFlag(CameraSettingFlags.VramDrawDistance);
        public float CustomizeTurnMotionDuration => mWorld.CustomizeTurnMotionDuration;
        public bool EnableAltZoom => SettingFlag(CameraSettingFlags.EnableAltZoom);


        public bool RlvIsEnabled => WorldFlag(CameraWorldFlags.RlvEnabled);
        public bool RlvHasBehaviourSetcamUnlock => WorldFlag(CameraWorldFlags.RlvSetcamUnlock);
        public bool RlvIsCameraDistanceClamped => WorldFlag(CameraWorldFlags.RlvDistanceClamped);

        private bool Limits(uint limited_flag, float lo, float hi, out float min, out float max)
        {
            min = lo;
            max = hi;
            return WorldFlag(limited_flag);
        }

        public unsafe bool RlvGetCameraAvatarDistanceLimits(out float min, out float max)
        {
            fixed (float* v = mWorld.RlvAvatarDistance)
            {
                return Limits(CameraWorldFlags.RlvAvatarDistanceLimited, v[0], v[1], out min, out max);
            }
        }

        public unsafe bool RlvGetCameraOriginDistanceLimits(out float min, out float max)
        {
            fixed (float* v = mWorld.RlvOriginDistance)
            {
                return Limits(CameraWorldFlags.RlvOriginDistanceLimited, v[0], v[1], out min, out max);
            }
        }

        public unsafe bool RlvGetCameraFOVLimits(out float min, out float max)
        {
            fixed (float* v = mWorld.RlvFov)
            {
                return Limits(CameraWorldFlags.RlvFovLimited, v[0], v[1], out min, out max);
            }
        }

        public bool RlvCanChangeToMouselook => WorldFlag(CameraWorldFlags.RlvCanMouselook);
        public bool RlvCanStand => WorldFlag(CameraWorldFlags.RlvCanStand);


        public void SetShowAvatar(bool show) { }

        public void EndAnimationUpdateUI() => EndAnimationUpdateUIHook?.Invoke();

        public void AvatarUpdateAttachmentVisibility(ECameraMode camera_mode) { }
        public void UpdateLookAt(int mouse_x, int mouse_y) { }
        public bool SetLookAt(ELookAtType target_type, ulong @object, LLVector3 position) => false;
        public void MouselookSkeletonUpdate(LLVector3 camera_position_agent) { }

        public void ResetViewLibrary(bool reset_camera, bool change_camera, bool movement)
        {
            mRequestFlags |= CameraStateFlags.ResetView;
            if (change_camera)
            {
                mRequestFlags |= CameraStateFlags.ResetViewChangeCamera;
            }
            ResetViewHook?.Invoke(reset_camera, change_camera, movement);
        }

        public void ChangeCameraModeLibrary(ECameraMode target, bool mode_changed) =>
            ChangeCameraModeHook?.Invoke(target, mode_changed);

        public void SetFocusOffsetRearView(LLVector3d offset)
        {
            mFocusOffsetRearView = offset;
            mFocusOffsetRearViewBase = FocusOffsetRearViewWorld;
            mFocusOffsetRearViewSet = true;
        }

        public void SetCameraOffsetRearView(LLVector3 offset)
        {
            mCameraOffsetRearView = offset;
            mCameraOffsetRearViewBase = CameraOffsetRearViewWorld;
            mCameraOffsetRearViewSet = true;
        }

        public void ToolHandleMouseDown(int x, int y, uint mask) { }
        public void ToolHandleMouseUp(int x, int y, uint mask) { }
        public void PickAsync(int x, int y, uint mask) => Pick?.Invoke(x, y, mask);
        public void ClearTransientTool() => CameraToolIsCurrent = false;
        public void AgentPushForward(EKeystate state) { }
        public void ShowSteerGrabPoint(LLVector3d pos_global) { }
        public void HideCursor() => HideCursorHook?.Invoke();
        public void ShowCursor() => ShowCursorHook?.Invoke();
        public void MoveCursorToCenter() => MoveCursorToCenterHook?.Invoke();
        public void SetMousePositionScreen(int x, int y) => SetMousePositionHook?.Invoke(x, y);
        public void SetCursor(ECursorType cursor) => SetCursorHook?.Invoke(cursor);
        public void SetMouseClipping(bool clip) => SetMouseClippingHook?.Invoke(clip);


        public bool IsMovementLocked => WorldFlag(CameraWorldFlags.MovementLocked);
        public bool MouseSteerMode => WorldFlag(CameraWorldFlags.MouseSteer);
        public bool GetRunning => WorldFlag(CameraWorldFlags.Running);
        public bool GetAlwaysRun => WorldFlag(CameraWorldFlags.AlwaysRun);

        private const uint AGENT_CONTROL_AT_POS = 0x00000001;
        private const uint AGENT_CONTROL_AT_NEG = 0x00000002;
        private const uint AGENT_CONTROL_UP_POS = 0x00000010;
        private const uint AGENT_CONTROL_UP_NEG = 0x00000020;
        public bool ForwardGrabbed => (mWorld.ControlGrabs & AGENT_CONTROL_AT_POS) != 0;
        public bool BackwardGrabbed => (mWorld.ControlGrabs & AGENT_CONTROL_AT_NEG) != 0;
        public bool UpGrabbed => (mWorld.ControlGrabs & AGENT_CONTROL_UP_POS) != 0;
        public bool DownGrabbed => (mWorld.ControlGrabs & AGENT_CONTROL_UP_NEG) != 0;
        public LLViewerInput.EDoubleTapRunMode DoubleTapRunMode => (LLViewerInput.EDoubleTapRunMode)mWorld.DoubleTapRunMode;

        public void LibraryKeyAction(string action, EKeystate state) { }
    }
}
