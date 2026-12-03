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
#include "libcrystalfrost.h"

class LLMessageSystem;

namespace cf
{
    struct Config
    {
        std::string data_dir;
        std::string channel = "libcrystalfrost";
        S32         version_major = 0;
        S32         version_minor = 1;
        S32         version_patch = 0;
        S32         version_build = 0;
        S32         log_level = 2;
        bool        log_messages = false;
        std::string user_agent;
        S32         terrain_mask_texels_per_meter = 4;
        S32         texture_format = 0;
        S32         max_texture_size = 1024;
        std::string cache_dir;
        S32         cache_size_mb = 4096;
        std::string settings_overrides;
    };

    class Session
    {
    public:
        void    setCameraControl(int32_t mode);
        static Session& instance();

        int32_t run(const Config& config, const std::function<void(int32_t)>& ready);

        int32_t login(LoginRequest request);
        int32_t logout();
        int32_t state() const;
        void    requestQuit();

        void onUseCircuitCodeAck(S32 result);
        void onRegionHandshake();
        void onAgentMovementComplete();
        void onLogoutReply();
        void onKicked(const std::string& reason);
        void onRegionDisabled();
        void onEnableSimulator();
        void onLayerData();
        void onEventQueueMessage(const std::string& sender, const std::string& name, const LLSD& body);
        void onEstablishAgentCommunication(const LLSD& body);
        void onForceDisconnect(const std::string& message);
        void onRequestQuit();

        void setCamera(F32 x, F32 y, F32 z, F32 fx, F32 fy, F32 fz, F32 ux, F32 uy, F32 uz, F32 fov_degrees);
        void setDrawDistance(F32 metres);
        void setCameraState(const cf_camera_state& state);
        void cameraPick(const cf_camera_pick_request& request);
        void setAnimationControl(int32_t mode);
        void requestAnimationAsset(const uint8_t uuid[16]);
        void requestAttachmentDump();
        void setOcclusionResults(const cf_occlusion_result* results, int32_t count);
        void setOccludedObjects(const uint32_t* object_ids, int32_t count);
        void uiInput(std::string json);
        void voiceCommand(voice::Command command);

        struct Impl;
        Impl& impl() { return *mImpl; }

    private:
        Session();
        ~Session();
        Session(const Session&) = delete;
        Session& operator=(const Session&) = delete;

        void post(std::function<void()> command);
        void frameLoop();

        std::unique_ptr<Impl> mImpl;
        MpscList<std::function<void()>> mCommands;
        std::atomic<bool>     mQuit{ false };
        std::atomic<bool>     mStarted{ false };
        std::atomic<bool>     mShutDown{ false };
        std::atomic<int32_t>  mState{ 0 };
    };
}
