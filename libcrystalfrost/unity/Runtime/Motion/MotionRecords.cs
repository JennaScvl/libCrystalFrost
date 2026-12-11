// Part of libcrystalfrost (LGPL 2.1). Blittable mirrors of the render-clock motion records in libcrystalfrost.h
// (CF_EVENT_OBJECT_MOTION, CF_EVENT_AVATAR_ROOTS, CF_EVENT_MOTION_REGIONS, CF_EVENT_LAND_HEIGHTS). Keep in sync.

using System.Runtime.InteropServices;

namespace CrystalFrost.Runtime.Motion
{
    /// <summary>cf_object_motion_flags.</summary>
    public static class MotionFlags
    {
        public const uint Static = 1;
        public const uint Selected = 2;
        public const uint Attachment = 4;
        public const uint New = 8;
        public const uint Volume = 16;
        public const uint Avatar = 32;
        public const uint Self = 64;
        public const uint Child = 128;
        public const uint Physical = 256;
        public const uint Removed = 512;
    }

    /// <summary>cf_avatar_root_flags.</summary>
    public static class AvatarRootFlags
    {
        public const uint Sitting = 1;
        public const uint OnObject = 2;
        public const uint GroundSit = 4;
        public const uint NoRotate = 8;
        public const uint Walk = 16;
        public const uint InAir = 32;
        public const uint Mouselook = 64;
        public const uint Flying = 128;
        public const uint Control = 256;
    }

    /// <summary>cf_motion_settings.</summary>
    public static class MotionSettings
    {
        public const uint VelocityInterpolate = 1;
        public const uint NoFlyHeightLimit = 2;
        public const uint NoTurnBackwards = 4;
    }

    /// <summary>cf_object_motion (144 bytes).</summary>
    [StructLayout(LayoutKind.Sequential)]
    public unsafe struct CfObjectMotion
    {
        public const int Size = 144;
        public ulong Key;
        public ulong RegionHandle;
        public double LastInterpTime;
        public double LastMessageTime;
        public fixed float Position[3];
        public fixed float Rotation[4];
        public fixed float Velocity[3];
        public fixed float Acceleration[3];
        public fixed float AngularVelocity[3];
        public fixed float Scale[3];
        public uint Flags;
        public fixed float RenderPosition[3];
        public fixed float RenderRotation[4];
        public uint Reserved;
    }

    /// <summary>cf_avatar_root (144 bytes).</summary>
    [StructLayout(LayoutKind.Sequential)]
    public unsafe struct CfAvatarRoot
    {
        public const int Size = 144;
        public ulong AvatarId;
        public ulong SeatKey;
        public uint Flags;
        public int UpdatePeriod;
        public uint IdByte;
        public float HoverWeight;
        public float BodySizeZ;
        public float PelvisToFoot;
        public float PelvisFixup;
        public float JellyOffsetZ;
        public fixed float HoverOffset[3];
        public fixed float AgentAt[3];
        public fixed float AgentUp[3];
        public fixed float CameraAt[3];
        public fixed float RootRotation[4];
        public fixed float SeatPosition[3];
        public fixed float SeatRotation[4];
        public uint Reserved;
    }

    /// <summary>cf_motion_region (24 bytes).</summary>
    [StructLayout(LayoutKind.Sequential)]
    public struct CfMotionRegion
    {
        public const int Size = 24;
        public ulong Handle;
        public float Width;
        public float TimeDilation;
        public int CircuitStale;
        public uint Reserved;
    }

    /// <summary>cf_motion_regions (48 bytes).</summary>
    [StructLayout(LayoutKind.Sequential)]
    public struct CfMotionRegions
    {
        public const int Size = 48;
        public ulong AgentRegion;
        public float MaxHeight;
        public int Count;
        public float PhaseOutStart;
        public float PhaseOutEnd;
        public float RegionCrossingTime;
        public int RegionCrossingFix;
        public uint Settings;
        public float RotateThresholdSlow;
        public float RotateThresholdFast;
        public float TurnSpeed;
    }

    /// <summary>cf_land_heights (16 bytes) followed by pitch * pitch floats.</summary>
    [StructLayout(LayoutKind.Sequential)]
    public struct CfLandHeights
    {
        public const int Size = 16;
        public ulong Handle;
        public int Width;
        public int Pitch;
    }

    internal static unsafe class RecordRead
    {
        public static LLVector3 V3(float* p) => new LLVector3(p[0], p[1], p[2]);

        public static LLQuaternion Q(float* p) => new LLQuaternion(p[0], p[1], p[2], p[3]);
    }
}
