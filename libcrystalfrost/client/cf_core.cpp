/*
 * libcrystalfrost - exports of libcrystalfrost_core.dll (see cf_core.h).
 *
 * This library is derived from the Firestorm viewer and is licensed under
 * the GNU Lesser General Public License, version 2.1.
 */
#include "linden_common.h"

#include "cf_core.h"
#include "cf_audio.h"

#include <algorithm>
#include <cstring>
#include <string>

#include "cf_event_queue.h"
#include "cf_login.h"
#include "cf_session.h"
#include "cf_settings_bridge.h"
#include "../port/seams/cf_sky_draw.h"
#include "cf_probes.h"
#include "cf_rlv_overlay.h"
#include "cf_memory_stats.h"
#include "cf_voice.h"
#include "cf_msgapi.h"
#include "cf_teleport_bridge.h"
#include "cf_media_bridge.h"
#include "cf_inventory_bridge.h"
#include "cf_wearable_bridge.h"

namespace
{
    std::string safe(const char* text)
    {
        return text ? std::string(text) : std::string();
    }

    // Storage behind the pointers handed out by cf_core_poll_event().
    cf::Event g_current_event;
}

extern "C" {

CF_CORE_API int32_t CF_CALL cf_core_run(const cf_config* config, cf_core_ready_fn ready, void* context)
{
    cf::Config cfg;
    if (config)
    {
        cfg.data_dir      = safe(config->data_dir);
        if (config->channel && *config->channel)
        {
            cfg.channel = config->channel;
        }
        cfg.version_major = config->version_major;
        cfg.version_minor = config->version_minor;
        cfg.version_patch = config->version_patch;
        cfg.version_build = config->version_build;
        cfg.log_level     = config->log_level;
        cfg.log_messages  = config->log_messages != 0;
        cfg.user_agent    = safe(config->user_agent);
        if (config->terrain_mask_texels_per_meter > 0)
        {
            cfg.terrain_mask_texels_per_meter = std::clamp(config->terrain_mask_texels_per_meter, 1, 8);
        }
        if (config->texture_format >= 0)
        {
            cfg.texture_format = config->texture_format;
        }
        if (config->max_texture_size > 0)
        {
            cfg.max_texture_size = std::clamp(config->max_texture_size, 64, 2048);
        }
        cfg.cache_dir = safe(config->cache_dir);
        cfg.settings_overrides = safe(config->settings_overrides);
        if (config->cache_size_mb > 0)
        {
            cfg.cache_size_mb = config->cache_size_mb;
        }
    }
    return cf::Session::instance().run(cfg, [ready, context](int32_t status)
    {
        if (ready)
        {
            ready(status, context);
        }
    });
}

CF_CORE_API void CF_CALL cf_core_request_quit(void)
{
    cf::Session::instance().requestQuit();
}

CF_CORE_API int32_t CF_CALL cf_core_login(const cf_login_params* params)
{
    if (!params || !params->first || !*params->first || !params->password)
    {
        return CF_ERR_BAD_ARGS;
    }

    // The login panel's fields (port/fspanellogin.cpp); the MFA, ToS and critical-message answers come from the
    // prompts Firestorm's login shows (the params' agree_to_tos, read_critical, mfa_token and mfa_hash are unused).
    cf::LoginRequest request;
    request.uri      = safe(params->login_uri);
    request.username = params->first;
    if (params->last && *params->last)
    {
        request.username += std::string(" ") + params->last;
    }
    request.password = params->password;
    request.start    = safe(params->start);
    return cf::Session::instance().login(std::move(request));
}

CF_CORE_API int32_t CF_CALL cf_core_logout(void)
{
    return cf::Session::instance().logout();
}

CF_CORE_API int32_t CF_CALL cf_core_poll_event(cf_event* out)
{
    if (!out)
    {
        return CF_ERR_BAD_ARGS;
    }
    out->reserved = 0;
    if (!cf::events().pop(g_current_event))
    {
        out->type = CF_EVENT_NONE;
        out->code = 0;
        out->text = "";
        out->json = "";
        out->data = nullptr;
        out->data_size = 0;
        return 0;
    }
    out->type = g_current_event.type;
    out->code = g_current_event.code;
    out->text = g_current_event.text.c_str();
    out->json = g_current_event.json.c_str();
    out->data = g_current_event.data.empty() ? nullptr : g_current_event.data.data();
    out->data_size = static_cast<int32_t>(g_current_event.data.size());
    return 1;
}

CF_CORE_API int32_t CF_CALL cf_core_get_state(void)
{
    return cf::Session::instance().state();
}

CF_CORE_API void CF_CALL cf_core_set_camera(float x, float y, float z, float fx, float fy, float fz,
                                             float ux, float uy, float uz, float fov)
{
    cf::Session::instance().setCamera(x, y, z, fx, fy, fz, ux, uy, uz, fov);
}

CF_CORE_API void CF_CALL cf_core_set_camera_control(int32_t renderer)
{
    cf::Session::instance().setCameraControl(renderer);
}

CF_CORE_API void CF_CALL cf_core_set_camera_state(const cf_camera_state* state)
{
    if (state)
    {
        cf::Session::instance().setCameraState(*state);
    }
}

CF_CORE_API void CF_CALL cf_core_camera_pick(const cf_camera_pick_request* request)
{
    if (request)
    {
        cf::Session::instance().cameraPick(*request);
    }
}

CF_CORE_API void CF_CALL cf_core_set_animation_control(int32_t renderer)
{
    cf::Session::instance().setAnimationControl(renderer);
}

CF_CORE_API void CF_CALL cf_core_request_animation_asset(const uint8_t uuid[16])
{
    if (uuid)
    {
        cf::Session::instance().requestAnimationAsset(uuid);
    }
}

CF_CORE_API void CF_CALL cf_core_set_draw_distance(float metres)
{
    cf::Session::instance().setDrawDistance(metres);
}

CF_CORE_API void CF_CALL cf_core_debug_dump_attachments(void)
{
    cf::Session::instance().requestAttachmentDump();
}

CF_CORE_API void CF_CALL cf_core_set_occlusion_results(const cf_occlusion_result* results, int32_t count)
{
    cf::Session::instance().setOcclusionResults(results, count);
}

CF_CORE_API void CF_CALL cf_core_set_occluded_objects(const uint32_t* object_ids, int32_t count)
{
    cf::Session::instance().setOccludedObjects(object_ids, count);
}

CF_CORE_API void CF_CALL cf_core_settings_claim(const char* const* names, int32_t count)
{
    cf::settings_bridge::claim(names, count);
}

CF_CORE_API int32_t CF_CALL cf_core_sky_get_frame(cf_sky_frame* out, uint32_t have_serial)
{
    return cf::sky_draw::getFrame(out, have_serial);
}

CF_CORE_API int32_t CF_CALL cf_core_light_func_table(float* out, int32_t capacity, int32_t* width, int32_t* height)
{
    return cf::sky_draw::lightFuncTable(out, capacity, width, height);
}

CF_CORE_API int32_t CF_CALL cf_core_probe_get_frame(cf_probe_frame* out, uint32_t have_serial)
{
    return cf::probes::getFrame(out, have_serial);
}

CF_CORE_API int32_t CF_CALL cf_core_rlv_overlay_get_frame(cf_rlv_overlay_frame* out, uint32_t have_serial)
{
    return cf::rlv_overlay::getFrame(out, have_serial);
}

CF_CORE_API int32_t CF_CALL cf_core_rlv_login_hold()
{
    return cf::rlv_overlay::isLoginHold() ? 1 : 0;
}

CF_CORE_API int32_t CF_CALL cf_core_memory_get_stats(cf_memory_stats* out)
{
    return cf::memory_stats::get(out);
}

CF_CORE_API int32_t CF_CALL cf_core_voice_command(const cf_voice_cmd* command)
{
    if (!command || !cf::voice::validOp(command->op))
    {
        return CF_ERR_BAD_ARGS;
    }
    cf::voice::Command copy;
    copy.op = command->op;
    copy.value = command->value;
    std::memcpy(copy.id, command->id, sizeof(copy.id));
    copy.text = safe(command->text);
    cf::Session::instance().voiceCommand(std::move(copy));
    return CF_OK;
}

CF_CORE_API int32_t CF_CALL cf_core_voice_get_state(cf_voice_state* out, cf_voice_participant* participants,
                                                    int32_t capacity, uint32_t have_serial)
{
    return cf::voice::getState(out, participants, capacity, have_serial);
}

CF_CORE_API void CF_CALL cf_core_ui_input(const char* json)
{
    if (json && *json)
    {
        cf::Session::instance().uiInput(json);
    }
}

// API 65 (client/cf_msgapi.h, client/cf_teleport_bridge.h): any thread, never blocks
CF_CORE_API void CF_CALL cf_core_msg_subscribe(const char* message_name)
{
    cf::msgapi::subscribe(message_name);
}

CF_CORE_API int32_t CF_CALL cf_core_msg_poll(char* buffer, int32_t capacity)
{
    return cf::msgapi::poll(buffer, capacity);
}

CF_CORE_API void CF_CALL cf_core_msg_send(const char* json)
{
    cf::msgapi::send(json);
}

CF_CORE_API int32_t CF_CALL cf_core_agent_snapshot(char* buffer, int32_t capacity, uint32_t have_serial, uint32_t* serial)
{
    return cf::teleport_bridge::readSnapshot(buffer, capacity, have_serial, serial);
}

CF_CORE_API void CF_CALL cf_core_teleport_op(const char* json)
{
    cf::teleport_bridge::op(json);
}

CF_CORE_API void CF_CALL cf_core_request_ui_sound(const char* uuid)
{
    cf::audio::requestUiSound(uuid);
}

CF_CORE_API int32_t CF_CALL cf_core_teleport_poll_request(char* buffer, int32_t capacity)
{
    return cf::teleport_bridge::pollRequest(buffer, capacity);
}

CF_CORE_API void CF_CALL cf_core_teleport_publish_status(const char* json)
{
    cf::teleport_bridge::publishStatus(json);
}

CF_CORE_API int32_t CF_CALL cf_core_media_poll(char* buffer, int32_t capacity)
{
    return cf::media_bridge::poll(buffer, capacity);
}

CF_CORE_API void CF_CALL cf_core_media_op(const char* json)
{
    cf::media_bridge::op(json);
}

CF_CORE_API int32_t CF_CALL cf_core_media_snapshot(char* buffer, int32_t capacity, uint32_t have_serial, uint32_t* serial)
{
    return cf::media_bridge::readSnapshot(buffer, capacity, have_serial, serial);
}

CF_CORE_API int32_t CF_CALL cf_core_inventory_poll(char* buffer, int32_t capacity)
{
    return cf::inventory_bridge::poll(buffer, capacity);
}

CF_CORE_API void CF_CALL cf_core_inventory_op(const char* json)
{
    cf::inventory_bridge::op(json);
}

CF_CORE_API int32_t CF_CALL cf_core_wearable_poll(char* buffer, int32_t capacity)
{
    return cf::wearable_bridge::poll(buffer, capacity);
}

CF_CORE_API void CF_CALL cf_core_wearable_op(const char* json)
{
    cf::wearable_bridge::op(json);
}

} // extern "C"
