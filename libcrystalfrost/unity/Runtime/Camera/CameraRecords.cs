// Part of libcrystalfrost (LGPL 2.1). Blittable mirrors of libcrystalfrost.h's renderer camera records (cf_camera_state,
// cf_camera_object, cf_camera_world, cf_follow_cam_params) and their flag and field enums. Layouts are the C structs'
// natural (MSVC x64) layout; Size is the size the library static_asserts, checked against sizeof in the tests.

using System.Runtime.InteropServices;

namespace CrystalFrost.Runtime.Camera
{
    /// <summary>cf_camera_state_flags.</summary>
    public static class CameraStateFlags
    {
        public const uint Initialized = 1;
        public const uint ForceMouselook = 2;
        public const uint Animating = 4;
        public const uint SmoothingStop = 8;
        public const uint SitCameraEnabled = 16;
        public const uint FocusOnAvatar = 32;
        public const uint AllowChangeToFollow = 64;
        public const uint TrackFocusObject = 128;
        public const uint RlvMaxDist = 256;
        public const uint RlvMinDist = 512;
        public const uint ShowAvatar = 1024;
        /// <summary>CF_CAMERA_FIELD_FLAGS' bits (1..1024); the requests below are not part of it.</summary>
        public const uint FieldMask = 2047;

        // Requests, cf_set_camera_state() only (never in events, never adopted)
        /// <summary>The renderer ran LLAgentCamera::resetView(): the library runs its non-camera parts.</summary>
        public const uint ResetView = 2048;
        /// <summary>With ResetView: its change_camera branch ran (changeCameraToDefault()'s non-camera parts).</summary>
        public const uint ResetViewChangeCamera = 4096;
    }

    /// <summary>cf_camera_field: bit index of cf_camera_state.changed, one per field (or field group).</summary>
    public enum CameraField
    {
        FocusOffset = 0,
        FocusOffsetTarget,
        FocusGlobal,
        FocusTargetGlobal,
        SmoothingGlobal,
        SmoothingAgent,
        AnimationCameraStart,
        AnimationFocusStart,
        PanFocusDiff,
        RlvRefGlobal,
        AnimationTimerStart,
        FocusObject,
        SitCameraReference,
        CollidePlane,
        InitSitRot,
        ThirdPersonHeadOffset,
        VirtualPosition,
        Lag,
        UpVector,
        SitCameraPos,
        SitCameraFocus,
        FocusObjectOffset,
        DrawDistance,
        HudTargetZoom,
        HudCurZoom,
        AnimationDuration,
        FovZoomFactor,
        CurrentFovZoomFactor,
        CurrentDistance,
        TargetDistance,
        ZoomFraction,
        FocusObjectDist,
        OrbitAround,
        OrbitOver,
        RollAngle,
        CameraMode,
        LastCameraMode,
        CameraPreset,
        Flags,
        FrameAgent,
        View,
        RearViewOffsets,
        Pick,
        Count
    }

    /// <summary>cf_camera_object_flags.</summary>
    public static class CameraObjectFlags
    {
        public const uint Dead = 1;
        public const uint Mesh = 2;
        public const uint HasDrawable = 4;
        public const uint Active = 8;
        public const uint Avatar = 16;
        public const uint Attachment = 32;
        public const uint HudAttachment = 64;
        public const uint YouOwn = 128;
        public const uint SelfAttachment = 256;
        public const uint CameraDecoupled = 512;
    }

    /// <summary>cf_camera_world_flags.</summary>
    public static class CameraWorldFlags
    {
        public const uint Disconnected = 1;
        public const uint TeleportDisplay = 2;
        public const uint Godlike = 4;
        public const uint AvatarValid = 8;
        public const uint AvatarHasDrawable = 16;
        public const uint AvatarSitting = 32;
        public const uint AvatarInAir = 64;
        public const uint VisibleInFirstPerson = 128;
        public const uint HudSelection = 256;
        public const uint BuildMode = 512;
        public const uint KeyboardFocus = 1024;
        public const uint MouseSteer = 2048;
        public const uint MovementLocked = 4096;
        public const uint CanManageEstate = 8192;
        public const uint RlvEnabled = 16384;
        public const uint RlvSetcamUnlock = 32768;
        public const uint RlvDistanceClamped = 65536;
        public const uint RlvCanMouselook = 131072;
        public const uint RlvCanStand = 262144;
        public const uint RotateGrabbed = 524288;
        public const uint Running = 1u << 20;
        public const uint AlwaysRun = 1u << 21;
        public const uint TempRun = 1u << 22;
        public const uint RlvAvatarDistanceLimited = 1u << 23;
        public const uint RlvOriginDistanceLimited = 1u << 24;
        public const uint RlvFovLimited = 1u << 25;
        public const uint BaseToolIsCamera = 1u << 26;
    }

    /// <summary>cf_camera_setting_flags.</summary>
    public static class CameraSettingFlags
    {
        public const uint DisableConstraints = 1;
        public const uint ResetOnMovement = 2;
        public const uint FreezeTime = 4;
        public const uint HoverAffectsCamera = 8;
        public const uint NoWheelZoom = 16;
        public const uint EnableMouselook = 32;
        public const uint TrackFocusObject = 64;
        public const uint InvertMouse = 128;
        public const uint VramDrawDistance = 256;
        public const uint EnableAltZoom = 512;
    }

    /// <summary>cf_camera_state: LLAgentCamera's fields, mFrameAgent and LLViewerCamera's frame, both ways.</summary>
    [StructLayout(LayoutKind.Sequential)]
    public unsafe struct CfCameraState
    {
        /// <summary>sizeof(cf_camera_state) (static_asserted by the library).</summary>
        public const int Size = 608;

        public uint Serial;
        /// <summary>cf_set_camera_state(): the serial of the newest CF_EVENT_CAMERA_STATE adopted (0 in events).</summary>
        public uint AdoptedSerial;
        public ulong Changed;
        public fixed double CameraFocusOffset[3];
        public fixed double CameraFocusOffsetTarget[3];
        public fixed double FocusGlobal[3];
        public fixed double FocusTargetGlobal[3];
        public fixed double CameraSmoothingLastPositionGlobal[3];
        public fixed double CameraSmoothingLastPositionAgent[3];
        public fixed double AnimationCameraStartGlobal[3];
        public fixed double AnimationFocusStartGlobal[3];
        public fixed double PanFocusDiff[3];
        public fixed double RlvRefGlobal[3];
        public double AnimationTimerStart;
        public ulong FocusObject;
        public ulong SitCameraReferenceObject;
        public fixed float CameraCollidePlane[4];
        public fixed float InitSitRot[4];
        public fixed float ThirdPersonHeadOffset[3];
        public fixed float CameraVirtualPositionAgent[3];
        public fixed float CameraLag[3];
        public fixed float CameraUpVector[3];
        public fixed float SitCameraPos[3];
        public fixed float SitCameraFocus[3];
        public fixed float FocusObjectOffset[3];
        public float DrawDistance;
        public float HudTargetZoom;
        public float HudCurZoom;
        public float AnimationDuration;
        public float CameraFovZoomFactor;
        public float CameraCurrentFovZoomFactor;
        public float CurrentCameraDistance;
        public float TargetCameraDistance;
        public float CameraZoomFraction;
        public float FocusObjectDist;
        public float OrbitAroundRadians;
        public float OrbitOverAngle;
        public float RollAngle;
        public int CameraMode;
        public int LastCameraMode;
        public int CameraPreset;
        public uint Flags;
        public fixed float FrameAgentOrigin[3];
        public fixed float FrameAgentAt[3];
        public fixed float FrameAgentLeft[3];
        public fixed float FrameAgentUp[3];
        public fixed float CameraOrigin[3];
        public fixed float CameraAt[3];
        public fixed float CameraUp[3];
        public float CameraView;
        public float CameraNear;
        public float CameraFar;
        /// <summary>cf_set_camera_state(): AGENT_CONTROL_* bits the camera code set since the last state (0 in events).</summary>
        public uint ControlFlags;
        /// <summary>Events: counts finished cf_camera_pick() picks.</summary>
        public uint PickSerial;
        /// <summary>Events: 1 if the last pick was a valid click point.</summary>
        public int PickValid;
        public uint Reserved1;
        /// <summary>Events: the last pick's hit object (fs object key), 0 for land, sky or none.</summary>
        public ulong PickObject;
        public fixed float CameraOffsetRearView[3];
        public fixed float FocusOffsetRearView[3];
    }

    /// <summary>cf_camera_object: an object the camera may read (focus, sit camera reference, seat, last pick, follow-cam subject).</summary>
    [StructLayout(LayoutKind.Sequential)]
    public unsafe struct CfCameraObject
    {
        /// <summary>sizeof(cf_camera_object) (static_asserted by the library).</summary>
        public const int Size = 136;

        public ulong Key;
        public ulong Parent;
        public ulong MotionKey;
        public fixed double PositionGlobal[3];
        public fixed float PositionAgent[3];
        public fixed float RenderPosition[3];
        public fixed float RenderRotation[4];
        public fixed float Scale[3];
        public uint Flags;
        /// <summary>The pose relative to the linkset root drawable motion_key follows (zero / identity for a root).</summary>
        public fixed float LocalPosition[3];
        public fixed float LocalRotation[4];
        public uint Reserved;
    }

    /// <summary>cf_camera_world: the library-only facts the camera reads; object_count cf_camera_object follow it.</summary>
    [StructLayout(LayoutKind.Sequential)]
    public unsafe struct CfCameraWorld
    {
        /// <summary>sizeof(cf_camera_world) (static_asserted by the library).</summary>
        public const int Size = 272;

        public uint Flags;
        public int ObjectCount;
        public ulong AgentAvatar;
        public ulong AvatarParent;
        public ulong LastPickObject;
        public fixed double AgentOriginGlobal[3];
        public fixed float AvatarHeadOffset[3];
        public fixed float AvatarHeadFromRoot[3];
        public fixed float AvatarHoverOffset[3];
        public float AvatarPelvisFixup;
        public float AvatarTimeInAir;
        public float RegionWidth;
        public float WaterHeight;
        public float LockedDrawDistance;
        public float MemoryBudgetFactor;
        public fixed float RlvAvatarDistance[2];
        public fixed float RlvOriginDistance[2];
        public fixed float RlvFov[2];
        public float AutopilotYawRate;
        // settings
        public uint SettingFlags;
        public float CameraPositionSmoothing;
        public float DynamicCameraStrength;
        public float ZoomTime;
        public float CameraOffsetScale;
        public fixed float CameraOffsetRearView[3];
        public fixed float FocusOffsetRearView[3];
        public fixed float CameraOffsetBuild[3];
        public fixed float RlvCameraOffset[3];
        public fixed float RlvFocusOffset[3];
        public float RlvCameraOffsetScale;
        public int CameraPresetType;
        public float RenderFarClip;
        public float HudScaleFactor;
        public float MouseSensitivity;
        public float CustomizeTurnMotionDuration;
        public float CameraAngle;
        public float NearPlane;
        /// <summary>Bit 1 &lt;&lt; CONTROL_*_INDEX (= AGENT_CONTROL_*) per control a script took.</summary>
        public uint ControlGrabs;
        public int DoubleTapRunMode;
        public float DoubleTapRunTime;
        public uint Reserved;
    }

    /// <summary>cf_follow_cam_params: LLFollowCamMgr's parameters for one object (a scripted llSetCameraParams).</summary>
    [StructLayout(LayoutKind.Sequential)]
    public unsafe struct CfFollowCamParams
    {
        /// <summary>sizeof(cf_follow_cam_params) (static_asserted by the library).</summary>
        public const int Size = 112;
        /// <summary>NUM_FOLLOWCAM_ATTRIBUTES: values[] by FOLLOWCAM_* index.</summary>
        public const int ValueCount = 23;

        public ulong Object;
        public uint Active;
        public uint Used;
        public fixed float Values[ValueCount];
        public uint Reserved;
    }
}
