/*
 * libcrystalfrost - C API (libcrystalfrost.dll)
 *
 * This file deliberately contains no Firestorm code. It owns the network
 * thread, which loads libcrystalfrost_core.dll itself so that all of
 * Firestorm's static initialization happens on that thread (see cf_core.h),
 * and then forwards the public API to the core.
 *
 * This library is derived from the Firestorm viewer and is licensed under
 * the GNU Lesser General Public License, version 2.1.
 */
#include "cf_core.h"

#include <atomic>
#include <future>
#include <mutex>
#include <string>
#include <thread>

#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>

namespace
{
    struct CoreApi
    {
        cf_core_run_fn          run = nullptr;
        cf_core_request_quit_fn request_quit = nullptr;
        cf_core_login_fn        login = nullptr;
        cf_core_logout_fn       logout = nullptr;
        cf_core_poll_event_fn   poll_event = nullptr;
        cf_core_get_state_fn    get_state = nullptr;
        cf_core_set_camera_fn   set_camera = nullptr;
        cf_core_set_draw_distance_fn set_draw_distance = nullptr;
        cf_core_set_camera_control_fn set_camera_control = nullptr;
        cf_core_set_camera_state_fn set_camera_state = nullptr;
        cf_core_camera_pick_fn camera_pick = nullptr;
        cf_core_set_animation_control_fn set_animation_control = nullptr;
        cf_core_request_animation_asset_fn request_animation_asset = nullptr;
        cf_core_debug_dump_attachments_fn debug_dump_attachments = nullptr;
        cf_core_set_occlusion_results_fn set_occlusion_results = nullptr;
        cf_core_set_occluded_objects_fn set_occluded_objects = nullptr;
        cf_core_ui_input_fn ui_input = nullptr;
        cf_core_settings_claim_fn settings_claim = nullptr;
        cf_core_sky_get_frame_fn sky_get_frame = nullptr;
        cf_core_light_func_table_fn light_func_table = nullptr;
        cf_core_probe_get_frame_fn probe_get_frame = nullptr;
        cf_core_rlv_overlay_get_frame_fn rlv_overlay_get_frame = nullptr;
        cf_core_rlv_login_hold_fn rlv_login_hold = nullptr;
        cf_core_memory_get_stats_fn memory_get_stats = nullptr;
        cf_core_voice_command_fn voice_command = nullptr;
        cf_core_voice_get_state_fn voice_get_state = nullptr;
        cf_core_msg_subscribe_fn msg_subscribe = nullptr;
        cf_core_msg_poll_fn msg_poll = nullptr;
        cf_core_msg_send_fn msg_send = nullptr;
        cf_core_agent_snapshot_fn agent_snapshot = nullptr;
        cf_core_teleport_op_fn teleport_op = nullptr;
        cf_core_request_ui_sound_fn request_ui_sound = nullptr;
        cf_core_teleport_poll_request_fn teleport_poll_request = nullptr;
        cf_core_teleport_publish_status_fn teleport_publish_status = nullptr;
        cf_core_media_poll_fn media_poll = nullptr;
        cf_core_media_op_fn media_op = nullptr;
        cf_core_media_snapshot_fn media_snapshot = nullptr;
        cf_core_inventory_poll_fn inventory_poll = nullptr;
        cf_core_inventory_op_fn inventory_op = nullptr;
    cf_core_wearable_poll_fn wearable_poll = nullptr;
    cf_core_wearable_op_fn wearable_op = nullptr;
    };

    std::mutex          g_lifecycle_mutex;
    std::thread         g_thread;
    CoreApi             g_core;
    std::atomic<bool>   g_ready{ false };       // core loaded and initialized
    std::atomic<bool>   g_core_loaded{ false }; // safe to call poll/state
    std::atomic<bool>   g_shut_down{ false };

    // Error reported through cf_poll_event() when the core never loaded.
    std::string         g_load_error;
    bool                g_load_error_pending = false;

    std::wstring module_directory()
    {
        HMODULE module = nullptr;
        if (GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS
                               | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                               reinterpret_cast<LPCWSTR>(&module_directory), &module))
        {
            wchar_t path[MAX_PATH * 4] = {};
            const DWORD length = GetModuleFileNameW(module, path, (DWORD)(sizeof(path) / sizeof(path[0])));
            if (length > 0)
            {
                std::wstring wide(path, length);
                const size_t slash = wide.find_last_of(L"\\/");
                if (slash != std::wstring::npos)
                {
                    wide.resize(slash);
                }
                return wide;
            }
        }
        return L".";
    }

    std::string to_utf8(const std::wstring& wide)
    {
        if (wide.empty())
        {
            return std::string();
        }
        const int bytes = WideCharToMultiByte(CP_UTF8, 0, wide.c_str(), (int)wide.size(),
                                              nullptr, 0, nullptr, nullptr);
        std::string utf8(bytes, '\0');
        WideCharToMultiByte(CP_UTF8, 0, wide.c_str(), (int)wide.size(), utf8.data(), bytes, nullptr, nullptr);
        return utf8;
    }

    template <typename FN>
    bool resolve(HMODULE module, const char* name, FN& out)
    {
        out = reinterpret_cast<FN>(GetProcAddress(module, name));
        return out != nullptr;
    }

    bool load_core(const std::wstring& directory, std::string& error)
    {
        const std::wstring path = directory + L"\\" + CF_CORE_DLL_NAME;
        // Search the core's own directory for its dependencies too.
        HMODULE module = LoadLibraryExW(path.c_str(), nullptr,
                                        LOAD_LIBRARY_SEARCH_DLL_LOAD_DIR | LOAD_LIBRARY_SEARCH_DEFAULT_DIRS);
        if (!module)
        {
            error = "Could not load " + to_utf8(path) + " (Windows error " + std::to_string(GetLastError()) + ")";
            return false;
        }
        CoreApi api;
        if (!resolve(module, "cf_core_run", api.run)
            || !resolve(module, "cf_core_request_quit", api.request_quit)
            || !resolve(module, "cf_core_login", api.login)
            || !resolve(module, "cf_core_logout", api.logout)
            || !resolve(module, "cf_core_poll_event", api.poll_event)
            || !resolve(module, "cf_core_get_state", api.get_state)
            || !resolve(module, "cf_core_set_camera", api.set_camera)
            || !resolve(module, "cf_core_set_draw_distance", api.set_draw_distance)
            || !resolve(module, "cf_core_set_camera_control", api.set_camera_control)
            || !resolve(module, "cf_core_set_camera_state", api.set_camera_state)
            || !resolve(module, "cf_core_camera_pick", api.camera_pick)
            || !resolve(module, "cf_core_set_animation_control", api.set_animation_control)
            || !resolve(module, "cf_core_request_animation_asset", api.request_animation_asset)
            || !resolve(module, "cf_core_debug_dump_attachments", api.debug_dump_attachments)
            || !resolve(module, "cf_core_set_occlusion_results", api.set_occlusion_results)
            || !resolve(module, "cf_core_set_occluded_objects", api.set_occluded_objects)
            || !resolve(module, "cf_core_ui_input", api.ui_input)
            || !resolve(module, "cf_core_settings_claim", api.settings_claim)
            || !resolve(module, "cf_core_sky_get_frame", api.sky_get_frame)
            || !resolve(module, "cf_core_light_func_table", api.light_func_table)
            || !resolve(module, "cf_core_probe_get_frame", api.probe_get_frame)
            || !resolve(module, "cf_core_rlv_overlay_get_frame", api.rlv_overlay_get_frame)
            || !resolve(module, "cf_core_rlv_login_hold", api.rlv_login_hold)
            || !resolve(module, "cf_core_voice_command", api.voice_command)
            || !resolve(module, "cf_core_voice_get_state", api.voice_get_state)
            || !resolve(module, "cf_core_memory_get_stats", api.memory_get_stats)
            || !resolve(module, "cf_core_msg_subscribe", api.msg_subscribe)
            || !resolve(module, "cf_core_msg_poll", api.msg_poll)
            || !resolve(module, "cf_core_msg_send", api.msg_send)
            || !resolve(module, "cf_core_agent_snapshot", api.agent_snapshot)
            || !resolve(module, "cf_core_teleport_op", api.teleport_op)
            || !resolve(module, "cf_core_request_ui_sound", api.request_ui_sound)
            || !resolve(module, "cf_core_teleport_poll_request", api.teleport_poll_request)
            || !resolve(module, "cf_core_teleport_publish_status", api.teleport_publish_status)
            || !resolve(module, "cf_core_media_poll", api.media_poll)
            || !resolve(module, "cf_core_media_op", api.media_op)
            || !resolve(module, "cf_core_media_snapshot", api.media_snapshot)
            || !resolve(module, "cf_core_inventory_poll", api.inventory_poll)
            || !resolve(module, "cf_core_inventory_op", api.inventory_op)
            || !resolve(module, "cf_core_wearable_poll", api.wearable_poll)
            || !resolve(module, "cf_core_wearable_op", api.wearable_op))
        {
            error = to_utf8(path) + " is missing expected exports (mismatched build?)";
            return false;
        }
        // Intentionally never FreeLibrary'd: Firestorm's static destructors
        // are not safe to run while other threads may still reference them.
        g_core = api;
        g_core_loaded = true;
        return true;
    }

    void CF_CALL on_core_ready(int32_t status, void* context)
    {
        static_cast<std::promise<int32_t>*>(context)->set_value(status);
    }
}

extern "C" {

CF_API int32_t CF_CALL cf_api_version(void)
{
    return CF_API_VERSION;
}

CF_API const char* CF_CALL cf_build_info(void)
{
    return "libcrystalfrost " __DATE__ " " __TIME__;
}

CF_API int32_t CF_CALL cf_init(const cf_config* config)
{
    std::lock_guard<std::mutex> lock(g_lifecycle_mutex);
    if (g_shut_down)
    {
        return CF_ERR_SHUT_DOWN;
    }
    if (g_thread.joinable())
    {
        return CF_ERR_ALREADY;
    }

    // Copy the config: the caller's strings may not outlive this call.
    const std::wstring directory = module_directory();
    std::string data_dir = (config && config->data_dir && *config->data_dir)
                         ? std::string(config->data_dir) : to_utf8(directory);
    std::string channel = (config && config->channel) ? std::string(config->channel) : std::string();
    cf_config copy = config ? *config : cf_config{};

    std::promise<int32_t> ready;
    std::future<int32_t> result = ready.get_future();

    g_thread = std::thread([directory, data_dir, channel, copy, &ready]() mutable
    {
        std::string error;
        if (!load_core(directory, error))
        {
            g_load_error = "libcrystalfrost failed to initialize: " + error;
            g_load_error_pending = true;
            ready.set_value(CF_ERR_INIT_FAILED);
            return;
        }
        copy.data_dir = data_dir.c_str();
        copy.channel = channel.empty() ? nullptr : channel.c_str();
        g_core.run(&copy, on_core_ready, &ready); // returns when the loop ends
    });

    const int32_t status = result.get();
    if (status == CF_OK)
    {
        g_ready = true;
    }
    else
    {
        g_thread.join();
        g_shut_down = true;
    }
    return status;
}

CF_API int32_t CF_CALL cf_login(const cf_login_params* params)
{
    if (g_shut_down)
    {
        return CF_ERR_SHUT_DOWN;
    }
    if (!g_ready)
    {
        return CF_ERR_NOT_INITIALIZED;
    }
    return g_core.login(params);
}

CF_API int32_t CF_CALL cf_logout(void)
{
    if (g_shut_down)
    {
        return CF_ERR_SHUT_DOWN;
    }
    if (!g_ready)
    {
        return CF_ERR_NOT_INITIALIZED;
    }
    return g_core.logout();
}

CF_API int32_t CF_CALL cf_poll_event(cf_event* out)
{
    if (!out)
    {
        return CF_ERR_BAD_ARGS;
    }
    if (g_core_loaded)
    {
        return g_core.poll_event(out);
    }
    if (g_load_error_pending)
    {
        g_load_error_pending = false;
        out->type = CF_EVENT_FATAL;
        out->code = 0;
        out->text = g_load_error.c_str();
        out->json = "";
        out->data = nullptr;
        out->data_size = 0;
        out->reserved = 0;
        return 1;
    }
    out->type = CF_EVENT_NONE;
    out->code = 0;
    out->text = "";
    out->json = "";
    out->data = nullptr;
    out->data_size = 0;
    out->reserved = 0;
    return g_shut_down ? CF_ERR_SHUT_DOWN : CF_ERR_NOT_INITIALIZED;
}

CF_API int32_t CF_CALL cf_get_state(void)
{
    if (g_shut_down)
    {
        return CF_ERR_SHUT_DOWN;
    }
    if (!g_ready)
    {
        return CF_ERR_NOT_INITIALIZED;
    }
    return g_core.get_state();
}

CF_API void CF_CALL cf_set_camera(float x, float y, float z,
                                  float forward_x, float forward_y, float forward_z,
                                  float up_x, float up_y, float up_z,
                                  float vertical_fov_degrees)
{
    if (g_ready && g_core.set_camera)
    {
        g_core.set_camera(x, y, z, forward_x, forward_y, forward_z, up_x, up_y, up_z, vertical_fov_degrees);
    }
}

CF_API void CF_CALL cf_set_camera_control(int32_t renderer)
{
    if (g_ready && g_core.set_camera_control)
    {
        g_core.set_camera_control(renderer);
    }
}

CF_API void CF_CALL cf_set_camera_state(const cf_camera_state* state)
{
    if (state && g_ready && g_core.set_camera_state)
    {
        g_core.set_camera_state(state);
    }
}

CF_API void CF_CALL cf_camera_pick(const cf_camera_pick_request* request)
{
    if (request && g_ready && g_core.camera_pick)
    {
        g_core.camera_pick(request);
    }
}

CF_API void CF_CALL cf_set_animation_control(int32_t renderer)
{
    if (g_ready && g_core.set_animation_control)
    {
        g_core.set_animation_control(renderer);
    }
}

CF_API void CF_CALL cf_request_animation_asset(const uint8_t uuid[16])
{
    if (uuid && g_ready && g_core.request_animation_asset)
    {
        g_core.request_animation_asset(uuid);
    }
}

CF_API void CF_CALL cf_set_draw_distance(float metres)
{
    if (g_ready && g_core.set_draw_distance)
    {
        g_core.set_draw_distance(metres);
    }
}

CF_API void CF_CALL cf_debug_dump_attachments(void)
{
    if (g_ready && g_core.debug_dump_attachments)
    {
        g_core.debug_dump_attachments();
    }
}

CF_API void CF_CALL cf_set_occlusion_results(const cf_occlusion_result* results, int32_t count)
{
    if (g_ready && g_core.set_occlusion_results)
    {
        g_core.set_occlusion_results(results, count);
    }
}

CF_API void CF_CALL cf_ui_input(const char* json)
{
    if (g_ready && g_core.ui_input)
    {
        g_core.ui_input(json);
    }
}

CF_API void CF_CALL cf_settings_claim(const char* const* names, int32_t count)
{
    if (g_ready && g_core.settings_claim)
    {
        g_core.settings_claim(names, count);
    }
}

CF_API int32_t CF_CALL cf_light_func_table(float* out, int32_t capacity, int32_t* width, int32_t* height)
{
    if (g_ready && g_core.light_func_table)
    {
        return g_core.light_func_table(out, capacity, width, height);
    }
    return 0;
}

CF_API int32_t CF_CALL cf_probe_get_frame(cf_probe_frame* out, uint32_t have_serial)
{
    if (g_ready && g_core.probe_get_frame)
    {
        return g_core.probe_get_frame(out, have_serial);
    }
    return 0;
}

CF_API int32_t CF_CALL cf_rlv_overlay_get_frame(cf_rlv_overlay_frame* out, uint32_t have_serial)
{
    if (g_ready && g_core.rlv_overlay_get_frame)
    {
        return g_core.rlv_overlay_get_frame(out, have_serial);
    }
    return 0;
}

CF_API int32_t CF_CALL cf_rlv_login_hold(void)
{
    if (g_ready && g_core.rlv_login_hold)
    {
        return g_core.rlv_login_hold();
    }
    return 0;
}

CF_API int32_t CF_CALL cf_memory_get_stats(cf_memory_stats* out)
{
    if (g_ready && g_core.memory_get_stats)
    {
        return g_core.memory_get_stats(out);
    }
    return 0;
}

CF_API int32_t CF_CALL cf_sky_get_frame(cf_sky_frame* out, uint32_t have_serial)
{
    if (g_ready && g_core.sky_get_frame)
    {
        return g_core.sky_get_frame(out, have_serial);
    }
    return 0;
}

CF_API int32_t CF_CALL cf_voice_command(const cf_voice_cmd* command)
{
    if (g_ready && g_core.voice_command)
    {
        return g_core.voice_command(command);
    }
    return CF_ERR_NOT_INITIALIZED;
}

CF_API int32_t CF_CALL cf_voice_get_state(cf_voice_state* out, cf_voice_participant* participants, int32_t capacity,
                                          uint32_t have_serial)
{
    if (g_ready && g_core.voice_get_state)
    {
        return g_core.voice_get_state(out, participants, capacity, have_serial);
    }
    return 0;
}

CF_API void CF_CALL cf_set_occluded_objects(const uint32_t* object_ids, int32_t count)
{
    if (g_ready && g_core.set_occluded_objects)
    {
        g_core.set_occluded_objects(object_ids, count);
    }
}

// API 65: the generic message API and the teleport bridge
CF_API void CF_CALL cf_msg_subscribe(const char* message_name)
{
    if (message_name && *message_name && g_ready && g_core.msg_subscribe)
    {
        g_core.msg_subscribe(message_name);
    }
}

CF_API int32_t CF_CALL cf_msg_poll(char* buffer, int32_t capacity)
{
    if (g_ready && g_core.msg_poll)
    {
        return g_core.msg_poll(buffer, capacity);
    }
    return 0;
}

CF_API void CF_CALL cf_msg_send(const char* json)
{
    if (json && *json && g_ready && g_core.msg_send)
    {
        g_core.msg_send(json);
    }
}

CF_API int32_t CF_CALL cf_agent_snapshot(char* buffer, int32_t capacity, uint32_t have_serial, uint32_t* serial)
{
    if (g_ready && g_core.agent_snapshot)
    {
        return g_core.agent_snapshot(buffer, capacity, have_serial, serial);
    }
    return 0;
}

CF_API void CF_CALL cf_teleport_op(const char* json)
{
    if (json && *json && g_ready && g_core.teleport_op)
    {
        g_core.teleport_op(json);
    }
}

CF_API void CF_CALL cf_request_ui_sound(const char* uuid)
{
    if (uuid && *uuid && g_ready && g_core.request_ui_sound)
    {
        g_core.request_ui_sound(uuid);
    }
}

CF_API int32_t CF_CALL cf_media_poll(char* buffer, int32_t capacity)
{
    if (g_ready && g_core.media_poll)
    {
        return g_core.media_poll(buffer, capacity);
    }
    return 0;
}

CF_API void CF_CALL cf_media_op(const char* json)
{
    if (json && *json && g_ready && g_core.media_op)
    {
        g_core.media_op(json);
    }
}

CF_API int32_t CF_CALL cf_media_snapshot(char* buffer, int32_t capacity, uint32_t have_serial, uint32_t* serial)
{
    if (g_ready && g_core.media_snapshot)
    {
        return g_core.media_snapshot(buffer, capacity, have_serial, serial);
    }
    return 0;
}

// API 70: the inventory bridge
CF_API int32_t CF_CALL cf_inventory_poll(char* buffer, int32_t capacity)
{
    if (g_ready && g_core.inventory_poll)
    {
        return g_core.inventory_poll(buffer, capacity);
    }
    return 0;
}

CF_API void CF_CALL cf_inventory_op(const char* json)
{
    if (json && *json && g_ready && g_core.inventory_op)
    {
        g_core.inventory_op(json);
    }
}

// API 71: the wearable bridge
CF_API int32_t CF_CALL cf_wearable_poll(char* buffer, int32_t capacity)
{
    if (g_ready && g_core.wearable_poll)
    {
        return g_core.wearable_poll(buffer, capacity);
    }
    return 0;
}

CF_API void CF_CALL cf_wearable_op(const char* json)
{
    if (json && *json && g_ready && g_core.wearable_op)
    {
        g_core.wearable_op(json);
    }
}

CF_API int32_t CF_CALL cf_teleport_poll_request(char* buffer, int32_t capacity)
{
    if (g_ready && g_core.teleport_poll_request)
    {
        return g_core.teleport_poll_request(buffer, capacity);
    }
    return 0;
}

CF_API void CF_CALL cf_teleport_publish_status(const char* json)
{
    if (json && *json && g_ready && g_core.teleport_publish_status)
    {
        g_core.teleport_publish_status(json);
    }
}

CF_API void CF_CALL cf_shutdown(void)
{
    std::lock_guard<std::mutex> lock(g_lifecycle_mutex);
    if (g_shut_down.exchange(true))
    {
        return;
    }
    g_ready = false;
    if (g_core_loaded && g_core.request_quit)
    {
        g_core.request_quit();
    }
    if (g_thread.joinable())
    {
        g_thread.join();
    }
}

} // extern "C"
