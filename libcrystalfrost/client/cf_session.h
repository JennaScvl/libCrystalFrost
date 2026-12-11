/*
 * libcrystalfrost - session: owns the network thread and drives login,
 * capabilities, the region circuit and logout.
 *
 * All Firestorm code runs on the network thread, which therefore becomes
 * llcommon's "main thread". Public methods are safe to call from the owner
 * thread; they only enqueue commands.
 *
 * This library is derived from the Firestorm viewer and is licensed under
 * the GNU Lesser General Public License, version 2.1.
 */
#pragma once

#include <atomic>
#include <cstdint>
#include <functional>
#include <memory>
#include <string>

#include "cf_login.h"
#include "cf_mpsc.h"
#include "cf_voice.h"
#include "libcrystalfrost.h"   // cf_occlusion_result

class LLMessageSystem;

namespace cf
{
    struct Config
    {
        std::string data_dir;       // holds message_template.msg, message.xml, ca-bundle.crt
        std::string channel = "libcrystalfrost";
        S32         version_major = 0;
        S32         version_minor = 1;
        S32         version_patch = 0;
        S32         version_build = 0;
        S32         log_level = 2;  // cf_log_level
        bool        log_messages = false;
        std::string user_agent;     // empty = derived from channel and version
        S32         terrain_mask_texels_per_meter = 4;
        S32         texture_format = 0; // 0 = BC1/BC3, CF_PIXEL_RGBA8 = uncompressed
        S32         max_texture_size = 1024;
        std::string cache_dir;      // empty = no disk cache
        S32         cache_size_mb = 4096;
        std::string settings_overrides; // JSON object, Firestorm's --set (see cf_config)
    };

    class Session
    {
    public:
        // cf_set_camera_control (any thread; the network thread takes it up at its next frame): 0 = Firestorm's
        // camera, 1 = the renderer flies the camera (cf_set_camera), 2 = the renderer runs Firestorm's camera and
        // the library mirrors it (cf_camera_mirror.h).
        void    setCameraControl(int32_t mode);
        static Session& instance();

        // Network-thread entry point. Initializes, calls ready(status), then
        // runs the frame loop until requestQuit(). Returns the init status.
        int32_t run(const Config& config, const std::function<void(int32_t)>& ready);

        // Owner-thread API. Return cf_result codes.
        int32_t login(LoginRequest request);
        int32_t logout();
        int32_t state() const;
        void    requestQuit();

        // Network-thread callbacks from message handlers (see cf_session.cpp).
        void onUseCircuitCodeAck(S32 result);
        void onRegionHandshake();
        void onAgentMovementComplete();
        void onLogoutReply();
        void onKicked(const std::string& reason);
        void onRegionDisabled();
        void onEnableSimulator();
        void onLayerData();
        // The event queue (port/lleventpoll.cpp): each event after Firestorm's dispatch, the neighbour seed
        // capability (llworld.cpp's LLEstablishAgentCommunication node) and LLAppViewer::forceDisconnect().
        void onEventQueueMessage(const std::string& sender, const std::string& name, const LLSD& body);
        void onEstablishAgentCommunication(const LLSD& body);
        void onForceDisconnect(const std::string& message);
        // LLAppViewer::requestQuit() (network thread): log out, then CF_EVENT_QUIT
        void onRequestQuit();

        // One writer thread at a time (the owner thread: the hand-off is single-producer). Unity space (see
        // cf_set_camera).
        void setCamera(F32 x, F32 y, F32 z, F32 fx, F32 fy, F32 fz, F32 ux, F32 uy, F32 uz, F32 fov_degrees);
        void setDrawDistance(F32 metres); // any thread
        // Renderer camera (cf_set_camera_control(2)): the renderer's camera after its frame (one writer thread at a
        // time, the owner thread: the hand-off is single-producer), and an alt-click focus pick (any thread).
        void setCameraState(const cf_camera_state& state);
        void cameraPick(const cf_camera_pick_request& request);
        // Renderer animation (cf_animation_emit.h): cf_set_animation_control (any thread; taken up at the next
        // frame) and cf_request_animation_asset (any thread; posted).
        void setAnimationControl(int32_t mode);
        void requestAnimationAsset(const uint8_t uuid[16]);
        void requestAttachmentDump();     // any thread
        // The renderer's occlusion answers (one call per rendered frame; any thread) and occluded objects (one
        // writer thread at a time, the owner thread: the hand-off is single-producer).
        void setOcclusionResults(const cf_occlusion_result* results, int32_t count);
        void setOccludedObjects(const uint32_t* object_ids, int32_t count);
        void uiInput(std::string json);   // any thread: queued for the UI bridge (client/cf_ui_bridge.h)
        void voiceCommand(voice::Command command);  // any thread: queued for client/cf_voice.cpp

        struct Impl;
        // Network thread: the session's internals, for the port's hooks into it (port/cf_teleport.h).
        Impl& impl() { return *mImpl; }

    private:
        Session();
        ~Session();
        Session(const Session&) = delete;
        Session& operator=(const Session&) = delete;

        void post(std::function<void()> command);
        void frameLoop();

        std::unique_ptr<Impl> mImpl;
        // Commands for the network thread (post(), any thread), run in order by frameLoop(): a lock-free hand-off,
        // so the owner thread never waits on the network thread.
        MpscList<std::function<void()>> mCommands;
        std::atomic<bool>     mQuit{ false };
        std::atomic<bool>     mStarted{ false };
        std::atomic<bool>     mShutDown{ false };
        std::atomic<int32_t>  mState{ 0 };
    };
}
