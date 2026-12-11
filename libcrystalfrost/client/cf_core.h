/*
 * libcrystalfrost - internal interface between libcrystalfrost.dll (the C API
 * Unity loads) and libcrystalfrost_core.dll (all Firestorm code).
 *
 * Why two DLLs: Firestorm's static initializers (e.g. message_prehash.cpp)
 * touch LLSingletons, and llcommon treats the first thread to do that as
 * "the main thread". Loading the core DLL from our network thread makes
 * sure that thread is the one. Nothing outside libcrystalfrost should use
 * these functions; they may change at any time.
 *
 * This library is derived from the Firestorm viewer and is licensed under
 * the GNU Lesser General Public License, version 2.1.
 */
#ifndef LIBCRYSTALFROST_CORE_H
#define LIBCRYSTALFROST_CORE_H

#include "libcrystalfrost.h"

#if defined(CF_BUILDING_CORE)
#  define CF_CORE_API __declspec(dllexport)
#else
#  define CF_CORE_API __declspec(dllimport)
#endif

#define CF_CORE_DLL_NAME L"libcrystalfrost_core.dll"

#ifdef __cplusplus
extern "C" {
#endif

typedef void (CF_CALL *cf_core_ready_fn)(int32_t status, void* context);

/* Runs on the network thread: initializes, calls ready(status, context),
   then runs the frame loop until cf_core_request_quit(). */
typedef int32_t (CF_CALL *cf_core_run_fn)(const cf_config* config, cf_core_ready_fn ready, void* context);
typedef void    (CF_CALL *cf_core_request_quit_fn)(void);
typedef int32_t (CF_CALL *cf_core_login_fn)(const cf_login_params* params);
typedef int32_t (CF_CALL *cf_core_logout_fn)(void);
typedef int32_t (CF_CALL *cf_core_poll_event_fn)(cf_event* out);
typedef int32_t (CF_CALL *cf_core_get_state_fn)(void);
typedef void    (CF_CALL *cf_core_set_camera_fn)(float x, float y, float z, float fx, float fy, float fz,
                                                 float ux, float uy, float uz, float fov);
typedef void    (CF_CALL *cf_core_set_draw_distance_fn)(float metres);
typedef void    (CF_CALL *cf_core_set_camera_control_fn)(int32_t renderer);
typedef void    (CF_CALL *cf_core_set_camera_state_fn)(const cf_camera_state* state);
typedef void    (CF_CALL *cf_core_camera_pick_fn)(const cf_camera_pick_request* request);
typedef void    (CF_CALL *cf_core_set_animation_control_fn)(int32_t renderer);
typedef void    (CF_CALL *cf_core_request_animation_asset_fn)(const uint8_t uuid[16]);
typedef void    (CF_CALL *cf_core_debug_dump_attachments_fn)(void);
typedef void    (CF_CALL *cf_core_set_occlusion_results_fn)(const cf_occlusion_result* results, int32_t count);
typedef void    (CF_CALL *cf_core_set_occluded_objects_fn)(const uint32_t* object_ids, int32_t count);
typedef void    (CF_CALL *cf_core_ui_input_fn)(const char* json);
typedef void    (CF_CALL *cf_core_settings_claim_fn)(const char* const* names, int32_t count);
typedef int32_t (CF_CALL *cf_core_sky_get_frame_fn)(cf_sky_frame* out, uint32_t have_serial);
typedef int32_t (CF_CALL *cf_core_light_func_table_fn)(float* out, int32_t capacity, int32_t* width, int32_t* height);
typedef int32_t (CF_CALL *cf_core_probe_get_frame_fn)(cf_probe_frame* out, uint32_t have_serial);
typedef int32_t (CF_CALL *cf_core_rlv_overlay_get_frame_fn)(cf_rlv_overlay_frame* out, uint32_t have_serial);
typedef int32_t (CF_CALL *cf_core_rlv_login_hold_fn)();
typedef int32_t (CF_CALL *cf_core_memory_get_stats_fn)(cf_memory_stats* out);
typedef int32_t (CF_CALL *cf_core_voice_command_fn)(const cf_voice_cmd* command);
typedef int32_t (CF_CALL *cf_core_voice_get_state_fn)(cf_voice_state* out, cf_voice_participant* participants,
                                                      int32_t capacity, uint32_t have_serial);
/* API 65: the generic message API and the teleport bridge (client/cf_msgapi.h, client/cf_teleport_bridge.h) */
typedef void    (CF_CALL *cf_core_msg_subscribe_fn)(const char* message_name);
typedef int32_t (CF_CALL *cf_core_msg_poll_fn)(char* buffer, int32_t capacity);
typedef void    (CF_CALL *cf_core_msg_send_fn)(const char* json);
typedef int32_t (CF_CALL *cf_core_agent_snapshot_fn)(char* buffer, int32_t capacity, uint32_t have_serial,
                                                     uint32_t* serial);
typedef void    (CF_CALL *cf_core_teleport_op_fn)(const char* json);
typedef void    (CF_CALL *cf_core_request_ui_sound_fn)(const char* uuid);
typedef int32_t (CF_CALL *cf_core_teleport_poll_request_fn)(char* buffer, int32_t capacity);
typedef void    (CF_CALL *cf_core_teleport_publish_status_fn)(const char* json);
typedef int32_t (CF_CALL *cf_core_media_poll_fn)(char* buffer, int32_t capacity);
typedef void    (CF_CALL *cf_core_media_op_fn)(const char* json);
typedef int32_t (CF_CALL *cf_core_media_snapshot_fn)(char* buffer, int32_t capacity, uint32_t have_serial,
                                                     uint32_t* serial);
/* API 70: the inventory bridge (client/cf_inventory_bridge.h) */
typedef int32_t (CF_CALL *cf_core_inventory_poll_fn)(char* buffer, int32_t capacity);
typedef void    (CF_CALL *cf_core_inventory_op_fn)(const char* json);
/* API 71: the wearable bridge (client/cf_wearable_bridge.h) */
typedef int32_t (CF_CALL *cf_core_wearable_poll_fn)(char* buffer, int32_t capacity);
typedef void    (CF_CALL *cf_core_wearable_op_fn)(const char* json);

#ifdef __cplusplus
}
#endif

#endif /* LIBCRYSTALFROST_CORE_H */
