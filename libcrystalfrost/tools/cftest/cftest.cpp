/*
 * cftest - console harness for libcrystalfrost milestone 1.
 *
 * Logs in, connects to the start region, stays connected for a while,
 * then logs out cleanly, printing every library event.
 *
 * Credentials come from environment variables so they never appear on a
 * command line or in shell history:
 *   CF_FIRST        first name or username (required)
 *   CF_LAST         last name (optional; defaults to Resident)
 *   CF_PASSWORD     password (required)
 *   CF_START        "last", "home" or "uri:Region&x&y&z" (optional)
 *   CF_LOGIN_URI    login server (optional; defaults to Second Life)
 *   CF_STAY_SECONDS seconds to stay connected before logging out (default 30)
 *   CF_DUMP_SECONDS seconds after connecting to call cf_debug_dump_attachments()
 *                   (the attachment report, logged as warnings); 0/unset = never.
 *                   The session still stays until CF_STAY_SECONDS (at least
 *                   5 s after the dump).
 *   CF_LOGINS       number of login/logout cycles in this one process (default 1);
 *                   2 checks that a second login after a logout works
 *   CF_INIT_ONLY    1 = initialize, print the startup events and shut down
 *                   (no login, no credentials needed)
 *   CF_UI_DUMP      with CF_INIT_ONLY: a folder; writes each CF_EVENT_UI_VIEW
 *                   snapshot there (<view id>.json) and sends the UI inputs in
 *                   CF_UI_INPUT (one JSON operation per line in that file)
 *   CF_LOG_LEVEL    0=debug 1=info 2=warn 3=error (default 1)
 *   CF_LOG_MESSAGES 1 = print every inbound UDP message name
 *   CF_SETTINGS     settings overrides (cf_config.settings_overrides), a JSON
 *                   object, e.g. {"LetterKeysAffectsMovementNotFocusChatBar":true}
 *
 * Ctrl+C logs out early.
 *
 * This program is part of libcrystalfrost and is licensed under the GNU
 * Lesser General Public License, version 2.1.
 */
#include <algorithm>
#include <atomic>
#include <chrono>
#include <csignal>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <thread>
#include <vector>

#include "libcrystalfrost.h"

namespace
{
    std::atomic<bool> g_interrupted{ false };

    void on_signal(int)
    {
        g_interrupted = true;
    }

    std::string env(const char* name, const char* fallback = "")
    {
        char* value = nullptr;
        size_t length = 0;
        if (_dupenv_s(&value, &length, name) == 0 && value)
        {
            std::string result(value);
            free(value);
            return result;
        }
        return fallback;
    }

    const char* event_name(int32_t type)
    {
        switch (type)
        {
        case CF_EVENT_LOG:              return "LOG";
        case CF_EVENT_STATE:            return "STATE";
        case CF_EVENT_LOGIN_FAILED:     return "LOGIN_FAILED";
        case CF_EVENT_LOGIN_SUCCEEDED:  return "LOGIN_SUCCEEDED";
        case CF_EVENT_CAPS:             return "CAPS";
        case CF_EVENT_REGION_HANDSHAKE: return "REGION_HANDSHAKE";
        case CF_EVENT_REGION_CONNECTED: return "REGION_CONNECTED";
        case CF_EVENT_EVENT_QUEUE:      return "EVENT_QUEUE";
        case CF_EVENT_MESSAGE:          return "MESSAGE";
        case CF_EVENT_DISCONNECTED:     return "DISCONNECTED";
        case CF_EVENT_LOGGED_OUT:       return "LOGGED_OUT";
        case CF_EVENT_FATAL:            return "FATAL";
        case CF_EVENT_REGION_ADDED:     return "REGION_ADDED";
        case CF_EVENT_REGION_REMOVED:   return "REGION_REMOVED";
        case CF_EVENT_TERRAIN_PATCH:    return "TERRAIN_PATCH";
        case CF_EVENT_TEXTURE:          return "TEXTURE";
        case CF_EVENT_TERRAIN_MASK:     return "TERRAIN_MASK";
        case CF_EVENT_TERRAIN_MATERIALS: return "TERRAIN_MATERIALS";
        case CF_EVENT_GEOMETRY:         return "GEOMETRY";
        case CF_EVENT_GEOMETRY_RELEASED: return "GEOMETRY_RELEASED";
        case CF_EVENT_OBJECTS_UPDATED:  return "OBJECTS_UPDATED";
        case CF_EVENT_OBJECTS_REMOVED:  return "OBJECTS_REMOVED";
        case CF_EVENT_TEXTURE_RELEASED: return "TEXTURE_RELEASED";
        case CF_EVENT_AVATARS_UPDATED:  return "AVATARS_UPDATED";
        case CF_EVENT_AVATARS_REMOVED:  return "AVATARS_REMOVED";
        case CF_EVENT_AVATAR_SKELETON:  return "AVATAR_SKELETON";
        case CF_EVENT_AVATAR_MESHES:    return "AVATAR_MESHES";
        case CF_EVENT_AVATAR_APPEARANCE: return "AVATAR_APPEARANCE";
        case CF_EVENT_SKIN:             return "SKIN";
        case CF_EVENT_ATTACHMENTS_UPDATED: return "ATTACHMENTS_UPDATED";
        case CF_EVENT_ATTACHMENTS_REMOVED: return "ATTACHMENTS_REMOVED";
        case CF_EVENT_UI_VIEW:          return "UI_VIEW";
        case CF_EVENT_UI_VIEW_CLOSED:   return "UI_VIEW_CLOSED";
        case CF_EVENT_UI_DRAW:          return "UI_DRAW";
        case CF_EVENT_HUD:              return "HUD";
        case CF_EVENT_CAMERA:           return "CAMERA";
        case CF_EVENT_FRAME:            return "FRAME";
        case CF_EVENT_NOTIFICATION:     return "NOTIFICATION";
        case CF_EVENT_OPEN_URL:         return "OPEN_URL";
        case CF_EVENT_FLASH_WINDOW:     return "FLASH_WINDOW";
        case CF_EVENT_UI_MODEL:         return "UI_MODEL";
        default:                        return "?";
        }
    }

    // Object and avatar events come in the thousands: counted, and summarized every few seconds.
    struct Tally
    {
        int events = 0;
        long long records = 0;   // entries (instances, avatars, ids) or bytes for single-payload events
    };
    Tally g_tally[64];
    auto g_last_summary = std::chrono::steady_clock::now();

    // Leading int32 record count of the list events, or 1.
    long long record_count(const cf_event& ev)
    {
        switch (ev.type)
        {
        case CF_EVENT_OBJECTS_UPDATED:
        case CF_EVENT_OBJECTS_REMOVED:
        case CF_EVENT_AVATARS_UPDATED:
        case CF_EVENT_AVATARS_REMOVED:
        case CF_EVENT_ATTACHMENTS_UPDATED:
        case CF_EVENT_ATTACHMENTS_REMOVED:
            return (ev.data && ev.data_size >= 4) ? *static_cast<const int32_t*>(ev.data) : 0;
        default:
            return 1;
        }
    }

    bool tallied(int32_t type)
    {
        return type >= CF_EVENT_GEOMETRY && type <= CF_EVENT_ATTACHMENTS_REMOVED && type != CF_EVENT_AVATAR_SKELETON
            && type != CF_EVENT_AVATAR_MESHES;
    }

    void print_summary(bool force)
    {
        const auto now = std::chrono::steady_clock::now();
        if (!force && now - g_last_summary < std::chrono::seconds(5))
        {
            return;
        }
        g_last_summary = now;
        std::string line;
        for (int32_t type = CF_EVENT_GEOMETRY; type <= CF_EVENT_ATTACHMENTS_REMOVED; ++type)
        {
            if (g_tally[type].events == 0)
            {
                continue;
            }
            char part[96];
            std::snprintf(part, sizeof(part), " %s=%d/%lld", event_name(type), g_tally[type].events, g_tally[type].records);
            line += part;
        }
        if (!line.empty())
        {
            std::printf("[SUMMARY          ] events/records so far:%s\n", line.c_str());
            std::fflush(stdout);
        }
    }

    // Terrain patches arrive in the hundreds; summarize instead of printing each.
    int g_terrain_patches = 0;
    float g_terrain_min = 1e9f;
    float g_terrain_max = -1e9f;

    std::string g_ui_dump;

    void print_event(const cf_event& ev)
    {
        if (ev.type == CF_EVENT_FRAME)
        {
            return;     // every library frame (Motion): too many to print
        }
        if (ev.type == CF_EVENT_UI_DRAW)
        {
            std::printf("[%-16s   ] %d bytes, %s\n", event_name(ev.type), (int)ev.data_size, ev.json);
            if (!g_ui_dump.empty())
            {
                static int frame = 0;
                if (FILE* f = std::fopen((g_ui_dump + "/draw_" + std::to_string(frame++) + ".bin").c_str(), "wb"))
                {
                    std::fwrite(ev.data, 1, (size_t)ev.data_size, f);
                    std::fclose(f);
                }
            }
            std::fflush(stdout);
            return;
        }
        if (ev.type == CF_EVENT_UI_VIEW)
        {
            std::printf("[%-16s %2d] %s, %d bytes\n", event_name(ev.type), ev.code, ev.text, (int)strlen(ev.json));
            if (!g_ui_dump.empty())
            {
                std::string name = ev.text;
                std::replace(name.begin(), name.end(), '|', '_');
                std::replace(name.begin(), name.end(), ':', '_');
                if (FILE* f = std::fopen((g_ui_dump + "/" + name + ".json").c_str(), "wb"))
                {
                    std::fputs(ev.json, f);
                    std::fclose(f);
                }
            }
            std::fflush(stdout);
            return;
        }
        if (tallied(ev.type))
        {
            ++g_tally[ev.type].events;
            g_tally[ev.type].records += record_count(ev);
            print_summary(false);
            return;
        }
        if (ev.type == CF_EVENT_AVATAR_SKELETON || ev.type == CF_EVENT_AVATAR_MESHES)
        {
            std::printf("[%-16s %2d] %d bytes\n", event_name(ev.type), ev.code, ev.data_size);
            std::fflush(stdout);
            return;
        }
        if (ev.type == CF_EVENT_TERRAIN_PATCH)
        {
            if (ev.data && ev.data_size >= (int32_t)sizeof(cf_terrain_patch))
            {
                const auto* patch = static_cast<const cf_terrain_patch*>(ev.data);
                const int32_t expected = (int32_t)sizeof(cf_terrain_patch)
                    + patch->vertices_per_edge * patch->vertices_per_edge * (int32_t)sizeof(cf_terrain_vertex);
                if (ev.data_size != expected)
                {
                    std::printf("[TERRAIN_PATCH   ] bad payload size %d (expected %d)\n", ev.data_size, expected);
                }
                g_terrain_min = patch->min_height < g_terrain_min ? patch->min_height : g_terrain_min;
                g_terrain_max = patch->max_height > g_terrain_max ? patch->max_height : g_terrain_max;
            }
            if (++g_terrain_patches % 64 == 0)
            {
                std::printf("[TERRAIN_PATCH   ] %d patches so far, heights %.1f..%.1f m\n",
                            g_terrain_patches, g_terrain_min, g_terrain_max);
                std::fflush(stdout);
            }
            return;
        }
        if (ev.type == CF_EVENT_TEXTURE && ev.data && ev.data_size >= (int32_t)sizeof(cf_texture))
        {
            const auto* tex = static_cast<const cf_texture*>(ev.data);
            std::printf("[TEXTURE          ] %s %dx%d, %d mips, %d channels, %d bytes\n",
                        ev.text, tex->width, tex->height, tex->mip_count, tex->components, ev.data_size);
            std::fflush(stdout);
            return;
        }
        if (ev.type == CF_EVENT_TERRAIN_MASK && ev.data && ev.data_size >= (int32_t)sizeof(cf_terrain_mask))
        {
            const auto* mask = static_cast<const cf_terrain_mask*>(ev.data);
            std::printf("[TERRAIN_MASK     ] region %llu %dx%d, %d mips\n",
                        (unsigned long long)mask->region_handle, mask->width, mask->height, mask->mip_count);
            std::fflush(stdout);
            return;
        }
        if (ev.type == CF_EVENT_EVENT_QUEUE || ev.type == CF_EVENT_CAPS)
        {
            std::printf("[%-16s %2d] %s\n", event_name(ev.type), ev.code, ev.text);
            std::fflush(stdout);
            return;
        }
        std::string json = ev.json;
        // the UI model's messages (chat lines, sessions) are what the chat tests check: printed longer
        const size_t MAX_JSON = ev.type == CF_EVENT_UI_MODEL ? 16000 : 600;
        if (json.size() > MAX_JSON)
        {
            json = json.substr(0, MAX_JSON) + "...";
        }
        std::printf("[%-16s %2d] %s%s%s\n", event_name(ev.type), ev.code, ev.text,
                    json.empty() ? "" : "  ", json.c_str());
        std::fflush(stdout);
    }
}

// API 65: prints what the teleport bridge hands the client (cf_msg_poll, cf_teleport_poll_request) and the agent
// snapshot's size whenever its serial changes.
static void poll_teleport_bridge()
{
    static std::vector<char> buffer(1 << 16);
    static uint32_t snapshot_serial = 0;
    for (int32_t n; (n = cf_msg_poll(buffer.data(), (int32_t)buffer.size())) != 0;)
    {
        if (n < 0) { buffer.resize((size_t)-n); continue; }
        std::printf("[MSG_POLL        ] %.*s\n", n, buffer.data());
    }
    for (int32_t n; (n = cf_teleport_poll_request(buffer.data(), (int32_t)buffer.size())) != 0;)
    {
        if (n < 0) { buffer.resize((size_t)-n); continue; }
        std::printf("[TELEPORT_REQUEST] %.*s\n", n, buffer.data());
    }
    // API 70: the inventory bridge's events (truncated: a dump chunk is large)
    for (int32_t n; (n = cf_inventory_poll(buffer.data(), (int32_t)buffer.size())) != 0;)
    {
        if (n < 0) { buffer.resize((size_t)-n); continue; }
        std::printf("[INVENTORY       ] %.*s\n", n > 600 ? 600 : n, buffer.data());
    }
    uint32_t serial = 0;
    int32_t n = cf_agent_snapshot(buffer.data(), (int32_t)buffer.size(), snapshot_serial, &serial);
    if (n < 0)
    {
        buffer.resize((size_t)-n);
        n = cf_agent_snapshot(buffer.data(), (int32_t)buffer.size(), snapshot_serial, &serial);
    }
    if (n > 0)
    {
        snapshot_serial = serial;
        std::printf("[AGENT_SNAPSHOT  ] serial %u, %d bytes: %.*s\n", serial, n, n > 300 ? 300 : n, buffer.data());
    }
    std::fflush(stdout);
}

int main()
{
    const bool init_only = env("CF_INIT_ONLY") == "1";
    const std::string first = env("CF_FIRST");
    const std::string last = env("CF_LAST");
    std::string password = env("CF_PASSWORD");
    if (!init_only && (first.empty() || password.empty()))
    {
        std::fprintf(stderr, "Set CF_FIRST and CF_PASSWORD (and optionally CF_LAST, CF_START, CF_LOGIN_URI),\n"
                             "or CF_INIT_ONLY=1 to test initialization only.\n");
        return 2;
    }
    const std::string start = env("CF_START", "last");
    const std::string login_uri = env("CF_LOGIN_URI");
    const int dump_seconds = std::atoi(env("CF_DUMP_SECONDS", "0").c_str());
    int stay_seconds = std::atoi(env("CF_STAY_SECONDS", "30").c_str());
    if (dump_seconds > 0 && stay_seconds < dump_seconds + 5)
    {
        stay_seconds = dump_seconds + 5; // let the dump's log lines arrive before logging out
    }
    const int logins = std::max(1, std::atoi(env("CF_LOGINS", "1").c_str()));

    std::signal(SIGINT, on_signal);

    std::printf("libcrystalfrost API %d (%s)\n", cf_api_version(), cf_build_info());

    cf_config config = {};
    config.channel = "libcrystalfrost cftest";
    config.version_major = 0;
    config.version_minor = 1;
    config.version_patch = 0;
    config.version_build = 1;
    config.log_level = std::atoi(env("CF_LOG_LEVEL", "1").c_str());
    config.log_messages = env("CF_LOG_MESSAGES") == "1" ? 1 : 0;
    const std::string settings_overrides = env("CF_SETTINGS");
    config.settings_overrides = settings_overrides.empty() ? nullptr : settings_overrides.c_str();

    const int32_t init = cf_init(&config);
    cf_event ev = {};
    while (cf_poll_event(&ev) == 1)
    {
        print_event(ev);
    }
    if (init != CF_OK)
    {
        std::fprintf(stderr, "cf_init failed: %d\n", init);
        return 1;
    }
    if (init_only)
    {
        g_ui_dump = env("CF_UI_DUMP");
        if (!g_ui_dump.empty())
        {
            // the view snapshots this dump writes are off unless asked for (client/cf_ui_bridge.cpp)
            cf_ui_input("{\"op\":\"snapshots\",\"enabled\":true}");
        }
        if (env("CF_INVENTORY_TEST") == "1")
        {
            // API 70: the inventory bridge's records, callback and not-usable answer, without a session
            cf_inventory_op("{\"op\":\"inventory_test\",\"request_id\":1}");
            cf_inventory_op("{\"op\":\"create_category\",\"request_id\":2,\"name\":\"x\"}");
        }
        if (env("CF_OUTFIT_TEST") == "1")
        {
            // API 72: the outfit bridge's LLSD -> JSON and held-callback plumbing, without a session
            cf_wearable_op("{\"op\":\"outfit_test\"}");
        }
        // Let the network thread run a few frames (the object layer ticks without a session).
        auto until = std::chrono::steady_clock::now() + std::chrono::seconds(2);
        while (std::chrono::steady_clock::now() < until)
        {
            while (cf_poll_event(&ev) == 1)
            {
                print_event(ev);
            }
            poll_teleport_bridge();
            if (env("CF_OUTFIT_TEST") == "1")
            {
                char outfit[4096];
                const int32_t n = cf_wearable_poll(outfit, static_cast<int32_t>(sizeof(outfit)));
                if (n > 0)
                {
                    std::printf("[WEARABLE_EVENT  ] %.*s\n", static_cast<int>(n), outfit);
                }
            }
            std::this_thread::sleep_for(std::chrono::milliseconds(16));
        }
        if (FILE* f = std::fopen(env("CF_UI_INPUT").c_str(), "rb"))
        {
            // One UI input per line, 0.3 s apart, then a second for the last snapshots.
            char line[4096];
            while (std::fgets(line, sizeof(line), f))
            {
                std::string op = line;
                while (!op.empty() && (op.back() == '\n' || op.back() == '\r'))
                {
                    op.pop_back();
                }
                if (op.empty() || op[0] == '#')
                {
                    continue;
                }
                std::printf("[UI_INPUT        ] %s\n", op.c_str());
                cf_ui_input(op.c_str());
                until = std::chrono::steady_clock::now() + std::chrono::milliseconds(300);
                while (std::chrono::steady_clock::now() < until)
                {
                    while (cf_poll_event(&ev) == 1)
                    {
                        print_event(ev);
                    }
                    poll_teleport_bridge();
                    std::this_thread::sleep_for(std::chrono::milliseconds(16));
                }
            }
            std::fclose(f);
            until = std::chrono::steady_clock::now() + std::chrono::seconds(1);
            while (std::chrono::steady_clock::now() < until)
            {
                while (cf_poll_event(&ev) == 1)
                {
                    print_event(ev);
                }
                poll_teleport_bridge();
                std::this_thread::sleep_for(std::chrono::milliseconds(16));
            }
        }
        cf_shutdown();
        while (cf_poll_event(&ev) == 1)
        {
            print_event(ev);
        }
        std::printf("cftest finished (initialization only)\n");
        return 0;
    }

    int exit_code = 0;
    for (int cycle = 1; cycle <= logins && !g_interrupted; ++cycle)
    {
        if (logins > 1)
        {
            std::printf("=== Login %d of %d ===\n", cycle, logins);
        }
        cf_login_params params = {};
        params.login_uri = login_uri.empty() ? nullptr : login_uri.c_str();
        params.first = first.c_str();
        params.last = last.c_str();
        params.password = password.c_str();
        params.start = start.c_str();
        int32_t login = cf_login(&params);
        for (int retry = 0; login == CF_ERR_BUSY && retry < 100; ++retry)
        {
            // The previous session's logout is still finishing on the network thread.
            std::this_thread::sleep_for(std::chrono::milliseconds(50));
            login = cf_login(&params);
        }
        if (cycle == logins)
        {
            password.assign(password.size(), '\0');
        }
        if (login != CF_OK)
        {
            std::fprintf(stderr, "cf_login failed: %d\n", login);
            exit_code = 1;
            break;
        }

        int cycle_exit = 1;
        bool done = false;
        bool logout_sent = false;
        bool dumped = false;
        auto connected_at = std::chrono::steady_clock::time_point();

        while (!done)
        {
            while (cf_poll_event(&ev) == 1)
            {
                print_event(ev);
                switch (ev.type)
                {
                case CF_EVENT_REGION_CONNECTED:
                    connected_at = std::chrono::steady_clock::now();
                    std::printf("Connected. Staying %d s, then logging out (Ctrl+C to leave now).\n", stay_seconds);
                    if (dump_seconds > 0)
                    {
                        std::printf("Attachment dump in %d s.\n", dump_seconds);
                    }
                    break;
                case CF_EVENT_LOGGED_OUT:
                    cycle_exit = connected_at.time_since_epoch().count() ? 0 : 1;
                    done = true;
                    break;
                case CF_EVENT_LOGIN_FAILED:
                case CF_EVENT_DISCONNECTED:
                case CF_EVENT_FATAL:
                    done = true;
                    break;
                default:
                    break;
                }
            }

            const bool connected = connected_at.time_since_epoch().count() != 0;
            const auto connected_for = std::chrono::steady_clock::now() - connected_at;
            if (connected && !dumped && dump_seconds > 0 && connected_for >= std::chrono::seconds(dump_seconds))
            {
                dumped = true;
                print_summary(true);
                std::printf("Dumping attachments (library warnings tagged [dump])...\n");
                cf_debug_dump_attachments();
            }
            const bool stay_over = connected && connected_for >= std::chrono::seconds(stay_seconds);
            if (!done && !logout_sent && (g_interrupted || stay_over))
            {
                std::printf("Logging out...\n");
                logout_sent = (cf_logout() == CF_OK);
                if (!logout_sent)
                {
                    done = true;
                }
            }
            std::this_thread::sleep_for(std::chrono::milliseconds(16));
        }
        print_summary(true);
        if (cycle_exit != 0)
        {
            exit_code = 1;
            break;
        }
    }
    password.assign(password.size(), '\0');

    cf_shutdown();
    while (cf_poll_event(&ev) == 1)
    {
        print_event(ev);
    }
    std::printf("cftest finished (%s)\n", exit_code == 0 ? (logins > 1 ? "clean login/logout cycles" : "clean login/logout")
                                                         : "failed");
    return exit_code;
}
