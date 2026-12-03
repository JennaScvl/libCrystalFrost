// Part of libcrystalfrost (LGPL 2.1). Types and constants the camera port shares, translated from:

namespace CrystalFrost.Runtime.Camera
{
    public enum ECameraMode
    {
        CAMERA_MODE_THIRD_PERSON,
        CAMERA_MODE_MOUSELOOK,
        CAMERA_MODE_CUSTOMIZE_AVATAR,
        CAMERA_MODE_FOLLOW,
    }

    public enum ECameraPreset
    {
        CAMERA_PRESET_REAR_VIEW,
        CAMERA_PRESET_FRONT_VIEW,
        CAMERA_PRESET_GROUP_VIEW,
        CAMERA_PRESET_CUSTOM,
        CAMERA_PRESET_TPP_VIEW,
        CAMERA_RLV_SETCAM_VIEW,
    }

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

    public enum EKeystate
    {
        KEYSTATE_DOWN,
        KEYSTATE_LEVEL,
        KEYSTATE_UP,
    }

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
        public const uint MASK_NONE = 0x0000;
        public const uint MASK_CONTROL = 0x0001;
        public const uint MASK_ALT = 0x0002;
        public const uint MASK_SHIFT = 0x0004;

        public const uint MASK_ORBIT = MASK_CONTROL;
        public const uint MASK_PAN = MASK_CONTROL | MASK_SHIFT;

        public const uint AGENT_CONTROL_PITCH_POS = 0x00000040;
        public const uint AGENT_CONTROL_PITCH_NEG = 0x00000080;
        public const uint AGENT_CONTROL_YAW_POS = 0x00000100;
        public const uint AGENT_CONTROL_YAW_NEG = 0x00000200;
        public const uint AGENT_CONTROL_MOUSELOOK = 0x00040000;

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

        public const bool ANIMATE = true;
    }

    public struct CameraPickInfo
    {
        public ulong mObjectID;
        public LLVector3d mPosGlobal;
        public LLVector3 mObjectOffset;
        public int mGLTFNodeIndex;
        public uint mKeyMask;
        public int mMousePtX;
        public int mMousePtY;
    }
}
