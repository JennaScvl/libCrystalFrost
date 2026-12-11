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

/* Bumped whenever the C API changes incompatibly. */
#define CF_API_VERSION 74

/* ---- Return codes ------------------------------------------------------ */
enum cf_result
{
    CF_OK                  =  0,
    CF_ERR_NOT_INITIALIZED = -1,  /* cf_init() not called or failed       */
    CF_ERR_ALREADY         = -2,  /* already initialized / already doing it */
    CF_ERR_BAD_ARGS        = -3,  /* missing or invalid argument            */
    CF_ERR_BUSY            = -4,  /* not valid in the current session state */
    CF_ERR_SHUT_DOWN       = -5,  /* cf_shutdown() was called               */
    CF_ERR_INIT_FAILED     = -6   /* see the CF_EVENT_FATAL event for why   */
};

/* ---- Session states (CF_EVENT_STATE code, cf_get_state()) -------------- */
enum cf_state
{
    CF_STATE_IDLE               = 0,
    CF_STATE_LOGGING_IN         = 1,
    CF_STATE_REQUESTING_CAPS    = 2,
    CF_STATE_CONNECTING_REGION  = 3,
    CF_STATE_CONNECTED          = 4,
    CF_STATE_LOGGING_OUT        = 5
};

/* ---- Events ------------------------------------------------------------ */
enum cf_event_type
{
    CF_EVENT_NONE             = 0,
    CF_EVENT_LOG              = 1,  /* code = log level, text = message                  */
    CF_EVENT_STATE            = 2,  /* code = new cf_state, text = state name            */
    CF_EVENT_LOGIN_FAILED     = 3,  /* text = message, json = {reason, message, ...}      */
    CF_EVENT_LOGIN_SUCCEEDED  = 4,  /* json = agent/region details                        */
    CF_EVENT_CAPS             = 5,  /* json = {capability name: url}                      */
    CF_EVENT_REGION_HANDSHAKE = 6,  /* text = region name, json = region info             */
    CF_EVENT_REGION_CONNECTED = 7,  /* json = {position, look_at, region_handle}          */
    CF_EVENT_EVENT_QUEUE      = 8,  /* text = message name, json = message body           */
    CF_EVENT_MESSAGE          = 9,  /* text = inbound UDP message name (if log_messages)  */
    CF_EVENT_DISCONNECTED     = 10, /* text = reason                                      */
    CF_EVENT_LOGGED_OUT       = 11, /* clean logout finished                              */
    CF_EVENT_FATAL            = 12, /* text = error; the library is unusable afterwards   */
    CF_EVENT_REGION_ADDED     = 13, /* json = {handle, size, offset[3], is_agent, ...}     */
    CF_EVENT_REGION_REMOVED   = 14, /* json = {handle}                                     */
    CF_EVENT_TERRAIN_PATCH    = 15, /* data = cf_terrain_patch + vertices (binary)         */
    CF_EVENT_TEXTURE          = 16, /* text = texture key, data = cf_texture + mip chain (binary) */
    CF_EVENT_TERRAIN_MASK     = 17, /* data = cf_terrain_mask + mip chain (binary)         */
    CF_EVENT_TERRAIN_MATERIALS = 18,/* json = {handle, mode, layers[4]} (see below)          */
    CF_EVENT_GEOMETRY         = 19, /* data = cf_geometry + faces + vertices + indices     */
    CF_EVENT_GEOMETRY_RELEASED = 20,/* data = uint64_t geometry key, no longer used         */
    CF_EVENT_OBJECTS_UPDATED  = 21, /* data = int32_t count + count x (cf_object_instance
                                       + face_count x cf_object_face), variable length    */
    CF_EVENT_OBJECTS_REMOVED  = 22, /* data = int32_t count + count x uint32_t object_id   */
    CF_EVENT_TEXTURE_RELEASED = 23, /* text = texture key no longer used by any object    */
    CF_EVENT_AVATARS_UPDATED  = 24, /* data = int32_t count + count x cf_avatar             */
    CF_EVENT_AVATARS_REMOVED  = 25, /* data = int32_t count + count x uint32_t avatar_id    */
    CF_EVENT_AVATAR_SKELETON  = 26, /* data = cf_skeleton + joints + attachment points;
                                       sent once per login, before any avatar           */
    CF_EVENT_AVATAR_MESHES    = 27, /* data = cf_avatar_meshes + parts (see below);
                                       sent once per login, after the skeleton          */
    CF_EVENT_AVATAR_APPEARANCE = 28,/* data = cf_avatar_appearance + joints + weights    */
    CF_EVENT_SKIN             = 29, /* data = cf_skin + joint_count x cf_skin_joint;
                                       sent before the first rigged geometry using it   */
    CF_EVENT_ATTACHMENTS_UPDATED = 30, /* data = int32_t count + count x (cf_attachment
                                       + face_count x cf_object_face), variable length    */
    CF_EVENT_ATTACHMENTS_REMOVED = 31, /* data = int32_t count + count x uint32_t object_id */
    CF_EVENT_ANIMATION        = 32, /* data = cf_animation + tracks (see Animation);
                                       sent once per animation, before the first
                                       CF_EVENT_AVATAR_MOTIONS that plays it            */
    CF_EVENT_AVATAR_MOTIONS   = 33, /* data = cf_avatar_motions + motions + joints +
                                       morphs (see Animation); per avatar, when its
                                       motion state changed                              */
    CF_EVENT_OCCLUSION_QUERIES = 34,/* data = int32_t count + count x cf_occlusion_query
                                       (see Occlusion); boxes to test this frame          */
    CF_EVENT_UI_VIEW          = 35, /* text = view id, json = the view's snapshot (see UI)  */
    CF_EVENT_UI_VIEW_CLOSED   = 36, /* text = view id; the view no longer exists           */
    CF_EVENT_UI_DRAW          = 37, /* data = the UI's draw list for this frame, json = the
                                       UI's input state (see UI)                          */
    CF_EVENT_HUD              = 38, /* data = cf_hud + point_count x cf_hud_point (see HUD),
                                       when it changes                                    */
    CF_EVENT_CAMERA           = 39, /* data = cf_camera, when it changes (see Camera)     */
    CF_EVENT_BATCH_BUFFER     = 40, /* data = cf_batch_buffer + vertices + indices + ranges
                                       (see Batched geometry)                             */
    CF_EVENT_BATCH_BUFFERS_RELEASED = 41, /* data = int32_t count + count x uint64_t buffer id */
    CF_EVENT_BATCH_GROUP      = 42, /* data = cf_batch_group + draw_count x cf_batch_draw    */
    CF_EVENT_BATCH_GROUPS_RELEASED = 43, /* data = int32_t count + count x uint32_t group id  */
    CF_EVENT_BATCH_MATRICES   = 44, /* data = int32_t count + count x cf_batch_matrix        */
    CF_EVENT_BATCH_VISIBLE    = 45, /* data = int32_t count + count x uint32_t group id     */
    CF_EVENT_SETTING_CHANGED  = 46, /* text = a claimed setting's name, json = {value}
                                       (see cf_settings_claim)                          */
    CF_EVENT_FRAME            = 47, /* data = cf_frame: the library frame whose records
                                       follow (see Motion)                              */
    CF_EVENT_OBJECT_MOTION    = 48, /* data = int32_t count + count x cf_object_motion
                                       (see Render-clock motion)                        */
    CF_EVENT_AVATAR_ROOTS     = 49, /* data = int32_t count + count x cf_avatar_root    */
    CF_EVENT_MOTION_REGIONS   = 50, /* data = cf_motion_regions + count x cf_motion_region */
    CF_EVENT_LAND_HEIGHTS     = 51, /* data = cf_land_heights + pitch * pitch float heights */
    CF_EVENT_CAMERA_STATE     = 52, /* data = cf_camera_state: library code changed the camera
                                       (see Renderer camera)                            */
    CF_EVENT_CAMERA_WORLD     = 53, /* data = cf_camera_world + object_count x
                                       cf_camera_object (see Renderer camera)           */
    CF_EVENT_FOLLOW_CAM       = 54, /* data = cf_follow_cam_params (a scripted follow cam
                                       changed or ended)                                */
    CF_EVENT_KEY_BINDINGS     = 55, /* json = the key bindings per mode (see Renderer camera) */
    CF_EVENT_ANIMATION_ASSET  = 56, /* text = animation UUID; data = the raw .anim asset bytes,
                                       or code 1 and no data: it failed (see Renderer animation) */
    CF_EVENT_MOTION_COMMANDS  = 57, /* data = int32_t count + count x cf_motion_command;
                                       at most one per library frame                   */
    CF_EVENT_CHARACTER_SKELETON = 58, /* data = cf_character_skeleton + joint_count x
                                       cf_character_joint                              */
    CF_EVENT_CHARACTER_STATE  = 59, /* data = int32_t count + count x cf_character_state */
    CF_EVENT_VISUAL_PARAMS    = 60, /* data = cf_visual_params + param_count records (see
                                       Renderer visual parameters)                     */
    CF_EVENT_VISUAL_PARAM_WEIGHTS = 61, /* data = cf_visual_param_weights + weights + joints
                                       (see Renderer visual parameters)                */
    CF_EVENT_LIBRARY_TIMING   = 62, /* text = once a second, where the library frame's time went:
                                       "frames N (R/s) | frame avg A max M | <phase> avg/max ..."
                                       (ms per library frame, busiest phase first)     */
    CF_EVENT_NOTIFICATION     = 63, /* text = notification id; code 0: show (or update) its window,
                                       json = its description; code 1: the window goes away
                                       (see Notification windows)                       */
    CF_EVENT_OPEN_URL         = 64, /* text = a URL; code 0: open it in the system's web browser
                                       (the user has agreed); code 1: show it in the renderer's
                                       built-in web window (LLFloaterWebContent)         */
    CF_EVENT_FLASH_WINDOW     = 65, /* code = milliseconds: flash the window's taskbar button
                                       (FSFlashOnScriptDialog)                          */
    CF_EVENT_UI_MODEL         = 66, /* text = a UI model channel ("chat", "contacts", "profile", ...),
                                       json = a message on it, always with "kind"
                                       (see UI model windows)                           */
    CF_EVENT_QUIT             = 67, /* the viewer quits (Firestorm's LLAppViewer::requestQuit(): File.Quit,
                                       ConfirmQuit, QuitAfterSecondsOfAFK, the "user_quit" UI op): the
                                       logout, if any, is over. The host exits the process. */
    CF_EVENT_PARTICLE_SOURCES = 68, /* data = cf_particle_sources + count x cf_particle_source +
                                       cleared_count x cf_particle_cleared_region (see Particles) */
    CF_EVENT_PARTICLE_SOURCES_REMOVED = 69, /* data = int32_t count + count x cf_particle_source_removed */
    CF_EVENT_PARTICLE_WIND    = 70, /* data = cf_particle_wind: a region's wind (see Particles) */
    CF_EVENT_ORIGIN_SHIFT     = 71, /* data = cf_origin_shift: the agent moved into another region (a
                                       teleport or a region crossing); see Origin shift */
    CF_EVENT_SOUND_BUFFER     = 72, /* text = sound asset UUID, data = cf_sound_buffer + frames x channels
                                       int16 samples: a decoded sound (see Sounds)              */
    CF_EVENT_SOUND_BUFFER_RELEASED = 73, /* data = uint32_t buffer id: no voice plays it any more */
    CF_EVENT_SOUNDS           = 74, /* data = cf_sounds + count x cf_sound_voice: the listener and the
                                       voices that play, when they changed (see Sounds)          */
    CF_EVENT_AVATAR_NAME_TAG  = 75, /* code = avatar id (cf_avatar.avatar_id), json = its name tag, when it
                                       changed: Firestorm's lines (LLVOAvatar::idleUpdateNameTagText)
                                       {"lines":[{"text","color":[r,g,b,a],"small"}], "serial" (+1 per
                                       rebuild: restarts the fade), "shown", "mode" (AvatarNameTagMode:
                                       0 never, 1 always, 2 fade), "show_time", "fade_time" (seconds),
                                       "z_offset" (m), "legacy_position", "background":[r,g,b,a],
                                       "radius" (m: getVObjRadius, the push towards the camera),
                                       "over_water" (NametagOverWater, transparent water and the
                                       avatar under its region's water: drawn over the water unless
                                       the camera is under water)}.
                                       The renderer places, fades and draws it as LLHUDNameTag. */
    CF_EVENT_VOICE_STATUS     = 76, /* code = cf_voice_status_type, text = Firestorm's status name, data =
                                       cf_voice_status (see Voice)                              */
    CF_EVENT_VOICE_DEVICES    = 77, /* json = the audio devices and the selected ones, when they changed
                                       (see Voice)                                              */
    CF_EVENT_VOICE_PARTICIPANT = 78, /* code = 1 joined / 0 left the current voice channel, text = the
                                       avatar's UUID (see Voice)                                */
    CF_EVENT_SELECTION_MESH   = 79  /* data = uint32_t vertex_count, uint32_t index_count, uint32_t
                                       root_index_count, uint32_t selection_index_count, uint32_t
                                       highlight_root_index_count, uint32_t flags (API 64: bit 0 = ctrl
                                       subtracts from the selection: the highlights are red; bit 1 =
                                       the selection is the media-focused object: focus colour), then
                                       vertex_count x float[3] positions, index_count x uint32_t triangle
                                       indices, in the agent frame with Unity axes (x east, y up, z north).
                                       Indices [0, selection_index_count) are the selected prims'
                                       (LLSelectMgr) volume faces, linkset roots (isRootEdit) first
                                       (root_index_count of them), then child prims. The rest are the
                                       rectangle selection's highlights (mHighlightedObjects, as
                                       renderSilhouettes draws them: every one while subtracting, else the
                                       unselected ones), roots (isRoot) first (highlight_root_index_count),
                                       then children. Sent when any of that or a pose in it changes;
                                       counts 0 = nothing.                                       */,
    CF_EVENT_LOGIN_PANEL      = 80  /* json = the login panel's state (Firestorm's FSPanelLogin, which the renderer
                                       draws), when it changed: {"shown", "users":[{label,value}], "username",
                                       "user", "password_filler", "remember", "can_remove", "grids":[{label,value}],
                                       "grid", "location", "pending_grid", "tos":{kind:"tos"|"critical",message},
                                       "serial"}. The renderer answers with cf_ui_input {"op":"login_panel",
                                       "action":"edit"|"select_user"|"select_grid"|"connect"|"remove_user"|"tos",
                                       ...} (see port/fspanellogin.cpp). */,
    /* 81: retired (API 57..59: CF_EVENT_WATER_PRIMS; water prims are the renderer's own since API 60) */
    CF_EVENT_BATCH_PICK       = 82  /* API 58: data = cf_batch_pick + count x cf_batch_pick_span: which object and
                                       face each vertex range of a batch group's buffers belongs to, so the renderer
                                       can pick what is under the mouse on its own frame (its GPU pick resolves a
                                       draw's provoking vertex). Sent right after the group's CF_EVENT_BATCH_GROUP,
                                       whole; dropped with the group (CF_EVENT_BATCH_GROUPS_RELEASED). */,
    CF_EVENT_OBJECT_KEYS      = 83  /* API 58: data = int32_t count, int32_t reserved, then count x
                                       cf_object_key_entry: the object key of each renderer object id handed out since
                                       the last one (objects, attachments, avatars), for the renderer's own pick. An id
                                       keeps its key for its lifetime. */,
    CF_EVENT_HOVER_TEXT       = 84  /* API 59: data = cf_hover_text_header, then count x (cf_hover_text, followed by
                                       text_bytes of UTF-8 padded to 4): every object's llSetText hover text (see
                                       Hover text), sent whole when anything in it changed. A text not in the set
                                       is gone. */,
    CF_EVENT_OBJECT_DESCRIPTION = 85 /* API 61: data = uint64_t object_key, int32_t bytes, int32_t reserved, then
                                       bytes of UTF-8: an object's description, the answer to the renderer's
                                       {"op":"object_description","key":"<object key, 16 hex digits>"} (the library
                                       asks the object's region for its properties family, as Firestorm's hover tips
                                       do). Nothing comes when the object is unknown or the region does not answer. */,
    CF_EVENT_CAMERA_PICK      = 86  /* API 63: data = cf_camera_pick_result: the answer to a cf_camera_pick(), once.
                                       Nothing comes when Firestorm's pick returns without calling back (land beyond
                                       the draw distance). */,
    CF_EVENT_UI_SOUND         = 88, /* API 66: text = sound asset UUID. code 0: play it now (Firestorm's make_ui_sound
                                       decided: the UISnd* setting, its PlayMode, the gains), json = {"gain"
                                       (master x UI level x mutes, 0..1), "deferred" (make_ui_sound_deferred)};
                                       code 2: preload it (init_audio's UI sound preloads), no json. The
                                       renderer plays UI sounds itself: ask for the decoded sound once per UUID
                                       with cf_request_ui_sound() and keep it. */
    CF_EVENT_UI_SOUND_DATA    = 89, /* API 66: text = sound asset UUID, the answer to cf_request_ui_sound().
                                       code 0: data = cf_sound_buffer (id 0) + frames x channels int16 samples;
                                       code 1: the asset could not be fetched or decoded (no data). */
    CF_EVENT_RECT_SELECT      = 87  /* API 64: data = cf_rect_select_header, then object_count x cf_rect_select_object,
                                       then volume_count x (uint32_t vertex_count, then vertex_count x float[3]
                                       volume-space positions, every volume face's in order). The once-per-drag
                                       snapshot the renderer's LLToolSelectRect (unity/Runtime/Manip) tests a
                                       rectangle selection against; the answer to the "manip" channel's
                                       "select_rect" "snapshot" action (see port/cf_select_rect.h). */
};

/*
 * Motion. The library runs its own frames, not in step with the renderer's.
 * Each library frame that reaches the renderer starts with CF_EVENT_FRAME,
 * carrying the time Firestorm's motion was computed for (its frame time).
 * The avatar, camera and batch-matrix records that follow are as of that
 * time; records that are not re-sent are unchanged as of it. To draw them at
 * its own frame time, the renderer carries the records the latest library
 * frame sent forward by the time since then (capped; 0.1 s is plenty):
 * position + velocity t + acceleration t^2 / 2, and rotation turned by
 * angular_velocity t (radians/s about a world axis, applied on the world
 * side, i.e. q' = dq * q in Unity's convention). Records not in the latest
 * library frame are drawn as they are. Velocities already include the
 * region's time dilation, as Firestorm's interpolation does.
 */
typedef struct cf_frame
{
    double   time;               /* seconds: QueryPerformanceCounter / QueryPerformanceFrequency */
    uint32_t frame;              /* the library's frame count */
    uint32_t reserved;           /* 0 */
} cf_frame;

/*
 * Render-clock motion. Firestorm moves objects and avatars every frame between
 * server updates (LLViewerObject::idleUpdate, the drawable damping, and
 * LLVOAvatar::updateRootPositionAndRotation). The renderer runs that same
 * per-frame code at its own frame rate, from the state these records give,
 * instead of carrying the library's frames. A record is sent when the state it
 * starts from changes: a server update was applied, the object was selected or
 * deselected, it started or stopped moving, or it changed region. Everything is
 * in Firestorm's own frame: SL axes (x east, y north, z up), positions relative
 * to the region named by region_handle, quaternions x, y, z, w as LLQuaternion.
 * Times are seconds on the cf_frame clock.
 */
enum cf_object_motion_flags
{
    CF_MOTION_STATIC      = 1,   /* mStatic: no velocity, acceleration or spin */
    CF_MOTION_SELECTED    = 2,   /* selected: not interpolated, drawn as the library has it */
    CF_MOTION_ATTACHMENT  = 4,   /* attachments only spin */
    CF_MOTION_NEW         = 8,   /* the drawable was created this frame (getGeneration() == -1) */
    CF_MOTION_VOLUME      = 16,  /* LL_PCODE_VOLUME (the drawable damping applies to volumes) */
    CF_MOTION_AVATAR      = 32,  /* an avatar (cf_avatar_root carries the rest) */
    CF_MOTION_SELF        = 64,  /* the agent's own avatar */
    CF_MOTION_CHILD       = 128, /* parented (a seated avatar): position and rotation are parent-relative */
    CF_MOTION_PHYSICAL    = 256, /* flagUsePhysics */
    CF_MOTION_REMOVED     = 512  /* no longer tracked: drop it (only key is set) */
};

/* One entry of CF_EVENT_OBJECT_MOTION. 144 bytes. */
typedef struct cf_object_motion
{
    uint64_t key;                /* a batch matrix key (the linkset root's render matrix), or an
                                    cf_avatar.avatar_id for CF_MOTION_AVATAR */
    uint64_t region_handle;      /* the region position is relative to */
    double   last_interp_time;   /* mLastInterpUpdateSecs */
    double   last_message_time;  /* mLastMessageUpdateSecs */
    float    position[3];        /* getPositionRegion(), or getPosition() for CF_MOTION_CHILD */
    float    rotation[4];        /* getRotation() */
    float    velocity[3];        /* m/s, not dilated */
    float    acceleration[3];    /* m/s^2, not dilated */
    float    angular_velocity[3];/* rad/s, not dilated */
    float    scale[3];           /* getScale() */
    uint32_t flags;              /* cf_object_motion_flags */
    float    render_position[3]; /* the drawable's position now (agent frame; parent-relative if a child) */
    float    render_rotation[4]; /* the drawable's rotation now */
    uint32_t reserved;           /* 0 */
} cf_object_motion;

enum cf_avatar_root_flags
{
    CF_AVATAR_ROOT_SITTING          = 1,   /* isSitting() */
    CF_AVATAR_ROOT_ON_OBJECT        = 2,   /* sitting on an object (getParent()) */
    CF_AVATAR_ROOT_GROUND_SIT       = 4,   /* ANIM_AGENT_SIT_GROUND_CONSTRAINED active */
    CF_AVATAR_ROOT_NO_ROTATE        = 8,   /* an AGENT_NO_ROTATE_ANIMS animation is signaled */
    CF_AVATAR_ROOT_WALK             = 16,  /* ANIM_AGENT_WALK is signaled */
    CF_AVATAR_ROOT_IN_AIR           = 32,  /* mInAir */
    CF_AVATAR_ROOT_MOUSELOOK        = 64,  /* self, camera in mouselook */
    CF_AVATAR_ROOT_FLYING           = 128, /* self, flying */
    CF_AVATAR_ROOT_CONTROL          = 256  /* an animated object's avatar (follows its volume: cf_avatar.frame_key) */
};

/*
 * One entry of CF_EVENT_AVATAR_ROOTS: what updateRootPositionAndRotation() reads besides the
 * avatar's cf_object_motion. Sent when it changes. 144 bytes.
 */
typedef struct cf_avatar_root
{
    uint64_t avatar_id;          /* cf_avatar.avatar_id */
    uint64_t seat_key;           /* sitting on an active linkset: its batch matrix key, else 0 */
    uint32_t flags;              /* cf_avatar_root_flags */
    int32_t  update_period;      /* mUpdatePeriod (computeNeedsUpdate) */
    uint32_t id_byte;            /* mID.mData[0] */
    float    hover_weight;       /* getVisualParamWeight(AVATAR_HOVER) */
    float    body_size_z;        /* mBodySize.mV[VZ] */
    float    pelvis_to_foot;     /* mPelvisToFoot */
    float    pelvis_fixup;       /* hasPelvisFixup(), else 0 */
    float    jelly_offset_z;     /* jellydoll: -0.5 (scale z - body size z), else 0 */
    float    hover_offset[3];    /* getHoverOffset() */
    float    agent_at[3];        /* self: gAgent.getAtAxis() */
    float    agent_up[3];        /* self: gAgent.getReferenceUpVector() */
    float    camera_at[3];       /* self: LLViewerCamera's at axis (mouselook) */
    float    root_rotation[4];   /* mRoot's world rotation now (agent frame) */
    float    seat_position[3];   /* sitting on an object: the seat drawable's world position (agent frame) */
    float    seat_rotation[4];   /* ...and rotation */
    uint32_t reserved;           /* 0 */
} cf_avatar_root;

/* One region in CF_EVENT_MOTION_REGIONS. 24 bytes. */
typedef struct cf_motion_region
{
    uint64_t handle;             /* global origin, metres: x << 32 | y */
    float    width;              /* getWidth() */
    float    time_dilation;      /* getTimeDilation() */
    int32_t  circuit_stale;      /* circuit dead, blocked, or silent longer than InterpolationTime */
    uint32_t reserved;           /* 0 */
} cf_motion_region;

/* cf_motion_regions.settings */
enum cf_motion_settings
{
    CF_MOTION_SETTING_VELOCITY_INTERPOLATE = 1,  /* VelocityInterpolate */
    CF_MOTION_SETTING_NO_FLY_HEIGHT_LIMIT  = 2,  /* FSRemoveFlyHeightLimit */
    CF_MOTION_SETTING_NO_TURN_BACKWARDS    = 4   /* FSDisableTurningAroundWhenWalkingBackwards */
};

/*
 * CF_EVENT_MOTION_REGIONS: every region, plus the settings the per-frame motion reads (as
 * LLViewerObjectList::update() applies them). Sent when any of it changes. 48 bytes.
 */
typedef struct cf_motion_regions
{
    uint64_t agent_region;       /* handle of the agent's region (the agent frame's origin) */
    float    max_height;         /* LLWorld::getRegionMaxHeight() */
    int32_t  count;
    float    phase_out_start;    /* LLViewerObject::sPhaseOutUpdateInterpolationTime */
    float    phase_out_end;      /* LLViewerObject::sMaxUpdateInterpolationTime */
    float    region_crossing_time; /* sMaxRegionCrossingInterpolationTime */
    int32_t  region_crossing_fix;  /* FSExperimentalRegionCrossingMovementFix */
    uint32_t settings;           /* cf_motion_settings */
    float    rotate_threshold_slow; /* AvatarRotateThresholdSlow */
    float    rotate_threshold_fast; /* AvatarRotateThresholdFast */
    float    turn_speed;         /* FSAvatarTurnSpeed */
} cf_motion_regions;

/* CF_EVENT_LAND_HEIGHTS: a region's terrain heights (1 m grid), sent when they change. */
typedef struct cf_land_heights
{
    uint64_t handle;
    int32_t  width;              /* metres per edge */
    int32_t  pitch;              /* width + 1; heights[x + y * pitch] */
} cf_land_heights;

/*
 * Renderer camera. With cf_set_camera_control(2) the renderer runs Firestorm's
 * camera itself (LLAgentCamera including updateCamera()'s mode transitions,
 * LLFollowCam, the agent's facing in LLAgent, and the camera and mouselook
 * tools' mouse handling), every one of its frames, from input it reads itself,
 * and the library mirrors it:
 *
 * - On cf_set_camera_control(2) the library sends, at the start of its next
 *   frame, a full CF_EVENT_CAMERA_STATE (changed = every field bit), an
 *   CF_EVENT_CAMERA_WORLD, CF_EVENT_KEY_BINDINGS and the scripted follow cams
 *   (CF_EVENT_FOLLOW_CAM), so the renderer can start from the library's camera.
 * - cf_set_camera_state(): the renderer's camera after its frame (see
 *   cf_camera_state). At the start of its next frame the library adopts the
 *   CONTINUOUS and MIXED fields, plus every field whose bit the renderer set in
 *   `changed`, into its own LLAgentCamera, mFrameAgent and LLViewerCamera, so
 *   its agent updates, culling, levels of detail and look-at use what is drawn.
 *   When the renderer changed camera_mode, the library runs the parts of the
 *   mode change that are not the camera's (see CF_CAMERA_FIELD_CAMERA_MODE).
 *   What the library adopts is never echoed back. Never blocks; call when the
 *   camera changed or when control_flags / a request flag must go out (at most
 *   once per frame). States the library has not picked up yet are merged: their
 *   `changed`, control_flags and request flags are ORed into the newest.
 * - CF_EVENT_CAMERA_STATE: library code changed the camera during a frame (a
 *   camera mode key or menu, sitting, an cf_camera_pick, the library's
 *   resetView() from movement, RLVa, the server's constraint plane, a server
 *   autopilot, the rear-view offset settings...). `changed` has a bit per field
 *   the library changed (CF_CAMERA_FIELD_*); the renderer adopts exactly those
 *   fields. serial counts these events.
 * - CF_EVENT_CAMERA_WORLD: the facts the renderer's camera reads that only the
 *   library knows (settings, the agent's avatar and seat, the focus objects,
 *   RLVa limits, the agent's running and control state, UI state). Sent when
 *   it changes.
 * - CF_EVENT_KEY_BINDINGS: LLViewerInput's key bindings, so the renderer can
 *   dispatch the camera and turning actions itself (sent when this mode starts
 *   and when the bindings change). The library skips those actions in this
 *   mode: turn_left/right (unless LLToolCamera::mouseSteerMode(): they slide,
 *   which stays the library's; the key-up run check stays too), look_up/down,
 *   spin_*, move_forward/backward(_fast) (camera), pan_*, roll_*, edit_avatar_*,
 *   and the camera and turning branches of the *_sitting ones (their jump /
 *   push branches stay the library's). The renderer sends the AGENT_CONTROL_*
 *   bits its turning sets in cf_camera_state.control_flags. Movement, UI and
 *   everything else stay the library's. json: {"modes":[[{"key":
 *   LLKeyboard::stringFromKey (untranslated), "mask": MASK, "action": the
 *   function name}, ...] per EKeyboardMode: first person, third person, edit
 *   avatar, sitting]}; within a mode, in LLViewerInput's order.
 * - In this mode the library also skips LLAgentCamera::handleScrollWheel()'s
 *   zoom, LLToolCamera::handleHover()'s orbit / pan / zoom, LLToolGun::
 *   handleHover()'s turning, the yaw / pitch keys in LLAgent::propagate(), and
 *   gAgentCamera.updateCamera() itself; its LLToolCamera no longer sets the
 *   focus from its own pick (the renderer's LLToolCamera does).
 * - cf_camera_pick(): an alt-click focus pick (LLToolCamera's pickAsync). The
 *   request carries the renderer's camera for that frame; the library takes it
 *   into LLViewerCamera, runs LLPickInfo::fetchResults() at once and answers
 *   with one CF_EVENT_CAMERA_PICK. It sets no focus: the renderer runs
 *   pickCallback (API 63; pick_serial / pick_valid / pick_object stay 0).
 *
 * Object references are fs object keys: stable 64-bit ids the library assigns
 * per object (CF_EVENT_CAMERA_WORLD lists the ones the camera may need): the
 * object's UUID, its two 64-bit halves xored (1 if that is 0).
 * Vectors are SL axes in the agent frame unless named _global (metres, global).
 */

/* cf_camera_state.flags */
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
    /* Requests, cf_set_camera_state() only (never in events, not part of CF_CAMERA_FIELD_FLAGS): */
    CF_CAMERA_RESET_VIEW           = 2048,  /* the renderer ran LLAgentCamera::resetView() since its last state:
                                               the library runs its non-camera parts (stops the autopilot,
                                               unhighlights, deselects a selected attachment, hides menus,
                                               the AllowSelectAvatar overrides) */
    CF_CAMERA_RESET_VIEW_CHANGE_CAMERA = 4096 /* with CF_CAMERA_RESET_VIEW: resetView() ran its change_camera
                                               branch: the library also hides the build floater, switches to
                                               the basic toolset, shows the cursor and applies HideUIControls
                                               (changeCameraToDefault()) */
};

/*
 * Bits of cf_camera_state.changed: one per field (or field group), in declaration order.
 * CONTINUOUS: the renderer's (it computes them every frame); the library adopts them from every state and
 * reports them only when its own code changed them. MIXED: both change them; same as CONTINUOUS. DISCRETE:
 * changed by events; the library adopts them only when the renderer sets their bit in `changed`.
 * LIBRARY: only the library changes them (never adopted).
 */
enum cf_camera_field
{
    CF_CAMERA_FIELD_FOCUS_OFFSET = 0,          /* camera_focus_offset (CONTINUOUS) */
    CF_CAMERA_FIELD_FOCUS_OFFSET_TARGET,       /* camera_focus_offset_target (MIXED) */
    CF_CAMERA_FIELD_FOCUS_GLOBAL,              /* focus_global (MIXED) */
    CF_CAMERA_FIELD_FOCUS_TARGET_GLOBAL,       /* focus_target_global (MIXED) */
    CF_CAMERA_FIELD_SMOOTHING_GLOBAL,          /* camera_smoothing_last_position_global (CONTINUOUS) */
    CF_CAMERA_FIELD_SMOOTHING_AGENT,           /* camera_smoothing_last_position_agent (CONTINUOUS) */
    CF_CAMERA_FIELD_ANIMATION_CAMERA_START,    /* animation_camera_start_global (CONTINUOUS) */
    CF_CAMERA_FIELD_ANIMATION_FOCUS_START,     /* animation_focus_start_global (CONTINUOUS) */
    CF_CAMERA_FIELD_PAN_FOCUS_DIFF,            /* pan_focus_diff (CONTINUOUS) */
    CF_CAMERA_FIELD_RLV_REF_GLOBAL,            /* rlv_ref_global (CONTINUOUS) */
    CF_CAMERA_FIELD_ANIMATION_TIMER_START,     /* animation_timer_start (CONTINUOUS) */
    CF_CAMERA_FIELD_FOCUS_OBJECT,              /* focus_object (DISCRETE; a key the library does not find
                                                  clears it) */
    CF_CAMERA_FIELD_SIT_CAMERA_REFERENCE,      /* sit_camera_reference_object (DISCRETE; likewise) */
    CF_CAMERA_FIELD_COLLIDE_PLANE,             /* camera_collide_plane (DISCRETE) */
    CF_CAMERA_FIELD_INIT_SIT_ROT,              /* init_sit_rot (DISCRETE) */
    CF_CAMERA_FIELD_THIRD_PERSON_HEAD_OFFSET,  /* third_person_head_offset (DISCRETE) */
    CF_CAMERA_FIELD_VIRTUAL_POSITION,          /* camera_virtual_position_agent (CONTINUOUS) */
    CF_CAMERA_FIELD_LAG,                       /* camera_lag (CONTINUOUS) */
    CF_CAMERA_FIELD_UP_VECTOR,                 /* camera_up_vector (CONTINUOUS) */
    CF_CAMERA_FIELD_SIT_CAMERA_POS,            /* sit_camera_pos (DISCRETE) */
    CF_CAMERA_FIELD_SIT_CAMERA_FOCUS,          /* sit_camera_focus (DISCRETE) */
    CF_CAMERA_FIELD_FOCUS_OBJECT_OFFSET,       /* focus_object_offset (MIXED) */
    CF_CAMERA_FIELD_DRAW_DISTANCE,             /* draw_distance (DISCRETE) */
    CF_CAMERA_FIELD_HUD_TARGET_ZOOM,           /* hud_target_zoom (CONTINUOUS) */
    CF_CAMERA_FIELD_HUD_CUR_ZOOM,              /* hud_cur_zoom (DISCRETE: the library eases it, display()) */
    CF_CAMERA_FIELD_ANIMATION_DURATION,        /* animation_duration (CONTINUOUS) */
    CF_CAMERA_FIELD_FOV_ZOOM_FACTOR,           /* camera_fov_zoom_factor (CONTINUOUS) */
    CF_CAMERA_FIELD_CURRENT_FOV_ZOOM_FACTOR,   /* camera_current_fov_zoom_factor (CONTINUOUS) */
    CF_CAMERA_FIELD_CURRENT_DISTANCE,          /* current_camera_distance (CONTINUOUS) */
    CF_CAMERA_FIELD_TARGET_DISTANCE,           /* target_camera_distance (CONTINUOUS) */
    CF_CAMERA_FIELD_ZOOM_FRACTION,             /* camera_zoom_fraction (MIXED) */
    CF_CAMERA_FIELD_FOCUS_OBJECT_DIST,         /* focus_object_dist (CONTINUOUS) */
    CF_CAMERA_FIELD_ORBIT_AROUND,              /* orbit_around_radians (CONTINUOUS) */
    CF_CAMERA_FIELD_ORBIT_OVER,                /* orbit_over_angle (CONTINUOUS) */
    CF_CAMERA_FIELD_ROLL_ANGLE,                /* roll_angle (CONTINUOUS) */
    CF_CAMERA_FIELD_CAMERA_MODE,               /* camera_mode (DISCRETE). Adopting a new mode, the library does
                                                  what changeCameraToMouselook / ThirdPerson / Follow /
                                                  CustomizeAvatar do besides the camera math: toolset, menus and
                                                  popups, keyboard focus and mouse capture, avatar motions and
                                                  pause, the AO, AGENT_CONTROL_MOUSELOOK, selection, stand-up,
                                                  the appearance editor's animation */
    CF_CAMERA_FIELD_LAST_CAMERA_MODE,          /* last_camera_mode (DISCRETE). Adopting last == mode (a finished
                                                  transition), the library runs endAnimationUpdateUI() (UI,
                                                  attachment visibility, cursor); with camera_mode changed in the
                                                  same state it first sets last to its old mode, as
                                                  updateLastCamera() did */
    CF_CAMERA_FIELD_CAMERA_PRESET,             /* camera_preset (DISCRETE; adopting it saves CameraPresetType) */
    CF_CAMERA_FIELD_FLAGS,                     /* flags 1..1024 (each DISCRETE except ANIMATING, SMOOTHING_STOP,
                                                  RLV_*_DIST and SHOW_AVATAR, which are CONTINUOUS; INITIALIZED is
                                                  LIBRARY) */
    CF_CAMERA_FIELD_FRAME_AGENT,               /* frame_agent_* (CONTINUOUS: the agent's facing; the origin is the
                                                  library's and never adopted) */
    CF_CAMERA_FIELD_VIEW,                      /* camera_origin/at/up/view/near/far (CONTINUOUS; never reported
                                                  except in the full state) */
    CF_CAMERA_FIELD_REAR_VIEW_OFFSETS,         /* camera_offset_rear_view, focus_offset_rear_view (DISCRETE: the
                                                  CameraOffsetRearView / FocusOffsetRearView settings; adopting
                                                  writes the settings) */
    CF_CAMERA_FIELD_PICK,                      /* pick_serial, pick_valid, pick_object (LIBRARY) */
    CF_CAMERA_FIELD_COUNT
};

/*
 * The camera's state (LLAgentCamera's fields, mFrameAgent, LLViewerCamera's frame), both ways. Names are
 * Firestorm's without the m prefix. 608 bytes.
 *
 * adopted_serial: in cf_set_camera_state(), the serial of the newest CF_EVENT_CAMERA_STATE the renderer has
 * adopted (0 before the first). Until the renderer acknowledges an event, the library keeps its own values of
 * the fields that event changed instead of adopting the renderer's (which predate it), even when the renderer
 * set their `changed` bits; without an acknowledgement it adopts them again after half a second.
 */
typedef struct cf_camera_state
{
    uint32_t serial;                              /* the sender's change counter */
    uint32_t adopted_serial;                      /* cf_set_camera_state(): see above; 0 in events */
    uint64_t changed;                             /* 1 << cf_camera_field the sender changed (events: the library's
                                                     changes; cf_set_camera_state: the renderer's DISCRETE changes,
                                                     CONTINUOUS bits may be set too) */
    double   camera_focus_offset[3];              /* mCameraFocusOffset */
    double   camera_focus_offset_target[3];       /* mCameraFocusOffsetTarget */
    double   focus_global[3];                     /* mFocusGlobal */
    double   focus_target_global[3];              /* mFocusTargetGlobal */
    double   camera_smoothing_last_position_global[3];
    double   camera_smoothing_last_position_agent[3];
    double   animation_camera_start_global[3];
    double   animation_focus_start_global[3];
    double   pan_focus_diff[3];
    double   rlv_ref_global[3];                   /* m_posRlvRefGlobal */
    double   animation_timer_start;               /* mAnimationTimer's start, cf_frame clock seconds */
    uint64_t focus_object;                        /* mFocusObject, an fs object key or 0 */
    uint64_t sit_camera_reference_object;         /* mSitCameraReferenceObject, an fs object key or 0 */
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
    int32_t  camera_mode;                         /* ECameraMode */
    int32_t  last_camera_mode;
    int32_t  camera_preset;                       /* ECameraPreset */
    uint32_t flags;                               /* cf_camera_state_flags */
    float    frame_agent_origin[3];               /* gAgent.mFrameAgent */
    float    frame_agent_at[3];
    float    frame_agent_left[3];
    float    frame_agent_up[3];
    float    camera_origin[3];                    /* LLViewerCamera (agent frame) */
    float    camera_at[3];
    float    camera_up[3];
    float    camera_view;                         /* vertical field of view, radians */
    float    camera_near;
    float    camera_far;
    uint32_t control_flags;                       /* cf_set_camera_state(): the AGENT_CONTROL_* bits the renderer's
                                                     camera code set since its last state (LLAgent::moveYaw /
                                                     movePitch: YAW_POS/NEG, PITCH_POS/NEG, TURN_LEFT/RIGHT...);
                                                     ORed into the next AgentUpdate's control flags. 0 in events */
    uint32_t pick_serial;                         /* unused since API 63 (CF_EVENT_CAMERA_PICK): 0 */
    int32_t  pick_valid;                          /* unused since API 63: 0 */
    uint32_t reserved1;                           /* 0 */
    uint64_t pick_object;                         /* unused since API 63: 0 */
    float    camera_offset_rear_view[3];          /* the CameraOffsetRearView setting */
    float    focus_offset_rear_view[3];           /* the FocusOffsetRearView setting */
} cf_camera_state;

/* cf_camera_pick()'s request: the click and the renderer's LLViewerCamera for the frame it was made in. 64 bytes. */
typedef struct cf_camera_pick_request
{
    int32_t  x, y;                                /* Firestorm's scaled UI coordinates (window pixels / UI scale, y
                                                     up from the bottom): what LLToolCamera::handleMouseDown() passes
                                                     to pickAsync */
    uint32_t mask;                                /* MASK_* of the click */
    uint32_t request_id;                          /* echoed in the answer */
    float    camera_origin[3];                    /* LLViewerCamera (agent frame), as in cf_camera_state */
    float    camera_at[3];
    float    camera_up[3];
    float    camera_view;                         /* vertical field of view, radians */
    float    camera_near;
    float    reserved;                            /* 0 */
} cf_camera_pick_request;

/* CF_EVENT_CAMERA_PICK: a cf_camera_pick() answer (LLPickInfo after fetchResults()). 72 bytes. */
typedef struct cf_camera_pick_result
{
    uint32_t request_id;
    int32_t  pick_type;                           /* LLPickInfo::EPickType: 0 none, 1 object, 2 flora, 3 land, 4 icon,
                                                     5 parcel wall, 6 invalid */
    int32_t  x, y;                                /* the request's */
    uint32_t mask;                                /* the request's */
    int32_t  reserved;                            /* 0 */
    uint64_t object_key;                          /* the hit object (fs object key), 0 for land, sky or none */
    double   pos_global[3];                       /* mPosGlobal (all 0: the sky or nothing) */
    float    object_offset[3];                    /* mObjectOffset (LLAgentCamera::calcFocusOffset) */
    int32_t  reserved2;                           /* 0 */
} cf_camera_pick_result;

/* CF_EVENT_RECT_SELECT: what llglsandbox.cpp LLToolSelectRect::handleRectangleSelection() reads, as of the drag's
   start (port/cf_select_rect.h). Vectors are Firestorm's agent frame (SL axes). 80 bytes. */
typedef struct cf_rect_select_header
{
    uint32_t serial;                              /* the drag's (the "rect_begin" message's) */
    uint32_t object_count;
    uint32_t volume_count;
    uint32_t flags;                               /* CF_RECT_SELECT_* */
    float    agent_position[3];                   /* gAgent.getPositionAgent() */
    float    max_select_distance;                 /* MaxSelectDistance */
    float    fartouch_distance;                   /* RLV_MODIFIER_FARTOUCHDIST (when CF_RECT_SELECT_FARTOUCH) */
    float    draw_distance;                       /* gAgentCamera.mDrawDistance (the selection frustum's far plane when
                                                     not limited) */
    float    camera_near;                         /* LLViewerCamera::getNear() */
    float    reserved[9];                         /* 0 */
} cf_rect_select_header;

/* cf_rect_select_header.flags */
#define CF_RECT_SELECT_LIMIT_DISTANCE    0x0001u  /* LimitSelectDistance */
#define CF_RECT_SELECT_INCLUSIVE         0x0002u  /* LLSelectMgr::sRectSelectInclusive (RectangleSelectInclusive) */
#define CF_RECT_SELECT_OWNED_ONLY        0x0004u  /* SelectOwnedOnly */
#define CF_RECT_SELECT_MOVABLE_ONLY      0x0008u  /* SelectMovableOnly */
#define CF_RECT_SELECT_COPYABLE_ONLY     0x0010u  /* FSSelectCopyableOnly */
#define CF_RECT_SELECT_INCLUDE_GROUP     0x0020u  /* FSSelectIncludeGroupOwned */
#define CF_RECT_SELECT_RLV_ENABLED       0x0040u  /* RlvActions::isRlvEnabled() */
#define CF_RECT_SELECT_RLV_BLOCKED       0x0080u  /* RLVa blocks rectangle selection outright (@edit / @interact) */
#define CF_RECT_SELECT_FARTOUCH          0x0100u  /* RLV_BHVR_FARTOUCH */

/* One object a rectangle selection may test (a volume with a drawable). 96 bytes. */
typedef struct cf_rect_select_object
{
    uint64_t key;                                 /* fs object key */
    uint32_t flags;                               /* CF_RECT_OBJECT_* */
    int32_t  volume;                              /* index into the snapshot's volumes, -1 none (areVertsVisible false) */
    float    position_agent[3];                   /* mDrawable->getPositionAgent() (the bounding sphere's centre) */
    float    radius;                              /* mDrawable->getRadius() */
    float    world_position[3];                   /* mDrawable->getWorldPosition() (the distance limit's) */
    float    reserved;                            /* 0 */
    float    transform[12];                       /* volume space -> agent: rows x, y, z, translation (a point is
                                                     p.x * row0 + p.y * row1 + p.z * row2 + row3), what areVertsVisible
                                                     composes (getRelativeXform, then the render matrix when active) */
} cf_rect_select_object;

/* cf_rect_select_object.flags */
#define CF_RECT_OBJECT_VOLUME            0x0001u  /* getPCode() == LL_PCODE_VOLUME */
#define CF_RECT_OBJECT_ATTACHMENT        0x0002u  /* isAttachment() */
#define CF_RECT_OBJECT_SELECTED          0x0004u  /* isSelected() */
#define CF_RECT_OBJECT_HIGHLIGHTED       0x0008u  /* in LLSelectMgr::getHighlightedObjects() */
#define CF_RECT_OBJECT_YOU_OWNER         0x0010u  /* permYouOwner() */
#define CF_RECT_OBJECT_MOVE              0x0020u  /* permMove() */
#define CF_RECT_OBJECT_PERMANENT_ENFORCED 0x0040u /* isPermanentEnforced() */
#define CF_RECT_OBJECT_COPY              0x0080u  /* permCopy() */
#define CF_RECT_OBJECT_GROUP_OWNER       0x0100u  /* permGroupOwner() */
#define CF_RECT_OBJECT_RLV_CAN_EDIT      0x0200u  /* RlvActions::canEdit(object) */

/* cf_camera_object.flags */
enum cf_camera_object_flags
{
    CF_CAMERA_OBJECT_DEAD          = 1,
    CF_CAMERA_OBJECT_MESH          = 2,
    CF_CAMERA_OBJECT_HAS_DRAWABLE  = 4,
    CF_CAMERA_OBJECT_ACTIVE        = 8,     /* drawable isActive() */
    CF_CAMERA_OBJECT_AVATAR        = 16,
    CF_CAMERA_OBJECT_ATTACHMENT    = 32,
    CF_CAMERA_OBJECT_HUD_ATTACHMENT = 64,
    CF_CAMERA_OBJECT_YOU_OWN       = 128,   /* permYouOwner() */
    CF_CAMERA_OBJECT_SELF_ATTACHMENT = 256,
    CF_CAMERA_OBJECT_CAMERA_DECOUPLED = 512 /* flagCameraDecoupled() */
};

/*
 * An object the camera may read (focus, sit camera reference, seat, last pick, follow-cam subject). 136 bytes.
 * motion_key: for a linkset whose root drawable is active, the batch matrix key of the root's world matrix (as
 * CF_EVENT_OBJECT_MOTION keys it); for a shown avatar, its cf_avatar.avatar_id; else 0.
 * local_position / local_rotation: the object's pose relative to its linkset root (the drawable motion_key
 * follows: for a child prim its parent-relative getPosition() / getRotation(); zero and identity for a root, an
 * attachment's root and an avatar). Its render pose = the root's render-clock pose composed with it.
 */
typedef struct cf_camera_object
{
    uint64_t key;                     /* fs object key */
    uint64_t parent;                  /* getParent()'s key, or 0 */
    uint64_t motion_key;              /* the render-clock motion key of its linkset (cf_object_motion.key), or 0 */
    double   position_global[3];      /* getPositionGlobal() */
    float    position_agent[3];       /* getPositionAgent() */
    float    render_position[3];      /* getRenderPosition() (agent frame) */
    float    render_rotation[4];      /* getRenderRotation() */
    float    scale[3];                /* getScale() */
    uint32_t flags;                   /* cf_camera_object_flags */
    float    local_position[3];       /* relative to the linkset root (see above) */
    float    local_rotation[4];       /* x, y, z, w */
    uint32_t reserved;                /* 0 */
} cf_camera_object;

/* cf_camera_world.flags */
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
    CF_CAMERA_WORLD_KEYBOARD_FOCUS      = 1024,  /* a UI control has keyboard focus: no key actions */
    CF_CAMERA_WORLD_MOUSE_STEER         = 2048,  /* LLToolCamera::mouseSteerMode() (the library's tool) */
    CF_CAMERA_WORLD_MOVEMENT_LOCKED     = 4096,  /* gAgent.isMovementLocked() */
    CF_CAMERA_WORLD_CAN_MANAGE_ESTATE   = 8192,  /* the agent's region: canManageEstate() */
    CF_CAMERA_WORLD_RLV_ENABLED         = 16384,
    CF_CAMERA_WORLD_RLV_SETCAM_UNLOCK   = 32768,
    CF_CAMERA_WORLD_RLV_DISTANCE_CLAMPED = 65536,
    CF_CAMERA_WORLD_RLV_CAN_MOUSELOOK   = 131072,
    CF_CAMERA_WORLD_RLV_CAN_STAND       = 262144,
    CF_CAMERA_WORLD_ROTATE_GRABBED      = 524288,
    CF_CAMERA_WORLD_RUNNING             = 1048576,   /* gAgent.getRunning() (always run or temporary run) */
    CF_CAMERA_WORLD_ALWAYS_RUN          = 2097152,   /* gAgent.getAlwaysRun() */
    CF_CAMERA_WORLD_TEMP_RUN            = 4194304,   /* gAgent.getTempRun() (double-tap run) */
    CF_CAMERA_WORLD_RLV_AVATAR_DISTANCE_LIMITED = 8388608,  /* RlvActions::getCameraAvatarDistanceLimits() */
    CF_CAMERA_WORLD_RLV_ORIGIN_DISTANCE_LIMITED = 16777216, /* RlvActions::getCameraOriginDistanceLimits() */
    CF_CAMERA_WORLD_RLV_FOV_LIMITED     = 33554432,  /* RlvActions::getCameraFOVLimits() */
    CF_CAMERA_WORLD_BASE_TOOL_IS_CAMERA = 67108864   /* LLToolMgr::getBaseTool() == LLToolCamera */
};

/*
 * CF_EVENT_CAMERA_WORLD: the library-only facts the renderer's camera reads, followed by object_count
 * cf_camera_object. Settings are the values Firestorm's camera reads (LLCachedControl). 272 bytes.
 */
typedef struct cf_camera_world
{
    uint32_t flags;                   /* cf_camera_world_flags */
    int32_t  object_count;
    uint64_t agent_avatar;            /* the agent's avatar's fs object key */
    uint64_t avatar_parent;           /* its seat's key, or 0 */
    uint64_t last_pick_object;        /* gViewerWindow->getLastPick() object's key, or 0 */
    double   agent_origin_global[3];  /* the agent region's origin */
    float    avatar_head_offset[3];   /* mHeadOffset */
    float    avatar_head_from_root[3];/* mHeadp world position minus mRoot world position, in mRoot's frame */
    float    avatar_hover_offset[3];  /* getHoverOffset() */
    float    avatar_pelvis_fixup;     /* hasPelvisFixup(), else 0 */
    float    avatar_time_in_air;      /* mTimeInAir seconds */
    float    region_width;
    float    water_height;
    float    locked_draw_distance;
    float    memory_budget_factor;
    float    rlv_avatar_distance[2];  /* RlvGetCameraAvatarDistanceLimits min, max */
    float    rlv_origin_distance[2];  /* RlvGetCameraOriginDistanceLimits min, max */
    float    rlv_fov[2];              /* RlvGetCameraFOVLimits min, max */
    float    autopilot_yaw_rate;      /* radians/s the autopilot turns the agent (0 when off) */
    /* settings */
    uint32_t setting_flags;           /* cf_camera_setting_flags */
    float    camera_position_smoothing;
    float    dynamic_camera_strength;
    float    zoom_time;
    float    camera_offset_scale;
    float    camera_offset_rear_view[3];
    float    focus_offset_rear_view[3];
    float    camera_offset_build[3];
    float    rlv_camera_offset[3];    /* the RLVa view controls (CameraOffsetRLVaView etc.), see port */
    float    rlv_focus_offset[3];
    float    rlv_camera_offset_scale;
    int32_t  camera_preset_type;
    float    render_far_clip;
    float    hud_scale_factor;
    float    mouse_sensitivity;
    float    customize_turn_motion_duration;
    float    camera_angle;            /* CameraAngle: the default vertical FOV, radians */
    float    near_plane;              /* MIN_NEAR_PLANE (display() sets the camera's near plane to it) */
    uint32_t control_grabs;           /* bit 1 << CONTROL_*_INDEX (= AGENT_CONTROL_*) for each control a script
                                         took (LLAgent::isControlGrabbed(), as rotateGrabbed() etc. read it) */
    int32_t  double_tap_run_mode;     /* gAgent.mDoubleTapRunMode (LLAgent::EDoubleTapRunMode) */
    float    double_tap_run_time;     /* gAgent.mDoubleTapRunTimer's elapsed seconds */
    uint32_t reserved;                /* 0 */
} cf_camera_world;

/* cf_camera_world.setting_flags */
enum cf_camera_setting_flags
{
    CF_CAMERA_SETTING_DISABLE_CONSTRAINTS   = 1,   /* DisableCameraConstraints */
    CF_CAMERA_SETTING_RESET_ON_MOVEMENT     = 2,   /* FSResetCameraOnMovement */
    CF_CAMERA_SETTING_FREEZE_TIME           = 4,   /* FreezeTime */
    CF_CAMERA_SETTING_HOVER_AFFECTS_CAMERA  = 8,   /* HoverHeightAffectsCamera */
    CF_CAMERA_SETTING_NO_WHEEL_ZOOM         = 16,  /* FSDisableMouseWheelCameraZoom */
    CF_CAMERA_SETTING_ENABLE_MOUSELOOK      = 32,  /* EnableMouselook */
    CF_CAMERA_SETTING_TRACK_FOCUS_OBJECT    = 64,  /* TrackFocusObject */
    CF_CAMERA_SETTING_INVERT_MOUSE          = 128, /* InvertMouse */
    CF_CAMERA_SETTING_VRAM_DRAW_DISTANCE    = 256, /* FSDrawDistanceVRAMOptimization */
    CF_CAMERA_SETTING_ENABLE_ALT_ZOOM       = 512  /* EnableAltZoom */
};

/*
 * CF_EVENT_FOLLOW_CAM: LLFollowCamMgr's parameters for one object (a scripted llSetCameraParams). 112 bytes.
 * values are indexed by EFollowCamAttributes (llfollowcamparams.h: FOLLOWCAM_PITCH = 0 .. FOLLOWCAM_FOCUS_LOCKED
 * = 22, NUM_FOLLOWCAM_ATTRIBUTES = 23): a vector is at its _X, _Y, _Z indices (FOCUS_OFFSET 2-4, POSITION
 * 14-16, FOCUS 18-20) and its own index (FOLLOWCAM_FOCUS_OFFSET 1, FOLLOWCAM_POSITION 13, FOLLOWCAM_FOCUS 17)
 * is 0; booleans are 0 or 1; values[FOLLOWCAM_ACTIVE] (12) is 1 while the object is on LLFollowCamMgr's
 * active stack.
 * used has a bit per index LLFollowCamParams holds: all 23, except FOLLOWCAM_POSITION and _POSITION_X/_Y/_Z
 * unless getUsePosition(), and FOLLOWCAM_FOCUS and _FOCUS_X/_Y/_Z unless getUseFocus().
 * The active stack (getActiveFollowCamParams() is its top): an event with values[FOLLOWCAM_ACTIVE] = 1 moves
 * the object to the top, one with 0 takes it off (and active = 0 forgets the object). When the stack or any
 * object on it changes, the library sends every object on it, bottom to top, after the other changes.
 */
typedef struct cf_follow_cam_params
{
    uint64_t object;                  /* fs object key */
    uint32_t active;                  /* 0: the object's follow cam ended (removeFollowCamParams) */
    uint32_t used;                    /* bit per FOLLOWCAM_* parameter LLFollowCamParams holds (see above) */
    float    values[23];              /* LLFollowCamParams by FOLLOWCAM_* index (NUM_FOLLOWCAM_ATTRIBUTES) */
    uint32_t reserved;                /* 0 */
} cf_follow_cam_params;

/*
 * Renderer animation. With cf_set_animation_control(1) the renderer runs Firestorm's motion
 * controller itself (LLMotionController, LLPoseBlender, LLKeyframeMotion and the skeletal
 * procedural motions), per avatar, every one of its frames, on its own LLCharacter / LLJoint
 * skeleton, and draws that pose. The library keeps deciding WHICH motions play:
 *
 * - CF_EVENT_MOTION_COMMANDS: every LLVOAvatar::startMotion / stopMotion the library makes
 *   (after remapMotionID: the id its motion controller gets), with the time it took effect (see
 *   Times below); at most one event per library frame, commands in the order they were made.
 *   The renderer applies them to its controller in order. Motions the controller starts or
 *   stops by itself (an emote a keyframe asset names, a keyframe motion's own end, what the
 *   agent does when a motion ends) are not sent: the renderer's controller does those itself.
 *   Also sent: LLVOAvatar::resetAnimations() (flushAllMotions) as STOP_IMMEDIATE for every
 *   active motion, then START for each at its elapsed time; resetSkeleton()'s removal of the
 *   avatar physics motion as its STOP_IMMEDIATE.
 * - CF_EVENT_ANIMATION_ASSET: the raw asset bytes of a keyframe animation a START names (sent
 *   once per UUID: the bytes, or code 1 with no data when the asset could not be had), and
 *   again on cf_request_animation_asset(). Built-in procedural motions have no asset.
 * - CF_EVENT_CHARACTER_SKELETON: an avatar's joints as LLVOAvatar has them after its visual
 *   parameters, joint offsets and attachment overrides (sent when they change; `serial` rises).
 * - CF_EVENT_CHARACTER_STATE: what the controller reads that only the library knows (animation
 *   data such as LookAtPoint, pixel area, visibility, time factor, pause, the ground under the
 *   pelvis); sent when it changes.
 * - CF_EVENT_VISUAL_PARAMS / CF_EVENT_VISUAL_PARAM_WEIGHTS: the visual parameters those motions
 *   write (emotes, hand poses, blinks, avatar physics), which the renderer then owns; see Renderer
 *   visual parameters below.
 * Vectors are SL axes; joint positions are parent-relative (LLJoint::getPosition), global
 * positions are metres, global.
 *
 * Times. A command's `time` is on the cf_frame clock: the library controller's animation time
 * when the command reached it (LLMotionController::getAnimTime(), which the controller last
 * advanced at a library frame time) mapped to that clock, i.e. t(a) = t_u - (A - a) / time_factor,
 * where A is the controller's animation time at its last update and t_u that update's frame time
 * (t(a) = t_u while paused). The renderer applies a command as its controller would have at
 * `time`: START activates at (its animation time at `time`) - start_offset, STOP sets the stop
 * time to its animation time at `time`. Times can be a frame or more in the past.
 *
 * Joining mid-play. When cf_set_animation_control(1) takes effect, and whenever an avatar becomes
 * shown (CF_EVENT_AVATARS_UPDATED) while it is on, the library sends, in this order within one
 * library frame: CF_EVENT_CHARACTER_SKELETON, CF_EVENT_CHARACTER_STATE, then in that frame's
 * CF_EVENT_MOTION_COMMANDS, for each motion the avatar's controller has active, oldest first:
 * START with time = t_u (its last update) and start_offset = A - the motion's activation time
 * (its elapsed animation time), so the renderer's motion time equals the library's; if the motion
 * is easing out, a STOP with time = t(its stop time) right after. A motion still loading that was
 * started gets START at t_u with start_offset 0 (Firestorm activates it when it loads). Commands
 * of that frame made before the join are not sent for it (the join already reflects them). An
 * avatar that stops being shown is forgotten; when it is shown again it joins again.
 */

/* cf_motion_command.op */
enum cf_motion_op
{
    CF_MOTION_START          = 1,   /* startMotion(id, start_offset) */
    CF_MOTION_STOP           = 2,   /* stopMotion(id, false) */
    CF_MOTION_STOP_IMMEDIATE = 3    /* stopMotion(id, true) */
};

/* One entry of CF_EVENT_MOTION_COMMANDS. 48 bytes. */
typedef struct cf_motion_command
{
    uint64_t avatar_id;              /* cf_avatar.avatar_id */
    uint8_t  motion[16];             /* motion UUID (after remapMotionID) */
    double   time;                   /* when it took effect, cf_frame clock (see Times above) */
    int32_t  op;                     /* cf_motion_op */
    float    start_offset;           /* startMotion's start_offset */
    uint64_t reserved;               /* 0 */
} cf_motion_command;

/*
 * CF_EVENT_CHARACTER_SKELETON header. 40 bytes. Sent when the avatar joins (see Joining
 * mid-play) and when its bones or these fields change (checked after the skeleton / joint
 * override hooks, and polled). The joints follow: every bone (joint numbers 0 to bone count - 1,
 * LLAvatarAppearance::mSkeleton), then every collision volume (bone count + i). Collision volumes
 * are as of the send; their later changes arrive as CF_EVENT_AVATAR_MOTIONS joint changes and do
 * not cause a re-send, except the joints the renderer owns (Renderer visual parameters): those are
 * sent at their resting values, and CF_EVENT_VISUAL_PARAM_WEIGHTS carries their later changes.
 */
typedef struct cf_character_skeleton
{
    uint64_t avatar_id;
    uint32_t serial;                 /* rises with every change */
    int32_t  joint_count;            /* entries that follow, one per joint number */
    float    body_size[3];           /* mBodySize */
    float    pelvis_to_foot;         /* mPelvisToFoot */
    float    hover;                  /* the AVATAR_HOVER visual parameter weight */
    uint32_t reserved;
} cf_character_skeleton;

/* cf_character_joint.flags */
enum cf_character_joint_flags
{
    CF_CHARACTER_JOINT_POSITION_OVERRIDE = 1,   /* hasAttachmentPosOverride() */
    CF_CHARACTER_JOINT_SCALE_OVERRIDE    = 2    /* hasAttachmentScaleOverride() */
};

/* One joint of CF_EVENT_CHARACTER_SKELETON, by joint number. 48 bytes. */
typedef struct cf_character_joint
{
    int32_t  joint_num;              /* LLJoint::getJointNum() (the skeleton definition's order) */
    uint32_t flags;                  /* cf_character_joint_flags */
    float    position[3];            /* getPosition() (parent-relative, after offsets/overrides) */
    float    scale[3];               /* getScale() */
    float    default_position[3];    /* getDefaultPosition() */
    float    reserved;
} cf_character_joint;

/* cf_character_state.flags */
enum cf_character_state_flags
{
    CF_CHARACTER_VISIBLE      = 1,   /* isVisible(): otherwise LLMotionController's hidden update */
    CF_CHARACTER_PAUSED       = 2,   /* the controller is paused */
    CF_CHARACTER_LOOK_AT      = 4,   /* "LookAtPoint" animation data is set */
    CF_CHARACTER_POINT_AT     = 8,   /* "PointAtPoint" animation data is set */
    CF_CHARACTER_SELF         = 16,
    CF_CHARACTER_IN_AIR       = 32,  /* mInAir */
    CF_CHARACTER_SITTING      = 64,  /* isSitting() */
    CF_CHARACTER_AVATAR_PHYSICS = 128, /* the AvatarPhysics setting (LLPhysicsMotionController::onUpdate
                                        does nothing without it); the same for every avatar */
    CF_CHARACTER_FOOT_PLANE   = 256  /* the server sent a foot plane (mFootPlane not exactly clear) */
};

/*
 * One entry of CF_EVENT_CHARACTER_STATE. 96 bytes. Sent when the avatar joins and when any field
 * changes (pixel_area: by more than 1%; the ground: by more than 1 mm / 0.001 in the normal).
 * The animation data are relative vectors in Firestorm, rebuilt from these by the renderer:
 * LookAtPoint = look_at_global - the head joint's world position (LLHUDEffectLookAt stores the
 * target relative to mHeadp), PointAtPoint = point_at_global - the avatar's render position
 * (LLHUDEffectPointAt), both in the agent frame. (The look-at / point-at effects are not ported
 * yet, so the library never sets either today.)
 */
typedef struct cf_character_state
{
    uint64_t avatar_id;
    uint32_t flags;                  /* cf_character_state_flags */
    int32_t  update_period;          /* mUpdatePeriod (computeNeedsUpdate) */
    double   look_at_global[3];      /* "LookAtPoint" (LLHUDEffectLookAt's target), global */
    double   point_at_global[3];     /* "PointAtPoint", global */
    float    pixel_area;             /* getPixelArea() */
    float    time_factor;            /* the motion controller's time factor (slow motion) */
    float    ground_normal[3];       /* LLVOAvatar::mFootPlane xyz: the server's foot plane normal */
    float    ground_height;          /* mFootPlane w: the plane constant, region frame (n . p_region = w);
                                        valid with CF_CHARACTER_FOOT_PLANE */
    float    physics_lod_factor;     /* LLVOAvatar::sPhysicsLODFactor (RenderAvatarPhysicsLODFactor, clamped
                                        0..MAX_AVATAR_LOD_FACTOR), which LLPhysicsMotion reads; the same for
                                        every avatar */
    uint32_t reserved;               /* 0 */
} cf_character_state;

/*
 * Renderer visual parameters. In renderer animation the renderer's procedural motions write visual
 * parameters (LLCharacter::setVisualParamWeight / LLVisualParam::setWeight, then
 * updateVisualParams): LLEmote (the "express_*" parameter its motion is named after, and
 * Express_Closed_Mouth), LLHandMotion (Hands_*), LLEyeMotion's blinks (Blink_Left, Blink_Right) and
 * LLPhysicsMotionController (its six *_Physics_*_Controller drivers, the parameters they drive, and
 * the *_Physics_* behaviour parameters it reads). The renderer keeps these, and everything they drive
 * (transitively), in its own LLVisualParam / LLViewerVisualParam / LLDriverParam / LLPolyMorphTarget /
 * LLPolySkeletalDistortion translation and applies their outputs itself: blend shape weights and
 * joint deltas. The library gives it the definitions and the resting weights, and stops driving those
 * outputs itself:
 *
 * - CF_EVENT_VISUAL_PARAMS: the parameter table (their avatar_lad.xml definitions), sent when
 *   cf_set_animation_control(1) takes effect and again after each login while it is on, before any
 *   other renderer-animation event. It is the same every time within a process.
 * - CF_EVENT_VISUAL_PARAM_WEIGHTS: per avatar, every table parameter's weight as the avatar's
 *   appearance sets it (its resting weight), the avatar's sex, and the owned joints' resting values.
 *   Sent when the avatar joins (after its CF_EVENT_CHARACTER_SKELETON and CF_EVENT_CHARACTER_STATE,
 *   before that frame's CF_EVENT_MOTION_COMMANDS) and whenever any of it changes (an appearance or
 *   shape update, the sex, a joint override). The renderer sets each parameter to its weight (for the
 *   appearance-set ones; see Holding) and re-bases the owned joints on the new resting values.
 *
 * Holding. While an avatar is joined, the library holds every table parameter of group 1
 * (VISUAL_PARAM_GROUP_ANIMATABLE: no appearance or wearable sets them; Firestorm's motions do) at its
 * resting weight: its default weight, a driven one as its table drivers drive it at theirs (this undoes
 * what the library's own motions write each frame), and it does not run avatar physics for the avatar.
 * The other groups (the physics behaviour parameters, group 0) are the appearance's. So everything the
 * library sends about those parameters' outputs is at rest.
 *
 * Ownership. While an avatar is joined:
 * - CF_EVENT_AVATAR_MOTIONS no longer carries morph changes for the blend shapes of table morphs
 *   (every cf_visual_param_morph in the table), nor joint changes for owned joints (every joint in a
 *   table parameter's volume or joint list; today LEFT_PEC, RIGHT_PEC, BELLY and BUTT). The rest of it
 *   (the motion list, other blend shapes, other collision volumes) is unchanged.
 * - CF_EVENT_AVATAR_APPEARANCE and CF_EVENT_CHARACTER_SKELETON still list those blend shapes and joints,
 *   at rest; the renderer draws them from its own parameters instead:
 *     blend shape weight = the effective weight of the morph's parameter (LLPolyMorphTarget::apply:
 *       the weight when the parameter's sex includes the avatar's, else its default weight); the
 *       1:1 scale CF_EVENT_AVATAR_APPEARANCE and cf_avatar_morph_change use (1 = the full delta);
 *     owned joint = its resting value (CF_EVENT_VISUAL_PARAM_WEIGHTS) + for each table parameter,
 *       (effective weight - effective resting weight) x its delta for the joint (scale and position,
 *       added as LLPolyMorphTarget's volume morphs and LLPolySkeletalDistortion::apply add them).
 *   I.e. start every parameter at its resting weight with its last applied weight (mLastWeight) the
 *   effective resting weight, and its joints at their resting values; Firestorm's differential apply
 *   then gives the rest.
 * - When the avatar stops being joined (no longer shown, or the mode turns off), the library's motions
 *   drive the parameters again, and its next CF_EVENT_AVATAR_MOTIONS for the avatar carries every owned
 *   blend shape weight and owned collision volume again.
 *
 * Joint numbers are cf_character_joint's: bones 0 .. bone_count - 1 (LLJoint::getJointNum(), the
 * skeleton definition's depth-first order), then collision volumes bone_count + i.
 * Blend shapes are identified as CF_EVENT_AVATAR_MESHES / cf_avatar_morph_change identify them: the
 * body part (CF_EVENT_AVATAR_MESHES order) and the morph index within the part. Vectors are SL axes.
 */

/* cf_visual_param.type */
enum cf_visual_param_type
{
    CF_VISUAL_PARAM_OTHER    = 0,  /* none of the below (a colour or alpha layer parameter): no outputs here */
    CF_VISUAL_PARAM_DRIVER   = 1,  /* LLDriverParam (param_driver); its driven entries follow */
    CF_VISUAL_PARAM_MORPH    = 2,  /* LLPolyMorphTarget (param_morph); blend shapes and volume morphs follow */
    CF_VISUAL_PARAM_SKELETAL = 3   /* LLPolySkeletalDistortion (param_skeleton); joint deltas follow */
};

/* cf_visual_param.flags */
enum cf_visual_param_flags
{
    CF_VISUAL_PARAM_CROSS_WEARABLE = 1,  /* cross_wearable (LLViewerVisualParam::getCrossWearable()) */
    CF_VISUAL_PARAM_ROOT           = 2   /* a motion names it (the others are only reached through drivers) */
};

/* cf_visual_param_joint.flags */
enum cf_visual_param_joint_flags
{
    CF_VISUAL_PARAM_JOINT_SCALE    = 1,  /* scale is a delta (LLPolySkeletalDistortion's mJointScales, volume morphs) */
    CF_VISUAL_PARAM_JOINT_POSITION = 2   /* position is a delta (mJointOffsets: the bone had an offset; volume morphs) */
};

/*
 * CF_EVENT_VISUAL_PARAMS header. 16 bytes. param_count records follow, in ascending id order (a
 * record's index is its index in CF_EVENT_VISUAL_PARAM_WEIGHTS), each an cf_visual_param followed by
 * its arrays in this order: driven_count cf_visual_param_driven, morph_count cf_visual_param_morph,
 * volume_count cf_visual_param_joint, joint_count cf_visual_param_joint. Every driven parameter is
 * itself in the table.
 */
typedef struct cf_visual_params
{
    uint32_t serial;                 /* 1; CF_EVENT_VISUAL_PARAM_WEIGHTS name the table they follow */
    int32_t  param_count;
    int32_t  bone_count;             /* joint numbers below this are bones, the rest collision volumes */
    uint32_t reserved;               /* 0 */
} cf_visual_params;

/* One parameter (LLVisualParamInfo / LLViewerVisualParamInfo). 112 bytes. */
typedef struct cf_visual_param
{
    int32_t  id;
    int32_t  type;                   /* cf_visual_param_type */
    int32_t  group;                  /* EVisualParamGroup: 0 tweakable, 1 animatable, 2 tweakable no
                                        transmit, 3 transmit not tweakable */
    uint32_t flags;                  /* cf_visual_param_flags */
    char     name[64];               /* avatar_lad.xml name (LLCharacter looks names up case-insensitively) */
    float    min_weight;             /* value_min */
    float    max_weight;             /* value_max */
    float    default_weight;         /* value_default, clamped to min..max */
    int32_t  sex;                    /* ESex: 1 female, 2 male, 3 both */
    int32_t  driven_count;           /* driver: its driven entries (LLDriverParamInfo::mDrivenInfoList order) */
    int32_t  morph_count;            /* morph: the blend shapes it weights (one per mesh section naming it) */
    int32_t  volume_count;           /* morph: its volume morphs (LLPolyMorphTargetInfo::mVolumeInfoList) */
    int32_t  joint_count;            /* skeletal distortion: its joints, ascending joint number */
} cf_visual_param;

/* A driver's driven entry (LLDrivenEntryInfo). 24 bytes. The ranges as LLDriverParamInfo stores them
   (defaults filled in: min1 = the driver's min weight, max1 = max2 = min2 = its max weight). */
typedef struct cf_visual_param_driven
{
    int32_t  id;                     /* the driven parameter's id */
    int32_t  index;                  /* its record index in this table */
    float    min1;
    float    max1;
    float    max2;
    float    min2;
} cf_visual_param_driven;

/* A blend shape a morph parameter weights. 8 bytes. */
typedef struct cf_visual_param_morph
{
    int32_t  part;                   /* body part (CF_EVENT_AVATAR_MESHES order) */
    int32_t  morph;                  /* blend shape index within the part (cf_avatar_morph_change.morph) */
} cf_visual_param_morph;

/* A joint delta at weight 1 (SL axes), per joint number. 32 bytes. Volume morphs: a collision volume,
   both flags. Skeletal distortions: the bone's scale delta, its position delta when the bone has an
   offset, and, for each collision volume child of the bone, a scale delta of the volume's default
   scale times the bone's (LLPolySkeletalDistortion::setInfo). */
typedef struct cf_visual_param_joint
{
    int32_t  joint;                  /* joint number (cf_character_joint.joint_num) */
    uint32_t flags;                  /* cf_visual_param_joint_flags */
    float    scale[3];
    float    position[3];
} cf_visual_param_joint;

/*
 * CF_EVENT_VISUAL_PARAM_WEIGHTS header. 32 bytes. Followed by param_count float weights (table order;
 * LLVisualParam::getWeight(), the raw weight, not the effective one), then joint_count
 * cf_character_joint: the owned joints at those weights (getPosition() / getScale() with the shape,
 * offsets and overrides; ascending joint number), which replace CF_EVENT_CHARACTER_SKELETON's values for
 * them.
 */
typedef struct cf_visual_param_weights
{
    uint64_t avatar_id;              /* cf_avatar.avatar_id */
    uint32_t table_serial;           /* cf_visual_params.serial */
    int32_t  sex;                    /* the avatar's ESex (LLCharacter::getSex()): 1 female, 2 male */
    int32_t  param_count;
    int32_t  joint_count;
    uint64_t reserved;               /* 0 */
} cf_visual_param_weights;

/*
 * UI. Firestorm's widget library (llui) runs inside the library, built from
 * the skin's XUI files. Test harnesses can ask (cf_ui_input
 * {"op":"snapshots","enabled":true}) for each top-level view (every
 * floater, the toolbar view with the chat bar, the chat console) as an
 * CF_EVENT_UI_VIEW JSON snapshot when it changes, with
 * CF_EVENT_UI_VIEW_CLOSED when it goes away; they are off by default.
 * cf_ui_input() also takes the user's input and runs it through the real
 * widgets. The snapshot and input formats are described in
 * client/cf_ui_bridge.cpp.
 *
 * CF_EVENT_UI_DRAW carries what Firestorm's UI draws each frame (when it
 * changes): textured triangles and text runs in window pixels, laid out by
 * llui with Firestorm's fonts (client/cf_ui_draw.cpp has the format). The
 * renderer draws the latest one over the world, and sends the window's raw
 * mouse and keyboard input with cf_ui_input(); the event's json says whether
 * the UI has the mouse and the keyboard (else they are the world's).
 */

/*
 * Notification windows (API 41). Firestorm's notification handlers run in the
 * library (script dialogs, llTextBox, llLoadURL, permission questions, object
 * inventory offers, the notification toasts, alerts) and decide what shows and
 * when; the renderer builds each window itself, places, stacks and times it.
 * CF_EVENT_NOTIFICATION code 0 describes a window (port/cf_notify_bridge.cpp
 * has the json format: kind "script" | "toast" | "alert", title, message
 * segments with links, buttons, text field, check box, ...); code 1 closes it.
 * The renderer sends the user's answer with cf_ui_input
 * {"op":"notification", "id", "action": "button" | "text" | "ignore" | "check"
 *  | "link" | "close" | "faded", ...}. The settings that shape the windows
 * (ScriptDialogsPosition, FSAnimatedScriptDialogs, FSScriptDialogNoTransparency,
 * FSRowsPerScriptDialog, NotificationToastLifeTime, ToastFadingTime, ...) are
 * the renderer's to claim with cf_settings_claim.
 */

/*
 * UI model windows (API 42). Windows the renderer builds itself from the
 * library's data, sharing one event type. Each window talks on a named
 * channel: the library publishes messages (CF_EVENT_UI_MODEL, text = the
 * channel, json = a message object that always has "kind"), and the renderer
 * sends actions with cf_ui_input {"op":"model", "channel": name,
 * "action": ..., ...}. port/cf_ui_model.h is the transport;
 * port/cf_chat_model.h documents the channels field by field:
 *   "chat"      the Conversations window (Contacts tab, Nearby Chat, a tab per
 *               IM / group / conference session), the bottom chat bar and the
 *               on-screen chat (console lines or toasts). Firestorm's chat logic
 *               runs in the library (logging, archives, unread counts, typing,
 *               sending with gestures / OOC / channels / RLVa, keyword alerts,
 *               what shows on screen); the renderer formats the raw line fields
 *               with Firestorm's settings, which it claims (cf_settings_claim).
 *   "contacts"  the friends (rights, online state, contact-set colours), the
 *               groups and the contact sets.
 *   "profile", "pay", "map", "group", "group_create", "search",
 *   "avatar_picker", "conversation_log", "file"
 *               open requests for windows built elsewhere.
 * The settings the renderer writes back (its window layout, CFWindowStates)
 * go through cf_ui_input {"op":"setting", "name", "value"}.
 *
 * API 68: SLURLs from outside the viewer (secondlife://, hop://, x-grid-location-info://) go through
 * cf_ui_input {"op":"slurl", "url", "launch":bool}. launch true = the URL the viewer was started with (before the
 * login screen shows: Firestorm's CmdLineLoginLocation, the login start location); otherwise a link handed over
 * by a second instance (LLViewerWindow::handleDataCopy: LLURLDispatcher, untrusted, "external").
 */

/*
 * Heights are absolute (SL metres, up to 4096). Any vertical floating origin
 * is the renderer's business: it should subtract its origin from positions it
 * receives and add it back to the camera it reports with cf_set_camera().
 */

/* Pixel formats for cf_texture / cf_terrain_mask. */
enum cf_pixel_format
{
    CF_PIXEL_RGBA8 = 1,  /* 4 bytes per pixel, rows bottom-to-top (Unity/GL order) */
    CF_PIXEL_BC1   = 2,  /* DXT1: 8 bytes per 4x4 block, opaque */
    CF_PIXEL_BC3   = 3   /* DXT5: 16 bytes per 4x4 block, with alpha */
};

/* cf_texture.flags */
enum cf_texture_flags
{
    CF_TEXTURE_LINEAR     = 1,   /* data, not colour: sample without sRGB decode */
    CF_TEXTURE_HAS_ALPHA  = 2,   /* some texels are not fully opaque */
    CF_TEXTURE_ALPHA_MASK = 4    /* alpha is (almost) only fully clear or fully opaque */
};

/* Payload of CF_EVENT_TEXTURE: this header, then the full mip chain
   (mip 0 first), each level max(1, w >> i) x max(1, h >> i) pixels; block
   formats store max(1, (w+3)/4) x max(1, (h+3)/4) blocks per level.
   The event text is the texture's key: an asset UUID for plain textures, or
   "<material uuid>:base|normal|mask" for textures the library composed from
   a PBR material. */
typedef struct cf_texture
{
    uint8_t  uuid[16];          /* source asset (texture or material) */
    int32_t  width;
    int32_t  height;
    int32_t  mip_count;
    int32_t  format;            /* cf_pixel_format */
    int32_t  components;        /* channels in the source image (1-4) */
    int32_t  flags;             /* cf_texture_flags */
} cf_texture;

/* ---- Objects (prims, sculpts, meshes; not avatars or attachments) ---------
 *
 * Geometry is shared: every object whose shape and level of detail match
 * uses the same geometry key, sent once with CF_EVENT_GEOMETRY and released
 * with CF_EVENT_GEOMETRY_RELEASED when nothing uses it any more. Geometry is
 * in object space (SL's unit cube, Unity axes); each instance's matrices
 * carry position, rotation and scale. Face i of a geometry is the object's
 * texture face i.
 */

/* One geometry vertex, interleaved. 32 bytes. u, v are the face's raw
   texture coordinates (planar mapping already projected); each face's
   texture transforms come per instance (cf_texture_transform). */
typedef struct cf_object_vertex
{
    float px, py, pz;
    float nx, ny, nz;
    float u, v;
} cf_object_vertex;

typedef struct cf_geometry_face
{
    int32_t vertex_offset;   /* first vertex of this face in the vertex array */
    int32_t vertex_count;
    int32_t index_offset;    /* first index of this face in the index array */
    int32_t index_count;     /* 0 = empty face (draw nothing) */
} cf_geometry_face;

/* cf_geometry.flags */
enum cf_geometry_flags
{
    CF_GEOMETRY_RIGGED   = 1,    /* skinned: cf_vertex_weights follow the indices */
    CF_GEOMETRY_TANGENTS = 2     /* vertices are cf_object_vertex_tangent */
};

/* A vertex with a tangent (x, y, z, handedness w; bitangent =
   w * cross(normal, tangent), Unity convention), interleaved in Unity's
   attribute order so skinning sees one stream. 48 bytes. */
typedef struct cf_object_vertex_tangent
{
    float px, py, pz;
    float nx, ny, nz;
    float tx, ty, tz, tw;
    float u, v;
} cf_object_vertex_tangent;

/* Payload of CF_EVENT_GEOMETRY: this header, then face_count
   cf_geometry_face, vertex_count cf_object_vertex, index_count uint32_t
   triangle indices (absolute into the vertex array, Unity winding), and for
   rigged geometry vertex_count cf_vertex_weights. With CF_GEOMETRY_TANGENTS
   (a face is normal-mapped) the vertices are cf_object_vertex_tangent.
   Rigged geometry already has its skin's bind shape matrix applied (mesh
   space). 64 bytes. */
typedef struct cf_geometry
{
    uint64_t key;
    int32_t  lod;            /* 0 (lowest) .. 3 (highest) */
    int32_t  face_count;
    int32_t  vertex_count;
    int32_t  index_count;
    float    bounds_min[3];
    float    bounds_max[3];
    uint32_t flags;          /* cf_geometry_flags */
    uint32_t reserved;
    uint64_t skin_key;       /* CF_EVENT_SKIN key for rigged geometry, else 0 */
} cf_geometry;

/* Up to four skin joints per vertex (indices into the skin's joints). */
typedef struct cf_vertex_weights
{
    uint16_t joints[4];
    float    weights[4];     /* sum to 1; unused entries 0 */
} cf_vertex_weights;

/* Payload of CF_EVENT_SKIN: a rigged mesh's skeleton binding. */
typedef struct cf_skin
{
    uint64_t key;
    int32_t  joint_count;
    int32_t  reserved;
} cf_skin;

/* 68 bytes. Vertex = sum of weights x joint_world x inverse_bind x vertex,
   joint_world including the joint's own scale (see CF_EVENT_AVATAR_MESHES). */
typedef struct cf_skin_joint
{
    int32_t joint;               /* skeleton joint index */
    float   inverse_bind[16];    /* Unity axes, column-major 4x4 */
} cf_skin_joint;

/* One entry of CF_EVENT_OBJECTS_UPDATED: an object to show (new) or whose
   transform, geometry or faces changed; face_count cf_object_face follow it.
   Matrices are Unity's packed float3x4 (column-major, last row dropped),
   world space relative to the agent region's origin. Texture repeats,
   offsets, rotation and planar mapping are already baked into the
   geometry's UVs. */
typedef struct cf_object_instance
{
    uint32_t object_id;          /* stable for the object's lifetime */
    int32_t  face_count;         /* = the geometry's face_count */
    uint64_t geometry_key;
    float    object_to_world[12];
    float    world_to_object[12];
    float    bounds_center[3];   /* world space */
    float    bounds_radius;
    uint32_t flags;              /* cf_object_flags */
    uint32_t reserved;           /* 0 */
} cf_object_instance;

/* cf_object_instance.flags */
enum cf_object_flags
{
    /* The drawable is active (LLDrawable::isActive(): it moved and has not settled, or is physical,
       flexible, animated, part of a linkset that once moved...); otherwise static. The object is
       re-sent when this changes (LLDrawable::makeActive()/makeStatic()). */
    CF_OBJECT_ACTIVE    = 1,
};

/* cf_object_face.flags */
enum cf_face_flags
{
    CF_FACE_FULLBRIGHT  = 1,     /* unlit */
    CF_FACE_ALPHA_BLEND = 2,     /* draw alpha-blended, sorted; discard below alpha_cutoff */
    CF_FACE_ALPHA_MASK  = 4,     /* draw opaque with alpha test at alpha_cutoff */
    CF_FACE_HIDDEN      = 8,     /* fully transparent: draw nothing */
    CF_FACE_EMISSIVE_MASK = 16,  /* opaque; texture alpha blends toward unlit (material EMISSIVE mode) */
    CF_FACE_PBR         = 32,    /* a PBR (glTF) material: see cf_object_face */
    CF_FACE_DOUBLE_SIDED = 64    /* PBR: no back-face culling, back faces lit with flipped normals */
};

/* A face's texture transform (LLFace::xform: rotation, repeats, offsets
   about the face centre), applied to the vertex u, v:
     u' = m[0] * (u - 0.5) + m[1] * (v - 0.5) + offset[0]
     v' = m[2] * (u - 0.5) + m[3] * (v - 0.5) + offset[1]
   24 bytes. */
typedef struct cf_texture_transform
{
    float m[4];
    float offset[2];
} cf_texture_transform;

/* Per-face appearance: legacy texture entry plus its legacy (Blinn-Phong)
   material, once fetched, or a PBR material (CF_FACE_PBR). 240 bytes.
   Textures are CF_EVENT_TEXTURE keys; all zero = none. texture and
   specular_map are colour textures keyed by their UUID; normal_map is the
   raw (linear) image keyed "<uuid>:linear".
   The alpha mode follows Firestorm (LLPipeline::getPoolTypeFromTE,
   LLFace::canRenderAsMask, the material's diffuse alpha mode) and accounts
   for the texture's alpha and the material once they have loaded; the
   instance is re-sent when that changes it.
   Shading (materialF): specular colour = specular.rgb (x specular map rgb);
   glossiness (x normal map alpha) gives a Blinn-Phong exponent g^2 * 368;
   no specular at all when glossiness is 0. Plain, blended and auto-masked
   legacy faces without a material have specular 0.
   Legacy bumpiness (bump codes 1..17 on an opaque, not fullbright face whose
   material has no normal map: Firestorm's PASS_BUMP): normal_map names the
   normal map the library makes from the bump (LLBumpImageList), keyed
   "<uuid>:linear" like any normal map, with the diffuse transform
   (transforms[1] = transforms[0]); its alpha is 1. Specular, glossiness and
   environment are the shiny level's, and the material's maps and alpha mode
   are not used (bumpF).
   PBR faces (CF_FACE_PBR; Firestorm ignores the legacy texture entry and
   material then): texture = base colour map (sRGB), normal_map = normal map
   ("<uuid>:linear"), specular_map = the glTF occlusion (R), roughness (G),
   metal (B) map ("<uuid>:linear"), emissive_map = emissive map (sRGB);
   transforms[0..2] and emissive_transform are their glTF texture transforms
   already in the form above. color = base colour factor (linear, alpha),
   multiplied with the base colour map; metallic and roughness multiply the
   map's B and G; emissive (linear) multiplies the emissive map. Alpha:
   CF_FACE_ALPHA_BLEND or CF_FACE_ALPHA_MASK (at alpha_cutoff) as the
   material says. The normal map's tangent frame turns with its transform:
   with the sampled tangent-space normal (x, y, z) and normal_rotation
   (a, b, s), use (a*x - s*b*y, b*x + s*a*y, z). glow and specular/glossiness
   are not used by PBR faces except glow. */
typedef struct cf_object_face
{
    uint8_t  texture[16];
    uint8_t  normal_map[16];
    uint8_t  specular_map[16];
    float    color[4];           /* linear RGB, alpha */
    float    specular[4];        /* linear RGB specular colour; a = environment intensity */
    cf_texture_transform transforms[3]; /* diffuse, normal map, specular map */
    float    glow;               /* 0..1 */
    float    glossiness;         /* 0..1 */
    float    alpha_cutoff;       /* mask: cutout threshold; blend: discard threshold */
    uint32_t flags;              /* cf_face_flags */
    /* PBR only (CF_FACE_PBR): */
    uint8_t  emissive_map[16];
    cf_texture_transform emissive_transform;
    float    emissive[3];        /* emissive factor, linear */
    float    metallic;           /* metallic factor */
    float    roughness;          /* roughness factor */
    float    normal_rotation[3]; /* a, b, s: see above (1, 0, 1 = none) */
} cf_object_face;

/* ---- Avatars -----------------------------------------------------------------
 *
 * Every avatar in view (including the agent's own) is an cf_avatar record,
 * re-sent whenever it moves: the library runs Firestorm's motion smoothing
 * every frame (object interpolation, drawable damping, the avatar root's
 * hover and body offsets and its turning), so the record is where Firestorm
 * draws the avatar (LLVOAvatar's mRoot, the skeleton's root above mPelvis):
 * draw it there. Positions are world space relative to the agent region's
 * origin (absolute height, Unity axes); velocity, acceleration and
 * angular_velocity carry it from the library's frame to the renderer's (see
 * Motion). A sitting avatar's record already includes its seat's transform;
 * its own velocities are 0 and it moves with seat_frame_key's batch matrix. All avatars share one skeleton definition (CF_EVENT_AVATAR_SKELETON,
 * from avatar_skeleton.xml and avatar_lad.xml).
 *
 * Animated objects (animesh): each has a control avatar (LLControlAvatar), an
 * avatar record with CF_AVATAR_CONTROL. It has no body, bakes or name: only a
 * skeleton (CF_EVENT_AVATAR_APPEARANCE joints, with the animesh's joint
 * overrides and Firestorm's constraint scale applied), its motions (renderer
 * animation, as any avatar's) and the rigged meshes of its linkset, which are
 * skinned to it (CF_BATCH_GROUP_ANIMATED). Firestorm places its root on the
 * linkset (LLControlAvatar::matchVolumeTransform): frame_key names the
 * linkset's frame and frame_position / frame_rotation are the root in it, so
 * root = frame x (frame_position, frame_rotation) where the frame is the
 * linkset root's model matrix (CF_EVENT_BATCH_MATRICES) without its scale, or
 * for a worn animated object its cf_attachment frame (the attachment point
 * composed with the linkset's offset from it). position / rotation are the
 * same root as the library has it this frame (absolute).
 */

/* cf_avatar.flags */
enum cf_avatar_flags
{
    CF_AVATAR_SELF    = 1,       /* the logged-in agent */
    CF_AVATAR_SITTING = 2,       /* on an object; seat_object_id names it if shown */
    CF_AVATAR_CONTROL = 4,       /* an animated object's control avatar (see Animated objects above) */
    CF_AVATAR_CONTROL_WORN = 8   /* CF_AVATAR_CONTROL of a worn animated object: frame_key is a cf_attachment
                                    frame_key, composed by the renderer */
};

/* One entry of CF_EVENT_AVATARS_UPDATED. 208 bytes. */
typedef struct cf_avatar
{
    uint32_t avatar_id;          /* stable for the avatar's lifetime here */
    uint32_t flags;              /* cf_avatar_flags */
    uint8_t  uuid[16];           /* agent ID */
    float    position[3];
    float    velocity[3];        /* m/s, Unity axes (Firestorm's object velocity) */
    float    acceleration[3];    /* m/s^2, Unity axes (Firestorm's object acceleration) */
    float    angular_velocity[3];/* rad/s, world axis: how the library turned it over its last frame */
    float    rotation[4];        /* Unity quaternion x, y, z, w (world) */
    uint32_t seat_object_id;     /* cf_object_instance.object_id, or 0 */
    uint32_t reserved;           /* 0 */
    uint64_t seat_frame_key;     /* sitting: the cf_batch_matrix key of the seat's linkset, or 0 */
    char     name[64];           /* legacy name "First Last", UTF-8, NUL-terminated */
    uint64_t frame_key;          /* CF_AVATAR_CONTROL: its linkset's frame (the root's cf_batch_matrix key), else 0 */
    float    frame_position[3];  /* CF_AVATAR_CONTROL: the root in that frame, Unity axes */
    float    frame_rotation[4];  /* x, y, z, w */
    uint32_t reserved2;          /* 0 */
} cf_avatar;

/* cf_skeleton_joint.flags */
enum cf_joint_flags
{
    CF_JOINT_COLLISION_VOLUME = 1,  /* a collision volume, not a bone */
    CF_JOINT_EXTENDED         = 2   /* support="extended" (Bento) */
};

/* Payload of CF_EVENT_AVATAR_SKELETON: this header, joint_count
   cf_skeleton_joint (parents before children; joint 0 is mPelvis, the root),
   then attachment_count cf_attachment_point. Unity axes; positions and
   rotations are relative to the parent joint.
   Composition (LLJoint / LLXformMatrix): a joint's scale is its own and does
   not carry down the chain, but it does scale its children's offsets:
     world_pos(child) = world_pos(parent)
                        + world_rot(parent) * (position(child) * scale(parent))
     world_rot(child) = world_rot(parent) * rotation(child)
     joint_world      = T(world_pos) R(world_rot) S(own scale)
   (component-wise product; attachment points are children of their joint
   the same way). CF_EVENT_AVATAR_APPEARANCE replaces positions and scales
   per avatar. */
typedef struct cf_skeleton
{
    int32_t joint_count;
    int32_t attachment_count;
} cf_skeleton;

/* 92 bytes. */
typedef struct cf_skeleton_joint
{
    char     name[32];           /* e.g. "mPelvis", "mHead", "PELVIS" */
    int32_t  parent;             /* index, -1 for the root */
    uint32_t flags;              /* cf_joint_flags */
    float    position[3];
    float    rotation[4];        /* x, y, z, w */
    float    scale[3];
    float    end[3];             /* bone tip, relative to the joint */
} cf_skeleton_joint;

/* 68 bytes. */
typedef struct cf_attachment_point
{
    char     name[32];           /* e.g. "Chest" */
    int32_t  id;                 /* SL attachment point number (object state) */
    int32_t  joint;              /* index into the joints */
    float    position[3];        /* relative to the joint */
    float    rotation[4];
} cf_attachment_point;

/* ---- System avatar body (CF_EVENT_AVATAR_MESHES) ------------------------------
 *
 * The SL system body parts (head, upper body, lower body, eyes, eyelashes,
 * hair, skirt) from the character .llm files, shared by every avatar. Each
 * part is followed by, in order:
 *   vertex_count cf_object_vertex (Unity axes, mesh space);
 *   if skinned: vertex_count cf_avatar_skin, then bone_count cf_avatar_bone;
 *   lod_count x (cf_avatar_lod + index_count uint32_t triangle indices into
 *     the part's vertices, Unity winding), most detailed first;
 *   morph_count x (cf_avatar_morph + vertex_count cf_avatar_morph_vertex):
 *     blend shapes, named as the .llm morphs.
 * Skinned parts: vertex = sum of weights x bone_world x bind x position, with
 * bind = translation by -bind_position, and bone_world the joint's world
 * matrix including its own scale (composed as CF_EVENT_AVATAR_SKELETON
 * describes). Rigid parts (eyes) hang from attach_joint with the part transform.
 */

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

/* 100 bytes. */
typedef struct cf_avatar_mesh_part
{
    char    name[32];            /* avatar_lad mesh type, e.g. "headMesh" */
    int32_t bake;                /* cf_bake textured onto it */
    int32_t attach_joint;        /* skeleton joint it hangs from; -1 = avatar root */
    int32_t skinned;             /* nonzero: skinned through bones */
    float   position[3];         /* part transform relative to attach_joint */
    float   rotation[4];
    float   scale[3];
    int32_t vertex_count;
    int32_t bone_count;
    int32_t lod_count;
    int32_t morph_count;
} cf_avatar_mesh_part;

/* Per vertex: two bones (indices into the part's bones) blended by weight. */
typedef struct cf_avatar_skin
{
    uint16_t bone0;
    uint16_t bone1;
    float    weight1;            /* bone0 gets 1 - weight1 */
} cf_avatar_skin;

typedef struct cf_avatar_bone
{
    int32_t joint;               /* skeleton joint; -1 = avatar root (mRoot) */
    float   bind_position[3];    /* the joint's rest position in mesh space */
} cf_avatar_bone;

typedef struct cf_avatar_lod
{
    float   min_pixel_area;      /* use this LOD when the avatar covers at least this */
    int32_t index_count;
} cf_avatar_lod;

typedef struct cf_avatar_morph
{
    char    name[64];
    int32_t vertex_count;
} cf_avatar_morph;

/* 28 bytes. */
typedef struct cf_avatar_morph_vertex
{
    uint32_t index;
    float    position[3];        /* delta at blend shape weight 1 */
    float    normal[3];
} cf_avatar_morph_vertex;

/* cf_avatar_appearance.flags */
enum cf_appearance_flags
{
    CF_APPEARANCE_MALE  = 1,
    CF_APPEARANCE_SKIRT = 2,     /* wearing a skirt: show the skirt part */
    /* Bits 8 + cf_bake: that bake's body parts are not drawn at all
       (LLVOAvatar::isTextureVisible: the bake is IMG_INVISIBLE, i.e. fully
       hidden by alpha layers, or undefined on someone else's avatar). */
    CF_APPEARANCE_HIDDEN_BAKES_SHIFT = 8
};

/* Payload of CF_EVENT_AVATAR_APPEARANCE: this header, joint_count x
   cf_avatar_joint_pose (every skeleton joint's local position and scale
   after shape sliders), then for each body part (CF_EVENT_AVATAR_MESHES
   order): int32_t morph_count + morph_count float blend shape weights
   (1 = the full delta; may be negative or above 1). 200 bytes. */
typedef struct cf_avatar_appearance
{
    uint32_t avatar_id;
    uint32_t flags;              /* cf_appearance_flags */
    int32_t  joint_count;
    int32_t  part_count;
    float    hover;              /* metres up (appearance hover); informational:
                                    cf_avatar.position already includes it */
    float    root_offset;        /* body size and pelvis fixup offset; informational:
                                    cf_avatar.position already includes it */
    uint8_t  bakes[CF_BAKE_COUNT][16]; /* CF_EVENT_TEXTURE keys (UUIDs); zero = none */
} cf_avatar_appearance;

typedef struct cf_avatar_joint_pose
{
    float position[3];           /* local, Unity axes */
    float scale[3];
} cf_avatar_joint_pose;

/* ---- Animation -----------------------------------------------------------------
 *
 * The library runs Firestorm's motion controller: it decides which motions
 * play on each avatar, their timing (loop points, ease in/out, stopping) and
 * the visual parameters motions drive (emotes, hand poses, avatar physics).
 * The renderer poses the skeleton itself from the keyframes.
 *
 * CF_EVENT_ANIMATION carries one keyframe animation's tracks, once (keys
 * restart at each login). CF_EVENT_AVATAR_MOTIONS gives, per avatar, every
 * active motion's current sample time and blend weight, whenever they change
 * (avatars Firestorm updates less often, or not at all, send less often).
 *
 * Blending, per joint channel (rotation, position): the motions animating it
 * are taken from the highest joint priority down; each adds its weight until
 * the total reaches 1, a lower priority filling only what is left. The result
 * blends over the joint's current value, which is kept from frame to frame:
 * channels no motion drives keep their last value (SL's "sticky" joints),
 * starting from the skeleton and CF_EVENT_AVATAR_APPEARANCE. Joint
 * composition is as CF_EVENT_AVATAR_SKELETON describes.
 */

/* cf_animation.flags */
enum cf_animation_flags
{
    CF_ANIMATION_LOOP = 1        /* loops between loop_in and loop_out (the library wraps the time) */
};

/* Payload of CF_EVENT_ANIMATION: this header, then track_count x
   (cf_animation_track + rotation_count x cf_rotation_key + position_count x
   cf_position_key). Keys are in time order; values are local to the joint
   (Unity axes), replacing its rotation / position. 48 bytes. */
typedef struct cf_animation
{
    uint32_t key;                /* cf_avatar_motion.animation (nonzero) */
    uint8_t  uuid[16];           /* animation asset */
    float    duration;           /* seconds */
    float    loop_in;            /* seconds (informational: times arrive wrapped) */
    float    loop_out;
    float    ease_in;            /* seconds (informational: weights arrive eased) */
    float    ease_out;
    uint32_t flags;              /* cf_animation_flags */
    int32_t  track_count;
} cf_animation;

typedef struct cf_animation_track
{
    int32_t joint;               /* skeleton joint index */
    int32_t priority;            /* this joint's priority (0-6, higher wins) */
    int32_t rotation_count;
    int32_t position_count;
} cf_animation_track;

typedef struct cf_rotation_key
{
    float time;                  /* seconds */
    float rotation[4];           /* Unity quaternion x, y, z, w */
} cf_rotation_key;

typedef struct cf_position_key
{
    float time;
    float position[3];           /* Unity axes */
} cf_position_key;

/* ---- Occlusion -----------------------------------------------------------------
 *
 * The library runs Firestorm's occlusion culling (LLOcclusionCullingGroup):
 * its object cache skips the parts of space hidden behind what is drawn, so
 * those objects are never created. Firestorm tests each part's box against
 * the depth buffer with a GPU occlusion query; the renderer does that test.
 *
 * CF_EVENT_OCCLUSION_QUERIES lists boxes to test. The renderer answers each
 * with cf_set_occlusion_results() once it knows: visible when any part of the
 * box would pass the depth test against what it drew (a conservative test is
 * fine: when unsure, visible). Call cf_set_occlusion_results() once per
 * rendered frame, with count 0 when there is nothing to answer: the library
 * counts frames by it (an unanswered query counts as visible after
 * RenderOcclusionTimeout frames).
 *
 * cf_set_occluded_objects() gives the objects (cf_object_instance.object_id)
 * the renderer found inside the view but hidden; the library treats them as
 * not visible, as Firestorm does with drawables in occluded groups.
 */

/* cf_occlusion_query.flags */
enum cf_occlusion_flags
{
    CF_OCCLUSION_DEPTH_CLAMP = 1 /* water: never hidden for being past the far plane */
};

/* 32 bytes. */
typedef struct cf_occlusion_query
{
    uint32_t id;
    uint32_t flags;              /* cf_occlusion_flags */
    float    center[3];          /* world (as positions), Unity axes */
    float    half_size[3];       /* Unity axes */
} cf_occlusion_query;

typedef struct cf_occlusion_result
{
    uint32_t id;                 /* cf_occlusion_query.id */
    uint32_t visible;            /* 0 = hidden */
} cf_occlusion_result;

/* cf_avatar_motion.flags */
enum cf_motion_flags
{
    CF_MOTION_ADDITIVE = 1       /* adds onto the blend instead of blending (procedural motions) */
};

/* Payload of CF_EVENT_AVATAR_MOTIONS: this header, motion_count x
   cf_avatar_motion (the complete active set), joint_count x
   cf_avatar_joint_change (collision volumes whose position or scale changed,
   e.g. avatar physics), morph_count x cf_avatar_morph_change (blend shape
   weights that changed, e.g. emotes and hand poses). 16 bytes. */
typedef struct cf_avatar_motions
{
    uint32_t avatar_id;
    int32_t  motion_count;
    int32_t  joint_count;
    int32_t  morph_count;
} cf_avatar_motions;

/* 32 bytes. */
typedef struct cf_avatar_motion
{
    uint32_t animation;          /* cf_animation.key; 0 = a built-in motion without keyframes */
    uint8_t  uuid[16];           /* the motion's ID (animation asset or built-in state) */
    float    time;               /* sample time in seconds, already wrapped for loops */
    float    weight;             /* 0..1, with ease in/out */
    uint32_t flags;              /* cf_motion_flags */
} cf_avatar_motion;

typedef struct cf_avatar_joint_change
{
    int32_t joint;               /* skeleton joint index */
    float   position[3];         /* local, Unity axes (as cf_avatar_joint_pose) */
    float   scale[3];
} cf_avatar_joint_change;

typedef struct cf_avatar_morph_change
{
    int32_t part;                /* body part (CF_EVENT_AVATAR_MESHES order) */
    int32_t morph;               /* blend shape index within the part */
    float   weight;
} cf_avatar_morph_change;

/* ---- Attachments --------------------------------------------------------------
 *
 * Prims worn by avatars. Each cf_attachment is one prim (face_count
 * cf_object_face follow). Rigid ones hang from their attachment point
 * (CF_EVENT_AVATAR_SKELETON) with this transform (the linkset root's offset
 * from the point, composed with the prim's offset from the root). Rigged
 * ones (CF_ATTACHMENT_RIGGED, rigged geometry) are skinned to the avatar's
 * joints and ignore the transform. Faces using the avatar's bakes (bakes on
 * mesh) already name the bake texture.
 *
 * CF_ATTACHMENT_BATCHED (every worn prim except HUD prims): the prim is drawn
 * from its linkset's spatial groups (Firestorm's LLAvatarBridge, see
 * CF_EVENT_BATCH_*) and the record carries no geometry and no faces
 * (geometry_key 0, face_count 0); it says who wears it, its bake-on-mesh use
 * and the linkset's frame. frame_key is the batch model matrix the linkset's
 * rigid draws and its groups' bounds use (LLDrawable::getRenderMatrix(): the
 * root's); the library never sends it in CF_EVENT_BATCH_MATRICES: the renderer
 * composes it from its own joints each frame, as the attachment point's
 * transform times (frame_position, frame_rotation) (the root's offset from the
 * point, no scale). Rigged draws need no model matrix (cf_batch_buffer skins).
 */

/* cf_attachment.flags */
enum cf_attachment_flags
{
    CF_ATTACHMENT_RIGGED  = 1,
    CF_ATTACHMENT_HUD     = 2,   /* HUD point (31-38): the agent's own screen overlay */
    CF_ATTACHMENT_BATCHED = 4,   /* drawn from its linkset's spatial groups (no geometry here; see above) */
    CF_ATTACHMENT_HIDDEN  = 8    /* not drawn now (LLVOAvatar attachment visibility, e.g. your own in mouselook) */
};

/* 72 bytes. */
/* ---- Batched geometry (CF_EVENT_BATCH_*) ----------------------------------------
 * In-world prims and meshes are drawn as Firestorm draws them: its render octree
 * (LLSpatialPartition / LLSpatialGroup, one LLSpatialBridge per active linkset)
 * merges the faces of nearby objects into shared vertex buffers
 * (LLVolumeGeometryManager::rebuildGeom / genDrawInfo, LLFace::getGeometryVolume)
 * and lists the draws (LLDrawInfo) per spatial group. Worn prims are batched too
 * (one LLAvatarBridge per attachment linkset, CF_BATCH_GROUP_ATTACHMENT; rigged
 * meshes skinned by the renderer, CF_BATCH_BUFFER_RIGGED), and so are
 * animated objects (one LLControlAVBridge per animesh linkset,
 * CF_BATCH_GROUP_ANIMATED; its rigged meshes skinned to its control avatar).
 * HUD prims keep the per-object events (CF_EVENT_ATTACHMENTS_UPDATED).
 *
 * - CF_EVENT_BATCH_BUFFER: a vertex buffer's contents (new, or rewritten in place
 *   by LLVolumeGeometryManager::rebuildMesh). Vertices are in the space of the
 *   draws' model matrix (region-local for static groups, bridge-local for active
 *   linksets), Unity axes; per-face values are baked in as Firestorm bakes them:
 *   colour (TE colour, sRGB, or the GLTF base colour factor, linear), glow
 *   (emissive[3]), texture coordinates with the texture entry's transform and
 *   planar mapping (uv0), the normal map's (uv1) and specular map's (uv2).
 *   Indices are 16-bit, triangles wound for Unity. ranges[] are the buffer's
 *   draws (index start/count, vertex start/count), one per cf_batch_draw that
 *   names this buffer.
 *   A rigged buffer (CF_BATCH_BUFFER_RIGGED: worn rigged meshes and playing
 *   animated objects' rigged meshes, Firestorm's rigged set with
 *   LLVertexBuffer::TYPE_WEIGHT4) is in its skins' bind-shape
 *   space (the bind shape matrix applied, as LLFace::getGeometryVolume does) and
 *   is skinned by the renderer: after the ranges come an cf_batch_skins header,
 *   skin_count cf_batch_skin and vertex_count cf_batch_weights. Each vertex's
 *   joint indices are into the buffer's palette (palette_size entries): skin s
 *   owns entries palette_base .. palette_base + its CF_EVENT_SKIN joint_count - 1,
 *   entry = that skin joint's skeleton joint world matrix x its inverse bind
 *   (LLSkinningUtil::initSkinningMatrixPalette). CF_EVENT_SKIN for every skin is
 *   sent before the buffer. Rigged draws are drawn as skinned (world space): no
 *   model matrix (matrix_key 0).
 *   A flexi buffer (CF_BATCH_BUFFER_FLEXI: it holds a flexible prim's faces) is bent by
 *   the renderer, which simulates the prims (Firestorm's LLVolumeImplFlexible) and skins
 *   the buffer as it does a rigged one. A flexi prim is built straight, at rest, with
 *   CF_FLEXI_RINGS rings along its length. After the ranges come an cf_batch_flexis
 *   header, block_count cf_batch_flexi and vertex_count cf_batch_weights (one palette
 *   entry each, weight 1). A flexi block owns CF_FLEXI_RINGS palette entries, one per
 *   ring from the base to the tip; the buffer's other vertices are rigid, in blocks of
 *   one entry (their draws' model matrix). The renderer draws the whole buffer skinned,
 *   in world space: it ignores the draws' matrix_key.
 * - CF_EVENT_BATCH_BUFFERS_RELEASED: buffers no draw uses any more.
 * - CF_EVENT_BATCH_GROUP: a spatial group's draws (resent whole when the group is
 *   rebuilt). Each draw is one LLDrawInfo: a buffer range, Firestorm's render
 *   pass, the model matrix it is drawn with, and its material as an
 *   cf_object_face (textures, alpha mode, specular, PBR factors and transforms);
 *   the face colour is white (the vertices carry it).
 * - CF_EVENT_BATCH_GROUPS_RELEASED: groups that no longer exist.
 * - CF_EVENT_BATCH_MATRICES: model matrices (region origins, active linksets'
 *   frames) and texture-animation matrices that changed, by key.
 * - CF_EVENT_BATCH_VISIBLE: the groups Firestorm draws this frame for the main
 *   camera (its cull, occlusion and render map); sent when the set changes.
 *   Shadow views are the renderer's to cull (every group's bounds are given).
 */
enum cf_batch_group_flags
{
    CF_BATCH_GROUP_STATIC = 1,   /* a region partition group (static drawables); else an active linkset's bridge */
    CF_BATCH_GROUP_ATTACHMENT = 2, /* an attachment's bridge (LLAvatarBridge): matrix_key is its cf_attachment
                                      frame_key, composed by the renderer. Also set on a worn animated object's
                                      bridge (with CF_BATCH_GROUP_ANIMATED). */
    CF_BATCH_GROUP_ANIMATED = 4,   /* an animated object's bridge (LLControlAVBridge): its rigged draws are skinned to
                                      the control avatar whose cf_avatar.frame_key is this group's matrix_key */
};

enum cf_batch_buffer_flags
{
    CF_BATCH_BUFFER_RIGGED = 1,  /* skinned by the renderer: skins and weights follow the ranges */
    CF_BATCH_BUFFER_FLEXI = 2,   /* holds flexible prims, bent by the renderer: blocks and weights follow the ranges */
};

enum cf_batch_draw_flags
{
    CF_BATCH_DRAW_VERTEX_ALPHA = 1,    /* multiply alpha by the vertex colour's alpha (alpha pool passes); otherwise
                                          the vertex alpha holds Firestorm's shiny level and is not alpha */
    CF_BATCH_DRAW_LINEAR_COLOR = 2,    /* the vertex colour is linear (GLTF base colour); else sRGB (TE colour) */
    CF_BATCH_DRAW_SHADOW_ONLY = 4,     /* a merged shadow caster: every opaque draw of one buffer with one model
                                          matrix (and sidedness) in one index run; shadow views only, never shaded */
    CF_BATCH_DRAW_NO_SHADOW = 8,       /* an opaque draw a SHADOW_ONLY draw casts for: no shadow of its own */
    CF_BATCH_DRAW_RIGGED = 16,         /* in a rigged buffer: drawn skinned, in world space (matrix_key 0) */
    CF_BATCH_DRAW_EMISSIVE = 64,       /* an alpha draw whose buffer carries glow (TYPE_EMISSIVE): after its colour,
                                          it adds its glow (LLDrawPoolAlpha::renderEmissives), sorted with the alpha;
                                          every alpha draw also dims the glow behind it by its alpha */
    CF_BATCH_DRAW_LEGACY_BUMP = 128,   /* legacy bumpiness (PASS_BUMP, bumpF): face.normal_map is the bump's normal
                                          map, sampled with uv1, which is uv0 for these vertices; the texture
                                          animation moves it with the diffuse map (bumpV's texture_matrix0) */
    CF_BATCH_DRAW_WATER_EXCLUSION = 256, /* API 69: a Firestorm water exclusion surface (PASS_INVISIBLE: an opaque
                                          invisiprim face, the build tools' "Hide water"). Never shown or shadowed:
                                          LLDrawPoolWaterExclusion draws it black, depth tested, over the water
                                          planes drawn white into the exclusion mask; the water is not drawn where
                                          the mask is 0. Face material unused. */
};

enum cf_batch_glow_flags
{
    CF_BATCH_GLOW_RIGGED = 1,          /* in a rigged buffer: drawn skinned, in world space (matrix_key 0) */
    CF_BATCH_GLOW_PBR = 2,             /* PASS_GLTF_GLOW: glows by the emissive colour's brightest channel (factor x
                                          map); else by the diffuse texture's alpha */
};

/* A glow draw (Firestorm's glow passes, PASS_GLOW / PASS_GLTF_GLOW and their rigged forms; LLDrawPoolGlow): drawn
   again into the glow only, never shaded or shadowed; the glow strength is the vertex glow (cf_batch_vertex
   emissive[3]). Compact: only what the glow needs. */
typedef struct cf_batch_glow
{
    uint64_t buffer_id;
    uint64_t matrix_key;               /* model matrix, or 0 (CF_BATCH_GLOW_RIGGED) */
    uint64_t texture_matrix_key;       /* texture animation matrix, or 0 */
    uint32_t range_index;              /* cf_batch_buffer ranges[] */
    uint32_t flags;                    /* cf_batch_glow_flags */
    uint32_t texture_count;            /* the UUIDs that follow: 0 = none (white), 1 = the diffuse texture (PBR: the
                                          emissive map), more = an indexed draw's diffuse textures (emissive[0]) */
    float    emissive[3];              /* PBR: the emissive factor (linear) */
    cf_texture_transform emissive_transform;   /* PBR: the emissive map's transform */
} cf_batch_glow;                       /* 72 bytes, then texture_count x 16-byte UUIDs (null = white) */

typedef struct cf_batch_vertex   /* Unity's attribute order: position, normal, tangent, colour, texture coordinates */
{
    float   position[3];
    float   normal[3];
    float   tangent[4];          /* w = handedness; (1,0,0,1) when the buffer has no tangents */
    uint8_t color[4];
    float   uv0[2];
    float   uv1[2];              /* = uv0 when the buffer has no TEXCOORD1 */
    float   uv2[2];              /* = uv0 when the buffer has no TEXCOORD2 */
    uint8_t emissive[4];         /* [0] = the texture index in its draw's texture list (indexed draws, else 0),
                                    [3] = glow * 255 (uv3) */
} cf_batch_vertex;               /* 72 bytes */

typedef struct cf_batch_range
{
    uint32_t index_start;
    uint32_t index_count;
    uint32_t vertex_start;
    uint32_t vertex_count;
} cf_batch_range;

/* CF_EVENT_OBJECT_KEYS (API 58) */
typedef struct cf_object_key_entry
{
    uint32_t object_id;          /* cf_object_instance.object_id (also attachments' and avatars') */
    uint32_t reserved;           /* 0 */
    uint64_t object_key;         /* its cf object key (UUID folded to 64 bits), 0 if unknown */
} cf_object_key_entry;           /* 16 bytes */

/* CF_EVENT_BATCH_PICK (API 58) */
typedef struct cf_batch_pick
{
    uint32_t group_id;
    int32_t  count;
} cf_batch_pick;                 /* then count x cf_batch_pick_span */

enum cf_batch_pick_flags
{
    CF_BATCH_PICK_ATTACHMENT = 1, /* the object is worn (an attachment prim) */
    CF_BATCH_PICK_RIGGED = 2,     /* a rigged face (skinned by the renderer) */
};

typedef struct cf_batch_pick_span
{
    uint64_t buffer_id;          /* cf_batch_buffer.id */
    uint64_t object_key;         /* the prim's cf object key (its UUID folded to 64 bits, as the camera's) */
    uint32_t vertex_start;       /* the face's vertices in the buffer (LLFace::getGeomIndex / getGeomCount) */
    uint32_t vertex_count;
    int32_t  face;               /* the face's texture entry index (LLFace::getTEOffset) */
    uint32_t flags;              /* cf_batch_pick_flags */
} cf_batch_pick_span;            /* 32 bytes */

typedef struct cf_batch_buffer
{
    uint64_t id;
    int32_t  vertex_count;
    int32_t  index_count;
    int32_t  range_count;
    uint32_t flags;              /* cf_batch_buffer_flags */
} cf_batch_buffer;               /* then vertex_count x cf_batch_vertex, index_count x uint16_t (padded to 4 bytes),
                                    range_count x cf_batch_range. The last ranges may be merged shadow runs: copies of
                                    several draws' indices appended after Firestorm's (CF_BATCH_DRAW_SHADOW_ONLY).
                                    CF_BATCH_BUFFER_RIGGED: then cf_batch_skins, skin_count x cf_batch_skin,
                                    vertex_count x cf_batch_weights.
                                    CF_BATCH_BUFFER_FLEXI: then cf_batch_flexis, block_count x cf_batch_flexi,
                                    vertex_count x cf_batch_weights. */

typedef struct cf_batch_skins
{
    int32_t  skin_count;
    int32_t  palette_size;       /* sum of the skins' joint counts */
} cf_batch_skins;

typedef struct cf_batch_skin
{
    uint64_t skin_key;           /* CF_EVENT_SKIN key */
    uint32_t palette_base;       /* its joints' first palette entry */
    uint32_t joint_count;
} cf_batch_skin;

typedef struct cf_batch_weights
{
    uint16_t joints[4];          /* palette entries */
    float    weights[4];         /* normalised (LLSkinningUtil::getPerVertexSkinMatrix) */
} cf_batch_weights;              /* 24 bytes */

#define CF_FLEXI_RINGS 9            /* a flexi prim's rings: (1 << FLEXIBLE_OBJECT_MAX_SECTIONS) + 1 */

typedef struct cf_batch_flexis
{
    int32_t  block_count;
    int32_t  palette_size;       /* sum of the blocks' palette counts */
} cf_batch_flexis;

/* A palette block of a flexi buffer: a flexible prim (object_key != 0, CF_FLEXI_RINGS entries) or the rigid
   vertices drawn with one model matrix (object_key 0, one entry). 80 bytes. */
typedef struct cf_batch_flexi
{
    uint64_t matrix_key;         /* the model matrix its vertices are in the space of (CF_EVENT_BATCH_MATRICES, or
                                    an attachment's frame_key) */
    uint64_t object_key;         /* the flexible prim, the same in every buffer sent for it (its simulation carries
                                    over a rebuilt buffer); 0 = rigid */
    uint32_t palette_base;
    uint32_t palette_count;
    int32_t  softness;           /* LLFlexibleObjectData: simulated sections = 1 << softness (0..3) */
    float    gravity;
    float    air_friction;
    float    wind_sensitivity;
    float    tension;
    float    force[3];           /* user force, region frame, Unity axes */
    float    base[3];            /* the centre of the first ring (the anchor), in the buffer's space */
    float    axis[3];            /* from there to the centre of the last ring, at rest */
} cf_batch_flexi;

typedef struct cf_batch_group
{
    uint32_t group_id;
    int32_t  draw_count;
    uint32_t flags;              /* cf_batch_group_flags */
    int32_t  glow_count;         /* cf_batch_glow records after the draws */
    uint64_t matrix_key;         /* the bounds' frame: 0 = agent space (a region's group); else the bridge's model
                                    matrix (an active linkset's local space) */
    float    bounds_center[3];   /* the group's objects (LLSpatialGroup::mObjectBounds), Unity axes, in that frame */
    float    bounds_radius;
} cf_batch_group;                /* then draw_count x cf_batch_draw, then glow_count x (cf_batch_glow + its UUIDs) */

#define CF_BATCH_MAX_TEXTURES 16    /* LLGLSLShader::sIndexedTextureChannels (Firestorm's RenderMaxTextureIndex default) */

typedef struct cf_batch_draw
{
    uint64_t       buffer_id;
    uint32_t       range_index;  /* cf_batch_buffer ranges[] */
    uint32_t       pass;         /* LLRenderPass::PASS_* */
    uint64_t       matrix_key;   /* model matrix (CF_EVENT_BATCH_MATRICES) */
    uint64_t       texture_matrix_key; /* texture animation matrix, or 0 */
    uint32_t       flags;        /* cf_batch_draw_flags */
    uint32_t       reserved;
    cf_object_face face;         /* material: textures, alpha mode, specular, PBR; colour white */
    uint32_t       texture_count;  /* an indexed draw (Firestorm's texture batching, LLDrawInfo::mTextureList): its
                                      diffuse textures, each vertex picking one (cf_batch_vertex.emissive[0]); 0 = one
                                      texture, face.texture. Plain legacy faces only (no normal/specular maps, no PBR). */
    uint32_t       reserved2;
    uint8_t        texture_list[CF_BATCH_MAX_TEXTURES][16];   /* UUIDs; null = no texture (white) */
} cf_batch_draw;                 /* 544 bytes */

enum cf_batch_matrix_kind
{
    CF_BATCH_MATRIX_MODEL = 0,   /* object_to_world / world_to_object, Unity packed float3x4, absolute heights */
    CF_BATCH_MATRIX_TEXTURE = 1, /* texture: transform (applies to uv0) */
};

/* cf_batch_matrix.flags */
enum cf_batch_matrix_flags
{
    /* A spinning child prim's own matrix (target omega, llTargetOmega, on a prim that is not its linkset's root,
       in a linkset that does not move): angular_velocity is that prim's own spin (rad/s about a world axis,
       time dilated, Unity axes), velocity and acceleration are 0. The renderer turns object_to_world about its
       origin by |w| t, t from the cf_frame this record came in. The library sends it again only when where the
       spin starts from changes (a server update, the root moved, a new rate), not as the prim turns. */
    CF_BATCH_MATRIX_SPIN = 1,
};

/* 176 bytes. A model matrix's velocities (see Motion) are its linkset root's, as Firestorm interpolates it
   (0 for region matrices, static, selected or non-interpolated objects); the rotation turns about the
   matrix's own origin (object_to_world's translation). CF_BATCH_MATRIX_SPIN: the prim's own spin instead. */
typedef struct cf_batch_matrix
{
    uint64_t key;
    uint32_t kind;               /* cf_batch_matrix_kind */
    uint32_t flags;              /* cf_batch_matrix_flags (model matrices) */
    float    object_to_world[12];
    float    world_to_object[12];
    cf_texture_transform texture;
    float    velocity[3];        /* m/s, Unity axes */
    float    acceleration[3];    /* m/s^2, Unity axes */
    float    angular_velocity[3];/* rad/s, world axis */
    uint32_t reserved2;          /* 0 */
} cf_batch_matrix;

/* ---- Camera (CF_EVENT_CAMERA) ---------------------------------------------------
 *
 * The library runs Firestorm's camera (LLAgentCamera: third person behind the
 * avatar, scroll-wheel zoom, alt-click orbit, mouselook, scripted follow
 * cameras, sit cameras) and sends where it is whenever it changes. Unity axes,
 * relative to the agent region's origin, absolute height (as cf_set_camera()
 * takes it). cf_set_camera_control(1) hands the camera to the renderer
 * instead (a debug free camera): the library then uses what cf_set_camera()
 * reports, and this event follows it.
 */
typedef struct cf_camera
{
    float    position[3];
    float    forward[3];         /* unit */
    float    up[3];              /* unit */
    float    vertical_fov;       /* radians (Firestorm's CameraAngle, zoomed) */
    float    near_clip;          /* metres */
    float    far_clip;           /* metres (the draw distance) */
    int32_t  mode;               /* 0 third person, 1 mouselook, 2 customize avatar, 3 follow (ECameraMode) */
    float    velocity[3];        /* m/s: how the library moved it over its last frame (see Motion) */
    float    angular_velocity[3];/* rad/s, world axis: how the library turned it over its last frame */
} cf_camera;                     /* 76 bytes */

/* ---- HUD (CF_EVENT_HUD) ---------------------------------------------------------
 *
 * The agent's HUD attachments draw over the world in their own space, as
 * llviewerdisplay.cpp render_hud_attachments() / get_hud_matrices() do: the
 * HUD attachment points hang from the agent's screen joint, which scales their
 * offsets by (1, aspect, 1) (LLVOAvatarSelf::updateCharacter()); HUD prims are
 * cf_attachment records with CF_ATTACHMENT_HUD, relative to their point as any
 * attachment. The view is get_hud_matrices()'s: view = HUD space (Unity axes)
 * -> camera space (OpenGL convention, looking down -z, as Unity's
 * Camera.worldToCameraMatrix), projection = camera space -> OpenGL clip space
 * (as Unity's Camera.projectionMatrix). Both column-major, as Unity's
 * Matrix4x4. Draw the HUD with them over the world, depth cleared.
 */
typedef struct cf_hud
{
    int32_t  visible;            /* 0: no HUD attachments (or HUDs hidden) */
    float    zoom;               /* LLAgentCamera::mHUDCurZoom */
    float    view[16];           /* HUD space -> camera space, column-major */
    float    projection[16];     /* camera space -> clip space, column-major */
    int32_t  point_count;
} cf_hud;

typedef struct cf_hud_point
{
    int32_t  id;                 /* attachment point id (31..38) */
    float    position[3];        /* in HUD space */
    float    rotation[4];
} cf_hud_point;

typedef struct cf_attachment
{
    uint32_t object_id;
    uint32_t avatar_id;          /* cf_avatar.avatar_id */
    int32_t  point;              /* attachment point id */
    uint32_t flags;              /* cf_attachment_flags */
    uint64_t geometry_key;
    int32_t  face_count;
    /* Bit per cf_bake whose bake-on-mesh placeholder a face of this prim
       uses. LLVOAvatar::updateMeshVisibility hides the system body parts of
       every bake any worn prim uses (how BOM mesh bodies hide the body). */
    uint32_t bake_mask;
    float    position[3];        /* relative to the attachment point, Unity axes */
    float    rotation[4];
    float    scale[3];
    uint64_t frame_key;          /* CF_ATTACHMENT_BATCHED: the linkset's batch model matrix key, else 0 */
    float    frame_position[3];  /* CF_ATTACHMENT_BATCHED: the linkset root's offset from the point, Unity axes */
    float    frame_rotation[4];
    uint32_t reserved;
} cf_attachment;                 /* 112 bytes */

/*
 * CF_EVENT_TERRAIN_MATERIALS json:
 *   { "handle": "<region handle>", "mode": "legacy" | "pbr",
 *     "layers": [ 4 x { "base": key, "normal": key or "", "mask": key or "",
 *                       "base_color": [r,g,b,a] (linear),
 *                       "st": [scale_u, scale_v, offset_u, offset_v] } ] }
 * Keys name CF_EVENT_TEXTURE textures. "st" maps the region's 0..1 UV
 * (cf_terrain_vertex.u0/v0) to the layer's texture coordinates. In "pbr"
 * mode "mask" is HDRP mask-map layout: R metallic, G occlusion, B 0,
 * A smoothness.
 */

/* Payload of CF_EVENT_TERRAIN_MASK: this header, then the full mip chain.
   Linear (not sRGB) RGBA8 blend weights for HDRP LayeredLit's layer mask:
   R = layer 1, G = layer 2, B = layer 3, A = layer 0; they sum to 1. */
typedef struct cf_terrain_mask
{
    uint64_t region_handle;
    int32_t  width;
    int32_t  height;
    int32_t  mip_count;
    int32_t  format;            /* cf_pixel_format */
} cf_terrain_mask;

/*
 * Coordinates: everything handed to the renderer is in Unity space
 * (x = east, y = up, z = north, metres), relative to the agent's region
 * origin. Region handles are SL's global (x << 32 | y) in metres.
 */

/* One terrain vertex, interleaved. 40 bytes. */
typedef struct cf_terrain_vertex
{
    float px, py, pz;   /* region-local position (x east, y up, z north) */
    float nx, ny, nz;   /* unit normal */
    float u0, v0;       /* region UV 0..1 (blend mask lookup) */
    float u1, v1;       /* region-local metres east/north (texture tiling) */
} cf_terrain_vertex;

/* Payload of CF_EVENT_TERRAIN_PATCH: this header, immediately followed by
   vertices_per_edge * vertices_per_edge cf_terrain_vertex, rows going
   north (j), each row going east (i). Triangles are not included: every
   patch uses the same grid topology. */
typedef struct cf_terrain_patch
{
    uint64_t region_handle;
    int32_t  patch_x;            /* patch column, east */
    int32_t  patch_y;            /* patch row, north */
    int32_t  patches_per_edge;
    int32_t  vertices_per_edge;  /* 17 */
    float    min_height;
    float    max_height;
} cf_terrain_patch;

/* Log levels for cf_config.log_level and CF_EVENT_LOG codes. */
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
    int32_t     type;       /* cf_event_type */
    int32_t     code;       /* meaning depends on type */
    const char* text;       /* never NULL; may be "" */
    const char* json;       /* never NULL; may be "" */
    const void* data;       /* binary payload or NULL; valid until the next cf_poll_event() */
    int32_t     data_size;  /* bytes at data */
    int32_t     reserved;
} cf_event;

/* ---- Configuration ----------------------------------------------------- */
typedef struct cf_config
{
    /* Directory holding message_template.msg, message.xml and
       ca-bundle.crt. NULL = the directory libcrystalfrost.dll is in. */
    const char* data_dir;
    /* Viewer channel reported to the grid. NULL = "libcrystalfrost". */
    const char* channel;
    int32_t     version_major;
    int32_t     version_minor;
    int32_t     version_patch;
    int32_t     version_build;
    int32_t     log_level;      /* cf_log_level; minimum level forwarded as events */
    int32_t     log_messages;   /* nonzero: one CF_EVENT_MESSAGE per inbound UDP message */
    /* HTTP User-Agent sent with every request the library makes (login,
       capabilities, event queue, assets). NULL or "" = derived from the
       channel and version: "<channel> <major>.<minor>.<patch> (<build>)". */
    const char* user_agent;
    /* Terrain blend mask resolution in texels per metre (1-8). 0 = 4. */
    int32_t     terrain_mask_texels_per_meter;
    /* Asset texture format: 0 = compressed (CF_PIXEL_BC1 opaque, CF_PIXEL_BC3
       with alpha), CF_PIXEL_RGBA8 = uncompressed. Library-composed textures
       (terrain) are always RGBA8. */
    int32_t     texture_format;
    /* Largest texture edge in pixels; bigger textures decode at a lower
       resolution. 0 = 1024. */
    int32_t     max_texture_size;
    /* Disk cache folder (Firestorm's asset cache, LLDiskCache: downloaded
       textures and meshes). Created if missing. NULL or "" = no disk cache.
       Use a folder of its own, not a Firestorm viewer's cache. */
    const char* cache_dir;
    /* No longer used: the FSDiskCacheSize preference sizes the disk cache
       (purged from the oldest files above FSDiskCacheHighWaterPercent, down
       to FSDiskCacheLowWaterPercent), as in Firestorm. Kept for the ABI. */
    int32_t     cache_size_mb;
    /* Settings to set after Firestorm's settings files and its settings mode
       (settings_firestorm.xml on first run), as Firestorm's command line
       "--set NAME VALUE" does: a JSON object {"Name": value, ...}; a name
       may be "Group.Name" (default group Global). Values are given as
       Firestorm parses them from the command line (strings; numbers and
       booleans are converted to their text). NULL or "" = none. */
    const char* settings_overrides;
} cf_config;

typedef struct cf_login_params
{
    const char* login_uri;      /* NULL = Second Life main grid */
    const char* first;          /* first name, or full username */
    const char* last;           /* NULL or "" = "Resident" */
    const char* password;       /* plaintext; hashed inside cf_login(), never stored */
    const char* start;          /* "last", "home" or "uri:Region&x&y&z"; NULL = "last" */
    int32_t     agree_to_tos;   /* nonzero after the user accepted a ToS prompt */
    int32_t     read_critical;  /* nonzero after the user read a critical message */
    const char* mfa_token;      /* optional; answer to an mfa_challenge */
    const char* mfa_hash;       /* optional; remembered MFA hash */
} cf_login_params;

/* ---- Functions --------------------------------------------------------- */

/* Returns CF_API_VERSION as compiled into the DLL. */
CF_API int32_t CF_CALL cf_api_version(void);

/* Returns a static, human-readable build description. */
CF_API const char* CF_CALL cf_build_info(void);

/* Starts the network thread and initializes Firestorm's subsystems.
   Blocks until initialization finishes. Call once per process. */
CF_API int32_t CF_CALL cf_init(const cf_config* config);

/* Begins logging in. Progress and results arrive as events. */
CF_API int32_t CF_CALL cf_login(const cf_login_params* params);

/* Begins a clean logout. CF_EVENT_LOGGED_OUT follows. */
CF_API int32_t CF_CALL cf_logout(void);

/* Copies the next pending event into *out. Returns 1 if an event was
   returned, 0 if the queue is empty, or a negative cf_result. */
CF_API int32_t CF_CALL cf_poll_event(cf_event* out);

/* Returns the current cf_state, or a negative cf_result. */
CF_API int32_t CF_CALL cf_get_state(void);

/* Tells the library where the camera is and where it looks, in Unity space
   relative to the agent region's origin (absolute height): position, unit
   forward and up vectors, and the vertical field of view in degrees. Used to
   pick object levels of detail, and sent to the region in AgentUpdate (its
   interest list sends what the camera can see first). Cheap; call every
   frame. */
CF_API void CF_CALL cf_set_camera(float x, float y, float z,
                                  float forward_x, float forward_y, float forward_z,
                                  float up_x, float up_y, float up_z,
                                  float vertical_fov_degrees);

/* Who moves the camera: 0 = the library's Firestorm camera (CF_EVENT_CAMERA;
   cf_set_camera() is ignored), 1 = the renderer (a debug free camera reported
   with cf_set_camera()), 2 = the renderer runs Firestorm's camera itself (see
   Renderer camera). Any thread. */
CF_API void CF_CALL cf_set_camera_control(int32_t renderer);

/* Renderer camera (see Renderer camera; cf_set_camera_control(2)): the renderer's camera after its frame,
   with `changed`, control_flags and the request flags (cf_camera_state). Never blocks; one calling thread
   (the renderer's main thread). */
CF_API void CF_CALL cf_set_camera_state(const cf_camera_state* state);

/* Renderer camera: an alt-click focus pick (cf_camera_pick_request: the click and the renderer's camera for
   that frame). The library takes the camera into LLViewerCamera, picks (LLPickInfo::fetchResults(), Firestorm's
   pickAsync arguments) and answers with one CF_EVENT_CAMERA_PICK; it sets no focus. Never blocks. Any thread. */
CF_API void CF_CALL cf_camera_pick(const cf_camera_pick_request* request);

/* Renderer animation (see Renderer animation): 1 = the renderer runs the motion controller and
   draws its pose; 0 = it draws CF_EVENT_AVATAR_MOTIONS as before. Takes effect at the library's
   next frame (turning it on: every shown avatar joins; see Joining mid-play). Any thread. */
CF_API void CF_CALL cf_set_animation_control(int32_t renderer);

/* Renderer animation: ask for an animation asset's raw bytes (CF_EVENT_ANIMATION_ASSET answers,
   fetching it first if needed). Never blocks; any thread. */
CF_API void CF_CALL cf_request_animation_asset(const uint8_t uuid[16]);

/* Draw distance in metres (Firestorm's RenderFarClip; 32-1024, default 128).
   Sent to the region as AgentUpdate's Far, which limits how far away it
   sends objects. Like Firestorm, the library asks for half of it (at least
   50 m) on arrival and grows it by a tenth per second, so nearby objects
   come first. It sets (and saves) the RenderFarClip setting, as the
   preferences do; the saved value is used at login. The far clip plane is
   CF_EVENT_CAMERA's far_clip. Any thread. */
CF_API void CF_CALL cf_set_draw_distance(float metres);

/* Settings the renderer applies itself. Firestorm's graphics settings
   (RenderShadowDetail, RenderFSAAType, RenderDepthOfField, ...) drive its GL
   pipeline, which is not in the library; the renderer maps the ones it can
   onto its own. For each claimed setting (a Firestorm settings.xml or
   settings_per_account.xml name) the library sends CF_EVENT_SETTING_CHANGED
   with its value (bool, number or string) once after the claim and whenever
   it changes (the preferences, the debug settings, a dev override). The
   preferences floater draws controls of settings that nothing applies in
   red; a claimed setting's controls are not red. Claim before the
   preferences are first opened, after cf_init. Any thread. */
CF_API void CF_CALL cf_settings_claim(const char* const* names, int32_t count);

/* The WindLight/EEP sky (API 31), as Firestorm draws it.

   Each frame the library runs Firestorm's sky pass (LLDrawPoolWLSky) and
   records it: a list of draws in Firestorm's order, each naming the GLSL
   program it used and carrying every uniform that program held at the
   draw (named as in Firestorm's shaders: "sunlight_color", "blue_horizon",
   "cloud_pos_density1", ...), the textures it bound (by sampler uniform
   name, or "unit0".."unit3" for fixed texture units; asset ids) and the
   modelview it drew with. The renderer replays the list with its own ports
   of those programs.

   Coordinates are the library's agent space (SL axes, metres), relative to
   the camera: the modelview starts as a translation by minus the camera's
   origin (the camera's rotation and projection are the renderer's), so the
   sky's geometry ends up centred on the camera. */
typedef enum cf_sky_draw_kind
{
    CF_SKY_DRAW_DOME  = 0,  /* the sky dome strips (cf_sky_frame.dome), sky or clouds program */
    CF_SKY_DRAW_STARS = 1,  /* the stars (cf_sky_frame.stars), first vertex_count vertices as triangles */
    CF_SKY_DRAW_SUN   = 2,  /* the sun disc quad (quad) */
    CF_SKY_DRAW_MOON  = 3,  /* the moon quad (quad) */
    CF_SKY_DRAW_GLOBALS = 4, /* no geometry: the environment uniforms another program gets ("Deferred Soften
                               Shader": the deferred lighting, whose sky branch applies sky_hdr_scale and
                               classic_mode to the sky's colour; "Water Shader", "Underwater Shader"; the passes
                               after lighting: "Haze Shader" (sun_dir, moon_dir and waterPlane in agent space),
                               "Luminance", "Exposure", "Deferred Tonemap Post Process" (the flags cf_no_post and
                               cf_legacy_gamma pick Firestorm's program variants); "Water Haze Shader" (API 56:
                               pipeline.cpp doWaterHaze(), after the haze: above_water is 1 above the water, where
                               it draws the water patches with a depth test, and -1 below, where it is a full screen
                               pass)) */
    CF_SKY_DRAW_WATER = 5   /* API 56: the water (lldrawpoolwater.cpp renderPostDeferred()), program "Water Shader",
                               or "Underwater Shader" when the camera is under water. No geometry of its own: it
                               draws cf_sky_frame.water (every patch) with the draw's modelview. Recorded only while
                               the camera is below 1024 m (getNumPostDeferredPasses()). Its uniforms are Firestorm's
                               (bumpMap / bumpMap2 normal maps, blend_factor, waterHeight, time, eyeVec, specular,
                               waveDir1/2, lightDir, normScale, fresnelScale/Offset, blurMultiplier, refScale,
                               exposure, tonemap_*, sun_up_factor, lightnorm, camPosLocal, the SG_WATER environment
                               values waterFogColor, waterFogColorLinear, waterFogDensity, waterFogKS, waterPlane ...)
                               plus cf_water_normal_mips (RenderWaterMipNormal: 1 sample the normal maps with mips,
                               anisotropic; 0 point sampled). The renderer supplies screenTex / depthMap (the scene
                               before the water, Firestorm's mWaterDis) and exclusionTex (white: CF-CUT, no water
                               exclusion surfaces). */
    /* 6: retired (API 57..59: CF_SKY_DRAW_WATER_PRIM) */
} cf_sky_draw_kind;

typedef struct cf_sky_value
{
    const char* name;       /* the GLSL uniform name */
    float       v[16];      /* the first count values are set (vec: 1-4, mat3: 9, mat4: 16, column-major) */
    int32_t     count;
} cf_sky_value;

typedef struct cf_sky_texture_bind
{
    const char* name;           /* the sampler uniform ("cloud_noise_texture", "diffuseMap", ...) or "unitN" */
    uint8_t     texture_id[16]; /* the texture's asset id. The library delivers it as raw data (CF_TEXTURE_LINEAR,
                                   key "<uuid>:linear"): Firestorm's shaders read the values undecoded */
} cf_sky_texture_bind;

typedef struct cf_sky_draw
{
    const char*                program;     /* Firestorm's program name ("Deferred Windlight Sky Shader", ...) */
    int32_t                    kind;        /* cf_sky_draw_kind */
    float                      modelview[16]; /* column-major (GL) */
    const cf_sky_value*        values;
    int32_t                    value_count;
    const cf_sky_texture_bind* textures;
    int32_t                    texture_count;
    float                      quad[12];    /* sun/moon: the 4 corners (x,y,z), Firestorm's vertex order: texcoords
                                               (0,1) (0,0) (1,1) (1,0), triangles 0-2-1 and 1-2-3 */
    int32_t                    vertex_count; /* stars: the vertices drawn; sun/moon: 4 */
} cf_sky_draw;

typedef struct cf_sky_mesh
{
    uint32_t        version;        /* changes when the geometry changed: upload again only then */
    const float*    positions;      /* x,y,z,w per vertex */
    const float*    texcoords;      /* u,v per vertex, or NULL */
    const uint8_t*  colors;         /* r,g,b,a per vertex, or NULL */
    int32_t         vertex_count;
    const uint16_t* indices;        /* the dome: a triangle strip; the stars: NULL */
    int32_t         index_count;
} cf_sky_mesh;

/* A local light Firestorm's deferred lighting draws this frame (API 32): the light programs (multiPointLightF.glsl,
   spotLightF.glsl) light a surface point at distance d from center when d < size, fading by
   deferredUtil.glsl calcLegacyDistanceAttenuation(d / size, falloff). Agent space. */
typedef struct cf_local_light
{
    float   center[3];
    float   size;           /* the light's reach: its radius * 1.5 */
    float   color[3];       /* linear RGB, the intensity included */
    float   falloff;        /* 0 .. 1 */
    int32_t spot;           /* a projector (Firestorm's spot light program), described below (API 33) */
    /* Projectors: Firestorm's projection frustum (pipeline.cpp setupSpotLight()), agent space, as spotLightF.glsl
       uses it: proj_mat from origin/forward/up/fov/aspect/near_clip/far_clip, proj_n = forward, proj_origin =
       origin, proj_focus = focus, proj_range = far_clip - near_clip, proj_ambiance = ambiance. proj_lod is
       log2 of the projected texture's width as the renderer has it loaded (Firestorm: img->getWidth() of the bound
       GL image; 32, white.tga, when there is no texture). */
    float   origin[3];      /* the frustum's apex */
    float   forward[3];     /* the direction it projects in (unit) */
    float   up[3];          /* the projection's up (unit): the texture's +v. Its +u is along right, where
                               (right, up, forward) is the frustum's frame as Firestorm's light matrix has it
                               (right = up x -forward in SL's right-handed axes) */
    float   fov;            /* vertical field of view, radians */
    float   aspect;         /* width / height */
    float   near_clip;      /* from the apex */
    float   far_clip;       /* from the apex */
    float   focus;
    float   ambiance;
    uint8_t texture_id[16]; /* the projected texture (all zero: white). The library holds it for the renderer
                               (colour, key "<uuid>") while it is in the frame. */
    int32_t shadow_index;   /* 0 or 1: one of Firestorm's two shadowed projectors; -1: no shadow */
    float   shadow_fade;    /* the shadow's strength, 0..1 (it fades in and out as the two change) */
} cf_local_light;

/* One of Firestorm's eight forward light slots (API 44; LLLightState as syncLightState() packs it) */
typedef struct cf_hw_light
{
    float   position[3];    /* light_position.xyz (agent space; w is 1 for local lights) */
    float   direction[3];   /* light_direction: the spot axis (agent space, unit); zero for point lights */
    float   diffuse[3];     /* light_diffuse: linear colour times the light's fade; black for an empty slot */
    float   attenuation[4]; /* light_attenuation: linear attenuation, quadratic attenuation (falloff + 1),
                               1 for a point light / 0 for a spot light, ambiance */
    float   size;           /* light_deferred_attenuation.x: radius * 1.5 */
    float   falloff;        /* light_deferred_attenuation.y: the deferred falloff */
} cf_hw_light;

/* One of Firestorm's water objects (API 56), as LLWorld::updateWaterObjects() and LLSurface place them: each
   region's own water, "hole" water where no region is connected (within 256 or 512 m of the agent's region) and the
   eight edge (void) patches that stretch to the horizon. Its quads are in cf_sky_frame.water: vertices first_vertex ..
   first_vertex + vertex_count - 1, triangle-list indices first_index .. first_index + index_count - 1, which count
   from first_vertex (draw them with first_vertex as the base vertex). The grid is LLVOWater::updateGeometry()'s: 8 x 8
   quads per 256 m with transparent water, 1 per 256 m without, at most 8 per side x those. */
typedef struct cf_water_patch
{
    float   center[3];      /* agent space; z = the water surface height */
    float   size[2];        /* x, y extent, metres */
    int32_t edge;           /* 1: void/edge water (LLVOVoidWater), 0: region or hole water */
    int32_t region;         /* 1: a region's own water, 0: hole/edge water (it uses the agent region's height) */
    int32_t first_vertex;
    int32_t vertex_count;
    int32_t first_index;
    int32_t index_count;
} cf_water_patch;

/* ---- Hover text (API 59, CF_EVENT_HOVER_TEXT; object fields API 60) ------------------------------------------
 *
 * Firestorm's LLHUDText, split: the library keeps each object's llSetText text and colour, runs LLHUDText::setString()'s
 * RLVa filters (@showhovertext*, @showloc, @shownames, @shownearby: the text arrives filtered, or empty when RLVa hides
 * it) and LLViewerObject::updateText()'s anchor (render position + 0.6 x scale z). The renderer fades, wraps, culls and
 * draws it (the compartment's LLHUDText). Invisible text (alpha 0) is sent as the object holds it, unfiltered:
 * nothing shows it, and the renderer may read it (Crystal Frost water prims, the renderer's own feature).
 *
 * Placement: with motion_key 0, position is where the anchor is (agent space, absolute height, Unity axes; HUD space on
 * a CF_HOVER_TEXT_HUD text, drawn with the cf_hud matrices); otherwise it moves with that render-clock frame
 * (cf_object_motion's key): draw it at frame x local_position.
 *
 * The object (API 60): object_key names it as the batch pick spans do (cf_batch_pick_span.object_key); object_position
 * and object_rotation are its render position and rotation (agent space, absolute height, Unity axes; HUD space on a
 * HUD), or with motion_key set, object_local_position / object_local_rotation in that frame. object_scale and the
 * shape (API 62) are the prim's: its scale (Unity axes) and its LLVolumeParams as the object holds them (profile and
 * path curve bytes with their hole bits, then the floats), so the renderer can tell what kind of prim it is. */
enum cf_hover_text_shape_flags
{
    CF_HOVER_TEXT_SHAPE_VOLUME = 1,    /* the shape fields are the object's volume parameters */
    CF_HOVER_TEXT_SHAPE_SCULPT = 2     /* a sculpt or mesh (isSculpted() / isMesh()): the parameters don't describe it */
};
enum cf_hover_text_flags
{
    CF_HOVER_TEXT_HUD    = 1,   /* on a HUD attachment (LLHUDText::mOnHUDAttachment) */
    CF_HOVER_TEXT_HIDDEN = 2,   /* setHidden(): an attachment of a muted avatar */
    CF_HOVER_TEXT_WATER_EXCLUSION = 4  /* API 69: the object has a Firestorm water exclusion face ("Hide water": an
                                          opaque invisiprim face in-world, PASS_INVISIBLE). An object with no text gets
                                          a record of its own: no text, colour alpha 0, an id with the top bit set. */
};

/* 16 bytes. */
typedef struct cf_hover_text_header
{
    int32_t count;
    float   fade_distance;      /* FSHudTextFadeDistance (LLHUDText::mFadeDistance) */
    float   fade_range;         /* FSHudTextFadeRange (mFadeRange) */
    float   max_draw_distance;  /* PrimTextMaxDrawDistance, clamped 0..300 */
} cf_hover_text_header;

/* 216 bytes. */
typedef struct cf_hover_text
{
    uint32_t id;                /* stable while the object has text */
    uint32_t flags;             /* cf_hover_text_flags */
    uint64_t motion_key;        /* 0, or the render-clock frame it moves with (see above) */
    float    position[3];       /* the anchor: agent (or HUD) space, Unity axes */
    float    local_position[3]; /* in motion_key's frame */
    float    color[4];          /* llSetText colour and alpha (linear 0..1 as sent, not gamma-corrected) */
    float    radius;            /* getVObjRadius(): the text is pushed this far towards the camera */
    int32_t  text_bytes;        /* UTF-8 bytes that follow (then padding to 4) */
    uint64_t object_key;        /* API 60: the object (its UUID folded to 64 bits) */
    float    object_position[3];        /* API 60: getRenderPosition() */
    float    object_rotation[4];        /* API 60: getRenderRotation(), Unity axes (x, y, z, w) */
    float    object_local_position[3];  /* API 60: in motion_key's frame (motion_key 0: unused) */
    float    object_local_rotation[4];  /* API 60: in motion_key's frame (motion_key 0: identity) */
    float    object_scale[3];   /* API 62: getScale(), Unity axes */
    uint32_t shape_flags;       /* API 62: cf_hover_text_shape_flags */
    uint8_t  profile_curve;     /* LLProfileParams::getCurveType() (hole type in the high bits) */
    uint8_t  path_curve;        /* LLPathParams::getCurveType() */
    uint8_t  shape_reserved[2];
    float    profile_begin, profile_end, profile_hollow;
    float    path_begin, path_end;
    float    path_scale[2], path_shear[2];
    float    path_twist_begin, path_twist_end, path_radius_offset;
    float    path_taper[2];
    float    path_revolutions, path_skew;
    uint32_t reserved2;         /* 0 */
} cf_hover_text;

/* The current EEP water (API 60): LLEnvironment::getCurrentWater()'s values as LLSettingsWater holds them (the
   settings, not the uniforms derived from them). Zeros before there is a water setting. */
typedef struct cf_eep_water
{
    float   fog_color[3];       /* getWaterFogColor() (sRGB) */
    float   fog_density;        /* getWaterFogDensity() */
    float   fog_mod;            /* getFogMod() (underwater fog modifier) */
    float   normal_scale[3];    /* getNormalScale() */
    float   wave1_dir[2];       /* getWave1Dir() */
    float   wave2_dir[2];       /* getWave2Dir() */
    float   fresnel_scale;      /* getFresnelScale() */
    float   fresnel_offset;     /* getFresnelOffset() */
    float   scale_above;        /* getScaleAbove() */
    float   scale_below;        /* getScaleBelow() */
    float   blur_multiplier;    /* getBlurMultiplier() */
    int32_t valid;              /* 1 when there is a water setting */
} cf_eep_water;                 /* 76 bytes */

typedef struct cf_sky_frame
{
    uint32_t           serial;
    const cf_sky_draw* draws;
    int32_t            draw_count;
    const cf_sky_mesh* dome;        /* the dome's strip segments, all drawn by every CF_SKY_DRAW_DOME */
    int32_t            dome_count;
    cf_sky_mesh        stars;
    /* LLEnvironment: the direction the scene is lit from (toward the sun when it is up, else the moon, as the
       deferred lighting picks it; straight north when neither is up), and both
       bodies' directions, agent space (SL axes, unit vectors) */
    float              light_dir[3];
    float              sun_dir[3];
    float              moon_dir[3];
    int32_t            sun_up;
    int32_t            moon_up;
    /* The sun or moon light on opaque surfaces, linear RGB: Firestorm's deferred lighting gives a surface
       (diffuse / PI + specular) * N.L * light_color, so it is the light's illuminance in the renderer's units */
    float              light_color[3];
    /* The camera's origin, agent space (the haze tests it against the water plane) */
    float              camera_origin[3];
    /* The local lights (API 32) */
    const cf_local_light* lights;
    int32_t            light_count;
    /* The light programs' classic_mode uniform (pipeline.cpp renderDeferredLighting(): psky->canAutoAdjust()):
       1 scales their output by 0.9 (API 44) */
    int32_t            classic_mode;
    /* The forward (alpha) programs' classic_mode uniform (llsettingsvo.cpp updateShaderUniforms(): LLRender::sClassicMode,
       the sky can auto adjust and RenderSkyAutoAdjustLegacy is off): their light functions scale by 0.9 and the
       programs their output by 1.1 (API 44) */
    int32_t            forward_classic_mode;
    /* The forward (alpha) programs' local lights (API 44): pipeline.cpp setupHWLights() as LLRender::syncLightState()
       hands them to alphaF.glsl / materialF.glsl / pbralphaF.glsl, slots 0..7. Slot 0 is the sun or moon and slot 1
       is unused (black), as in Firestorm; the shaders' LIGHT_LOOP runs 1..7. Agent space (Firestorm gives them in eye
       space: the renderer applies its own view). */
    cf_hw_light        hw_lights[8];
    /* The water (API 56). water: every patch's quads, agent space (positions x,y,z,1, texcoords u,v; LLVOWater's
       vertex order: per quad (-x,+y) (-x,-y) (+x,+y) (+x,-y), triangles 0-1-2 and 1-3-2), indices per patch (see
       cf_water_patch). water.version changes when the patches change (regions, water heights, the agent's region,
       far clip past 256 m, transparent water, an origin shift). */
    cf_sky_mesh           water;
    const cf_water_patch* water_patches;
    int32_t               water_patch_count;
    float                 water_height;         /* LLEnvironment::getWaterHeight() (the agent's region) */
    int32_t               camera_under_water;   /* LLViewerCamera::cameraUnderWater() */
    int32_t               transparent_water;    /* LLPipeline::sRenderTransparentWater (RenderTransparentWater) */
    cf_eep_water          eep_water;            /* API 60: the current EEP water settings */
} cf_sky_frame;

/* Fills *out with the last recorded sky frame and returns 1, or returns 0
   when it is still have_serial (nothing new) or there is no sky. The
   pointers stay valid until the next call. One reader thread. */
CF_API int32_t CF_CALL cf_sky_get_frame(cf_sky_frame* out, uint32_t have_serial);

/* Firestorm's lightFunc texture (pipeline.cpp createLUTBuffers(): the normalized Blinn-Phong lookup the legacy
   light programs sample at (N.H, glossiness)), RenderSpecularResX x RenderSpecularResY floats, row-major (API 44).
   Firestorm stores it as R16F with linear filtering and clamping. Writes *width and *height; fills out when it holds
   width * height floats (out may be NULL to ask the size). Returns 1, or 0 before the library is ready. */
CF_API int32_t CF_CALL cf_light_func_table(float* out, int32_t capacity, int32_t* width, int32_t* height);

/* ---- Reflection probes (API 34): Firestorm's LLReflectionMapManager. The library places the probes and schedules
   their updates; the renderer captures them (a probe's render_serial bumps when the manager starts a full update of
   it) and reads Firestorm's ReflectionProbeData for the probe ambient. */
#define CF_MAX_REFLECTION_PROBES 256    /* LL_MAX_REFLECTION_PROBE_COUNT */
#define CF_IRRADIANCE_MAP_RESOLUTION 16 /* LL_IRRADIANCE_MAP_RESOLUTION */

typedef struct cf_reflection_probe
{
    uint32_t id;              /* unique for the session (never reused) */
    int32_t  cube_index;      /* Firestorm's cube slot (mCubeIndex): 0 = the default probe. The irradiance cube
                                 array layer, and ref_index[i][0] in cf_reflection_probe_data. Only probes with a
                                 slot (>= 0) are listed. */
    int32_t  is_default;      /* the default probe (mDefaultProbe: follows the camera, 64m up; sky fallback) */
    float    origin[3];       /* agent space capture position (mOrigin) */
    float    radius;          /* influence radius (mRadius) */
    float    near_clip;       /* getNearClip() */
    int32_t  is_box;          /* manual probe with a box influence volume (getReflectionProbeIsBox()) */
    float    box_center[3];   /* box: the object's agent position */
    float    box_rotation[4]; /* box: the object's render rotation, SL quaternion x,y,z,w (agent space) */
    float    box_half_size[3];/* box: scale * 0.5 */
    int32_t  priority;        /* mPriority: 0 automatic, 1 manual */
    int32_t  dynamic;         /* getIsDynamic(): avatars appear in it */
    int32_t  realtime;        /* the manager updates it every frame (detail REALTIME's closest dynamic probe) */
    uint32_t render_serial;   /* bumps when the manager starts a full update of this probe (irradiance pass,
                                 face 0) or, for the realtime probe, every frame: render it again then */
    int32_t  complete;        /* mComplete */
} cf_reflection_probe;

/* Firestorm's ReflectionProbeData (reflectionProbeF.glsl's ReflectionProbes block), as updateUniforms() fills it,
   in the eye space of `modelview` (Firestorm's gGLModelView for the world camera that frame). Matrices column-major
   (GL / LLMatrix4 memory order). */
typedef struct cf_reflection_probe_data
{
    float   modelview[16];                       /* agent -> eye */
    float   ref_box[CF_MAX_REFLECTION_PROBES][16];
    float   ref_sphere[CF_MAX_REFLECTION_PROBES][4];
    float   ref_params[CF_MAX_REFLECTION_PROBES][4];
    int32_t ref_index[CF_MAX_REFLECTION_PROBES][4];
    int32_t ref_neighbor[4096];
    int32_t ref_bucket[256][4];
    int32_t refmap_count;
    float   max_probe_lod;                       /* mMaxProbeLOD */
    int32_t pad[2];
} cf_reflection_probe_data;

typedef struct cf_probe_frame
{
    uint32_t serial;
    int32_t  enabled;          /* LLPipeline::sReflectionProbesEnabled (RenderReflectionsEnabled). With
                                  RenderReflectionProbeLevel 0 (none) Firestorm still keeps the default probe, so
                                  it is listed then too. 0: no probes, the renderer turns the feature off. */
    int32_t  probe_resolution; /* mProbeResolution (RenderReflectionProbeResolution, power of two, 64..512) */
    int32_t  cube_count;       /* mReflectionProbeCount: the irradiance array's layer count */
    const cf_reflection_probe* probes;
    int32_t  probe_count;
    const cf_reflection_probe_data* data;   /* never NULL when enabled */
} cf_probe_frame;

/* Fills *out with the newest probe frame and returns 1, or 0 when it is still have_serial. Pointers valid until
   the next call. One reader thread. */
CF_API int32_t CF_CALL cf_probe_get_frame(cf_probe_frame* out, uint32_t have_serial);

/* ---- RLVa @setoverlay (API 49): RlvOverlayEffect. Firestorm draws each overlay in render_ui() after the world's
   post-processing and render_hud_elements(), before the HUD attachments: its image stretched over the world view,
   modulated by color (tint) and alpha, alpha-blended, in list order. The library keeps the image acquired (the
   renderer gets it as CF_EVENT_TEXTURE) and does the touch blocking itself (@setoverlay_touch). */
typedef struct cf_rlv_overlay
{
    uint8_t  texture[16];       /* CF_EVENT_TEXTURE key (UUID); never zero */
    float    color[3];          /* tint, 0..1 (gGL.color4f, as a UI color) */
    float    alpha;             /* 0..1 */
} cf_rlv_overlay;               /* 32 bytes */

typedef struct cf_rlv_overlay_frame
{
    uint32_t serial;
    const cf_rlv_overlay* overlays;   /* NULL when overlay_count is 0: nothing to draw */
    int32_t  overlay_count;
} cf_rlv_overlay_frame;

/* Fills *out with the newest overlay frame and returns 1, or 0 when it is still have_serial. A new frame only comes
   when the overlays change (tweens publish every frame while they run). Pointers valid until the next call. One
   reader thread. */
CF_API int32_t CF_CALL cf_rlv_overlay_get_frame(cf_rlv_overlay_frame* out, uint32_t have_serial);

/* ---- RLVa login hold (API 52): returns 1 from login until the agent's attachments have rezzed and re-issued their
   restrictions (or 60 seconds), else 0. Kokua's "blind startup": while it is 1 the renderer shows nothing of the world
   and hides its UI. A lock-free read; any thread. */
CF_API int32_t CF_CALL cf_rlv_login_hold(void);
/* ---- Memory statistics (API 50): for the renderer's debug overlay. The library thread gathers them once a
   second. "process_*", "heap_*" and "gpu_*" are the whole process (Unity included); the rest is what the
   library itself holds. */
typedef struct cf_memory_stats
{
    uint64_t process_private_bytes;  /* the process's committed private memory */
    uint64_t process_working_set;    /* the process's resident memory */
    uint64_t heap_committed;         /* all Win32 heaps (HeapSummary): CRT malloc/new of the library, plugins */
    uint64_t heap_allocated;         /*   and Windows components; Unity's own allocators are not in it */
    uint64_t gpu_local_bytes;        /* DXGI video memory this process uses: dedicated (VRAM) */
    uint64_t gpu_nonlocal_bytes;     /*   and shared (system memory; counts in process_private_bytes) */
    uint64_t volume_geometry_bytes;  /* the faces of the objects' unique LLVolumes: positions, normals, UVs,
                                        tangents, weights, indices (the geometry Unity also has as meshes) */
    uint64_t volume_octree_bytes;    /* their raycast octrees (estimated from triangle counts) */
    uint64_t vertex_buffer_bytes;    /* the library's CPU LLVertexBuffers (batched geometry sent to Unity) */
    uint64_t formatted_image_bytes;  /* LLImageFormatted::sGlobalFormattedMemory (encoded images held) */
    uint64_t texture_emitted_bytes;  /* pixel bytes sent to the renderer and still held by it (renderer memory) */
    uint32_t serial;                 /* bumped with each snapshot */
    int32_t  vertex_buffer_count;    /* LLVertexBuffers with storage */
    int32_t  volume_count;           /* unique LLVolumes referenced by objects */
    int32_t  volume_face_count;
    int32_t  raw_image_count;        /* LLImageRaw::sRawImageCount (decoded images alive) */
    int32_t  texture_entries;        /* the texture fetcher's entries */
    int32_t  object_count;           /* gObjectList */
    int32_t  avatar_count;           /* LLCharacter instances */
    int32_t  region_count;           /* LLWorld's regions */
    int32_t  pad;
} cf_memory_stats;

/* Copies the newest snapshot into *out and returns 1, or 0 before the first one. Never blocks. One reader thread. */
CF_API int32_t CF_CALL cf_memory_get_stats(cf_memory_stats* out);


/* Diagnostics: logs (as warnings) every avatar's worn prims with their load
   state on the next network tick. Any thread. */
CF_API void CF_CALL cf_debug_dump_attachments(void);

/* Occlusion (see Occlusion above). Never blocks the caller. cf_set_occlusion_results: any thread.
   cf_set_occluded_objects: one calling thread (the renderer's main thread). */
CF_API void CF_CALL cf_set_occlusion_results(const cf_occlusion_result* results, int32_t count);
CF_API void CF_CALL cf_set_occluded_objects(const uint32_t* object_ids, int32_t count);

/* UI input (see UI above): one JSON operation, e.g.
   {"op":"char","view":"toolbar_view","path":"...","char":97}. Applied on the
   library's thread in order. Any thread. Besides the widget and raw input ops
   (client/cf_ui_bridge.cpp):
     {"op":"notification", "id", "action", ...}  a notification window's answer
     {"op":"model", "channel", "action", ...}    a UI model window's action (see
                                                 UI model windows)
     {"op":"setting", "name", "value"}           sets an existing setting: a
                                                 gSavedSettings control, else a
                                                 gSavedPerAccountSettings one (unknown
                                                 names are ignored with a warning).
                                                 The JSON value is converted to the
                                                 control's type: bool, integer (S32,
                                                 U32), number (F32), string (a JSON
                                                 object or array becomes its JSON
                                                 text), colours / vectors / rects as
                                                 arrays, LLSD controls as is. The
                                                 change reaches claimed settings
                                                 through the settings events.
     {"op":"ui_sound", "name", "force": bool}  a renderer-built widget plays the UI
                                                 sound llui's widget would (make_ui_sound:
                                                 "name" is the sound's setting, e.g.
                                                 "UISndClick"; Firestorm's UI sound
                                                 preferences and volume apply)
     {"op":"ui_texture", "id", "use": bool}      a renderer window shows (use=true)
                                                 or stops showing (false) the texture
                                                 asset "id" (profile pictures, pick
                                                 snapshots): it arrives as
                                                 CF_EVENT_TEXTURE keyed by the id and is
                                                 reference counted with the world's. */
CF_API void CF_CALL cf_ui_input(const char* json);

/* Logs out if needed, stops the network thread and releases resources.
   Blocks for up to a few seconds. The library cannot be re-initialized
   in the same process afterwards. */
CF_API void CF_CALL cf_shutdown(void);

/*
 * Particles (API 45). Firestorm's particle sources (llviewerpartsource.cpp: the script, spiral, beam and chat
 * kinds) live in the library: unpacking, owners, mutes, suspension, which sources run each frame
 * (LLViewerPartSim::updateSimulation()'s checks) and how long they live. The renderer runs the rest every
 * rendered frame: each running source's emission on its own clock (the burst loop of
 * LLViewerPartSourceScript::update(), the spiral/beam/chat updates), the particles (LLViewerPartGroup::updateParticles,
 * the updatePart callbacks, the throttles and counts of LLViewerPartSim), their geometry (LLVOPartGroup::getGeometry)
 * and their back-to-front order (LLParticlePartition). Agent space throughout (SL axes, metres, z up).
 *
 * CF_EVENT_PARTICLE_SOURCES, each library frame anything changed: the simulation's state, then whole records of the
 * sources that changed (new ones included), then the regions whose particles went with them.
 * CF_EVENT_PARTICLE_SOURCES_REMOVED when sources go; a source killed with its particles
 * (LLViewerPartSim::clearParticlesByID(): mutes, the particle editor) has `kill` set, others leave their particles to
 * live out their age (Firestorm's particles hold their source).
 *
 * A source with no texture of its own draws Firestorm's pixiesmall.j2c; it is sent as CF_EVENT_TEXTURE like any
 * texture, under the key in cf_particle_source.texture.
 */

enum cf_particle_source_kind
{
    CF_PARTICLE_SOURCE_SCRIPT = 0,  /* LLViewerPartSourceScript: an object's particle system (LLPartSysData) */
    CF_PARTICLE_SOURCE_SPIRAL = 1,  /* LLViewerPartSourceSpiral (LLHUDEffectSpiral's swirl) */
    CF_PARTICLE_SOURCE_BEAM   = 2,  /* LLViewerPartSourceBeam (selection and edit beams) */
    CF_PARTICLE_SOURCE_CHAT   = 3   /* LLViewerPartSourceChat (EffectScriptChatParticles) */
};

enum cf_particle_source_flags
{
    CF_PARTICLE_SOURCE_RUNS          = 1,  /* update() runs this frame, past its early returns (not dead, owner not
                                              muted, the avatar not too complex, attachments' particles shown, not
                                              suspended, the owner drawn normally): the source's clock advances and
                                              it emits. Otherwise its clock stands still. */
    CF_PARTICLE_SOURCE_HUD           = 2,  /* the source object is a HUD attachment: LL_PART_HUD particles */
    CF_PARTICLE_SOURCE_RESTART       = 4,  /* the source's clock starts again (a new source, or unpackPSS() reset
                                              mLastUpdateTime / mLastPartTime) */
    CF_PARTICLE_SOURCE_HAS_OBJECT    = 8,  /* mSourceObjectp is set (rotation, ribbons' axis, beams) */
    CF_PARTICLE_SOURCE_HAS_TARGET    = 16, /* a target position is known (the target object, or a beam's last known) */
    CF_PARTICLE_SOURCE_TARGET_OBJECT = 32  /* the target is an object (mTargetObjectp) */
};

/* Where a source or target is, every rendered frame. The renderer resolves the frame it moves with (its own motion
   for linksets and avatars, the posed skeleton for attachments and joints) and places the offset in it; when it
   cannot, it uses position and rotation, the library's getRenderPosition() / getRenderRotation() as of this
   frame. */
enum cf_particle_frame_kind
{
    CF_PARTICLE_FRAME_NONE       = 0,   /* the library's position only (static objects, HUD attachments, no object) */
    CF_PARTICLE_FRAME_LINKSET    = 1,   /* key = the linkset's motion key (CF_EVENT_OBJECT_MOTION, the root drawable's
                                           world matrix); offset = the prim's pose in its root's frame */
    CF_PARTICLE_FRAME_ATTACHMENT = 2,   /* key = the worn linkset's cf_attachment.frame_key; offset as LINKSET */
    CF_PARTICLE_FRAME_AVATAR     = 3,   /* key = cf_avatar.avatar_id: its root; offset_position is added in agent axes
                                           (LLVOAvatar::getRenderPosition()'s pelvis fixup) */
    CF_PARTICLE_FRAME_JOINT      = 4    /* key = cf_avatar.avatar_id, joint = the joint's index (CF_EVENT_AVATAR_SKELETON
                                           order): its world position (a beam's mWristLeftp) */
};

typedef struct cf_particle_frame
{
    uint64_t key;
    uint32_t kind;                  /* cf_particle_frame_kind */
    int32_t  joint;                 /* CF_PARTICLE_FRAME_JOINT; else -1 */
    float    position[3];           /* the library's render position now (agent space) */
    float    rotation[4];           /* the library's render rotation now (x, y, z, w) */
    float    offset_position[3];    /* in the frame (SL axes) */
    float    offset_rotation[4];    /* in the frame */
} cf_particle_frame;                /* 72 bytes */

typedef struct cf_particle_source
{
    uint32_t id;                    /* LLViewerPartSource::getID() */
    uint32_t kind;                  /* cf_particle_source_kind */
    uint32_t flags;                 /* cf_particle_source_flags */
    uint32_t data_serial;           /* changes whenever the system data is unpacked or set again: the renderer takes
                                       it afresh, its burst radius restored (the burst loop zeroes it for
                                       FOLLOW_SRC / TARGET_LINEAR) */
    cf_particle_frame source;       /* mSourceObjectp, or the source's own mPosAgent */
    cf_particle_frame target;       /* mTargetObjectp; position = mTargetPosAgent */

    /* LLPartSysData (script sources) */
    uint32_t sys_flags;             /* mFlags: LL_PART_SRC_OBJ_REL_MASK 0x01, LL_PART_USE_NEW_ANGLE 0x02 */
    uint32_t pattern;               /* mPattern: DROP 0x01, EXPLODE 0x02, ANGLE 0x04, ANGLE_CONE 0x08, ANGLE_CONE_EMPTY 0x10 */
    float    inner_angle;
    float    outer_angle;
    float    angular_velocity[3];
    float    burst_rate;            /* seconds between bursts */
    uint32_t burst_part_count;
    float    burst_radius;
    float    burst_speed_min;
    float    burst_speed_max;
    float    max_age;               /* the source's (0: forever) */
    float    start_age;
    float    part_accel[3];
    /* LLPartData: the particles' (script sources) */
    uint32_t part_flags;            /* LLPartData masks (INTERP_COLOR 0x01 .. RIBBON 0x400) */
    float    part_max_age;
    float    start_color[4];        /* rgb, alpha */
    float    end_color[4];
    float    start_scale[2];
    float    end_scale[2];
    float    start_glow;
    float    end_glow;
    uint32_t blend_func_source;     /* LLRender::eBlendFactor (BF_ONE 0 .. BF_ONE_MINUS_SOURCE_ALPHA 9) */
    uint32_t blend_func_dest;
    /* Spiral, beam and chat sources: mColor */
    float    color[4];
    /* The image the particles are drawn with (the source's mImagep): an CF_EVENT_TEXTURE key */
    char     texture[64];
} cf_particle_source;               /* 384 bytes */

typedef struct cf_particle_source_removed
{
    uint32_t id;
    uint32_t kill;                  /* 1: its particles go too */
} cf_particle_source_removed;

/* A region whose particles were deleted with it (LLViewerPartSim::cleanupRegion()): agent space, its x and y */
typedef struct cf_particle_cleared_region
{
    float    min[2];
    float    max[2];
} cf_particle_cleared_region;

enum cf_particle_render_flags
{
    CF_PARTICLE_RENDER_WORLD = 1,   /* RENDER_TYPE_PARTICLES shown (the particles run either way: <FS:LO>) */
    CF_PARTICLE_RENDER_HUD   = 2    /* RENDER_TYPE_HUD_PARTICLES shown */
};

typedef struct cf_particle_sources
{
    int32_t  count;                 /* cf_particle_source records that follow */
    int32_t  cleared_count;         /* cf_particle_cleared_region records after them */
    int32_t  max_particles;         /* LLViewerPartSim::getMaxPartCount() (RenderMaxPartCount; 0 = disabled) */
    uint32_t render_flags;          /* cf_particle_render_flags */
    float    shift[3];              /* LLViewerPartSim::shift() since the last event: add to every particle */
    float    wind_region_width;     /* LLWind::getVelocity(): the agent region's width (metres) */
} cf_particle_sources;              /* 32 bytes */

/* CF_EVENT_PARTICLE_WIND: a region's wind (LLWind, decoded from LayerData) for LL_PART_WIND_MASK particles; sent when
   it changes. The renderer drops it with the region (CF_EVENT_REGION_REMOVED). */
typedef struct cf_particle_wind
{
    uint64_t handle;                /* the region */
    float    origin[3];             /* its south-west corner, agent space */
    float    width;                 /* metres */
    float    velocity_x[256];       /* LLWind::mVelX, 16 x 16, x fastest */
    float    velocity_y[256];       /* LLWind::mVelY */
} cf_particle_wind;                 /* 2072 bytes */

/* ---- Origin shift (CF_EVENT_ORIGIN_SHIFT) ---------------------------------------------------------------------
 *
 * Everything the library sends is relative to the agent region's origin. When the agent moves into another region
 * (Firestorm's process_agent_movement_complete after a teleport or a region crossing: LLAgent::setRegion() and
 * gObjectList.shiftObjects()), that origin moves and Firestorm shifts every agent-space position by `shift`. This
 * event comes in the library frame where that happened, before the frame's records (which are already in the new
 * frame). The renderer adds `shift` to everything it keeps in agent space that the library does not send again:
 * region roots (CF_EVENT_REGION_ADDED offsets), region-group bounds (cf_batch_group with matrix_key 0), cached
 * shadows and the like. Records the library re-sends (batch matrices, avatars, the camera, motion, particles:
 * cf_particle_sources.shift) arrive in the new frame by themselves. Motion carried from before the shift (camera
 * and avatar velocities) must snap, not extrapolate across it.
 */
typedef struct cf_origin_shift
{
    uint64_t agent_region;       /* the new agent region's handle */
    float    shift[3];           /* Unity axes, metres: new position = old position + shift */
    int32_t  teleport;           /* 1: a teleport (the progress screen is up), 0: a region crossing */
} cf_origin_shift;               /* 24 bytes */


/* ---- Sounds (API 48) ------------------------------------------------------------------------------------------
 *
 * Firestorm's audio engine (indra/llaudio LLAudioEngine) runs in the library: the sounds objects play and loop
 * (AttachedSound, the object updates' sound), the sounds triggered in-world (SoundTrigger: collisions, llTriggerSound,
 * gestures), preloads, queueing, sync masters and slaves, the priorities that pick which LL_MAX_AUDIO_CHANNELS (30)
 * sounds get a voice, the mutes, parcel sound restrictions and maturity, the cut-off radius, the UI sounds. It
 * fetches and decodes the sound assets (Ogg Vorbis to 16-bit PCM, its sound cache). The renderer only plays voices.
 *
 * CF_EVENT_SOUND_BUFFER hands a decoded sound to the renderer, once per id, before any CF_EVENT_SOUNDS that plays it.
 * CF_EVENT_SOUND_BUFFER_RELEASED says the id is no longer used (the engine flushed the buffer; the sound comes back
 * under a new id if it plays again).
 *
 * CF_EVENT_SOUNDS comes at the end of a library frame in which anything about the listener or the voices changed
 * (other than the time playing voices advance by). It lists every voice that plays now; a voice the renderer plays
 * that is not listed stops. A voice whose `serial` differs from the one the renderer plays (or that it does not
 * play) starts again, `offset` seconds into its buffer. Otherwise the renderer keeps playing it and applies the
 * rest (gain, position, loop): a looping voice whose loop flag goes off plays to the end of its buffer.
 *
 * Positions are agent space (SL axes, metres, z up), as the particles' are; global positions the library rounds to
 * floats as Firestorm does. Attenuation is Firestorm's (OpenAL AL_INVERSE_DISTANCE_CLAMPED, FMOD's inverse
 * roll-off; reference distance 1 m): gain x 1 / (1 + rolloff x (max(distance, 1) - 1)), distance from the
 * listener, panned by the listener's at / up. CF_SOUND_VOICE_RELATIVE voices (UI sounds, previews) sit at the
 * listener, unattenuated and unpanned. The final gain is cf_sounds.gain x cf_sound_voice.gain x attenuation.
 */
enum cf_sound_voice_flags
{
    CF_SOUND_VOICE_LOOP     = 1,    /* LLAudioSource::isLoop(): the buffer repeats */
    CF_SOUND_VOICE_RELATIVE = 2     /* LLAudioSource::isForcedPriority(): at the listener (UI sounds) */
};

enum cf_sounds_flags
{
    CF_SOUNDS_LISTENER_CAMERA = 1   /* MediaSoundsEarLocation 0: the ear is the camera (the renderer may use its own
                                       camera's pose, which is newer); otherwise it is the avatar */
};

typedef struct cf_sound_buffer
{
    uint32_t id;                    /* the buffer's id (CF_EVENT_SOUNDS voices, CF_EVENT_SOUND_BUFFER_RELEASED) */
    uint32_t channels;              /* interleaved channels: 1 or 2 */
    uint32_t sample_rate;           /* Hz */
    uint32_t frames;                /* samples per channel that follow */
} cf_sound_buffer;                  /* 16 bytes, then frames x channels int16 */

typedef struct cf_sound_voice
{
    uint32_t voice;                 /* the engine's channel index, 0 .. 29 */
    uint32_t buffer;                /* cf_sound_buffer id */
    uint32_t serial;                /* changes when the voice (re)starts */
    uint32_t flags;                 /* cf_sound_voice_flags */
    float    gain;                  /* the source's gain x its type's volume (AudioLevelSFX, AudioLevelUI, ...) */
    float    offset;                /* seconds into the buffer as of this event */
    float    position[3];           /* agent space */
    float    velocity[3];           /* metres / s, agent space */
    uint32_t type;                  /* LLAudioEngine::LLAudioType: 1 SFX, 2 UI, 3 ambient */
    uint32_t reserved;              /* 0 */
} cf_sound_voice;                   /* 56 bytes */

typedef struct cf_sounds
{
    float    listener_position[3];  /* agent space */
    float    listener_velocity[3];
    float    listener_at[3];        /* unit forward */
    float    listener_up[3];        /* unit up */
    float    gain;                  /* the master volume (AudioLevelMaster); 0 while muted (MuteAudio, the progress
                                       screen) */
    float    rolloff;               /* the roll-off factor: 1, or 5 under water */
    float    doppler;               /* the Doppler factor: 1 */
    uint32_t flags;                 /* cf_sounds_flags */
    int32_t  count;                 /* cf_sound_voice records that follow */
    uint32_t reserved;              /* 0 */
} cf_sounds;                        /* 72 bytes */


/* ---- Voice (API 51) -------------------------------------------------------------------------------------------
 *
 * Firestorm's voice client (LLVoiceClient over LLWebRTCVoiceClient, llwebrtc) runs in the library: it joins the
 * region's / parcel's spatial channel, places the agent and the speakers, captures and plays the audio itself (the
 * renderer plays none of it), and keeps the speakers, their levels and the per-avatar volumes. Push-to-talk follows
 * Firestorm's key bindings (toggle_voice / voice_follow_key, MMB by default) through cf_ui_input like any other
 * input; cf_voice_command is for the renderer's own controls (a speak button, a volume slider, device pickers).
 *
 * Commands (cf_voice_command, an cf_voice_cmd) are queued and carried out on the library's next frame; they never block. The ones
 * that are preferences set Firestorm's setting, so the Preferences window and the renderer stay in step:
 *   CF_VOICE_CMD_ENABLE          value != 0: EnableVoiceChat
 *   CF_VOICE_CMD_PTT             value != 0: the talk key is down (LLVoiceClient::inputUserControlState(): in
 *                                toggle mode a press toggles, otherwise the mic is open while it is held)
 *   CF_VOICE_CMD_PTT_TOGGLE      LLVoiceClient::toggleUserPTTState() (the "speak" button)
 *   CF_VOICE_CMD_OPEN_MIC        value != 0: open mic, no push-to-talk (PTTCurrentlyEnabled = !value)
 *   CF_VOICE_CMD_MUTE_MIC        value != 0: the renderer mutes the mic whatever the talk state
 *                                (LLVoiceClient::setMuteMic, as Firestorm does while minimized with MuteWhenMinimized)
 *   CF_VOICE_CMD_USER_VOLUME     id, value 0..1 (0.5 nominal): LLVoiceClient::setUserVolume (kept per avatar)
 *   CF_VOICE_CMD_USER_MUTE       id, value != 0: the avatar's voice on / off the mute list (LLMute::flagVoiceChat)
 *   CF_VOICE_CMD_CAPTURE_DEVICE  text = a device id (CF_EVENT_VOICE_DEVICES "id"): VoiceInputAudioDevice
 *   CF_VOICE_CMD_RENDER_DEVICE   text = a device id: VoiceOutputAudioDevice
 *   CF_VOICE_CMD_MIC_GAIN        value 0..2 (1 nominal): AudioLevelMic
 *   CF_VOICE_CMD_SPEAKER_VOLUME  value 0..1: AudioLevelVoice
 *   CF_VOICE_CMD_TUNING          value != 0: the mic test (LLVoiceClient::tuningStart / tuningStop), as the voice
 *                                device panel runs it; cf_voice_state.tuning_level is the mic's level meanwhile
 *   CF_VOICE_CMD_REFRESH_DEVICES enumerate the devices again (CF_EVENT_VOICE_DEVICES if they changed)
 *
 * Events:
 *   CF_EVENT_VOICE_STATUS at each LLVoiceClientStatusObserver::onChange: code = the status, data = cf_voice_status.
 *   CF_EVENT_VOICE_DEVICES when the device lists or the selections change: json
 *     {"capture":[{"name","id"}...], "render":[...], "capture_current": id, "render_current": id}
 *     ("name" is for display, "id" is what CF_VOICE_CMD_*_DEVICE takes).
 *   CF_EVENT_VOICE_PARTICIPANT when an avatar joins (code 1) or leaves (code 0) the current channel; all leave when
 *     the channel changes or voice goes.
 *
 * State: cf_voice_get_state copies the latest snapshot, published at the end of a library frame in which anything
 * in it changed (levels included). It never waits: it returns 0 while there is nothing newer than have_serial.
 */
enum cf_voice_status_type                   /* LLVoiceClientStatusObserver::EStatusType */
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

enum cf_voice_channel_kind                  /* LLVoiceChannel::getCurrentVoiceChannel() */
{
    CF_VOICE_CHANNEL_NONE    = 0,
    CF_VOICE_CHANNEL_SPATIAL = 1,           /* LLVoiceChannelProximal: nearby voice */
    CF_VOICE_CHANNEL_P2P     = 2,           /* LLVoiceChannelP2P: a call with one avatar */
    CF_VOICE_CHANNEL_GROUP   = 3,           /* LLVoiceChannelGroup whose session is one of the agent's groups */
    CF_VOICE_CHANNEL_ADHOC   = 4            /* any other LLVoiceChannelGroup: a conference */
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
    int32_t     op;                 /* cf_voice_command_op */
    float       value;
    uint8_t     id[16];             /* an avatar UUID (USER_VOLUME, USER_MUTE) */
    const char* text;               /* UTF-8 (the *_DEVICE ops); copied before cf_voice_command returns */
} cf_voice_cmd;

typedef struct cf_voice_status
{
    int32_t status;                 /* cf_voice_status_type */
    int32_t channel;                /* cf_voice_channel_kind, as of the change */
    int32_t proximal;               /* the observer's "proximal": the change is about the spatial channel */
    int32_t reserved;               /* 0 */
} cf_voice_status;                  /* 16 bytes */

enum cf_voice_state_flags
{
    CF_VOICE_ENABLED     = 1,       /* LLVoiceClient::voiceEnabled(): EnableVoiceChat */
    CF_VOICE_CONNECTED   = 2,       /* LLVoiceClient::isVoiceWorking(): connected to a voice server and channel */
    CF_VOICE_IN_SPATIAL  = 4,       /* LLVoiceClient::inProximalChannel() */
    CF_VOICE_PTT_MODE    = 8,       /* PTTCurrentlyEnabled: the mic opens with the talk key / speak button */
    CF_VOICE_PTT_TOGGLE  = 16,      /* PushToTalkToggle: the talk key toggles */
    CF_VOICE_PTT_ON      = 32,      /* LLVoiceClient::getUserPTTState() */
    CF_VOICE_MIC_OPEN    = 64,      /* the mic sends (LLVoiceClient::updateMicMuteLogic(): open mic or PTT on, not
                                       muted by CF_VOICE_CMD_MUTE_MIC or VoiceDisableMic) and voice is connected */
    CF_VOICE_SPEAKING    = 128,     /* the agent's own voice is detected */
    CF_VOICE_TUNING      = 256,     /* LLVoiceClient::inTuningMode() */
    CF_VOICE_CAN_SPEAK   = 512      /* LLAgent::isActionAllowed("speak"): the talk key would open the mic */
};

enum cf_voice_participant_flags
{
    CF_VOICE_PARTICIPANT_SPEAKING        = 1,   /* LLVoiceClient::getIsSpeaking() */
    CF_VOICE_PARTICIPANT_MUTED           = 2,   /* on the agent's mute list for voice (LLVoiceClient::getOnMuteList) */
    CF_VOICE_PARTICIPANT_MODERATOR_MUTED = 4,   /* LLVoiceClient::getIsModeratorMuted() */
    CF_VOICE_PARTICIPANT_SELF            = 8,   /* the agent */
    CF_VOICE_PARTICIPANT_SHOW_INDICATOR  = 16,  /* Firestorm would draw the voice visualizer over this avatar
                                                   (llvoavatar.cpp idleUpdateVoiceVisualizer():
                                                   VoiceVisualizerEnabled, in the spatial channel or
                                                   ShowVoiceVisualizersInCalls; for the agent
                                                   FSShowMyOwnVoiceVisualizer and not VoiceDisableMic; the renderer
                                                   also hides the agent's in mouselook) */
    CF_VOICE_PARTICIPANT_SHOW_DOT        = 32   /* FSShowVoiceVisualizerWithDot: the indicator draws its dot, not
                                                   only the waves (llvoicevisualizer.cpp render()) */
};

typedef struct cf_voice_participant
{
    uint8_t  avatar_id[16];         /* the avatar's UUID */
    uint32_t flags;                 /* cf_voice_participant_flags */
    float    power;                 /* LLVoiceClient::getCurrentPower(): 0..1 (0 while silent; overdriven from 0.7) */
    float    volume;                /* LLVoiceClient::getUserVolume(): 0..1, 0.5 nominal */
    uint32_t reserved;              /* 0 */
} cf_voice_participant;             /* 32 bytes */

typedef struct cf_voice_state
{
    uint32_t serial;                /* +1 per published snapshot; 0 before the first */
    uint32_t flags;                 /* cf_voice_state_flags */
    int32_t  channel;               /* cf_voice_channel_kind */
    int32_t  status;                /* cf_voice_status_type: the last CF_EVENT_VOICE_STATUS, -1 before any */
    float    power;                 /* the agent's own level, 0..1 (LLVoiceClient::getCurrentPower(gAgentID)) */
    float    tuning_level;          /* while tuning: the mic's level, 0..1 (tuningGetEnergy() /
                                       OVERDRIVEN_POWER_LEVEL, as the device panel's bars); else 0 */
    float    mic_gain;              /* AudioLevelMic */
    float    speaker_volume;        /* AudioLevelVoice */
    int32_t  count;                 /* participants in the current channel (the agent among them) */
    uint32_t reserved;              /* 0 */
} cf_voice_state;                   /* 40 bytes */

/* Queues a voice command (any thread; never blocks). CF_ERR_BAD_ARGS for a missing command or unknown op. */
CF_API int32_t CF_CALL cf_voice_command(const cf_voice_cmd* command);

/* Copies the newest voice snapshot if its serial differs from have_serial (one reader thread at a time; never
   waits): *out, and up to capacity participant records (out->count says how many there are: call again with more
   room and have_serial 0 for all of them). Returns 1 if it copied, 0 if there was nothing new. */
CF_API int32_t CF_CALL cf_voice_get_state(cf_voice_state* out, cf_voice_participant* participants, int32_t capacity,
                                          uint32_t have_serial);


/* ---- Generic message API and the teleport bridge (API 65) ---------------------------------------------------------
 *
 * Firestorm's teleport system (llagent.cpp's teleport requests, llviewermessage.cpp's TeleportStart / Progress /
 * Finish / Failed / Local handlers, the lure offers of llimprocessing.cpp and their RLVa checks) runs in C# in the
 * client package (unity/Runtime/Teleport). The library keeps the region handoff, the teleport STATE
 * (LLAgent::mTeleportState, gTeleportDisplay) and every native side effect, which the C# asks for by op.
 *
 * Every function here is callable from any thread and never blocks (lock-free queues and atomics). The poll and
 * snapshot functions each have ONE consumer: call each from one thread at a time (the C# teleport worker).
 *
 * JSON encoding of a message (inbound and outbound):
 *   {"name":"TeleportFinish","sender":"1.2.3.4:13000",
 *    "blocks":{"Info":[{"AgentID":"<uuid>","LocationID":0,"SimIP":"1.2.3.4","SimPort":13000,
 *                       "RegionHandle":"1099511628032000","TeleportFlags":16,"SeedCapability":{"b64":"..."}}]}}
 *   Every block of the message template is present, as an array (empty when the message has none of it).
 *   Types: U8/U16/U32/S8/S16/S32 -> number; U64/S64 -> decimal string; F32/F64 -> number; BOOL -> true/false;
 *   LLUUID -> "8-4-4-4-12"; LLVector3/LLVector3d/LLVector4 -> [x,y,z(,w)]; LLQuaternion -> [x,y,z] (packed as
 *   Firestorm packs it); IPADDR -> "a.b.c.d"; IPPORT -> number; Fixed and Variable -> {"b64":"..."} (the raw bytes,
 *   a string's terminating NUL included). For sending, a Variable/Fixed field may also be a plain JSON string (sent
 *   as UTF-8 + NUL, as addString does). A var left out is sent as zero / empty.
 * Forwarded ImprovedInstantMessages (the lure dialogs, see below) carry an extra "cf":{...} object with the native
 *   state the dialog's handler had at that point (is_muted, is_friend, is_do_not_disturb, from_name, ...).
 */

/* Hand this template message to the client from now on (cf_msg_poll) instead of the library's own handler.
   Applied on the library thread at its next tick; UDP and event-queue delivery alike. */
CF_API void    CF_CALL cf_msg_subscribe(const char* message_name);

/* The next inbound message (subscribed or forwarded), as JSON (UTF-8, not NUL terminated). Returns its length, 0 when
   there is none, or -needed when capacity is too small (the message is kept for the next call). */
CF_API int32_t CF_CALL cf_msg_poll(char* buffer, int32_t capacity);

/* Sends a message built by its template on the library thread, at its next tick, in order with cf_teleport_op():
   {"name","reliable":true,"host":"agent"|"ip:port","blocks":{...}}. "agent" = the agent's region. */
CF_API void    CF_CALL cf_msg_send(const char* json);

/* The client's view of native state, republished by the library when it changes (the serial goes up):
   {"serial","agent_id","session_id","circuit_code","startup_started","logged_in","region":{...}|null,
    "position_global","position_agent","godlike","is_teen","is_mature","is_adult","prefers_pg","prefers_mature",
    "prefers_adult","maturity_synced","sitting","can_fly","flying","do_not_disturb","teleport_state",
    "teleport_keeps_look_at","tp_needs_nearby_chat_separator","joystick_override_camera","follow_cam_locked",
    "in_second_life","bridge_can_use","grid","camera_at","home":{...},"settings":{...},"rlv":{...}}
   (the full list is in client/cf_teleport_bridge.cpp). Returns 0 when nothing changed since have_serial, the length
   written (and *serial) when it copied, -needed when capacity is too small. */
CF_API int32_t CF_CALL cf_agent_snapshot(char* buffer, int32_t capacity, uint32_t have_serial, uint32_t* serial);

/* A native side effect the C# teleport code asks for, {"op":...}: queued and run on the library thread in order
   (with cf_msg_send). The ops are listed in client/cf_teleport_bridge.h. */
CF_API void    CF_CALL cf_teleport_op(const char* json);

/* API 66: fetch and decode a UI sound asset (text form UUID); answered once by CF_EVENT_UI_SOUND_DATA. Queued, never
   blocks; asking again after the answer asks again. */
CF_API void    CF_CALL cf_request_ui_sound(const char* uuid);

/* The next teleport request a native caller made (the map, landmarks, the nav bar, SLURLs, Home, RLVa @tpto, the
   progress screen's Cancel, ...) or a native event the C# reacts to: {"op":"landmark"|"lure"|"location"|
   "location_look_at"|"home"|"cancel"|"restart_failed"|"clear"|"cleanup"|"teleport_finished"|"teleport_failed"|
   "slurl_result", ...}. Same return rules as cf_msg_poll. */
CF_API int32_t CF_CALL cf_teleport_poll_request(char* buffer, int32_t capacity);

/* The C# publishes its request status, so native callers that query it get an answer without waiting:
   {"pending":bool,"failed":bool,"restartable_failed":bool,"can_restore_canceled":bool,"request":"lure|landmark|..."} */
CF_API void    CF_CALL cf_teleport_publish_status(const char* json);

/* API 67: the media bridge (client/cf_media_bridge.h): Firestorm's shared media runs in C# (unity/Runtime/Media).
   cf_media_poll: the next object-media / HTTP event JSON (same return rules as cf_msg_poll). cf_media_op: a JSON op
   run on the library thread in order. cf_media_snapshot: the per-frame media state (same rules as
   cf_agent_snapshot). */
CF_API int32_t CF_CALL cf_media_poll(char* buffer, int32_t capacity);
CF_API void    CF_CALL cf_media_op(const char* json);
CF_API int32_t CF_CALL cf_media_snapshot(char* buffer, int32_t capacity, uint32_t have_serial, uint32_t* serial);

/* ---- The inventory bridge (API 70) ----------------------------------------------------------------------------------
 *
 * A C# mirror of Firestorm's LLInventoryModel runs in the client package (unity/Runtime/Inventory), the base of the
 * C# LLAppearanceMgr / LLAgentWearables. gInventory stays native; an LLInventoryObserver on it sends every change as a
 * delta, and the C# asks for the model's mutators by op. Both functions are callable from any thread and never block
 * (lock-free queues); cf_inventory_poll has ONE consumer (the C# model's pump, on Unity's main thread).
 *
 * Events (cf_inventory_poll), {"op":...}:
 *   reset{root,library_root,library_owner,agent}  the inventory became usable (login, re-login): drop the mirror
 *   dump{categories:[cat],items:[item]}           the full model, chunked (1000 records), after reset
 *   dump_done{categories,items}                   the dump's end (counts)
 *   changes{mask,categories:[cat],items:[item],removed:[id],added:[id],transaction_id?}
 *                                                 one LLInventoryObserver::changed(mask) (LLInventoryObserver's mask
 *                                                 bits); every changed id that still exists as its record, else in
 *                                                 removed
 *   cleared                                       the inventory went away (logout)
 *   fire{request_id,id,category?|item?}           an op's LLInventoryCallback::fire(id), with the object's record
 *   result{request_id,ok,ids:[id],error?}         the op's callback was released (every id it fired), or it failed
 *   test{...}                                     inventory_test's output (test harnesses)
 *   cat  = {id,parent,name,type(LLFolderType),version,descendents,owner,thumbnail}
 *   item = {id,parent,name,desc,type(actual LLAssetType),inv_type,flags,asset_id,linked_id?(links),creator,owner,
 *           last_owner,group,group_owned,perm_base,perm_owner,perm_group,perm_everyone,perm_next,sale_type,
 *           sale_price,creation_date,thumbnail,complete}: the item's own fields, never resolved through a link.
 *
 * Ops (cf_inventory_op), each with "request_id", run on the library thread in order: create_category,
 * link_inventory_object(s), remove_inventory_object(s), remove_inventory_category, purge_descendents,
 * remove_folder_contents, slam_inventory_folder, update_inventory_item, update_inventory_category,
 * copy_inventory_item, move_inventory_object, fetch_descendents, fetch_cof, fetch_item, create_inventory_item,
 * inventory_test. Their fields are listed in client/cf_inventory_bridge.h.
 */

/* The next inventory event as JSON (UTF-8, not NUL terminated). Same return rules as cf_msg_poll. */
CF_API int32_t CF_CALL cf_inventory_poll(char* buffer, int32_t capacity);

/* An inventory op, {"op":...,"request_id":n,...}: queued and run on the library thread at its next tick, in order. */
CF_API void    CF_CALL cf_inventory_op(const char* json);

/* ---- The wearable bridge (API 71, outfits API 72, morph_camera API 73, save_wearable_as API 74) ---------------------------------------------------------------------
 *
 * The appearance editor's data model runs in C# in the client package (unity/Runtime/Appearance): LLWearableType,
 * LLWearable / LLViewerWearable (the wearable asset text, importStream / exportStream), LLLocalTextureObject,
 * LLWearableData, LLWearableList, and a self preview: an LLAvatarVisualParams over EVERY avatar_lad.xml parameter
 * (the "Renderer visual parameters" table layout, all parameters) that the renderer draws the agent's avatar's blend
 * shapes and joints from while editing, with Firestorm's appearance animation, without waiting on the library.
 * Firestorm's own LLAgentWearables / LLViewerWearable / LLVOAvatarSelf stay native: the editor mirrors its edits onto
 * them by op, so the library recomposites the texture layers (the CPU baker, as Firestorm throttles local composite
 * updates) and saves as Firestorm does.
 *
 * Preview hold: between the ops edit_begin and edit_end, CF_EVENT_AVATAR_MOTIONS carries none of the agent avatar's
 * visual-parameter blend shapes and collision volumes (the renderer's preview draws them all), and
 * CF_EVENT_AVATAR_APPEARANCE lists them at the library's values (the renderer overrides them); afterwards they are
 * all sent again. Local composites: while the agent's avatar uses its local appearance (edit_begin's
 * LLVOAvatarSelf::onCustomizeStart), each finished local composite comes as a CF_EVENT_TEXTURE (RGBA8, a new UUID key
 * each time) and the avatar's CF_EVENT_AVATAR_APPEARANCE names it as that bake; the one it replaced is released
 * (CF_EVENT_TEXTURE_RELEASED).
 *
 * Events (cf_wearable_poll), {"ev":...}: param_table, self_params, worn, asset, stored, saved.
 * Ops (cf_wearable_op), {"op":...}: param_table, self_params, worn, fetch, store, edit_begin, edit_end, set_params,
 * set_texture, revert, save_values, save_wearable. Fields and formats are listed in client/cf_wearable_bridge.h.
 * Both functions are callable from any thread and never block; cf_wearable_poll has ONE consumer (the C# appearance
 * service, on Unity's main thread).
 *
 * API 72 - outfits. Firestorm's outfit / wearing logic (LLAppearanceMgr, LLAgentWearables' decisions,
 * LLInitialWearablesFetch, LLOutfitObserver's dirty state, the attachments' COF links, RLVa force-wear's appearance
 * part) runs in C# (unity/Runtime/Outfits). The library keeps a passive wearable store the C# fills (op set_worn), the
 * network work (attach / detach, the server appearance request, AgentSetAppearance) and RLVa; its native callers of
 * LLAppearanceMgr are seams. More events on cf_wearable_poll: request (a native caller's outfit action for the C# to
 * run), applied, attachments (the self avatar snapshot), rlv (the RLVa wear / detach lock snapshot), outfit_test. More
 * ops: set_worn, update_attachments, attach, attach_items, detach, detach_into_inventory, attachment_links_done,
 * activate_gestures, deactivate_gestures, server_appearance_update, sync_cof_version, legacy_appearance,
 * agent_wearables_update, dummy_agent_wearables_update, save_wearable_as, notify_loading, set_crossing_region,
 * set_outfit_chosen, appearance_state, callback_fire, callback_release, post_update, rlv_force_wear_done, attachments,
 * rlv, outfit_test. Fields are listed in client/cf_wearable_bridge.h ("API 72").
 */

/* The next wearable event as JSON (UTF-8, not NUL terminated). Same return rules as cf_msg_poll. */
CF_API int32_t CF_CALL cf_wearable_poll(char* buffer, int32_t capacity);

/* A wearable op, {"op":...}: queued and run on the library thread at its next tick, in order. */
CF_API void    CF_CALL cf_wearable_op(const char* json);


#ifdef __cplusplus
}
#endif

#endif /* LIBCRYSTALFROST_H */
