// Part of libcrystalfrost (LGPL 2.1). Blittable mirrors of libcrystalfrost.h's "Renderer animation" and "Renderer visual

using System.Runtime.InteropServices;

namespace CrystalFrost.Runtime.Character.Renderer
{
    public static class CfMotionOp
    {
        public const int Start = 1;
        public const int Stop = 2;
        public const int StopImmediate = 3;
    }

    public static class CfCharacterStateFlags
    {
        public const uint Visible = 1;
        public const uint Paused = 2;
        public const uint LookAt = 4;
        public const uint PointAt = 8;
        public const uint Self = 16;
        public const uint InAir = 32;
        public const uint Sitting = 64;
        public const uint AvatarPhysics = 128;
        public const uint FootPlane = 256;
    }

    public static class CfCharacterJointFlags
    {
        public const uint PositionOverride = 1;   // hasAttachmentPosOverride()
        public const uint ScaleOverride = 2;      // hasAttachmentScaleOverride()
    }

    [StructLayout(LayoutKind.Sequential)]
    public unsafe struct CfMotionCommand
    {
        public const int Size = 48;
        public ulong AvatarId;
        public fixed byte Motion[16];
        public double Time;
        public int Op;
        public float StartOffset;            // 36
        public ulong Reserved;               // 40
    }

    [StructLayout(LayoutKind.Sequential)]
    public unsafe struct CfCharacterSkeleton
    {
        public const int Size = 40;
        public ulong AvatarId;               // 0
        public uint Serial;                  // 8
        public int JointCount;               // 12
        public fixed float BodySize[3];
        public float PelvisToFoot;
        public float Hover;
        public uint Reserved;                // 36
    }

    [StructLayout(LayoutKind.Sequential)]
    public unsafe struct CfCharacterJoint
    {
        public const int Size = 48;
        public int JointNum;
        public uint Flags;
        public fixed float Position[3];
        public fixed float Scale[3];
        public fixed float DefaultPosition[3];
        public float Reserved;               // 44
    }

    [StructLayout(LayoutKind.Sequential)]
    public unsafe struct CfCharacterState
    {
        public const int Size = 96;
        public ulong AvatarId;               // 0
        public uint Flags;
        public int UpdatePeriod;
        public fixed double LookAtGlobal[3]; // 16
        public fixed double PointAtGlobal[3];// 40
        public float PixelArea;              // 64
        public float TimeFactor;             // 68
        public fixed float GroundNormal[3];  // 72
        public float GroundHeight;           // 84
        public float PhysicsLodFactor;
        public uint Reserved;                // 92
    }


    public static class CfVisualParamType
    {
        public const int Other = 0;
        public const int Driver = 1;
        public const int Morph = 2;
        public const int Skeletal = 3;
    }

    public static class CfVisualParamFlags
    {
        public const uint CrossWearable = 1;
        public const uint Root = 2;
    }

    public static class CfVisualParamJointFlags
    {
        public const uint Scale = 1;
        public const uint Position = 2;
    }

    [StructLayout(LayoutKind.Sequential)]
    public struct CfVisualParams
    {
        public const int Size = 16;
        public uint Serial;
        public int ParamCount;               // 4
        public int BoneCount;
        public uint Reserved;                // 12
    }

    [StructLayout(LayoutKind.Sequential)]
    public unsafe struct CfVisualParam
    {
        public const int Size = 112;
        public const int NameSize = 64;
        public int Id;                       // 0
        public int Type;
        public int Group;
        public uint Flags;
        public fixed byte Name[NameSize];
        public float MinWeight;              // 80
        public float MaxWeight;              // 84
        public float DefaultWeight;
        public int Sex;
        public int DrivenCount;              // 96
        public int MorphCount;               // 100
        public int VolumeCount;              // 104
        public int JointCount;               // 108
    }

    [StructLayout(LayoutKind.Sequential)]
    public struct CfVisualParamDriven
    {
        public const int Size = 24;
        public int Id;
        public int Index;
        public float Min1;                   // 8
        public float Max1;                   // 12
        public float Max2;                   // 16
        public float Min2;                   // 20
    }

    [StructLayout(LayoutKind.Sequential)]
    public struct CfVisualParamMorph
    {
        public const int Size = 8;
        public int Part;
        public int Morph;
    }

    [StructLayout(LayoutKind.Sequential)]
    public unsafe struct CfVisualParamJoint
    {
        public const int Size = 32;
        public int Joint;
        public uint Flags;
        public fixed float Scale[3];         // 8
        public fixed float Position[3];      // 20
    }

    [StructLayout(LayoutKind.Sequential)]
    public struct CfVisualParamWeights
    {
        public const int Size = 32;
        public ulong AvatarId;               // 0
        public uint TableSerial;
        public int Sex;
        public int ParamCount;               // 16
        public int JointCount;               // 20
        public ulong Reserved;               // 24
    }

    internal static unsafe class RendererRecordRead
    {
        public static LLVector3 V3(float* p) => new LLVector3(p[0], p[1], p[2]);

        public static LLVector3d V3d(double* p) => new LLVector3d(p[0], p[1], p[2]);

        public static LLUUID Uuid(byte* p) => new LLUUID(new System.ReadOnlySpan<byte>(p, 16));
    }
}
