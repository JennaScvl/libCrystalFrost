/*
 * libcrystalfrost - C API
 *
 * Flat C interface over Firestorm's protocol/client code, intended for
 * P/Invoke from Unity.
 *
 * Threading model:
 *   - The library owns one network thread. All Firestorm code runs there.
 *   - Every function below may be called from any single "owner" thread
 *     (normally Unity's main thread). They only enqueue commands or read
 *     state; none of them block on the network.
 *   - Results arrive as events. Drain them with cf_poll_event() every frame.
 *
 * Strings: all strings are UTF-8 and NUL-terminated. Strings in an
 * cf_event stay valid until the next call to cf_poll_event().
 *
 * This library is derived from the Firestorm viewer and is licensed under
 * the GNU Lesser General Public License, version 2.1.
 */
#ifndef LIBCRYSTALFROST_H
#define LIBCRYSTALFROST_H

#include <stdint.h>

#if defined(_WIN32)
#  if defined(CF_BUILDING_DLL)
#    define CF_API __declspec(dllexport)
#  else
#    define CF_API __declspec(dllimport)
#  endif
#  define CF_CALL __cdecl
#else
#  define CF_API __attribute__((visibility("default")))
#  define CF_CALL
#endif

#ifdef __cplusplus
extern "C" {
#endif

#define CF_API_VERSION 67

enum cf_result
{
    CF_OK                  =  0,
    CF_ERR_NOT_INITIALIZED = -1,
    CF_ERR_ALREADY         = -2,
    CF_ERR_BAD_ARGS        = -3,
    CF_ERR_BUSY            = -4,
    CF_ERR_SHUT_DOWN       = -5,
    CF_ERR_INIT_FAILED     = -6
};

enum cf_state
{
    CF_STATE_IDLE               = 0,
    CF_STATE_LOGGING_IN         = 1,
    CF_STATE_REQUESTING_CAPS    = 2,
    CF_STATE_CONNECTING_REGION  = 3,
    CF_STATE_CONNECTED          = 4,
    CF_STATE_LOGGING_OUT        = 5
};

enum cf_event_type
{
    CF_EVENT_NONE             = 0,
    CF_EVENT_LOG              = 1,
    CF_EVENT_STATE            = 2,
    CF_EVENT_LOGIN_FAILED     = 3,
    CF_EVENT_LOGIN_SUCCEEDED  = 4,
    CF_EVENT_CAPS             = 5,
    CF_EVENT_REGION_HANDSHAKE = 6,
    CF_EVENT_REGION_CONNECTED = 7,
    CF_EVENT_EVENT_QUEUE      = 8,
    CF_EVENT_MESSAGE          = 9,
    CF_EVENT_DISCONNECTED     = 10,
    CF_EVENT_LOGGED_OUT       = 11,
    CF_EVENT_FATAL            = 12,
    CF_EVENT_REGION_ADDED     = 13,
    CF_EVENT_REGION_REMOVED   = 14,
    CF_EVENT_TERRAIN_PATCH    = 15,
    CF_EVENT_TEXTURE          = 16,
    CF_EVENT_TERRAIN_MASK     = 17,
    CF_EVENT_TERRAIN_MATERIALS = 18,
    CF_EVENT_GEOMETRY         = 19,
    CF_EVENT_GEOMETRY_RELEASED = 20,
    CF_EVENT_OBJECTS_UPDATED  = 21,
    CF_EVENT_OBJECTS_REMOVED  = 22,
    CF_EVENT_TEXTURE_RELEASED = 23,
    CF_EVENT_AVATARS_UPDATED  = 24,
    CF_EVENT_AVATARS_REMOVED  = 25,
    CF_EVENT_AVATAR_SKELETON  = 26,
    CF_EVENT_AVATAR_MESHES    = 27,
    CF_EVENT_AVATAR_APPEARANCE = 28,
    CF_EVENT_SKIN             = 29,
    CF_EVENT_ATTACHMENTS_UPDATED = 30,
    CF_EVENT_ATTACHMENTS_REMOVED = 31,
    CF_EVENT_ANIMATION        = 32,
    CF_EVENT_AVATAR_MOTIONS   = 33,
    CF_EVENT_OCCLUSION_QUERIES = 34,
    CF_EVENT_UI_VIEW          = 35,
    CF_EVENT_UI_VIEW_CLOSED   = 36,
    CF_EVENT_UI_DRAW          = 37,
    CF_EVENT_HUD              = 38,
    CF_EVENT_CAMERA           = 39,
    CF_EVENT_BATCH_BUFFER     = 40,
    CF_EVENT_BATCH_BUFFERS_RELEASED = 41,
    CF_EVENT_BATCH_GROUP      = 42,
    CF_EVENT_BATCH_GROUPS_RELEASED = 43,
    CF_EVENT_BATCH_MATRICES   = 44,
    CF_EVENT_BATCH_VISIBLE    = 45,
    CF_EVENT_SETTING_CHANGED  = 46,
    CF_EVENT_FRAME            = 47,
    CF_EVENT_OBJECT_MOTION    = 48,
    CF_EVENT_AVATAR_ROOTS     = 49,
    CF_EVENT_MOTION_REGIONS   = 50,
    CF_EVENT_LAND_HEIGHTS     = 51,
    CF_EVENT_CAMERA_STATE     = 52,
    CF_EVENT_CAMERA_WORLD     = 53,
    CF_EVENT_FOLLOW_CAM       = 54,
    CF_EVENT_KEY_BINDINGS     = 55,
    CF_EVENT_ANIMATION_ASSET  = 56,
    CF_EVENT_MOTION_COMMANDS  = 57,
    CF_EVENT_CHARACTER_SKELETON = 58,
    CF_EVENT_CHARACTER_STATE  = 59,
    CF_EVENT_VISUAL_PARAMS    = 60,
    CF_EVENT_VISUAL_PARAM_WEIGHTS = 61,
    CF_EVENT_LIBRARY_TIMING   = 62,
    CF_EVENT_NOTIFICATION     = 63,
    CF_EVENT_OPEN_URL         = 64,
    CF_EVENT_FLASH_WINDOW     = 65,
    CF_EVENT_UI_MODEL         = 66,
    CF_EVENT_QUIT             = 67,
    CF_EVENT_PARTICLE_SOURCES = 68,
    CF_EVENT_PARTICLE_SOURCES_REMOVED = 69,
    CF_EVENT_PARTICLE_WIND    = 70,
    CF_EVENT_ORIGIN_SHIFT     = 71,
    CF_EVENT_SOUND_BUFFER     = 72,
    CF_EVENT_SOUND_BUFFER_RELEASED = 73,
    CF_EVENT_SOUNDS           = 74,
    CF_EVENT_AVATAR_NAME_TAG  = 75,
    CF_EVENT_VOICE_STATUS     = 76,
    CF_EVENT_VOICE_DEVICES    = 77,
    CF_EVENT_VOICE_PARTICIPANT = 78,
    CF_EVENT_SELECTION_MESH   = 79  ,
    CF_EVENT_LOGIN_PANEL      = 80  ,
    CF_EVENT_BATCH_PICK       = 82  ,
    CF_EVENT_OBJECT_KEYS      = 83  ,
    CF_EVENT_HOVER_TEXT       = 84  ,
    CF_EVENT_OBJECT_DESCRIPTION = 85 ,
    CF_EVENT_CAMERA_PICK      = 86  ,
    CF_EVENT_UI_SOUND         = 88,
    CF_EVENT_UI_SOUND_DATA    = 89,
    CF_EVENT_RECT_SELECT      = 87
};

typedef struct cf_frame
{
    double   time;
    uint32_t frame;
    uint32_t reserved;           /* 0 */
} cf_frame;

enum cf_object_motion_flags
{
    CF_MOTION_STATIC      = 1,
    CF_MOTION_SELECTED    = 2,
    CF_MOTION_ATTACHMENT  = 4,
    CF_MOTION_NEW         = 8,
    CF_MOTION_VOLUME      = 16,
    CF_MOTION_AVATAR      = 32,
    CF_MOTION_SELF        = 64,
    CF_MOTION_CHILD       = 128,
    CF_MOTION_PHYSICAL    = 256,
    CF_MOTION_REMOVED     = 512
};

typedef struct cf_object_motion
{
    uint64_t key;
    uint64_t region_handle;
    double   last_interp_time;
    double   last_message_time;
    float    position[3];
    float    rotation[4];        /* getRotation() */
    float    velocity[3];
    float    acceleration[3];
    float    angular_velocity[3];
    float    scale[3];           /* getScale() */
    uint32_t flags;
    float    render_position[3];
    float    render_rotation[4];
    uint32_t reserved;           /* 0 */
} cf_object_motion;

enum cf_avatar_root_flags
{
    CF_AVATAR_ROOT_SITTING          = 1,
    CF_AVATAR_ROOT_ON_OBJECT        = 2,
    CF_AVATAR_ROOT_GROUND_SIT       = 4,
    CF_AVATAR_ROOT_NO_ROTATE        = 8,
    CF_AVATAR_ROOT_WALK             = 16,
    CF_AVATAR_ROOT_IN_AIR           = 32,
    CF_AVATAR_ROOT_MOUSELOOK        = 64,
    CF_AVATAR_ROOT_FLYING           = 128,
    CF_AVATAR_ROOT_CONTROL          = 256
};

typedef struct cf_avatar_root
{
    uint64_t avatar_id;
    uint64_t seat_key;
    uint32_t flags;
    int32_t  update_period;
    uint32_t id_byte;
    float    hover_weight;
    float    body_size_z;
    float    pelvis_to_foot;
    float    pelvis_fixup;
    float    jelly_offset_z;
    float    hover_offset[3];
    float    agent_at[3];
    float    agent_up[3];
    float    camera_at[3];
    float    root_rotation[4];
    float    seat_position[3];
    float    seat_rotation[4];
    uint32_t reserved;           /* 0 */
} cf_avatar_root;

typedef struct cf_motion_region
{
    uint64_t handle;
    float    width;
    float    time_dilation;
    int32_t  circuit_stale;
    uint32_t reserved;           /* 0 */
} cf_motion_region;

enum cf_motion_settings
{
    CF_MOTION_SETTING_VELOCITY_INTERPOLATE = 1,
    CF_MOTION_SETTING_NO_FLY_HEIGHT_LIMIT  = 2,
    CF_MOTION_SETTING_NO_TURN_BACKWARDS    = 4
};

typedef struct cf_motion_regions
{
    uint64_t agent_region;
    float    max_height;
    int32_t  count;
    float    phase_out_start;
    float    phase_out_end;
    float    region_crossing_time;
    int32_t  region_crossing_fix;
    uint32_t settings;
    float    rotate_threshold_slow;
    float    rotate_threshold_fast;
    float    turn_speed;
} cf_motion_regions;

typedef struct cf_land_heights
{
    uint64_t handle;
    int32_t  width;
    int32_t  pitch;
} cf_land_heights;


enum cf_camera_state_flags
{
    CF_CAMERA_INITIALIZED          = 1,
    CF_CAMERA_FORCE_MOUSELOOK      = 2,
    CF_CAMERA_ANIMATING            = 4,
    CF_CAMERA_SMOOTHING_STOP       = 8,
    CF_CAMERA_SIT_CAMERA_ENABLED   = 16,
    CF_CAMERA_FOCUS_ON_AVATAR      = 32,
    CF_CAMERA_ALLOW_CHANGE_TO_FOLLOW = 64,
    CF_CAMERA_TRACK_FOCUS_OBJECT   = 128,
    CF_CAMERA_RLV_MAX_DIST         = 256,
    CF_CAMERA_RLV_MIN_DIST         = 512,
    CF_CAMERA_SHOW_AVATAR          = 1024,
    CF_CAMERA_RESET_VIEW           = 2048,
    CF_CAMERA_RESET_VIEW_CHANGE_CAMERA = 4096
};

enum cf_camera_field
{
    CF_CAMERA_FIELD_FOCUS_OFFSET = 0,
    CF_CAMERA_FIELD_FOCUS_OFFSET_TARGET,
    CF_CAMERA_FIELD_FOCUS_GLOBAL,
    CF_CAMERA_FIELD_FOCUS_TARGET_GLOBAL,
    CF_CAMERA_FIELD_SMOOTHING_GLOBAL,
    CF_CAMERA_FIELD_SMOOTHING_AGENT,
    CF_CAMERA_FIELD_ANIMATION_CAMERA_START,
    CF_CAMERA_FIELD_ANIMATION_FOCUS_START,
    CF_CAMERA_FIELD_PAN_FOCUS_DIFF,
    CF_CAMERA_FIELD_RLV_REF_GLOBAL,
    CF_CAMERA_FIELD_ANIMATION_TIMER_START,
    CF_CAMERA_FIELD_FOCUS_OBJECT,
    CF_CAMERA_FIELD_SIT_CAMERA_REFERENCE,
    CF_CAMERA_FIELD_COLLIDE_PLANE,
    CF_CAMERA_FIELD_INIT_SIT_ROT,
    CF_CAMERA_FIELD_THIRD_PERSON_HEAD_OFFSET,
    CF_CAMERA_FIELD_VIRTUAL_POSITION,
    CF_CAMERA_FIELD_LAG,
    CF_CAMERA_FIELD_UP_VECTOR,
    CF_CAMERA_FIELD_SIT_CAMERA_POS,
    CF_CAMERA_FIELD_SIT_CAMERA_FOCUS,
    CF_CAMERA_FIELD_FOCUS_OBJECT_OFFSET,
    CF_CAMERA_FIELD_DRAW_DISTANCE,
    CF_CAMERA_FIELD_HUD_TARGET_ZOOM,
    CF_CAMERA_FIELD_HUD_CUR_ZOOM,
    CF_CAMERA_FIELD_ANIMATION_DURATION,
    CF_CAMERA_FIELD_FOV_ZOOM_FACTOR,
    CF_CAMERA_FIELD_CURRENT_FOV_ZOOM_FACTOR,
    CF_CAMERA_FIELD_CURRENT_DISTANCE,
    CF_CAMERA_FIELD_TARGET_DISTANCE,
    CF_CAMERA_FIELD_ZOOM_FRACTION,
    CF_CAMERA_FIELD_FOCUS_OBJECT_DIST,
    CF_CAMERA_FIELD_ORBIT_AROUND,
    CF_CAMERA_FIELD_ORBIT_OVER,
    CF_CAMERA_FIELD_ROLL_ANGLE,
    CF_CAMERA_FIELD_CAMERA_MODE,
    CF_CAMERA_FIELD_LAST_CAMERA_MODE,
    CF_CAMERA_FIELD_CAMERA_PRESET,
    CF_CAMERA_FIELD_FLAGS,
    CF_CAMERA_FIELD_FRAME_AGENT,
    CF_CAMERA_FIELD_VIEW,
    CF_CAMERA_FIELD_REAR_VIEW_OFFSETS,
    CF_CAMERA_FIELD_PICK,
    CF_CAMERA_FIELD_COUNT
};

typedef struct cf_camera_state
{
    uint32_t serial;
    uint32_t adopted_serial;
    uint64_t changed;
    double   camera_focus_offset[3];
    double   camera_focus_offset_target[3];
    double   focus_global[3];
    double   focus_target_global[3];
    double   camera_smoothing_last_position_global[3];
    double   camera_smoothing_last_position_agent[3];
    double   animation_camera_start_global[3];
    double   animation_focus_start_global[3];
    double   pan_focus_diff[3];
    double   rlv_ref_global[3];
    double   animation_timer_start;
    uint64_t focus_object;
    uint64_t sit_camera_reference_object;
    float    camera_collide_plane[4];
    float    init_sit_rot[4];
    float    third_person_head_offset[3];
    float    camera_virtual_position_agent[3];
    float    camera_lag[3];
    float    camera_up_vector[3];
    float    sit_camera_pos[3];
    float    sit_camera_focus[3];
    float    focus_object_offset[3];
    float    draw_distance;
    float    hud_target_zoom;
    float    hud_cur_zoom;
    float    animation_duration;
    float    camera_fov_zoom_factor;
    float    camera_current_fov_zoom_factor;
    float    current_camera_distance;
    float    target_camera_distance;
    float    camera_zoom_fraction;
    float    focus_object_dist;
    float    orbit_around_radians;
    float    orbit_over_angle;
    float    roll_angle;
    int32_t  camera_mode;
    int32_t  last_camera_mode;
    int32_t  camera_preset;
    uint32_t flags;
    float    frame_agent_origin[3];
    float    frame_agent_at[3];
    float    frame_agent_left[3];
    float    frame_agent_up[3];
    float    camera_origin[3];
    float    camera_at[3];
    float    camera_up[3];
    float    camera_view;
    float    camera_near;
    float    camera_far;
    uint32_t control_flags;
    uint32_t pick_serial;
    int32_t  pick_valid;
    uint32_t reserved1;                           /* 0 */
    uint64_t pick_object;
    float    camera_offset_rear_view[3];
    float    focus_offset_rear_view[3];
} cf_camera_state;

typedef struct cf_camera_pick_request
{
    int32_t  x, y;
    uint32_t mask;
    uint32_t request_id;
    float    camera_origin[3];
    float    camera_at[3];
    float    camera_up[3];
    float    camera_view;
    float    camera_near;
    float    reserved;                            /* 0 */
} cf_camera_pick_request;

typedef struct cf_camera_pick_result
{
    uint32_t request_id;
    int32_t  pick_type;
    int32_t  x, y;
    uint32_t mask;
    int32_t  reserved;                            /* 0 */
    uint64_t object_key;
    double   pos_global[3];
    float    object_offset[3];
    int32_t  reserved2;                           /* 0 */
} cf_camera_pick_result;

typedef struct cf_rect_select_header
{
    uint32_t serial;
    uint32_t object_count;
    uint32_t volume_count;
    uint32_t flags;
    float    agent_position[3];
    float    max_select_distance;
    float    fartouch_distance;
    float    draw_distance;
    float    camera_near;
    float    reserved[9];                         /* 0 */
} cf_rect_select_header;

#define CF_RECT_SELECT_LIMIT_DISTANCE    0x0001u
#define CF_RECT_SELECT_INCLUSIVE         0x0002u
#define CF_RECT_SELECT_OWNED_ONLY        0x0004u
#define CF_RECT_SELECT_MOVABLE_ONLY      0x0008u
#define CF_RECT_SELECT_COPYABLE_ONLY     0x0010u
#define CF_RECT_SELECT_INCLUDE_GROUP     0x0020u
#define CF_RECT_SELECT_RLV_ENABLED       0x0040u
#define CF_RECT_SELECT_RLV_BLOCKED       0x0080u
#define CF_RECT_SELECT_FARTOUCH          0x0100u

typedef struct cf_rect_select_object
{
    uint64_t key;
    uint32_t flags;
    int32_t  volume;
    float    position_agent[3];
    float    radius;
    float    world_position[3];
    float    reserved;                            /* 0 */
    float    transform[12];
} cf_rect_select_object;

#define CF_RECT_OBJECT_VOLUME            0x0001u
#define CF_RECT_OBJECT_ATTACHMENT        0x0002u
#define CF_RECT_OBJECT_SELECTED          0x0004u
#define CF_RECT_OBJECT_HIGHLIGHTED       0x0008u
#define CF_RECT_OBJECT_YOU_OWNER         0x0010u
#define CF_RECT_OBJECT_MOVE              0x0020u
#define CF_RECT_OBJECT_PERMANENT_ENFORCED 0x0040u
#define CF_RECT_OBJECT_COPY              0x0080u
#define CF_RECT_OBJECT_GROUP_OWNER       0x0100u
#define CF_RECT_OBJECT_RLV_CAN_EDIT      0x0200u

enum cf_camera_object_flags
{
    CF_CAMERA_OBJECT_DEAD          = 1,
    CF_CAMERA_OBJECT_MESH          = 2,
    CF_CAMERA_OBJECT_HAS_DRAWABLE  = 4,
    CF_CAMERA_OBJECT_ACTIVE        = 8,
    CF_CAMERA_OBJECT_AVATAR        = 16,
    CF_CAMERA_OBJECT_ATTACHMENT    = 32,
    CF_CAMERA_OBJECT_HUD_ATTACHMENT = 64,
    CF_CAMERA_OBJECT_YOU_OWN       = 128,
    CF_CAMERA_OBJECT_SELF_ATTACHMENT = 256,
    CF_CAMERA_OBJECT_CAMERA_DECOUPLED = 512
};

typedef struct cf_camera_object
{
    uint64_t key;
    uint64_t parent;
    uint64_t motion_key;
    double   position_global[3];      /* getPositionGlobal() */
    float    position_agent[3];       /* getPositionAgent() */
    float    render_position[3];
    float    render_rotation[4];
    float    scale[3];                /* getScale() */
    uint32_t flags;
    float    local_position[3];
    float    local_rotation[4];
    uint32_t reserved;                /* 0 */
} cf_camera_object;

enum cf_camera_world_flags
{
    CF_CAMERA_WORLD_DISCONNECTED        = 1,
    CF_CAMERA_WORLD_TELEPORT_DISPLAY    = 2,
    CF_CAMERA_WORLD_GODLIKE             = 4,
    CF_CAMERA_WORLD_AVATAR_VALID        = 8,
    CF_CAMERA_WORLD_AVATAR_HAS_DRAWABLE = 16,
    CF_CAMERA_WORLD_AVATAR_SITTING      = 32,
    CF_CAMERA_WORLD_AVATAR_IN_AIR       = 64,
    CF_CAMERA_WORLD_VISIBLE_IN_FIRST_PERSON = 128,
    CF_CAMERA_WORLD_HUD_SELECTION       = 256,
    CF_CAMERA_WORLD_BUILD_MODE          = 512,
    CF_CAMERA_WORLD_KEYBOARD_FOCUS      = 1024,
    CF_CAMERA_WORLD_MOUSE_STEER         = 2048,
    CF_CAMERA_WORLD_MOVEMENT_LOCKED     = 4096,
    CF_CAMERA_WORLD_CAN_MANAGE_ESTATE   = 8192,
    CF_CAMERA_WORLD_RLV_ENABLED         = 16384,
    CF_CAMERA_WORLD_RLV_SETCAM_UNLOCK   = 32768,
    CF_CAMERA_WORLD_RLV_DISTANCE_CLAMPED = 65536,
    CF_CAMERA_WORLD_RLV_CAN_MOUSELOOK   = 131072,
    CF_CAMERA_WORLD_RLV_CAN_STAND       = 262144,
    CF_CAMERA_WORLD_ROTATE_GRABBED      = 524288,
    CF_CAMERA_WORLD_RUNNING             = 1048576,
    CF_CAMERA_WORLD_ALWAYS_RUN          = 2097152,
    CF_CAMERA_WORLD_TEMP_RUN            = 4194304,
    CF_CAMERA_WORLD_RLV_AVATAR_DISTANCE_LIMITED = 8388608,
    CF_CAMERA_WORLD_RLV_ORIGIN_DISTANCE_LIMITED = 16777216,
    CF_CAMERA_WORLD_RLV_FOV_LIMITED     = 33554432,
    CF_CAMERA_WORLD_BASE_TOOL_IS_CAMERA = 67108864
};

typedef struct cf_camera_world
{
    uint32_t flags;
    int32_t  object_count;
    uint64_t agent_avatar;
    uint64_t avatar_parent;
    uint64_t last_pick_object;
    double   agent_origin_global[3];
    float    avatar_head_offset[3];
    float    avatar_head_from_root[3];
    float    avatar_hover_offset[3];
    float    avatar_pelvis_fixup;
    float    avatar_time_in_air;
    float    region_width;
    float    water_height;
    float    locked_draw_distance;
    float    memory_budget_factor;
    float    rlv_avatar_distance[2];
    float    rlv_origin_distance[2];
    float    rlv_fov[2];
    float    autopilot_yaw_rate;
    /* settings */
    uint32_t setting_flags;
    float    camera_position_smoothing;
    float    dynamic_camera_strength;
    float    zoom_time;
    float    camera_offset_scale;
    float    camera_offset_rear_view[3];
    float    focus_offset_rear_view[3];
    float    camera_offset_build[3];
    float    rlv_camera_offset[3];
    float    rlv_focus_offset[3];
    float    rlv_camera_offset_scale;
    int32_t  camera_preset_type;
    float    render_far_clip;
    float    hud_scale_factor;
    float    mouse_sensitivity;
    float    customize_turn_motion_duration;
    float    camera_angle;
    float    near_plane;
    uint32_t control_grabs;
    int32_t  double_tap_run_mode;
    float    double_tap_run_time;
    uint32_t reserved;                /* 0 */
} cf_camera_world;

enum cf_camera_setting_flags
{
    CF_CAMERA_SETTING_DISABLE_CONSTRAINTS   = 1,
    CF_CAMERA_SETTING_RESET_ON_MOVEMENT     = 2,
    CF_CAMERA_SETTING_FREEZE_TIME           = 4,
    CF_CAMERA_SETTING_HOVER_AFFECTS_CAMERA  = 8,
    CF_CAMERA_SETTING_NO_WHEEL_ZOOM         = 16,
    CF_CAMERA_SETTING_ENABLE_MOUSELOOK      = 32,
    CF_CAMERA_SETTING_TRACK_FOCUS_OBJECT    = 64,
    CF_CAMERA_SETTING_INVERT_MOUSE          = 128,
    CF_CAMERA_SETTING_VRAM_DRAW_DISTANCE    = 256,
    CF_CAMERA_SETTING_ENABLE_ALT_ZOOM       = 512
};

typedef struct cf_follow_cam_params
{
    uint64_t object;
    uint32_t active;
    uint32_t used;
    float    values[23];
    uint32_t reserved;                /* 0 */
} cf_follow_cam_params;


enum cf_motion_op
{
    CF_MOTION_START          = 1,
    CF_MOTION_STOP           = 2,
    CF_MOTION_STOP_IMMEDIATE = 3
};

typedef struct cf_motion_command
{
    uint64_t avatar_id;
    uint8_t  motion[16];
    double   time;
    int32_t  op;
    float    start_offset;
    uint64_t reserved;               /* 0 */
} cf_motion_command;

typedef struct cf_character_skeleton
{
    uint64_t avatar_id;
    uint32_t serial;
    int32_t  joint_count;
    float    body_size[3];
    float    pelvis_to_foot;
    float    hover;
    uint32_t reserved;
} cf_character_skeleton;

enum cf_character_joint_flags
{
    CF_CHARACTER_JOINT_POSITION_OVERRIDE = 1,   /* hasAttachmentPosOverride() */
    CF_CHARACTER_JOINT_SCALE_OVERRIDE    = 2    /* hasAttachmentScaleOverride() */
};

typedef struct cf_character_joint
{
    int32_t  joint_num;
    uint32_t flags;
    float    position[3];
    float    scale[3];               /* getScale() */
    float    default_position[3];
    float    reserved;
} cf_character_joint;

enum cf_character_state_flags
{
    CF_CHARACTER_VISIBLE      = 1,
    CF_CHARACTER_PAUSED       = 2,
    CF_CHARACTER_LOOK_AT      = 4,
    CF_CHARACTER_POINT_AT     = 8,
    CF_CHARACTER_SELF         = 16,
    CF_CHARACTER_IN_AIR       = 32,
    CF_CHARACTER_SITTING      = 64,
    CF_CHARACTER_AVATAR_PHYSICS = 128,
    CF_CHARACTER_FOOT_PLANE   = 256
};

typedef struct cf_character_state
{
    uint64_t avatar_id;
    uint32_t flags;
    int32_t  update_period;
    double   look_at_global[3];
    double   point_at_global[3];
    float    pixel_area;
    float    time_factor;
    float    ground_normal[3];
    float    ground_height;
    float    physics_lod_factor;
    uint32_t reserved;               /* 0 */
} cf_character_state;


enum cf_visual_param_type
{
    CF_VISUAL_PARAM_OTHER    = 0,
    CF_VISUAL_PARAM_DRIVER   = 1,
    CF_VISUAL_PARAM_MORPH    = 2,
    CF_VISUAL_PARAM_SKELETAL = 3
};

enum cf_visual_param_flags
{
    CF_VISUAL_PARAM_CROSS_WEARABLE = 1,
    CF_VISUAL_PARAM_ROOT           = 2
};

enum cf_visual_param_joint_flags
{
    CF_VISUAL_PARAM_JOINT_SCALE    = 1,
    CF_VISUAL_PARAM_JOINT_POSITION = 2
};

typedef struct cf_visual_params
{
    uint32_t serial;
    int32_t  param_count;
    int32_t  bone_count;
    uint32_t reserved;               /* 0 */
} cf_visual_params;

typedef struct cf_visual_param
{
    int32_t  id;
    int32_t  type;
    int32_t  group;
    uint32_t flags;
    char     name[64];
    float    min_weight;
    float    max_weight;
    float    default_weight;
    int32_t  sex;
    int32_t  driven_count;
    int32_t  morph_count;
    int32_t  volume_count;
    int32_t  joint_count;
} cf_visual_param;

typedef struct cf_visual_param_driven
{
    int32_t  id;
    int32_t  index;
    float    min1;
    float    max1;
    float    max2;
    float    min2;
} cf_visual_param_driven;

typedef struct cf_visual_param_morph
{
    int32_t  part;
    int32_t  morph;
} cf_visual_param_morph;

typedef struct cf_visual_param_joint
{
    int32_t  joint;
    uint32_t flags;
    float    scale[3];
    float    position[3];
} cf_visual_param_joint;

typedef struct cf_visual_param_weights
{
    uint64_t avatar_id;
    uint32_t table_serial;
    int32_t  sex;
    int32_t  param_count;
    int32_t  joint_count;
    uint64_t reserved;               /* 0 */
} cf_visual_param_weights;





enum cf_pixel_format
{
    CF_PIXEL_RGBA8 = 1,
    CF_PIXEL_BC1   = 2,
    CF_PIXEL_BC3   = 3
};

enum cf_texture_flags
{
    CF_TEXTURE_LINEAR     = 1,
    CF_TEXTURE_HAS_ALPHA  = 2,
    CF_TEXTURE_ALPHA_MASK = 4
};

typedef struct cf_texture
{
    uint8_t  uuid[16];
    int32_t  width;
    int32_t  height;
    int32_t  mip_count;
    int32_t  format;
    int32_t  components;
    int32_t  flags;
} cf_texture;


typedef struct cf_object_vertex
{
    float px, py, pz;
    float nx, ny, nz;
    float u, v;
} cf_object_vertex;

typedef struct cf_geometry_face
{
    int32_t vertex_offset;
    int32_t vertex_count;
    int32_t index_offset;
    int32_t index_count;
} cf_geometry_face;

enum cf_geometry_flags
{
    CF_GEOMETRY_RIGGED   = 1,
    CF_GEOMETRY_TANGENTS = 2
};

typedef struct cf_object_vertex_tangent
{
    float px, py, pz;
    float nx, ny, nz;
    float tx, ty, tz, tw;
    float u, v;
} cf_object_vertex_tangent;

typedef struct cf_geometry
{
    uint64_t key;
    int32_t  lod;
    int32_t  face_count;
    int32_t  vertex_count;
    int32_t  index_count;
    float    bounds_min[3];
    float    bounds_max[3];
    uint32_t flags;
    uint32_t reserved;
    uint64_t skin_key;
} cf_geometry;

typedef struct cf_vertex_weights
{
    uint16_t joints[4];
    float    weights[4];
} cf_vertex_weights;

typedef struct cf_skin
{
    uint64_t key;
    int32_t  joint_count;
    int32_t  reserved;
} cf_skin;

typedef struct cf_skin_joint
{
    int32_t joint;
    float   inverse_bind[16];
} cf_skin_joint;

typedef struct cf_object_instance
{
    uint32_t object_id;
    int32_t  face_count;
    uint64_t geometry_key;
    float    object_to_world[12];
    float    world_to_object[12];
    float    bounds_center[3];
    float    bounds_radius;
    uint32_t flags;
    uint32_t reserved;           /* 0 */
} cf_object_instance;

enum cf_object_flags
{
    CF_OBJECT_ACTIVE    = 1,
};

enum cf_face_flags
{
    CF_FACE_FULLBRIGHT  = 1,
    CF_FACE_ALPHA_BLEND = 2,
    CF_FACE_ALPHA_MASK  = 4,
    CF_FACE_HIDDEN      = 8,
    CF_FACE_EMISSIVE_MASK = 16,
    CF_FACE_PBR         = 32,
    CF_FACE_DOUBLE_SIDED = 64
};

typedef struct cf_texture_transform
{
    float m[4];
    float offset[2];
} cf_texture_transform;

typedef struct cf_object_face
{
    uint8_t  texture[16];
    uint8_t  normal_map[16];
    uint8_t  specular_map[16];
    float    color[4];
    float    specular[4];
    cf_texture_transform transforms[3];
    float    glow;
    float    glossiness;
    float    alpha_cutoff;
    uint32_t flags;
    uint8_t  emissive_map[16];
    cf_texture_transform emissive_transform;
    float    emissive[3];
    float    metallic;
    float    roughness;
    float    normal_rotation[3];
} cf_object_face;


enum cf_avatar_flags
{
    CF_AVATAR_SELF    = 1,
    CF_AVATAR_SITTING = 2,
    CF_AVATAR_CONTROL = 4,
    CF_AVATAR_CONTROL_WORN = 8
};

typedef struct cf_avatar
{
    uint32_t avatar_id;
    uint32_t flags;
    uint8_t  uuid[16];
    float    position[3];
    float    velocity[3];
    float    acceleration[3];
    float    angular_velocity[3];
    float    rotation[4];
    uint32_t seat_object_id;
    uint32_t reserved;           /* 0 */
    uint64_t seat_frame_key;
    char     name[64];
    uint64_t frame_key;
    float    frame_position[3];
    float    frame_rotation[4];
    uint32_t reserved2;          /* 0 */
} cf_avatar;

enum cf_joint_flags
{
    CF_JOINT_COLLISION_VOLUME = 1,
    CF_JOINT_EXTENDED         = 2
};

typedef struct cf_skeleton
{
    int32_t joint_count;
    int32_t attachment_count;
} cf_skeleton;

typedef struct cf_skeleton_joint
{
    char     name[32];
    int32_t  parent;
    uint32_t flags;
    float    position[3];
    float    rotation[4];
    float    scale[3];
    float    end[3];
} cf_skeleton_joint;

typedef struct cf_attachment_point
{
    char     name[32];
    int32_t  id;
    int32_t  joint;
    float    position[3];
    float    rotation[4];
} cf_attachment_point;


enum cf_bake
{
    CF_BAKE_HEAD = 0, CF_BAKE_UPPER, CF_BAKE_LOWER, CF_BAKE_EYES, CF_BAKE_SKIRT, CF_BAKE_HAIR,
    CF_BAKE_LEFT_ARM, CF_BAKE_LEFT_LEG, CF_BAKE_AUX1, CF_BAKE_AUX2, CF_BAKE_AUX3,
    CF_BAKE_COUNT
};

typedef struct cf_avatar_meshes
{
    int32_t part_count;
} cf_avatar_meshes;

typedef struct cf_avatar_mesh_part
{
    char    name[32];
    int32_t bake;
    int32_t attach_joint;
    int32_t skinned;
    float   position[3];
    float   rotation[4];
    float   scale[3];
    int32_t vertex_count;
    int32_t bone_count;
    int32_t lod_count;
    int32_t morph_count;
} cf_avatar_mesh_part;

typedef struct cf_avatar_skin
{
    uint16_t bone0;
    uint16_t bone1;
    float    weight1;
} cf_avatar_skin;

typedef struct cf_avatar_bone
{
    int32_t joint;
    float   bind_position[3];
} cf_avatar_bone;

typedef struct cf_avatar_lod
{
    float   min_pixel_area;
    int32_t index_count;
} cf_avatar_lod;

typedef struct cf_avatar_morph
{
    char    name[64];
    int32_t vertex_count;
} cf_avatar_morph;

typedef struct cf_avatar_morph_vertex
{
    uint32_t index;
    float    position[3];
    float    normal[3];
} cf_avatar_morph_vertex;

enum cf_appearance_flags
{
    CF_APPEARANCE_MALE  = 1,
    CF_APPEARANCE_SKIRT = 2,
    CF_APPEARANCE_HIDDEN_BAKES_SHIFT = 8
};

typedef struct cf_avatar_appearance
{
    uint32_t avatar_id;
    uint32_t flags;
    int32_t  joint_count;
    int32_t  part_count;
    float    hover;
    float    root_offset;
    uint8_t  bakes[CF_BAKE_COUNT][16];
} cf_avatar_appearance;

typedef struct cf_avatar_joint_pose
{
    float position[3];
    float scale[3];
} cf_avatar_joint_pose;


enum cf_animation_flags
{
    CF_ANIMATION_LOOP = 1
};

typedef struct cf_animation
{
    uint32_t key;
    uint8_t  uuid[16];
    float    duration;           /* seconds */
    float    loop_in;
    float    loop_out;
    float    ease_in;
    float    ease_out;
    uint32_t flags;
    int32_t  track_count;
} cf_animation;

typedef struct cf_animation_track
{
    int32_t joint;
    int32_t priority;
    int32_t rotation_count;
    int32_t position_count;
} cf_animation_track;

typedef struct cf_rotation_key
{
    float time;                  /* seconds */
    float rotation[4];
} cf_rotation_key;

typedef struct cf_position_key
{
    float time;
    float position[3];
} cf_position_key;


enum cf_occlusion_flags
{
    CF_OCCLUSION_DEPTH_CLAMP = 1
};

typedef struct cf_occlusion_query
{
    uint32_t id;
    uint32_t flags;
    float    center[3];
    float    half_size[3];
} cf_occlusion_query;

typedef struct cf_occlusion_result
{
    uint32_t id;
    uint32_t visible;
} cf_occlusion_result;

enum cf_motion_flags
{
    CF_MOTION_ADDITIVE = 1
};

typedef struct cf_avatar_motions
{
    uint32_t avatar_id;
    int32_t  motion_count;
    int32_t  joint_count;
    int32_t  morph_count;
} cf_avatar_motions;

typedef struct cf_avatar_motion
{
    uint32_t animation;
    uint8_t  uuid[16];
    float    time;
    float    weight;
    uint32_t flags;
} cf_avatar_motion;

typedef struct cf_avatar_joint_change
{
    int32_t joint;
    float   position[3];
    float   scale[3];
} cf_avatar_joint_change;

typedef struct cf_avatar_morph_change
{
    int32_t part;
    int32_t morph;
    float   weight;
} cf_avatar_morph_change;


enum cf_attachment_flags
{
    CF_ATTACHMENT_RIGGED  = 1,
    CF_ATTACHMENT_HUD     = 2,
    CF_ATTACHMENT_BATCHED = 4,
    CF_ATTACHMENT_HIDDEN  = 8
};

enum cf_batch_group_flags
{
    CF_BATCH_GROUP_STATIC = 1,
    CF_BATCH_GROUP_ATTACHMENT = 2,
    CF_BATCH_GROUP_ANIMATED = 4,
};

enum cf_batch_buffer_flags
{
    CF_BATCH_BUFFER_RIGGED = 1,
    CF_BATCH_BUFFER_FLEXI = 2,
};

enum cf_batch_draw_flags
{
    CF_BATCH_DRAW_VERTEX_ALPHA = 1,
    CF_BATCH_DRAW_LINEAR_COLOR = 2,
    CF_BATCH_DRAW_SHADOW_ONLY = 4,
    CF_BATCH_DRAW_NO_SHADOW = 8,
    CF_BATCH_DRAW_RIGGED = 16,
    CF_BATCH_DRAW_EMISSIVE = 64,
    CF_BATCH_DRAW_LEGACY_BUMP = 128,
};

enum cf_batch_glow_flags
{
    CF_BATCH_GLOW_RIGGED = 1,
    CF_BATCH_GLOW_PBR = 2,
};

typedef struct cf_batch_glow
{
    uint64_t buffer_id;
    uint64_t matrix_key;
    uint64_t texture_matrix_key;
    uint32_t range_index;
    uint32_t flags;
    uint32_t texture_count;
    float    emissive[3];
    cf_texture_transform emissive_transform;
} cf_batch_glow;

typedef struct cf_batch_vertex
{
    float   position[3];
    float   normal[3];
    float   tangent[4];
    uint8_t color[4];
    float   uv0[2];
    float   uv1[2];
    float   uv2[2];
    uint8_t emissive[4];
} cf_batch_vertex;

typedef struct cf_batch_range
{
    uint32_t index_start;
    uint32_t index_count;
    uint32_t vertex_start;
    uint32_t vertex_count;
} cf_batch_range;

typedef struct cf_object_key_entry
{
    uint32_t object_id;
    uint32_t reserved;           /* 0 */
    uint64_t object_key;
} cf_object_key_entry;           /* 16 bytes */

typedef struct cf_batch_pick
{
    uint32_t group_id;
    int32_t  count;
} cf_batch_pick;

enum cf_batch_pick_flags
{
    CF_BATCH_PICK_ATTACHMENT = 1,
    CF_BATCH_PICK_RIGGED = 2,
};

typedef struct cf_batch_pick_span
{
    uint64_t buffer_id;
    uint64_t object_key;
    uint32_t vertex_start;
    uint32_t vertex_count;
    int32_t  face;
    uint32_t flags;
} cf_batch_pick_span;

typedef struct cf_batch_buffer
{
    uint64_t id;
    int32_t  vertex_count;
    int32_t  index_count;
    int32_t  range_count;
    uint32_t flags;
} cf_batch_buffer;

typedef struct cf_batch_skins
{
    int32_t  skin_count;
    int32_t  palette_size;
} cf_batch_skins;

typedef struct cf_batch_skin
{
    uint64_t skin_key;
    uint32_t palette_base;
    uint32_t joint_count;
} cf_batch_skin;

typedef struct cf_batch_weights
{
    uint16_t joints[4];
    float    weights[4];
} cf_batch_weights;

#define CF_FLEXI_RINGS 9

typedef struct cf_batch_flexis
{
    int32_t  block_count;
    int32_t  palette_size;
} cf_batch_flexis;

typedef struct cf_batch_flexi
{
    uint64_t matrix_key;
    uint64_t object_key;
    uint32_t palette_base;
    uint32_t palette_count;
    int32_t  softness;
    float    gravity;
    float    air_friction;
    float    wind_sensitivity;
    float    tension;
    float    force[3];
    float    base[3];
    float    axis[3];
} cf_batch_flexi;

typedef struct cf_batch_group
{
    uint32_t group_id;
    int32_t  draw_count;
    uint32_t flags;
    int32_t  glow_count;
    uint64_t matrix_key;
    float    bounds_center[3];
    float    bounds_radius;
} cf_batch_group;

#define CF_BATCH_MAX_TEXTURES 16

typedef struct cf_batch_draw
{
    uint64_t       buffer_id;
    uint32_t       range_index;
    uint32_t       pass;
    uint64_t       matrix_key;
    uint64_t       texture_matrix_key;
    uint32_t       flags;
    uint32_t       reserved;
    cf_object_face face;
    uint32_t       texture_count;
    uint32_t       reserved2;
    uint8_t        texture_list[CF_BATCH_MAX_TEXTURES][16];
} cf_batch_draw;

enum cf_batch_matrix_kind
{
    CF_BATCH_MATRIX_MODEL = 0,
    CF_BATCH_MATRIX_TEXTURE = 1,
};

enum cf_batch_matrix_flags
{
    CF_BATCH_MATRIX_SPIN = 1,
};

typedef struct cf_batch_matrix
{
    uint64_t key;
    uint32_t kind;
    uint32_t flags;
    float    object_to_world[12];
    float    world_to_object[12];
    cf_texture_transform texture;
    float    velocity[3];
    float    acceleration[3];
    float    angular_velocity[3];
    uint32_t reserved2;          /* 0 */
} cf_batch_matrix;

typedef struct cf_camera
{
    float    position[3];
    float    forward[3];
    float    up[3];
    float    vertical_fov;
    float    near_clip;
    float    far_clip;
    int32_t  mode;
    float    velocity[3];
    float    angular_velocity[3];
} cf_camera;

typedef struct cf_hud
{
    int32_t  visible;
    float    zoom;
    float    view[16];
    float    projection[16];
    int32_t  point_count;
} cf_hud;

typedef struct cf_hud_point
{
    int32_t  id;
    float    position[3];
    float    rotation[4];
} cf_hud_point;

typedef struct cf_attachment
{
    uint32_t object_id;
    uint32_t avatar_id;
    int32_t  point;
    uint32_t flags;
    uint64_t geometry_key;
    int32_t  face_count;
    uint32_t bake_mask;
    float    position[3];
    float    rotation[4];
    float    scale[3];
    uint64_t frame_key;
    float    frame_position[3];
    float    frame_rotation[4];
    uint32_t reserved;
} cf_attachment;


typedef struct cf_terrain_mask
{
    uint64_t region_handle;
    int32_t  width;
    int32_t  height;
    int32_t  mip_count;
    int32_t  format;
} cf_terrain_mask;


typedef struct cf_terrain_vertex
{
    float px, py, pz;
    float nx, ny, nz;
    float u0, v0;
    float u1, v1;
} cf_terrain_vertex;

typedef struct cf_terrain_patch
{
    uint64_t region_handle;
    int32_t  patch_x;
    int32_t  patch_y;
    int32_t  patches_per_edge;
    int32_t  vertices_per_edge;  /* 17 */
    float    min_height;
    float    max_height;
} cf_terrain_patch;

enum cf_log_level
{
    CF_LOG_DEBUG = 0,
    CF_LOG_INFO  = 1,
    CF_LOG_WARN  = 2,
    CF_LOG_ERROR = 3,
    CF_LOG_NONE  = 4
};

typedef struct cf_event
{
    int32_t     type;
    int32_t     code;
    const char* text;
    const char* json;
    const void* data;
    int32_t     data_size;
    int32_t     reserved;
} cf_event;

typedef struct cf_config
{
    const char* data_dir;
    const char* channel;
    int32_t     version_major;
    int32_t     version_minor;
    int32_t     version_patch;
    int32_t     version_build;
    int32_t     log_level;
    int32_t     log_messages;
    const char* user_agent;
    int32_t     terrain_mask_texels_per_meter;
    int32_t     texture_format;
    int32_t     max_texture_size;
    const char* cache_dir;
    int32_t     cache_size_mb;
    const char* settings_overrides;
} cf_config;

typedef struct cf_login_params
{
    const char* login_uri;
    const char* first;
    const char* last;
    const char* password;
    const char* start;
    int32_t     agree_to_tos;
    int32_t     read_critical;
    const char* mfa_token;
    const char* mfa_hash;
} cf_login_params;


CF_API int32_t CF_CALL cf_api_version(void);

CF_API const char* CF_CALL cf_build_info(void);

CF_API int32_t CF_CALL cf_init(const cf_config* config);

CF_API int32_t CF_CALL cf_login(const cf_login_params* params);

CF_API int32_t CF_CALL cf_logout(void);

CF_API int32_t CF_CALL cf_poll_event(cf_event* out);

CF_API int32_t CF_CALL cf_get_state(void);

CF_API void CF_CALL cf_set_camera(float x, float y, float z,
                                  float forward_x, float forward_y, float forward_z,
                                  float up_x, float up_y, float up_z,
                                  float vertical_fov_degrees);

CF_API void CF_CALL cf_set_camera_control(int32_t renderer);

CF_API void CF_CALL cf_set_camera_state(const cf_camera_state* state);

CF_API void CF_CALL cf_camera_pick(const cf_camera_pick_request* request);

CF_API void CF_CALL cf_set_animation_control(int32_t renderer);

CF_API void CF_CALL cf_request_animation_asset(const uint8_t uuid[16]);

CF_API void CF_CALL cf_set_draw_distance(float metres);

CF_API void CF_CALL cf_settings_claim(const char* const* names, int32_t count);

typedef enum cf_sky_draw_kind
{
    CF_SKY_DRAW_DOME  = 0,
    CF_SKY_DRAW_STARS = 1,
    CF_SKY_DRAW_SUN   = 2,
    CF_SKY_DRAW_MOON  = 3,
    CF_SKY_DRAW_GLOBALS = 4,
    CF_SKY_DRAW_WATER = 5
} cf_sky_draw_kind;

typedef struct cf_sky_value
{
    const char* name;
    float       v[16];
    int32_t     count;
} cf_sky_value;

typedef struct cf_sky_texture_bind
{
    const char* name;
    uint8_t     texture_id[16];
} cf_sky_texture_bind;

typedef struct cf_sky_draw
{
    const char*                program;
    int32_t                    kind;
    float                      modelview[16];
    const cf_sky_value*        values;
    int32_t                    value_count;
    const cf_sky_texture_bind* textures;
    int32_t                    texture_count;
    float                      quad[12];
    int32_t                    vertex_count;
} cf_sky_draw;

typedef struct cf_sky_mesh
{
    uint32_t        version;
    const float*    positions;
    const float*    texcoords;
    const uint8_t*  colors;
    int32_t         vertex_count;
    const uint16_t* indices;
    int32_t         index_count;
} cf_sky_mesh;

typedef struct cf_local_light
{
    float   center[3];
    float   size;
    float   color[3];
    float   falloff;
    int32_t spot;
    float   origin[3];
    float   forward[3];
    float   up[3];
    float   fov;
    float   aspect;         /* width / height */
    float   near_clip;
    float   far_clip;
    float   focus;
    float   ambiance;
    uint8_t texture_id[16];
    int32_t shadow_index;
    float   shadow_fade;
} cf_local_light;

typedef struct cf_hw_light
{
    float   position[3];
    float   direction[3];
    float   diffuse[3];
    float   attenuation[4];
    float   size;
    float   falloff;
} cf_hw_light;

typedef struct cf_water_patch
{
    float   center[3];
    float   size[2];
    int32_t edge;
    int32_t region;
    int32_t first_vertex;
    int32_t vertex_count;
    int32_t first_index;
    int32_t index_count;
} cf_water_patch;

enum cf_hover_text_shape_flags
{
    CF_HOVER_TEXT_SHAPE_VOLUME = 1,
    CF_HOVER_TEXT_SHAPE_SCULPT = 2
};
enum cf_hover_text_flags
{
    CF_HOVER_TEXT_HUD    = 1,
    CF_HOVER_TEXT_HIDDEN = 2
};

typedef struct cf_hover_text_header
{
    int32_t count;
    float   fade_distance;
    float   fade_range;
    float   max_draw_distance;
} cf_hover_text_header;

typedef struct cf_hover_text
{
    uint32_t id;
    uint32_t flags;
    uint64_t motion_key;
    float    position[3];
    float    local_position[3];
    float    color[4];
    float    radius;
    int32_t  text_bytes;
    uint64_t object_key;
    float    object_position[3];
    float    object_rotation[4];
    float    object_local_position[3];
    float    object_local_rotation[4];
    float    object_scale[3];
    uint32_t shape_flags;
    uint8_t  profile_curve;
    uint8_t  path_curve;
    uint8_t  shape_reserved[2];
    float    profile_begin, profile_end, profile_hollow;
    float    path_begin, path_end;
    float    path_scale[2], path_shear[2];
    float    path_twist_begin, path_twist_end, path_radius_offset;
    float    path_taper[2];
    float    path_revolutions, path_skew;
    uint32_t reserved2;         /* 0 */
} cf_hover_text;

typedef struct cf_eep_water
{
    float   fog_color[3];
    float   fog_density;
    float   fog_mod;
    float   normal_scale[3];
    float   wave1_dir[2];
    float   wave2_dir[2];
    float   fresnel_scale;
    float   fresnel_offset;
    float   scale_above;
    float   scale_below;
    float   blur_multiplier;
    int32_t valid;
} cf_eep_water;

typedef struct cf_sky_frame
{
    uint32_t           serial;
    const cf_sky_draw* draws;
    int32_t            draw_count;
    const cf_sky_mesh* dome;
    int32_t            dome_count;
    cf_sky_mesh        stars;
    float              light_dir[3];
    float              sun_dir[3];
    float              moon_dir[3];
    int32_t            sun_up;
    int32_t            moon_up;
    float              light_color[3];
    float              camera_origin[3];
    const cf_local_light* lights;
    int32_t            light_count;
    int32_t            classic_mode;
    int32_t            forward_classic_mode;
    cf_hw_light        hw_lights[8];
    cf_sky_mesh           water;
    const cf_water_patch* water_patches;
    int32_t               water_patch_count;
    float                 water_height;
    int32_t               camera_under_water;
    int32_t               transparent_water;
    cf_eep_water          eep_water;
} cf_sky_frame;

CF_API int32_t CF_CALL cf_sky_get_frame(cf_sky_frame* out, uint32_t have_serial);

CF_API int32_t CF_CALL cf_light_func_table(float* out, int32_t capacity, int32_t* width, int32_t* height);

#define CF_MAX_REFLECTION_PROBES 256
#define CF_IRRADIANCE_MAP_RESOLUTION 16

typedef struct cf_reflection_probe
{
    uint32_t id;
    int32_t  cube_index;
    int32_t  is_default;
    float    origin[3];
    float    radius;
    float    near_clip;
    int32_t  is_box;
    float    box_center[3];
    float    box_rotation[4];
    float    box_half_size[3];
    int32_t  priority;
    int32_t  dynamic;
    int32_t  realtime;
    uint32_t render_serial;
    int32_t  complete;
} cf_reflection_probe;

typedef struct cf_reflection_probe_data
{
    float   modelview[16];
    float   ref_box[CF_MAX_REFLECTION_PROBES][16];
    float   ref_sphere[CF_MAX_REFLECTION_PROBES][4];
    float   ref_params[CF_MAX_REFLECTION_PROBES][4];
    int32_t ref_index[CF_MAX_REFLECTION_PROBES][4];
    int32_t ref_neighbor[4096];
    int32_t ref_bucket[256][4];
    int32_t refmap_count;
    float   max_probe_lod;
    int32_t pad[2];
} cf_reflection_probe_data;

typedef struct cf_probe_frame
{
    uint32_t serial;
    int32_t  enabled;
    int32_t  probe_resolution;
    int32_t  cube_count;
    const cf_reflection_probe* probes;
    int32_t  probe_count;
    const cf_reflection_probe_data* data;
} cf_probe_frame;

CF_API int32_t CF_CALL cf_probe_get_frame(cf_probe_frame* out, uint32_t have_serial);

typedef struct cf_rlv_overlay
{
    uint8_t  texture[16];
    float    color[3];
    float    alpha;
} cf_rlv_overlay;

typedef struct cf_rlv_overlay_frame
{
    uint32_t serial;
    const cf_rlv_overlay* overlays;
    int32_t  overlay_count;
} cf_rlv_overlay_frame;

CF_API int32_t CF_CALL cf_rlv_overlay_get_frame(cf_rlv_overlay_frame* out, uint32_t have_serial);

CF_API int32_t CF_CALL cf_rlv_login_hold(void);
typedef struct cf_memory_stats
{
    uint64_t process_private_bytes;
    uint64_t process_working_set;
    uint64_t heap_committed;
    uint64_t heap_allocated;
    uint64_t gpu_local_bytes;
    uint64_t gpu_nonlocal_bytes;
    uint64_t volume_geometry_bytes;
    uint64_t volume_octree_bytes;
    uint64_t vertex_buffer_bytes;
    uint64_t formatted_image_bytes;
    uint64_t texture_emitted_bytes;
    uint32_t serial;
    int32_t  vertex_buffer_count;
    int32_t  volume_count;
    int32_t  volume_face_count;
    int32_t  raw_image_count;
    int32_t  texture_entries;
    int32_t  object_count;           /* gObjectList */
    int32_t  avatar_count;
    int32_t  region_count;
    int32_t  pad;
} cf_memory_stats;

CF_API int32_t CF_CALL cf_memory_get_stats(cf_memory_stats* out);


CF_API void CF_CALL cf_debug_dump_attachments(void);

CF_API void CF_CALL cf_set_occlusion_results(const cf_occlusion_result* results, int32_t count);
CF_API void CF_CALL cf_set_occluded_objects(const uint32_t* object_ids, int32_t count);

CF_API void CF_CALL cf_ui_input(const char* json);

CF_API void CF_CALL cf_shutdown(void);


enum cf_particle_source_kind
{
    CF_PARTICLE_SOURCE_SCRIPT = 0,
    CF_PARTICLE_SOURCE_SPIRAL = 1,
    CF_PARTICLE_SOURCE_BEAM   = 2,
    CF_PARTICLE_SOURCE_CHAT   = 3
};

enum cf_particle_source_flags
{
    CF_PARTICLE_SOURCE_RUNS          = 1,
    CF_PARTICLE_SOURCE_HUD           = 2,
    CF_PARTICLE_SOURCE_RESTART       = 4,
    CF_PARTICLE_SOURCE_HAS_OBJECT    = 8,
    CF_PARTICLE_SOURCE_HAS_TARGET    = 16,
    CF_PARTICLE_SOURCE_TARGET_OBJECT = 32
};

enum cf_particle_frame_kind
{
    CF_PARTICLE_FRAME_NONE       = 0,
    CF_PARTICLE_FRAME_LINKSET    = 1,
    CF_PARTICLE_FRAME_ATTACHMENT = 2,
    CF_PARTICLE_FRAME_AVATAR     = 3,
    CF_PARTICLE_FRAME_JOINT      = 4
};

typedef struct cf_particle_frame
{
    uint64_t key;
    uint32_t kind;
    int32_t  joint;
    float    position[3];
    float    rotation[4];
    float    offset_position[3];
    float    offset_rotation[4];
} cf_particle_frame;

typedef struct cf_particle_source
{
    uint32_t id;
    uint32_t kind;
    uint32_t flags;
    uint32_t data_serial;
    cf_particle_frame source;
    cf_particle_frame target;

    uint32_t sys_flags;
    uint32_t pattern;
    float    inner_angle;
    float    outer_angle;
    float    angular_velocity[3];
    float    burst_rate;
    uint32_t burst_part_count;
    float    burst_radius;
    float    burst_speed_min;
    float    burst_speed_max;
    float    max_age;
    float    start_age;
    float    part_accel[3];
    uint32_t part_flags;
    float    part_max_age;
    float    start_color[4];
    float    end_color[4];
    float    start_scale[2];
    float    end_scale[2];
    float    start_glow;
    float    end_glow;
    uint32_t blend_func_source;
    uint32_t blend_func_dest;
    float    color[4];
    char     texture[64];
} cf_particle_source;

typedef struct cf_particle_source_removed
{
    uint32_t id;
    uint32_t kill;
} cf_particle_source_removed;

typedef struct cf_particle_cleared_region
{
    float    min[2];
    float    max[2];
} cf_particle_cleared_region;

enum cf_particle_render_flags
{
    CF_PARTICLE_RENDER_WORLD = 1,
    CF_PARTICLE_RENDER_HUD   = 2
};

typedef struct cf_particle_sources
{
    int32_t  count;
    int32_t  cleared_count;
    int32_t  max_particles;
    uint32_t render_flags;
    float    shift[3];
    float    wind_region_width;
} cf_particle_sources;

typedef struct cf_particle_wind
{
    uint64_t handle;
    float    origin[3];
    float    width;
    float    velocity_x[256];
    float    velocity_y[256];
} cf_particle_wind;

typedef struct cf_origin_shift
{
    uint64_t agent_region;
    float    shift[3];
    int32_t  teleport;
} cf_origin_shift;


enum cf_sound_voice_flags
{
    CF_SOUND_VOICE_LOOP     = 1,
    CF_SOUND_VOICE_RELATIVE = 2
};

enum cf_sounds_flags
{
    CF_SOUNDS_LISTENER_CAMERA = 1
};

typedef struct cf_sound_buffer
{
    uint32_t id;
    uint32_t channels;
    uint32_t sample_rate;
    uint32_t frames;
} cf_sound_buffer;

typedef struct cf_sound_voice
{
    uint32_t voice;
    uint32_t buffer;
    uint32_t serial;
    uint32_t flags;
    float    gain;
    float    offset;
    float    position[3];
    float    velocity[3];
    uint32_t type;
    uint32_t reserved;              /* 0 */
} cf_sound_voice;

typedef struct cf_sounds
{
    float    listener_position[3];
    float    listener_velocity[3];
    float    listener_at[3];
    float    listener_up[3];
    float    gain;
    float    rolloff;
    float    doppler;
    uint32_t flags;
    int32_t  count;
    uint32_t reserved;              /* 0 */
} cf_sounds;


enum cf_voice_status_type
{
    CF_VOICE_STATUS_LOGIN_RETRY          = 0,
    CF_VOICE_STATUS_LOGGED_IN            = 1,
    CF_VOICE_STATUS_JOINING              = 2,
    CF_VOICE_STATUS_JOINED               = 3,
    CF_VOICE_STATUS_LEFT_CHANNEL         = 4,
    CF_VOICE_STATUS_VOICE_DISABLED       = 5,
    CF_VOICE_STATUS_VOICE_ENABLED        = 6,
    CF_VOICE_STATUS_ERROR_CHANNEL_FULL   = 8,
    CF_VOICE_STATUS_ERROR_CHANNEL_LOCKED = 9,
    CF_VOICE_STATUS_ERROR_NOT_AVAILABLE  = 10,
    CF_VOICE_STATUS_ERROR_UNKNOWN        = 11
};

enum cf_voice_channel_kind
{
    CF_VOICE_CHANNEL_NONE    = 0,
    CF_VOICE_CHANNEL_SPATIAL = 1,
    CF_VOICE_CHANNEL_P2P     = 2,
    CF_VOICE_CHANNEL_GROUP   = 3,
    CF_VOICE_CHANNEL_ADHOC   = 4
};

enum cf_voice_command_op
{
    CF_VOICE_CMD_ENABLE          = 1,
    CF_VOICE_CMD_PTT             = 2,
    CF_VOICE_CMD_PTT_TOGGLE      = 3,
    CF_VOICE_CMD_OPEN_MIC        = 4,
    CF_VOICE_CMD_MUTE_MIC        = 5,
    CF_VOICE_CMD_USER_VOLUME     = 6,
    CF_VOICE_CMD_USER_MUTE       = 7,
    CF_VOICE_CMD_CAPTURE_DEVICE  = 8,
    CF_VOICE_CMD_RENDER_DEVICE   = 9,
    CF_VOICE_CMD_MIC_GAIN        = 10,
    CF_VOICE_CMD_SPEAKER_VOLUME  = 11,
    CF_VOICE_CMD_TUNING          = 12,
    CF_VOICE_CMD_REFRESH_DEVICES = 13
};

typedef struct cf_voice_cmd
{
    int32_t     op;
    float       value;
    uint8_t     id[16];
    const char* text;
} cf_voice_cmd;

typedef struct cf_voice_status
{
    int32_t status;
    int32_t channel;
    int32_t proximal;
    int32_t reserved;               /* 0 */
} cf_voice_status;                  /* 16 bytes */

enum cf_voice_state_flags
{
    CF_VOICE_ENABLED     = 1,
    CF_VOICE_CONNECTED   = 2,
    CF_VOICE_IN_SPATIAL  = 4,
    CF_VOICE_PTT_MODE    = 8,
    CF_VOICE_PTT_TOGGLE  = 16,
    CF_VOICE_PTT_ON      = 32,
    CF_VOICE_MIC_OPEN    = 64,
    CF_VOICE_SPEAKING    = 128,
    CF_VOICE_TUNING      = 256,
    CF_VOICE_CAN_SPEAK   = 512
};

enum cf_voice_participant_flags
{
    CF_VOICE_PARTICIPANT_SPEAKING        = 1,
    CF_VOICE_PARTICIPANT_MUTED           = 2,
    CF_VOICE_PARTICIPANT_MODERATOR_MUTED = 4,
    CF_VOICE_PARTICIPANT_SELF            = 8,
    CF_VOICE_PARTICIPANT_SHOW_INDICATOR  = 16,
    CF_VOICE_PARTICIPANT_SHOW_DOT        = 32
};

typedef struct cf_voice_participant
{
    uint8_t  avatar_id[16];
    uint32_t flags;
    float    power;
    float    volume;
    uint32_t reserved;              /* 0 */
} cf_voice_participant;

typedef struct cf_voice_state
{
    uint32_t serial;
    uint32_t flags;
    int32_t  channel;
    int32_t  status;
    float    power;
    float    tuning_level;
    float    mic_gain;
    float    speaker_volume;
    int32_t  count;
    uint32_t reserved;              /* 0 */
} cf_voice_state;

CF_API int32_t CF_CALL cf_voice_command(const cf_voice_cmd* command);

CF_API int32_t CF_CALL cf_voice_get_state(cf_voice_state* out, cf_voice_participant* participants, int32_t capacity,
                                          uint32_t have_serial);



CF_API void    CF_CALL cf_msg_subscribe(const char* message_name);

CF_API int32_t CF_CALL cf_msg_poll(char* buffer, int32_t capacity);

CF_API void    CF_CALL cf_msg_send(const char* json);

CF_API int32_t CF_CALL cf_agent_snapshot(char* buffer, int32_t capacity, uint32_t have_serial, uint32_t* serial);

CF_API void    CF_CALL cf_teleport_op(const char* json);

CF_API void    CF_CALL cf_request_ui_sound(const char* uuid);

CF_API int32_t CF_CALL cf_teleport_poll_request(char* buffer, int32_t capacity);

CF_API void    CF_CALL cf_teleport_publish_status(const char* json);

CF_API int32_t CF_CALL cf_media_poll(char* buffer, int32_t capacity);
CF_API void    CF_CALL cf_media_op(const char* json);
CF_API int32_t CF_CALL cf_media_snapshot(char* buffer, int32_t capacity, uint32_t have_serial, uint32_t* serial);


#ifdef __cplusplus
}
#endif

#endif
