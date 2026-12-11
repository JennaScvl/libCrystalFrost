// Part of libcrystalfrost (LGPL 2.1). Types and constants the camera port shares, translated from:
//   llagentcamera.h        ECameraMode, ECameraPreset
//   llhudeffectlookat.h    ELookAtType
//   indra_constants.h      MASK_*, AGENT_CONTROL_* (the ones the camera reads or sets)
//   lltoolmgr.h            MASK_ORBIT, MASK_PAN
//   llcamera.h             field of view / clip constants
//   llpickinfo (llviewerwindow.h) LLPickInfo: only the fields the camera reads

namespace CrystalFrost.Runtime.Camera
{
    /// <summary>llagentcamera.h ECameraMode.</summary>
    public enum ECameraMode
    {
        CAMERA_MODE_THIRD_PERSON,
        CAMERA_MODE_MOUSELOOK,
        CAMERA_MODE_CUSTOMIZE_AVATAR,
        CAMERA_MODE_FOLLOW,
    }

    /// <summary>llagentcamera.h ECameraPreset (Firestorm's, with FS:PP TPP and RLVa's setcam view).</summary>
    public enum ECameraPreset
    {
        CAMERA_PRESET_REAR_VIEW,
        CAMERA_PRESET_FRONT_VIEW,
        CAMERA_PRESET_GROUP_VIEW,
        CAMERA_PRESET_CUSTOM,
        CAMERA_PRESET_TPP_VIEW,
        CAMERA_RLV_SETCAM_VIEW,
    }

    /// <summary>llhudeffectlookat.h ELookAtType.</summary>
    public enum ELookAtType
    {
        LOOKAT_TARGET_NONE,
        LOOKAT_TARGET_IDLE,
        LOOKAT_TARGET_AUTO_LISTEN,
        LOOKAT_TARGET_FREELOOK,
        LOOKAT_TARGET_RESPOND,
        LOOKAT_TARGET_HOVER,
        LOOKAT_TARGET_CONVERSATION,
        LOOKAT_TARGET_SELECT,
        LOOKAT_TARGET_FOCUS,
        LOOKAT_TARGET_MOUSELOOK,
        LOOKAT_TARGET_CLEAR,
    }

    /// <summary>llkeyboard.h EKeystate (for agent_push_forward, the right-hold mouse walk).</summary>
    public enum EKeystate
    {
        KEYSTATE_DOWN,
        KEYSTATE_LEVEL,
        KEYSTATE_UP,
    }

    /// <summary>The cursors the camera tools set (llcursortypes.h ECursorType, the subset used).</summary>
    public enum ECursorType
    {
        UI_CURSOR_ARROW,
        UI_CURSOR_NO,
        UI_CURSOR_TOOLCAMERA,
        UI_CURSOR_TOOLPAN,
        UI_CURSOR_TOOLZOOMIN,
        UI_CURSOR_TOOLGRAB,
    }

    public static class CameraConst
    {
        // indra_constants.h
        public const uint MASK_NONE = 0x0000;
        public const uint MASK_CONTROL = 0x0001;
        public const uint MASK_ALT = 0x0002;
        public const uint MASK_SHIFT = 0x0004;

        // lltoolmgr.h
        public const uint MASK_ORBIT = MASK_CONTROL;
        public const uint MASK_PAN = MASK_CONTROL | MASK_SHIFT;

        // indra_constants.h
        public const uint AGENT_CONTROL_PITCH_POS = 0x00000040;
        public const uint AGENT_CONTROL_PITCH_NEG = 0x00000080;
        public const uint AGENT_CONTROL_YAW_POS = 0x00000100;
        public const uint AGENT_CONTROL_YAW_NEG = 0x00000200;
        public const uint AGENT_CONTROL_MOUSELOOK = 0x00040000;

        // llcamera.h
        public const float DEFAULT_FIELD_OF_VIEW = 60.0f * LLMathConst.DEG_TO_RAD;
        public const float DEFAULT_ASPECT_RATIO = 640.0f / 480.0f;
        public const float DEFAULT_NEAR_PLANE = 0.25f;
        public const float DEFAULT_FAR_PLANE = 64.0f;
        public const float MAX_ASPECT_RATIO = 50.0f;
        public const float MAX_NEAR_PLANE = 1023.9f;
        public const float MAX_FAR_PLANE = 100000.0f;
        public const float MIN_ASPECT_RATIO = 0.02f;
        public const float MIN_NEAR_PLANE = 0.1f;
        public const float MIN_FAR_PLANE = 0.2f;
        public const float MIN_FIELD_OF_VIEW = 5.0f * LLMathConst.DEG_TO_RAD;
        public const float MAX_FIELD_OF_VIEW = 175.0f * LLMathConst.DEG_TO_RAD;

        // llagentcamera.h ANIMATE (llagent.h: const bool ANIMATE = true)
        public const bool ANIMATE = true;
    }

    /// <summary>
    /// LLPickInfo: the fields of a finished pick the camera reads (the pick itself is a raycast against world geometry
    /// that stays in the library; its result comes back through LLToolCamera.pickCallback).
    /// CF-DEVIATION: object ids are the library's object keys (0 = none), not UUIDs.
    /// </summary>
    public struct CameraPickInfo
    {
        public ulong mObjectID;         // getObject() / mObjectID: the hit object (0 = none: land, water or sky)
        public LLVector3d mPosGlobal;   // the hit point (zero for the sky)
        public LLVector3 mObjectOffset; // hit point relative to the object's getPositionGlobal()
        public int mGLTFNodeIndex;      // -1 unless a GLTF node was hit
        public uint mKeyMask;           // the modifier mask the pick was started with
        public int mMousePtX;           // mMousePt
        public int mMousePtY;
    }
}
