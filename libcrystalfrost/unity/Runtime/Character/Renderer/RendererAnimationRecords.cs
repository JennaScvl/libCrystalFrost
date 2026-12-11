// Part of libcrystalfrost (LGPL 2.1). Blittable mirrors of libcrystalfrost.h's "Renderer animation" and "Renderer visual
// parameters" records (CF_API_VERSION 39): CF_EVENT_MOTION_COMMANDS, CF_EVENT_CHARACTER_SKELETON,
// CF_EVENT_CHARACTER_STATE, CF_EVENT_VISUAL_PARAMS and CF_EVENT_VISUAL_PARAM_WEIGHTS. Vectors are SL axes.

using System.Runtime.InteropServices;

namespace CrystalFrost.Runtime.Character.Renderer
{
    /// <summary>cf_motion_op (cf_motion_command.op).</summary>
    public static class CfMotionOp
    {
        public const int Start = 1;          // startMotion(id, start_offset)
        public const int Stop = 2;           // stopMotion(id, false)
        public const int StopImmediate = 3;  // stopMotion(id, true)
    }

    /// <summary>cf_character_state_flags.</summary>
    public static class CfCharacterStateFlags
    {
        public const uint Visible = 1;       // isVisible(): otherwise LLMotionController's hidden update
        public const uint Paused = 2;        // the controller is paused
        public const uint LookAt = 4;        // "LookAtPoint" animation data is set
        public const uint PointAt = 8;       // "PointAtPoint" animation data is set
        public const uint Self = 16;
        public const uint InAir = 32;        // mInAir
        public const uint Sitting = 64;      // isSitting()
        public const uint AvatarPhysics = 128; // the AvatarPhysics setting (the same for every avatar)
        public const uint FootPlane = 256;   // the server sent a foot plane (mFootPlane not exactly clear)
    }

    /// <summary>cf_character_joint_flags.</summary>
    public static class CfCharacterJointFlags
    {
        public const uint PositionOverride = 1;   // hasAttachmentPosOverride()
        public const uint ScaleOverride = 2;      // hasAttachmentScaleOverride()
    }

    /// <summary>cf_motion_command (48 bytes): one LLVOAvatar::startMotion / stopMotion of the library.</summary>
    [StructLayout(LayoutKind.Sequential)]
    public unsafe struct CfMotionCommand
    {
        public const int Size = 48;
        public ulong AvatarId;               // offset 0
        public fixed byte Motion[16];        // 8: motion UUID (after remapMotionID)
        public double Time;                  // 24: library frame time (cf_frame clock) it happened at
        public int Op;                       // 32: CfMotionOp
        public float StartOffset;            // 36
        public ulong Reserved;               // 40
    }

    /// <summary>cf_character_skeleton (40 bytes): CF_EVENT_CHARACTER_SKELETON's header.</summary>
    [StructLayout(LayoutKind.Sequential)]
    public unsafe struct CfCharacterSkeleton
    {
        public const int Size = 40;
        public ulong AvatarId;               // 0
        public uint Serial;                  // 8
        public int JointCount;               // 12
        public fixed float BodySize[3];      // 16: mBodySize
        public float PelvisToFoot;           // 28: mPelvisToFoot
        public float Hover;                  // 32: AVATAR_HOVER weight
        public uint Reserved;                // 36
    }

    /// <summary>cf_character_joint (48 bytes): one joint of CF_EVENT_CHARACTER_SKELETON, by joint number.</summary>
    [StructLayout(LayoutKind.Sequential)]
    public unsafe struct CfCharacterJoint
    {
        public const int Size = 48;
        public int JointNum;                 // 0: LLJoint::getJointNum()
        public uint Flags;                   // 4: CfCharacterJointFlags
        public fixed float Position[3];      // 8: getPosition()
        public fixed float Scale[3];         // 20: getScale()
        public fixed float DefaultPosition[3]; // 32: getDefaultPosition()
        public float Reserved;               // 44
    }

    /// <summary>
    /// cf_character_state (96 bytes): one entry of CF_EVENT_CHARACTER_STATE. The reader takes the stride from the
    /// payload (at least <see cref="Size"/>), so a later, longer record still reads.
    /// </summary>
    [StructLayout(LayoutKind.Sequential)]
    public unsafe struct CfCharacterState
    {
        public const int Size = 96;
        public ulong AvatarId;               // 0
        public uint Flags;                   // 8: CfCharacterStateFlags
        public int UpdatePeriod;             // 12: mUpdatePeriod
        public fixed double LookAtGlobal[3]; // 16
        public fixed double PointAtGlobal[3];// 40
        public float PixelArea;              // 64
        public float TimeFactor;             // 68
        public fixed float GroundNormal[3];  // 72
        public float GroundHeight;           // 84
        public float PhysicsLodFactor;       // 88: LLVOAvatar::sPhysicsLODFactor (the same for every avatar)
        public uint Reserved;                // 92
    }

    // ---- Renderer visual parameters (CF_API_VERSION 39) -----------------------------------------------------------

    /// <summary>cf_visual_param_type (cf_visual_param.type).</summary>
    public static class CfVisualParamType
    {
        public const int Other = 0;          // none of the below (colour / alpha layer): no outputs
        public const int Driver = 1;         // LLDriverParam: driven entries follow
        public const int Morph = 2;          // LLPolyMorphTarget: blend shapes and volume morphs follow
        public const int Skeletal = 3;       // LLPolySkeletalDistortion: joint deltas follow
    }

    /// <summary>cf_visual_param_flags (cf_visual_param.flags).</summary>
    public static class CfVisualParamFlags
    {
        public const uint CrossWearable = 1; // LLViewerVisualParam::getCrossWearable()
        public const uint Root = 2;          // a motion names it
    }

    /// <summary>cf_visual_param_joint_flags (cf_visual_param_joint.flags).</summary>
    public static class CfVisualParamJointFlags
    {
        public const uint Scale = 1;         // scale is a delta
        public const uint Position = 2;      // position is a delta
    }

    /// <summary>cf_visual_params (16 bytes): CF_EVENT_VISUAL_PARAMS' header.</summary>
    [StructLayout(LayoutKind.Sequential)]
    public struct CfVisualParams
    {
        public const int Size = 16;
        public uint Serial;                  // 0: CF_EVENT_VISUAL_PARAM_WEIGHTS name the table they follow
        public int ParamCount;               // 4
        public int BoneCount;                // 8: joint numbers below this are bones, the rest collision volumes
        public uint Reserved;                // 12
    }

    /// <summary>
    /// cf_visual_param (112 bytes): one parameter (LLVisualParamInfo / LLViewerVisualParamInfo), followed by
    /// DrivenCount x <see cref="CfVisualParamDriven"/>, MorphCount x <see cref="CfVisualParamMorph"/>, VolumeCount x
    /// <see cref="CfVisualParamJoint"/>, JointCount x <see cref="CfVisualParamJoint"/>.
    /// </summary>
    [StructLayout(LayoutKind.Sequential)]
    public unsafe struct CfVisualParam
    {
        public const int Size = 112;
        public const int NameSize = 64;
        public int Id;                       // 0
        public int Type;                     // 4: CfVisualParamType
        public int Group;                    // 8: EVisualParamGroup
        public uint Flags;                   // 12: CfVisualParamFlags
        public fixed byte Name[NameSize];    // 16: avatar_lad.xml name (NUL-terminated)
        public float MinWeight;              // 80
        public float MaxWeight;              // 84
        public float DefaultWeight;          // 88: clamped to min..max
        public int Sex;                      // 92: ESex (1 female, 2 male, 3 both)
        public int DrivenCount;              // 96
        public int MorphCount;               // 100
        public int VolumeCount;              // 104
        public int JointCount;               // 108
    }

    /// <summary>cf_visual_param_driven (24 bytes): a driver's driven entry (LLDrivenEntryInfo).</summary>
    [StructLayout(LayoutKind.Sequential)]
    public struct CfVisualParamDriven
    {
        public const int Size = 24;
        public int Id;                       // 0: the driven parameter's id
        public int Index;                    // 4: its record index in the table
        public float Min1;                   // 8
        public float Max1;                   // 12
        public float Max2;                   // 16
        public float Min2;                   // 20
    }

    /// <summary>cf_visual_param_morph (8 bytes): a blend shape a morph parameter weights (cf_avatar_morph_change's identity).</summary>
    [StructLayout(LayoutKind.Sequential)]
    public struct CfVisualParamMorph
    {
        public const int Size = 8;
        public int Part;                     // 0: body part (CF_EVENT_AVATAR_MESHES order)
        public int Morph;                    // 4: blend shape index within the part
    }

    /// <summary>cf_visual_param_joint (32 bytes): a joint delta at weight 1 (SL axes), per joint number.</summary>
    [StructLayout(LayoutKind.Sequential)]
    public unsafe struct CfVisualParamJoint
    {
        public const int Size = 32;
        public int Joint;                    // 0: joint number (cf_character_joint.joint_num)
        public uint Flags;                   // 4: CfVisualParamJointFlags
        public fixed float Scale[3];         // 8
        public fixed float Position[3];      // 20
    }

    /// <summary>
    /// cf_visual_param_weights (32 bytes): CF_EVENT_VISUAL_PARAM_WEIGHTS' header, followed by ParamCount floats (table
    /// order, raw weights) and JointCount x <see cref="CfCharacterJoint"/> (the owned joints' resting values).
    /// </summary>
    [StructLayout(LayoutKind.Sequential)]
    public struct CfVisualParamWeights
    {
        public const int Size = 32;
        public ulong AvatarId;               // 0
        public uint TableSerial;             // 8: CfVisualParams.Serial
        public int Sex;                      // 12: the avatar's ESex (1 female, 2 male)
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
