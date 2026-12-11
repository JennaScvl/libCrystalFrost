// Part of libcrystalfrost (LGPL 2.1). CF_EVENT_FOLLOW_CAM into LLFollowCamMgr, the way llviewermessage.cpp's
// process_set_follow_cam_properties / process_clear_follow_cam_properties apply a script's llSetCameraParams /
// llClearCameraParams (llmessage/llfollowcamparams.h EFollowCamAttributes for the indices). Each event carries every
// parameter the object's LLFollowCamParams holds; values[FOLLOWCAM_ACTIVE] = 1 puts it on top of the active stack,
// 0 takes it off, and the library resends the whole stack bottom to top when it changes, so applying the events in
// order rebuilds LLFollowCamMgr's stack.

namespace CrystalFrost.Runtime.Camera
{
    public static class LLFollowCamMirror
    {
        // llfollowcamparams.h EFollowCamAttributes
        public const int FOLLOWCAM_PITCH = 0;
        public const int FOLLOWCAM_FOCUS_OFFSET = 1;
        public const int FOLLOWCAM_FOCUS_OFFSET_X = 2;
        public const int FOLLOWCAM_FOCUS_OFFSET_Y = 3;
        public const int FOLLOWCAM_FOCUS_OFFSET_Z = 4;
        public const int FOLLOWCAM_POSITION_LAG = 5;
        public const int FOLLOWCAM_FOCUS_LAG = 6;
        public const int FOLLOWCAM_DISTANCE = 7;
        public const int FOLLOWCAM_BEHINDNESS_ANGLE = 8;
        public const int FOLLOWCAM_BEHINDNESS_LAG = 9;
        public const int FOLLOWCAM_POSITION_THRESHOLD = 10;
        public const int FOLLOWCAM_FOCUS_THRESHOLD = 11;
        public const int FOLLOWCAM_ACTIVE = 12;
        public const int FOLLOWCAM_POSITION = 13;
        public const int FOLLOWCAM_POSITION_X = 14;
        public const int FOLLOWCAM_POSITION_Y = 15;
        public const int FOLLOWCAM_POSITION_Z = 16;
        public const int FOLLOWCAM_FOCUS = 17;
        public const int FOLLOWCAM_FOCUS_X = 18;
        public const int FOLLOWCAM_FOCUS_Y = 19;
        public const int FOLLOWCAM_FOCUS_Z = 20;
        public const int FOLLOWCAM_POSITION_LOCKED = 21;
        public const int FOLLOWCAM_FOCUS_LOCKED = 22;
        public const int NUM_FOLLOWCAM_ATTRIBUTES = 23;

        /// <summary>CF_EVENT_FOLLOW_CAM: cf_follow_cam_params. False if malformed.</summary>
        public static unsafe bool Apply(LLFollowCamMgr mgr, byte* data, int size)
        {
            if (size < CfFollowCamParams.Size)
            {
                return false;
            }
            Apply(mgr, *(CfFollowCamParams*)data);
            return true;
        }

        public static unsafe void Apply(LLFollowCamMgr mgr, CfFollowCamParams p)
        {
            ulong source_id = p.Object;
            if (p.Active == 0)
            {
                // process_clear_follow_cam_properties
                mgr.removeFollowCamParams(source_id);
                return;
            }

            float* values = p.Values;
            uint used = p.Used;
            bool Has(int type) => (used & (1u << type)) != 0;

            // process_set_follow_cam_properties, in its order (the vectors are set after every scalar)
            bool settingPosition = false;
            bool settingFocus = false;
            bool settingFocusOffset = false;
            LLVector3 position = default;
            LLVector3 focus = default;
            LLVector3 focus_offset = default;

            for (int type = 0; type < NUM_FOLLOWCAM_ATTRIBUTES; ++type)
            {
                if (!Has(type))
                {
                    continue;
                }
                float value = values[type];
                switch (type)
                {
                    case FOLLOWCAM_PITCH:
                        mgr.setPitch(source_id, value);
                        break;
                    case FOLLOWCAM_FOCUS_OFFSET_X:
                        focus_offset.X = value;
                        settingFocusOffset = true;
                        break;
                    case FOLLOWCAM_FOCUS_OFFSET_Y:
                        focus_offset.Y = value;
                        settingFocusOffset = true;
                        break;
                    case FOLLOWCAM_FOCUS_OFFSET_Z:
                        focus_offset.Z = value;
                        settingFocusOffset = true;
                        break;
                    case FOLLOWCAM_POSITION_LAG:
                        mgr.setPositionLag(source_id, value);
                        break;
                    case FOLLOWCAM_FOCUS_LAG:
                        mgr.setFocusLag(source_id, value);
                        break;
                    case FOLLOWCAM_DISTANCE:
                        mgr.setDistance(source_id, value);
                        break;
                    case FOLLOWCAM_BEHINDNESS_ANGLE:
                        mgr.setBehindnessAngle(source_id, value);
                        break;
                    case FOLLOWCAM_BEHINDNESS_LAG:
                        mgr.setBehindnessLag(source_id, value);
                        break;
                    case FOLLOWCAM_POSITION_THRESHOLD:
                        mgr.setPositionThreshold(source_id, value);
                        break;
                    case FOLLOWCAM_FOCUS_THRESHOLD:
                        mgr.setFocusThreshold(source_id, value);
                        break;
                    case FOLLOWCAM_ACTIVE:
                        //if 1, set using followcam,.
                        mgr.setCameraActive(source_id, value != 0.0f);
                        break;
                    case FOLLOWCAM_POSITION_X:
                        settingPosition = true;
                        position.X = value;
                        break;
                    case FOLLOWCAM_POSITION_Y:
                        settingPosition = true;
                        position.Y = value;
                        break;
                    case FOLLOWCAM_POSITION_Z:
                        settingPosition = true;
                        position.Z = value;
                        break;
                    case FOLLOWCAM_FOCUS_X:
                        settingFocus = true;
                        focus.X = value;
                        break;
                    case FOLLOWCAM_FOCUS_Y:
                        settingFocus = true;
                        focus.Y = value;
                        break;
                    case FOLLOWCAM_FOCUS_Z:
                        settingFocus = true;
                        focus.Z = value;
                        break;
                    case FOLLOWCAM_POSITION_LOCKED:
                        mgr.setPositionLocked(source_id, value != 0.0f);
                        break;
                    case FOLLOWCAM_FOCUS_LOCKED:
                        mgr.setFocusLocked(source_id, value != 0.0f);
                        break;
                }
            }

            if (settingPosition)
            {
                mgr.setPosition(source_id, position);
            }
            if (settingFocus)
            {
                mgr.setFocus(source_id, focus);
            }
            if (settingFocusOffset)
            {
                mgr.setFocusOffset(source_id, focus_offset);
            }
        }
    }
}
