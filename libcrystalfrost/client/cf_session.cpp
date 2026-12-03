/*
 * libcrystalfrost - session: network thread, login, capabilities, region
 * circuits (agent region and neighbours), terrain, keep-alive and logout.
 *
 * The sequence follows indra/newview/llstartup.cpp (STATE_LOGIN_* through
 * STATE_AGENT_WAIT), LLViewerRegion (seed capability request and region
 * handshake reply), LLWorld (EnableSimulator, EstablishAgentCommunication,
 * DisableSimulator), LLEventPoll (event queue long-poll),
 * llviewermessage.cpp (CompleteAgentMovement, AgentMovementComplete,
 * AgentUpdate, LayerData, LogoutReply) and LLAppViewer (frame loop,
 * idleNetwork, sendLogoutRequest), reduced to what a headless client needs.
 *
 * Objects, the object cache, meshes, volumes and avatars are Firestorm's own
 * classes (port/): the session creates them as LLAppViewer::init() and
 * llstartup.cpp do, owns the LLViewerRegions alongside its cf::Regions, and
 * runs LLAppViewer::idle() and display() for them each frame (Impl::idle(),
 * Impl::display()). cf::RenderEmitter (cf_render_emit.cpp) is the render
 * bridge that turns their drawables into renderer events.
 *
 * Inventory and appearance are Firestorm's too (LLInventoryModel, the
 * background fetch, LLAgentWearables, LLAppearanceMgr): once the agent has
 * arrived, Impl::idleStartup() runs llstartup.cpp's post-arrival states
 * (STATE_AGENT_WAIT .. STATE_CLEANUP -> STATE_STARTED) verbatim where
 * LLAppViewer::idle() runs idle_startup(), and idle() runs gIdleCallbacks and
 * gInventory.idleNotifyObservers() where Firestorm does. The login request
 * and response handling, the per-account settings and the logout follow
 * lllogininstance.cpp, llstartup.cpp (STATE_LOGIN_CLEANUP,
 * process_login_success_response) and llappviewer.cpp (disconnectViewer,
 * cleanup).
 *
 * This library is derived from the Firestorm viewer and is licensed under
 * the GNU Lesser General Public License, version 2.1.
 */
#include "llviewerprecompiledheaders.h"

#include "cf_session.h"
#include "llpreviewscript.h"
#include "fsscriptlibrary.h"
#include "cf_coro.h"
#include "cf_ui_model.h"
#include "llfocusmgr.h"
#include "llkeyboard.h"
#include "llurlregistry.h"
#include "llviewerinput.h"
#include "lltracethreadrecorder.h"
#include "lltracerecording.h"
#include "llselectmgr.h"
#include "llviewerparcelmgr.h"
#include "llviewerwindow.h"
#include "llversioninfo.h"
#include "llcleanup.h"
#include "rlvcommon.h"
#include "rlvhandler.h"
#include "cf_ui.h"
#include "cf_ui_bridge.h"
#include "cf_startup_login.h"
#include "fspanellogin.h"
#include "lllogininstance.h"
#include "llsecapi.h"
#include <optional>
#include "cf_notify_bridge.h"
#include "cf_chat_model.h"
#include "cf_profile_model.h"
#include "llclassifiedinfo.h"
#include "llfloaterpay.h"
#include "llremoteparcelrequest.h"
#include "llstatusbar.h"
#include "fsfloatercontacts.h"
#include "fsfloaterim.h"
#include "fsfloaterimcontainer.h"
#include "fsfloaternearbychat.h"
#include "cf_camera_mirror.h"
#include "cf_tick_timing.h"
#include "cf_memory_stats.h"
#include "cf_msgapi.h"
#include "cf_teleport_bridge.h"
#include "cf_media_bridge.h"

#include <algorithm>
#include <atomic>
#include <mutex>
#include <thread>
#include <chrono>
#include <cmath>
#include <ctime>
#include <filesystem>

#if LL_WINDOWS
#include <dxgi.h>
#endif
#include "llgl.h"
#include <fstream>
#include <iomanip>
#include <regex>
#include <set>
#include <sstream>

#include "cf_event_queue.h"
#include "cf_http.h"
#include "cf_json.h"
#include "cf_skeleton.h"
#include "cf_appearance.h"
#include "cf_port_services.h"
#include "cf_region.h"
#include "cf_latest.h"
#include "cf_render_emit.h"
#include "cf_audio.h"
#include "cf_voice.h"
#include "fsfloatervoicecontrols.h"
#include "llvoiceclient.h"
#include "llvoicechannel.h"
#include "cf_particles.h"
#include "cf_hover_text_emit.h"
#include "cf_object_description.h"
#include "cf_object_tools.h"
#include "llhudmanager.h"
#include "llhudobject.h"
#include "llviewerpartsim.h"
#include "cf_settings.h"
#include "cf_terrain.h"
#include "cf_terrain_materials.h"
#include "cf_textures.h"
#include "libcrystalfrost.h"

#include "llagent.h"
#include "llnotificationsutil.h"
#include "llavatarpropertiesprocessor.h"
#include "llviewerthrottle.h"
#include "llvosky.h"
#include "cf_sky_draw.h"
#include "cf_probes.h"
#include "cf_rlv_overlay.h"
#include "llface.h"
#include "llsky.h"
#include "llenvironment.h"
#include "cf_settings_bridge.h"
#include "llagentcamera.h"
#include "llagentwearables.h"
#include "llavatarnamecache.h"
#include <map>
#include "llcachename.h"
#include "lltrans.h"
#include "llviewermenu.h"
#include "llcallingcard.h"
#include "llgroupmgr.h"
#include "llagentbenefits.h"
#include "llproductinforequest.h"
#include "llexperiencecache.h"
#include "fsgrouptitleregionmgr.h"
#include "cf_group_model.h"
#include "cf_search_model.h"
#include "cf_world_map_model.h"
#include "cf_teleport.h"
#include "cf_toolbar_model.h"
#include "cf_menubar_model.h"
#include "cf_context_menu_model.h"
#include "cf_statusbar_model.h"
#include "cf_navbar_model.h"
#include "llnavigationbar.h"
#include "lllocationhistory.h"
#include "llteleporthistory.h"
#include "cf_chiclet_model.h"
#include "lllandmark.h"
#include "lltracker.h"
#include "llworldmapmessage.h"
#include "llmemorystream.h"
#include "llsdutil_math.h"
#include "llfloateravatarpicker.h"
#include "lleventnotifier.h"
#include "lllogininstance.h"
#include "lggcontactsets.h"
#include "llappearancemgr.h"
#include "llappviewer.h"
#include "llfloaterscriptrecover.h"
#include "llhttpnode.h"
#include "cf_event_queue_hook.h"
#include "llattachmentsmgr.h"
#include "llavatarappearance.h"
#include "llinvtranslationbrdg.h"
#include "llwearabletype.h"
#include "lldrawable.h"
#include "llfolderviewitem.h"
#include "lleventtimer.h"
#include "llgltfmateriallist.h"
#include "llinventorymodel.h"
#include "llinventorymodelbackgroundfetch.h"
#include "llinventoryobserver.h"
#include "llmeshrepository.h"
#include "lllfsthread.h"
#include "llprimitive.h"
#include "llstartup.h"
#include "llimprocessing.h"
#include "llviewerassetstorage.h"
#include "llviewercamera.h"
#include "llviewercontrol.h"
#include "llviewerdisplay.h"
#include "llviewergenericmessage.h"
#include "llviewerinventory.h"
#include "llviewermessage.h"
#include "llviewernetwork.h"
#include "llpermissions.h"
#include "llviewerobject.h"
#include "llfloaterreg.h"
#include "llviewerobjectlist.h"
#include "llviewerregion.h"
#include "llviewertexture.h"
#include "llvoavatarself.h"
#include "llvocache.h"
#include "llvolumemgr.h"
#include "llwearablelist.h"
#include "llworld.h"
#include "pipeline.h"

#include "httpoptions.h"
#include "llapp.h"
#include "llapr.h"
#include "llcallbacklist.h"
#include "llcommon.h"
#include "llcontrol.h"
#include "llfoldertype.h"
#include "llinitdestroyclass.h"
#include "llcorehttputil.h"
#include "llcoproceduremanager.h"
#include "llcoros.h"
#include "lldiskcache.h"
#include "lldatapacker.h"
#include "lldir.h"
#include "llerrorcontrol.h"
#include "lleventcoro.h"
#include "llevents.h"
#include "llfile.h"
#include "llhost.h"
#include "llmessageconfig.h"
#include "llxfermanager.h"
#include "llpumpio.h"
#include "llquaternion.h"
#include "llregionhandle.h"
#include "llsdserialize.h"
#include "llthread.h"
#include "lltimer.h"
#include "message.h"
#include "message_prehash.h"
#include "threadpool.h"
#include "v3math.h"
#include "workqueue.h"

#if LL_WINDOWS
#include <dbghelp.h>
#include <shlobj.h>
#pragma comment(lib, "dbghelp.lib")
#pragma comment(lib, "shell32.lib")
#pragma comment(lib, "ole32.lib")
#endif

namespace
{
    void detectVRAM()
    {
        if (gGLManager.mVRAM > 0)
        {
            return;
        }
        U32 vram_mb = 0;
#if LL_WINDOWS
        using CreateFactoryFn = HRESULT(WINAPI*)(REFIID, void**);
        HMODULE dxgi = LoadLibraryW(L"dxgi.dll");
        auto create = dxgi ? reinterpret_cast<CreateFactoryFn>(GetProcAddress(dxgi, "CreateDXGIFactory1")) : nullptr;
        IDXGIFactory1* factory = nullptr;
        if (create && SUCCEEDED(create(__uuidof(IDXGIFactory1), reinterpret_cast<void**>(&factory))))
        {
            IDXGIAdapter1* adapter = nullptr;
            for (UINT i = 0; factory->EnumAdapters1(i, &adapter) != DXGI_ERROR_NOT_FOUND; ++i)
            {
                DXGI_ADAPTER_DESC1 desc{};
                if (SUCCEEDED(adapter->GetDesc1(&desc)) && !(desc.Flags & DXGI_ADAPTER_FLAG_SOFTWARE))
                {
                    vram_mb = std::max(vram_mb, static_cast<U32>(desc.DedicatedVideoMemory >> 20));
                }
                adapter->Release();
            }
            factory->Release();
        }
#endif
        gGLManager.mVRAM = vram_mb;
        gGLManager.mVRAMDetected = static_cast<S32>(vram_mb);
        LL_INFOS("libcrystalfrost") << "Video memory: " << vram_mb << " MB" << LL_ENDL;
    }

    void process_places_reply(LLMessageSystem* msg, void** data)
    {
        LLUUID query_id;

        msg->getUUID("AgentData", "QueryID", query_id);
        if (query_id.isNull())
        {
        }
        else if(gAgent.isInGroup(query_id))
        {
            cf::group::processPlacesReply(msg, data);
        }
        else
        {
            LL_WARNS("Messaging") << "Got invalid PlacesReply message" << LL_ENDL;
        }
    }

    bool mBenefitsSuccessfullyInit = false;

    void on_benefits_failed_callback(const LLSD& notification, const LLSD& response)
    {
        LL_WARNS("Benefits") << "Failed to load benefits information" << LL_ENDL;
    }

    bool init_benefits(LLSD& response)
    {
        bool succ = true;

        std::string package_name = response["account_type"].asString();
        const LLSD& benefits_sd = response["account_level_benefits"];
        if (!LLAgentBenefitsMgr::init(package_name, benefits_sd) ||
            !LLAgentBenefitsMgr::initCurrent(package_name, benefits_sd))
        {
            succ = false;
        }
        else
        {
            LL_DEBUGS("Benefits") << "Initialized current benefits, level " << package_name << " from " << benefits_sd << LL_ENDL;
        }
        const LLSD& packages_sd = response["premium_packages"];
        for(LLSD::map_const_iterator package_iter = packages_sd.beginMap();
            package_iter != packages_sd.endMap();
            ++package_iter)
        {
            std::string package_name = package_iter->first;
            const LLSD& benefits_sd = package_iter->second["benefits"];
            if (LLAgentBenefitsMgr::init(package_name, benefits_sd))
            {
                LL_DEBUGS("Benefits") << "Initialized benefits for package " << package_name << " from " << benefits_sd << LL_ENDL;
            }
            else
            {
                LL_WARNS("Benefits") << "Failed init for package " << package_name << " from " << benefits_sd << LL_ENDL;
                succ = false;
            }
        }

        if (!LLAgentBenefitsMgr::has("Base"))
        {
            LL_WARNS("Benefits") << "Benefits info did not include required package Base" << LL_ENDL;
            succ = false;
        }
        if (!LLAgentBenefitsMgr::has("Premium"))
        {
            LL_WARNS("Benefits") << "Benefits info did not include required package Premium" << LL_ENDL;
            succ = false;
        }

        return succ;
    }

    void logFatalStack()
    {
#if LL_WINDOWS
        void* frames[48];
        const USHORT count = CaptureStackBackTrace(1, 48, frames, nullptr);
        HANDLE process = GetCurrentProcess();
        static bool initialized = false;
        if (!initialized)
        {
            SymSetOptions(SYMOPT_LOAD_LINES | SYMOPT_UNDNAME | SYMOPT_DEFERRED_LOADS);
            initialized = SymInitialize(process, nullptr, TRUE) != FALSE;
        }
        std::ostringstream out;
        out << "Fatal error stack:";
        for (USHORT i = 0; i < count; ++i)
        {
            const DWORD64 address = reinterpret_cast<DWORD64>(frames[i]);
            char buffer[sizeof(SYMBOL_INFO) + 256] = {};
            SYMBOL_INFO* symbol = reinterpret_cast<SYMBOL_INFO*>(buffer);
            symbol->SizeOfStruct = sizeof(SYMBOL_INFO);
            symbol->MaxNameLen = 255;
            IMAGEHLP_LINE64 line = {};
            line.SizeOfStruct = sizeof(line);
            DWORD displacement = 0;
            out << "\n  " << i << ": ";
            if (initialized && SymFromAddr(process, address, nullptr, symbol))
            {
                out << symbol->Name;
            }
            else
            {
                out << frames[i];
            }
            if (initialized && SymGetLineFromAddr64(process, address, &displacement, &line))
            {
                out << " (" << line.FileName << ":" << line.LineNumber << ")";
            }
        }
        LL_WARNS("libcrystalfrost") << out.str() << LL_ENDL;
#endif
    }
}

namespace cf
{
    namespace
    {
        constexpr S32   USE_CIRCUIT_CODE_MAX_RETRIES = 3;
        constexpr F32   USE_CIRCUIT_CODE_TIMEOUT     = 5.f;
        constexpr F32   ACK_COLLECT_TIME             = 0.1f;
        constexpr S32   COROUTINE_STACK_SIZE         = 524288;
        constexpr F32   CIRCUIT_HEARTBEAT_SECONDS    = 5.f;
        constexpr F32   CIRCUIT_TIMEOUT_SECONDS      = 100.f;
        constexpr F64   AGENT_UPDATE_INTERVAL        = 1.0;
        constexpr F64   REGION_CONNECT_TIMEOUT       = 120.0;
        constexpr F64   LOGOUT_TIMEOUT               = 6.0;
        constexpr int   SEED_CAP_ATTEMPTS            = 4;
        constexpr auto  FRAME_SLEEP                  = std::chrono::milliseconds(5);

        F64 motionClock()
        {
            return std::chrono::duration<F64>(std::chrono::steady_clock::now().time_since_epoch()).count();
        }
        constexpr auto  MAINLOOP_WORK_SLICE          = std::chrono::milliseconds(5);
        constexpr F64   TERRAIN_BAKE_QUIET_SECONDS   = 0.5;
        constexpr S32   MIN_DECODE_THREADS           = 2;
        constexpr S32   MAX_DECODE_THREADS           = 6;

        void set_flags_and_update_appearance()
        {
            // this may be called from a coroutine but has many side effects
            // in non-thread-safe classes, post to main loop
            auto work = []()
                {
                    LLAppearanceMgr::instance().setAttachmentInvLinkEnable(true);
                    LLAppearanceMgr::instance().updateAppearanceFromCOF(true, true, no_op);

                    LLInventoryModelBackgroundFetch::instance().start();
                };

            LLAppViewer::instance()->postToMainCoro(work);

        }

        const char* state_name(int32_t state)
        {
            switch (state)
            {
            case CF_STATE_IDLE:              return "idle";
            case CF_STATE_LOGGING_IN:        return "logging_in";
            case CF_STATE_REQUESTING_CAPS:   return "requesting_caps";
            case CF_STATE_CONNECTING_REGION: return "connecting_region";
            case CF_STATE_CONNECTED:         return "connected";
            case CF_STATE_LOGGING_OUT:       return "logging_out";
            default:                         return "unknown";
            }
        }

        int32_t to_fs_level(LLError::ELevel level)
        {
            switch (level)
            {
            case LLError::LEVEL_DEBUG: return CF_LOG_DEBUG;
            case LLError::LEVEL_INFO:  return CF_LOG_INFO;
            case LLError::LEVEL_WARN:  return CF_LOG_WARN;
            default:                   return CF_LOG_ERROR;
            }
        }

        LLError::ELevel to_ll_level(int32_t level)
        {
            switch (level)
            {
            case CF_LOG_DEBUG: return LLError::LEVEL_DEBUG;
            case CF_LOG_INFO:  return LLError::LEVEL_INFO;
            case CF_LOG_WARN:  return LLError::LEVEL_WARN;
            case CF_LOG_ERROR: return LLError::LEVEL_ERROR;
            default:           return LLError::LEVEL_NONE;
            }
        }

        std::string handle_string(U64 handle)
        {
            return llformat("%llu", static_cast<unsigned long long>(handle));
        }

        std::string console_wording(LLError::ELevel level, const std::string& message)
        {
            if (level != LLError::LEVEL_WARN)
            {
                return message;
            }
            const size_t split = message.find(": ");
            if (split == std::string::npos)
            {
                return message;
            }
            const std::string header = message.substr(0, split + 2);
            const std::string text = message.substr(split + 2);
            auto starts = [&text](const char* prefix) { return text.rfind(prefix, 0) == 0; };
            std::smatch m;

            if (starts("Could not create widget "))
            {
                static const std::regex re(R"re(^Could not create widget (\S+) with name (.*?) for (.*) \(line no\. (\d+)\)$)re");
                if (std::regex_match(text, m, re))
                {
                    const std::string where = m[2].length() ? m[2].str() + " in " + m[3].str() : "in " + m[3].str();
                    return header + "Not ported yet: widget type '" + m[1].str() + "' (" + where + ", line " + m[4].str() + ")";
                }
            }
            else if (starts("Panel class \""))
            {
                static const std::regex re(R"re(^Panel class "(.*)" not registered\.$)re");
                if (std::regex_match(text, m, re))
                {
                    return header + "Not ported yet: panel class '" + m[1].str() + "'";
                }
            }
            else if (starts("No callback found for: "))
            {
                static const std::regex re(R"re(^No callback found for: '(.*)' in control: (.*)$)re");
                if (std::regex_match(text, m, re))
                {
                    return header + "Not ported yet: handler '" + m[1].str() + "' for control '" + m[2].str() + "'";
                }
            }
            else if (starts("Cannot find file ") && text.find("account_settings_firestorm.xml to load.") != std::string::npos)
            {
                return header + "No account_settings_firestorm.xml defaults file (Firestorm ships none either; expected)";
            }
            else if (text == "no settings found; loaded example.")
            {
                return header + "AutoReplace: no saved settings yet, using the example list (expected on first run)";
            }
            return message;
        }

        class EventRecorder : public LLError::Recorder
        {
        public:
            explicit EventRecorder(LLError::ELevel min_level) : mMinLevel(min_level)
            {
                showTime(false);
                showLocation(false);
                showFunctionName(false);
            }
            void recordMessage(LLError::ELevel level, const std::string& message) override
            {
                if (level < mMinLevel)
                {
                    return;
                }
                events().push(CF_EVENT_LOG, to_fs_level(level), console_wording(level, message));
            }

        private:
            const LLError::ELevel mMinLevel;
        };

        class FileRecorder : public LLError::Recorder
        {
        public:
            explicit FileRecorder(const std::filesystem::path& path)
                : mFile(path, std::ios_base::out | std::ios_base::trunc)
            {
                showTime(false);
                showMultiline(true);
            }
            bool okay() const { return mFile.good(); }
            void recordMessage(LLError::ELevel level, const std::string& message) override
            {
                if (level < LLError::LEVEL_INFO)
                {
                    return;
                }
                const auto now = std::chrono::system_clock::now();
                const std::time_t seconds = std::chrono::system_clock::to_time_t(now);
                const S32 millis = static_cast<S32>(
                    std::chrono::duration_cast<std::chrono::milliseconds>(now.time_since_epoch()).count() % 1000);
                std::tm utc = {};
#if LL_WINDOWS
                gmtime_s(&utc, &seconds);
#else
                gmtime_r(&seconds, &utc);
#endif
                char stamp[32];
                std::strftime(stamp, sizeof(stamp), "%Y-%m-%dT%H:%M:%S", &utc);
                mFile << stamp << llformat(".%03dZ", millis) << message << '\n';
                if (LLError::getAlwaysFlush() || level >= LLError::LEVEL_WARN)
                {
                    mFile.flush();
                }
            }

        private:
            std::ofstream mFile;
        };

        std::filesystem::path library_log_folder()
        {
#if LL_WINDOWS
            PWSTR folder = nullptr;
            std::filesystem::path local_app_data;
            if (SUCCEEDED(SHGetKnownFolderPath(FOLDERID_LocalAppData, 0, nullptr, &folder)) && folder)
            {
                local_app_data = folder;
            }
            CoTaskMemFree(folder);
#else
            const std::filesystem::path local_app_data = gDirUtilp->getOSCacheDir();
#endif
            if (local_app_data.empty())
            {
                return {};
            }
            return local_app_data / "CrystalFrost" / "logs";
        }

        class HeadlessApp : public LLApp
        {
        public:
            bool init() override { return true; }
            bool cleanup() override { return true; }
            bool frame() override { return true; }
        };

        struct FatalError : public std::runtime_error
        {
            using std::runtime_error::runtime_error;
        };

        void emit(int32_t type, int32_t code, const std::string& text, const std::string& json = std::string())
        {
            events().push(type, code, text, json);
        }


        void handle_region_handshake(LLMessageSystem*, void**)
        {
            Session::instance().onRegionHandshake();
        }

        void handle_agent_movement_complete(LLMessageSystem*, void**)
        {
            Session::instance().onAgentMovementComplete();
        }

        void idle_afk_check()
        {
            // Don't check AFK status during startup states
            if (LLStartUp::getStartupState() < STATE_STARTED)
            {
                return;
            }

            // check idle timers
            F32 current_idle = gAwayTriggerTimer.getElapsedTimeF32();
            // <FS:CR> Cache frequently hit location
            static LLCachedControl<S32> sAFKTimeout(gSavedSettings, "AFKTimeout");
            static LLCachedControl<bool> sAntiIdle(gSavedSettings, "CFAntiIdle", true);
// [RLVa:KB] - Checked: 2010-05-03 (RLVa-1.2.0g) | Modified: RLVa-1.2.0g
            // Enforce an idle time of 30 minutes if @allowidle=n restricted
            S32 afk_timeout = (!gRlvHandler.hasBehaviour(RLV_BHVR_ALLOWIDLE)) ? (sAntiIdle() ? 0 : static_cast<S32>(sAFKTimeout)) : 60 * 30;
// [/RLVa:KB]
//  static LLCachedControl<S32> afk_timeout(gSavedSettings, "AFKTimeout", 300);
            // <FS:CR> Explicit conversions just cos.
            //if (afk_timeout() && (current_idle > afk_timeout()) && !gAgent.getAFK())
            if (static_cast<S32>(afk_timeout) && (current_idle > static_cast<F32>(afk_timeout)))
            {
                if (!gAgent.getAFK())
                {
                    LL_INFOS("IdleAway") << "Idle more than " << afk_timeout << " seconds: automatically changing to Away status" << LL_ENDL;
                    gAgent.setAFK();
                }
                else
                {
                    // Refresh timer so that random one click or hover won't clear the status.
                    // But expanding the window still should lift afk status
                    gAwayTimer.reset();
                }
            }
        }

        void handle_logout_reply(LLMessageSystem*, void**)
        {
            Session::instance().onLogoutReply();
        }

        void handle_kick_user(LLMessageSystem* msg, void**)
        {
            std::string reason;
            msg->getStringFast(_PREHASH_UserInfo, _PREHASH_Reason, reason);
            Session::instance().onKicked(reason);
        }

        class LLEstablishAgentCommunication : public LLHTTPNode
        {
            LOG_CLASS(LLEstablishAgentCommunication);
        public:
            void describe(Description& desc) const override
            {
                desc.shortInfo("seed capability info for a region");
                desc.postAPI();
                desc.input("{ seed-capability: ..., sim-ip: ..., sim-port }");
                desc.source(__FILE__, __LINE__);
            }

            void post(ResponsePtr response, const LLSD& context, const LLSD& input) const override
            {
                if (!input["body"].has("agent-id") ||
                    !input["body"].has("sim-ip-and-port") ||
                    !input["body"].has("seed-capability"))
                {
                    LL_WARNS("Messaging") << "invalid parameters" << LL_ENDL;
                    return;
                }
                Session::instance().onEstablishAgentCommunication(input["body"]);
            }
        };

        void handle_disable_simulator(LLMessageSystem*, void**)
        {
            Session::instance().onRegionDisabled();
        }

        void handle_enable_simulator(LLMessageSystem*, void**)
        {
            Session::instance().onEnableSimulator();
        }

        void handle_layer_data(LLMessageSystem*, void**)
        {
            Session::instance().onLayerData();
        }

        template <void (*HANDLER)(LLMessageSystem*, void**)>
        void when_connected(LLMessageSystem* msg, void** user_data)
        {
            if (gAgent.getRegion() && LLWorld::getInstance()->getRegion(msg->getSender()))
            {
                HANDLER(msg, user_data);
            }
        }

        void on_use_circuit_code_ack(void**, S32 result)
        {
            Session::instance().onUseCircuitCodeAck(result);
        }

        void on_message_decoded(const char* name, F32, void*)
        {
            if (name)
            {
                emit(CF_EVENT_MESSAGE, 0, name);
            }
        }
    }

    struct Session::Impl
    {
        Session*                 self = nullptr;
        Config                   config;

        std::unique_ptr<HeadlessApp>       app;
        std::shared_ptr<LLError::Recorder> recorder;
        std::shared_ptr<LLError::Recorder> fileRecorder;
        std::unique_ptr<LL::WorkQueue>     mainloop;
        std::unique_ptr<LL::ThreadPool>    general;
        std::unique_ptr<LLPumpIO>          servicePump;
        bool                               commonInit = false;
        bool                               httpInit = false;
        bool                               messagingInit = false;
        bool                               objectLayerInit = false;
        S64                                frame = 0;
        textures::Fetcher                  fetcher;
        Appearance                         appearance;
        RenderEmitter                      emitter;
        ParticleEmitter                    particles;
        LLTimer                            idleTimer;
        std::string                        cacheDir;
        bool                               purgeCache = false;
        TerrainMaterials                   terrainMaterials;
        std::unique_ptr<LLPurgeDiskCacheThread> purgeThread;
        void startLogFile();
        bool startDiskCache();
        bool initObjectLayer(std::string& error);
        void idle();
        void display();
        void updateCamera();
        void emitCamera();
        cf_camera                lastCamera{};
        bool                     lastCameraValid = false;
        F64                      frameClock = 0.0;
        F64                      cameraClock = -1.0;
        LLVector3                cameraPosition;
        LLQuaternion             cameraRotation;
        LLVector3                cameraVelocity;
        LLVector3                cameraTurnRate;
        F32                      autopilotYaw = 0.f;
        F32 autopilotYawRate() const
        {
            return (gAgent.getAutoPilot() && gFrameDTClamped > 0.f) ? autopilotYaw / gFrameDTClamped : 0.f;
        }
        bool                               fetcherInit = false;
        std::shared_ptr<const composition::Ramp> ramp;
        bool                               rampRequested = false;

        U32                      generation = 0;
        LLUUID                   agentID;
        LLUUID                   sessionID;
        U64                      agentHandle = 0;
        RegionTable              regions;
        LLVector3                position;
        LLVector3                lookAt;
        LLTimer                  stateTimer;

        LLSD                     loginResponse;
        bool                     agentMovementCompleted = false;
        LLTimer                  startupTimeout;
        LLFrameTimer             wearablesTimer;
        bool                     wearablesTimerStarted = false;
        bool                     savePerAccountSettings = false;
        bool                     inStartup = false;
        bool                     inNetwork = false;
        bool                     finishPending = false;
        int32_t                  pendingFinishEvent = 0;
        std::string              pendingFinishReason;
        bool idleStartup();
        bool idleStartupStates();
        void doStartupFrame();
        void loadAccountSettings();
        void saveAccountSettings();

        std::atomic<F32>         pendingDrawDistance{ -1.f };
        std::atomic<bool>        dumpAttachments{ false };

        cf::MpscList<std::vector<cf_occlusion_result>> occlusionFrames;
        cf::LatestValue<std::vector<U32>>              occludedObjects;

        struct AgentCamera
        {
            LLVector3 center;
            LLVector3 at{ 1.f, 0.f, 0.f };
            LLVector3 left{ 0.f, 1.f, 0.f };
            LLVector3 up{ 0.f, 0.f, 1.f };
            F32       fov = DEFAULT_FIELD_OF_VIEW;
            bool      valid = false;
        };
        bool landHeight(U64 handle, F32 x, F32 y, F32& height);
        cf::LatestValue<AgentCamera> camera;

        AgentCamera currentCamera()
        {
            const AgentCamera* fresh = camera.acquire();
            return fresh ? *fresh : *camera.current();
        }

        LLTimer                  circuitCheckTimer;
        LLTimer                  textureBudgetTimer;
        bool                     configCompress = true;

        void updateTextureBudget()
        {
            static LLCachedControl<bool> limit(gSavedSettings, "FSLimitTextureVRAMUsage", true);
            static LLCachedControl<U32> budget_mb(gSavedSettings, "RenderMaxVRAMBudget", 0);
            static LLCachedControl<bool> compress(gSavedSettings, "RenderCompressTextures", true);
            static LLCachedControl<U32> divisor(gSavedSettings, "RenderTextureVRAMDivisor", 1);
            U64 mb = 0;
            if (limit())
            {
                mb = budget_mb();
            }
            else if (gGLManager.mVRAM > 0)
            {
                mb = std::max<U64>(1024, gGLManager.mVRAM / std::max<U32>(divisor(), 1));
            }
            fetcher.setBudget(mb << 20);
            fetcher.setCompress(configCompress && compress());
            emitter.refreshTextureStats();
        }


        bool initialize(std::string& error);
        void tick();
        void cleanup();


        int32_t state() const { return self->mState.load(); }

        void setState(int32_t next)
        {
            if (self->mState.exchange(next) != next)
            {
                stateTimer.reset();
                emit(CF_EVENT_STATE, next, state_name(next));
            }
            if (next == CF_STATE_IDLE && LLAppViewer::instance()->quitRequested() && !LLApp::isQuitting()
                && !LLApp::isExiting())
            {
                LLAppViewer::instance()->clearQuitRequested();
                emit(CF_EVENT_QUIT, 0, "quit");
            }
        }

        void requestQuit()
        {
            switch (state())
            {
            case CF_STATE_IDLE:
                setState(CF_STATE_IDLE);
                break;
            case CF_STATE_LOGGING_OUT:
                break;
            default:
                beginLogout();
                break;
            }
        }


        Region* agentRegion()
        {
            auto it = regions.find(agentHandle);
            return it == regions.end() ? nullptr : it->second.get();
        }

        Region* regionByHandle(U64 handle)
        {
            auto it = regions.find(handle);
            return it == regions.end() ? nullptr : it->second.get();
        }

        Region* regionByHost(const LLHost& host)
        {
            for (auto& entry : regions)
            {
                if (entry.second->host == host)
                {
                    return entry.second.get();
                }
            }
            return nullptr;
        }

        Region* addRegion(U64 handle, const LLHost& host, U32 width, bool is_agent);
        void    removeRegion(U64 handle);
        LLViewerRegion* worldAddRegion(U64 handle, const LLHost& host, U32 width);
        void    setSeedCapability(LLViewerRegion* viewer_region, const std::string& url);
        void    agentRegionChanged(LLViewerRegion* viewer_region, const LLVector3& shift, bool is_teleport);
        void    emitRegionAdded(const Region& region);
        void    connectCircuit(Region& region);
        void    scheduleTerrainBakes();
        void    onAgentCapabilities(const LLSD& caps);


        void beginLogin();
        void applyPendingLogin();
        std::optional<LoginRequest> pendingLogin;
        void loginFlow(U32 gen);
        void startRegionCaps(U32 gen, U64 handle);
        bool requestCapabilities(U32 gen, U64 handle);
        void requestSimulatorFeatures(U32 gen, U64 handle, std::string url);
        void establishAgentCommunication(const LLSD& body);
        void beginLogout();
        void finish(int32_t event_type, const std::string& reason);
        void teardown();


        void sendCompleteAgentMovement();
        void initNameCache();
        void idleNameCache();
        void cleanupNameCache();
        void sendRegionHandshakeReply(const LLHost& host, U32 flags);
        void sendAgentHeightWidth();
        void sendLogoutRequest();
    };


    bool Session::Impl::initialize(std::string& error)
    {
        LLError::initForApplication(config.data_dir, config.data_dir, false);
        LLError::setDefaultLevel(std::min(LLError::LEVEL_INFO, to_ll_level(config.log_level)));
        startLogFile();
        LLError::setFunctionLevel("decodeData", LLError::LEVEL_ERROR);
        LLError::setFunctionLevel("getConfiguredWidth", LLError::LEVEL_ERROR);
        LLError::setFunctionLevel("stageAfterCompletion", LLError::LEVEL_ERROR);
        LLError::setFunctionLevel("onCompleted", LLError::LEVEL_ERROR);
        recorder = std::make_shared<EventRecorder>(to_ll_level(config.log_level));
        LLError::addRecorder(recorder);
        LLError::setFatalFunction([](const std::string& message)
        {
            logFatalStack();
            throw FatalError(message);
        });
        LLError::LLUserWarningMsg::setHandler([](const std::string& title, const std::string& message, S32 error_code)
        {
            LL_WARNS() << (title.empty() ? std::string("Fatal error") : title) << ": " << message << LL_ENDL;
        });

        app = std::make_unique<HeadlessApp>();
        commonInit = true;
        if (!on_main_thread())
        {
            error = "Firestorm code ran on another thread before the network thread started";
            return false;
        }

        LLCoros::instance().setStackSize(COROUTINE_STACK_SIZE);
        mainloop = std::make_unique<LL::WorkQueue>("mainloop", 1024 * 1024);
        general = std::make_unique<LL::ThreadPool>("General", 2);
        general->start();
        servicePump = std::make_unique<LLPumpIO>(gAPRPoolp);

        gDirUtilp->initAppDirs("CrystalFrost", config.data_dir);

        if (!settings::load(config.data_dir, config.settings_overrides))
        {
            error = "Missing or unreadable app_settings/settings.xml or settings_per_account.xml in " + config.data_dir;
            return false;
        }
        LLCoprocedureManager::getInstance()->setPropertyMethods(
            std::bind(&LLControlGroup::getU32, std::ref(gSavedSettings), std::placeholders::_1),
            std::bind(&LLControlGroup::declareU32, std::ref(gSavedSettings), std::placeholders::_1, std::placeholders::_2, std::placeholders::_3, LLControlVariable::PERSIST_ALWAYS));
        if (!gSavedSettings.controlExists("FSLegacyNameCacheExpiration"))
        {
            gSavedSettings.declareBOOL("FSLegacyNameCacheExpiration", false, "", LLControlVariable::PERSIST_NO);
        }

        LLVersionInfo::instance().set(config.channel, config.version_major, config.version_minor,
                                      config.version_patch, (U64)config.version_build);
        gWindowTitle = config.channel;
        http::setUserAgent(config.user_agent.empty()
            ? llformat("%s %d.%d.%d (%d)", config.channel.c_str(), config.version_major,
                       config.version_minor, config.version_patch, config.version_build)
            : config.user_agent);

        const std::string ca_file = gDirUtilp->add(config.data_dir, "ca-bundle.crt");
        if (!http::init(ca_file, error))
        {
            return false;
        }
        httpInit = true;

        gViewerThrottle.load();

        gSavedSettings.setBOOL("FSInternalShowNavbarNavigationPanel", gSavedSettings.getBOOL("ShowNavbarNavigationPanel"));
        gSavedSettings.setBOOL("FSInternalShowNavbarFavoritesPanel", gSavedSettings.getBOOL("ShowNavbarFavoritesPanel"));
        // </FS:Ansariel>

        const std::string template_file = gDirUtilp->add(config.data_dir, "message_template.msg");
        if (!LLFile::isfile(template_file))
        {
            error = "Missing message template: " + template_file;
            return false;
        }
        if (!start_messaging_system(template_file, 0,
                                    config.version_major, config.version_minor, config.version_patch,
                                    false, std::string(), nullptr, false,
                                    CIRCUIT_HEARTBEAT_SECONDS, CIRCUIT_TIMEOUT_SECONDS))
        {
            error = "Failed to start the UDP message system";
            return false;
        }
        messagingInit = true;
        cf::msgapi::init(template_file);
        cf::teleport_bridge::init();
        cf::media_bridge::init();

        if (!LLFile::isfile(gDirUtilp->add(config.data_dir, "message.xml")))
        {
            error = "Missing message.xml in " + config.data_dir;
            return false;
        }
        LLMessageConfig::initClass("viewer", config.data_dir);

        gMessageSystem->setIsInSecondLife(true);
        gMessageSystem->setMaxMessageTime(0.5f);
        gMessageSystem->setHandlerFuncFast(_PREHASH_RegionHandshake, handle_region_handshake);
        gMessageSystem->setHandlerFuncFast(_PREHASH_AgentMovementComplete, handle_agent_movement_complete);
        gMessageSystem->setHandlerFuncFast(_PREHASH_LogoutReply, handle_logout_reply);
        gMessageSystem->setHandlerFuncFast(_PREHASH_KickUser, handle_kick_user);
        LLAppViewer::instance()->setForceDisconnectHandler(
            [](const std::string& message) { Session::instance().onForceDisconnect(message); });
        LLAppViewer::instance()->setRequestQuitHandler([]() { Session::instance().onRequestQuit(); });
        gMessageSystem->setHandlerFuncFast(_PREHASH_DisableSimulator, handle_disable_simulator);
        gMessageSystem->setHandlerFuncFast(_PREHASH_EnableSimulator, handle_enable_simulator);
        gMessageSystem->setHandlerFuncFast(_PREHASH_CrossedRegion,             process_crossed_region);
        gMessageSystem->setHandlerFuncFast(_PREHASH_TeleportFinish,            cf::msgapi::unclaimedHandler);
        gMessageSystem->setHandlerFuncFast(_PREHASH_LayerData, handle_layer_data);
        gMessageSystem->setHandlerFuncFast(_PREHASH_RegionInfo,                LLViewerRegion::processRegionInfo);
        gMessageSystem->setHandlerFuncFast(_PREHASH_SimulatorViewerTimeMessage,process_time_synch);
        gMessageSystem->setHandlerFuncFast(_PREHASH_ViewerEffect,              LLHUDManager::processViewerEffect);
        gMessageSystem->setHandlerFuncFast(_PREHASH_ObjectUpdate, when_connected<process_object_update>);
        gMessageSystem->setHandlerFuncFast(_PREHASH_ObjectUpdateCompressed, when_connected<process_compressed_object_update>);
        gMessageSystem->setHandlerFuncFast(_PREHASH_ObjectUpdateCached, when_connected<process_cached_object_update>);
        gMessageSystem->setHandlerFuncFast(_PREHASH_ImprovedTerseObjectUpdate, when_connected<process_terse_object_update_improved>);
        gMessageSystem->setHandlerFunc("KillObject", when_connected<process_kill_object>, NULL);
        gMessageSystem->setHandlerFuncFast(_PREHASH_AvatarAnimation, when_connected<process_avatar_animation>);
        gMessageSystem->setHandlerFuncFast(_PREHASH_ObjectAnimation, when_connected<process_object_animation>);
        gMessageSystem->setHandlerFuncFast(_PREHASH_AvatarAppearance, when_connected<process_avatar_appearance>);
        gMessageSystem->setHandlerFuncFast(_PREHASH_CameraConstraint,          process_camera_constraint);
        gMessageSystem->setHandlerFuncFast(_PREHASH_AvatarSitResponse,         process_avatar_sit_response);
        gMessageSystem->setHandlerFuncFast(_PREHASH_SetFollowCamProperties,    process_set_follow_cam_properties);
        gMessageSystem->setHandlerFuncFast(_PREHASH_ClearFollowCamProperties,  process_clear_follow_cam_properties);
        {
            LLMessageSystem* msg = gMessageSystem;
            msg->setHandlerFuncFast(_PREHASH_ChatFromSimulator,         process_chat_from_simulator);
            msg->setHandlerFuncFast(_PREHASH_ImprovedInstantMessage,    process_improved_im);
            msg->setHandlerFuncFast(_PREHASH_ScriptQuestion,            process_script_question);
            msg->setHandlerFuncFast(_PREHASH_ScriptRunningReply,        LLLiveLSLEditor::processScriptRunningReply);
            // <FS:Techwolf Lupindo> area search
            //msg->setHandlerFuncFast(_PREHASH_ObjectProperties,            LLSelectMgr::processObjectProperties);
            msg->setHandlerFuncFast(_PREHASH_ObjectProperties,          process_object_properties, NULL);
            // </FS:Techwolf Lupindo> area search
            // <FS:Ansariel> Anti spam
            //msg->setHandlerFuncFast(_PREHASH_ObjectPropertiesFamily,  LLSelectMgr::processObjectPropertiesFamily);
            msg->setHandlerFuncFast(_PREHASH_ObjectPropertiesFamily,    process_object_properties_family, NULL);
            cf::object_description::setCallback([](uint64_t object_key, const std::string& description)
            {
                Event event;
                event.type = CF_EVENT_OBJECT_DESCRIPTION;
                event.data.resize(16 + description.size());
                const int32_t header[2] = { static_cast<int32_t>(description.size()), 0 };
                std::memcpy(event.data.data(), &object_key, 8);
                std::memcpy(event.data.data() + 8, header, 8);
                if (!description.empty())
                {
                    std::memcpy(event.data.data() + 16, description.data(), description.size());
                }
                events().push(std::move(event));
            });
            // </FS:Ansariel>
            msg->setHandlerFuncFast(_PREHASH_ForceObjectSelect,         LLSelectMgr::processForceObjectSelect);
            msg->setHandlerFuncFast(_PREHASH_ReplyTaskInventory,        LLViewerObject::processTaskInv,  NULL);

            msg->setHandlerFuncFast(_PREHASH_MoneyBalanceReply,         process_money_balance_reply);
            msg->setHandlerFuncFast(_PREHASH_AvatarPropertiesReply, LLAvatarPropertiesProcessor::processAvatarLegacyPropertiesReply);
            msg->setHandlerFuncFast(_PREHASH_AvatarInterestsReply,  LLAvatarPropertiesProcessor::processAvatarInterestsReply);
            msg->setHandlerFuncFast(_PREHASH_AvatarGroupsReply,     LLAvatarPropertiesProcessor::processAvatarGroupsReply);
            msg->setHandlerFuncFast(_PREHASH_AvatarNotesReply,      LLAvatarPropertiesProcessor::processAvatarNotesReply);
            msg->setHandlerFuncFast(_PREHASH_AvatarPicksReply,      LLAvatarPropertiesProcessor::processAvatarPicksReply);
            msg->setHandlerFuncFast(_PREHASH_AvatarClassifiedReply, LLAvatarPropertiesProcessor::processAvatarClassifiedsReply);
            msg->setHandlerFuncFast(_PREHASH_UserInfoReply,                 process_user_info_reply);

            msg->setHandlerFuncFast(_PREHASH_TeleportStart,                 cf::msgapi::unclaimedHandler);
            msg->setHandlerFuncFast(_PREHASH_TeleportProgress,              cf::msgapi::unclaimedHandler);
            msg->setHandlerFuncFast(_PREHASH_TeleportFailed,                cf::msgapi::unclaimedHandler);
            msg->setHandlerFuncFast(_PREHASH_TeleportLocal,                 cf::msgapi::unclaimedHandler);

            msg->setHandlerFuncFast(_PREHASH_AgentDataUpdate,       LLAgent::processAgentDataUpdate);
            msg->setHandlerFuncFast(_PREHASH_AgentGroupDataUpdate,  LLAgent::processAgentGroupDataUpdate);
            msg->setHandlerFuncFast(_PREHASH_AgentDropGroup,        LLAgent::processAgentDropGroup);
            // land ownership messages
            msg->setHandlerFuncFast(_PREHASH_ParcelOverlay,         LLViewerParcelMgr::processParcelOverlay);
            msg->setHandlerFuncFast(_PREHASH_ParcelProperties,      LLViewerParcelMgr::processParcelProperties);

            msg->setHandlerFuncFast(_PREHASH_CreateGroupReply,      LLGroupMgr::processCreateGroupReply);
            msg->setHandlerFuncFast(_PREHASH_JoinGroupReply,        LLGroupMgr::processJoinGroupReply);
            msg->setHandlerFuncFast(_PREHASH_EjectGroupMemberReply, LLGroupMgr::processEjectGroupMemberReply);
            msg->setHandlerFuncFast(_PREHASH_LeaveGroupReply,       LLGroupMgr::processLeaveGroupReply);
            msg->setHandlerFuncFast(_PREHASH_GroupProfileReply,     LLGroupMgr::processGroupPropertiesReply);

            msg->setHandlerFuncFast(_PREHASH_AgentWearablesUpdate,          LLAgentWearables::processAgentInitialWearablesUpdate ); // <FS:Ansariel> [Legacy Bake]
            // <FS:Ansariel> [Legacy Bake]
            msg->setHandlerFuncFast(_PREHASH_AgentCachedTextureResponse,    LLAgent::processAgentCachedTextureResponse);
            msg->setHandlerFuncFast(_PREHASH_RebakeAvatarTextures,          LLVOAvatarSelf::processRebakeAvatarTextures);
            // </FS:Ansariel> [Legacy Bake]
            msg->setHandlerFuncFast(_PREHASH_ScriptControlChange,           LLAgent::processScriptControlChange );

            msg->setHandlerFuncFast(_PREHASH_GroupMembersReply,             LLGroupMgr::processGroupMembersReply);
            msg->setHandlerFuncFast(_PREHASH_GroupRoleDataReply,            LLGroupMgr::processGroupRoleDataReply);
            msg->setHandlerFuncFast(_PREHASH_GroupRoleMembersReply,         LLGroupMgr::processGroupRoleMembersReply);
            msg->setHandlerFuncFast(_PREHASH_GroupTitlesReply,              LLGroupMgr::processGroupTitlesReply);
            msg->setHandlerFuncFast(_PREHASH_GroupAccountSummaryReply,      cf::group::processGroupAccountSummaryReply);
            msg->setHandlerFuncFast(_PREHASH_GroupAccountDetailsReply,      cf::group::processGroupAccountDetailsReply);
            msg->setHandlerFuncFast(_PREHASH_GroupAccountTransactionsReply, cf::group::processGroupAccountTransactionsReply);
            msg->setHandlerFuncFast(_PREHASH_PlacesReply,                   process_places_reply);
            msg->setHandlerFuncFast(_PREHASH_GroupNoticesListReply,         cf::group::processGroupNoticesListReply);

            msg->setHandlerFuncFast(_PREHASH_AvatarPickerReply,             LLFloaterAvatarPicker::processAvatarPickerReply);

            msg->setHandlerFunc("DirPlacesReply",                           cf::search::processDirPlacesReply);
            msg->setHandlerFunc("DirPeopleReply",                           cf::search::processDirPeopleReply);
            msg->setHandlerFunc("DirEventsReply",                           cf::search::processDirEventsReply);
            msg->setHandlerFunc("DirGroupsReply",                           cf::search::processDirGroupsReply);
            msg->setHandlerFunc("DirClassifiedReply",                       cf::search::processDirClassifiedReply);
            msg->setHandlerFunc("DirLandReply",                             cf::search::processDirLandReply);

            msg->setHandlerFunc("MapBlockReply",                            LLWorldMapMessage::processMapBlockReply);
            msg->setHandlerFunc("MapItemReply",                             LLWorldMapMessage::processMapItemReply);
            msg->setHandlerFunc("EventInfoReply",                           LLEventNotifier::processEventInfoReply);

            msg->setHandlerFuncFast(_PREHASH_PickInfoReply,                 LLAvatarPropertiesProcessor::processPickInfoReply);
            msg->setHandlerFuncFast(_PREHASH_ClassifiedInfoReply,           LLAvatarPropertiesProcessor::processClassifiedInfoReply);
            msg->setHandlerFuncFast(_PREHASH_ParcelInfoReply,               LLRemoteParcelInfoProcessor::processParcelInfoReply);
            msg->setHandlerFuncFast(_PREHASH_ScriptDialog,                  process_script_dialog);
            msg->setHandlerFuncFast(_PREHASH_LoadURL,                       process_load_url);
            msg->setHandlerFunc("ScriptTeleportRequest",                    cf::worldmap::processScriptTeleportRequest);

            // calling cards
            msg->setHandlerFuncFast(_PREHASH_OfferCallingCard,              process_offer_callingcard);
            msg->setHandlerFuncFast(_PREHASH_AcceptCallingCard,             process_accept_callingcard);
            msg->setHandlerFuncFast(_PREHASH_DeclineCallingCard,            process_decline_callingcard);
            msg->setHandlerFuncFast(_PREHASH_GenericMessage,                process_generic_message);
            msg->setHandlerFuncFast(_PREHASH_GenericStreamingMessage,       process_generic_streaming_message);
            msg->setHandlerFuncFast(_PREHASH_LargeGenericMessage,           process_large_generic_message);
        }
        if (config.log_messages)
        {
            gMessageSystem->setTimingFunc(on_message_decoded);
        }

        {
            // start the xfer system. by default, choke the downloads
            // a lot...
            const S32 VIEWER_MAX_XFER = 3;
            start_xfer_manager();
            gXferManager->setMaxIncomingXfers(VIEWER_MAX_XFER);
            F32 xfer_throttle_bps = gSavedSettings.getF32("XferThrottle");
            if (xfer_throttle_bps > 1.f)
            {
                gXferManager->setUseAckThrottling(true);
                gXferManager->setAckThrottleBPS(xfer_throttle_bps);
            }
            gAssetStorage = new LLViewerAssetStorage(gMessageSystem, gXferManager);
        }

        composition::initNoise();
        const bool disk_cache = startDiskCache();
        {
            textures::Options options;
            detectVRAM();
            configCompress = config.texture_format != CF_PIXEL_RGBA8;
            options.compress = configCompress && gSavedSettings.getBOOL("RenderCompressTextures");
            options.maxSize = config.max_texture_size;
            options.diskCache = disk_cache && !config.cache_dir.empty();
            const S32 threads = std::clamp(static_cast<S32>(std::thread::hardware_concurrency()) / 2,
                                           MIN_DECODE_THREADS, MAX_DECODE_THREADS);
            fetcher.init(threads, options);
        }
        fetcherInit = true;
        appearance.init(config.data_dir);
        terrainMaterials.init(&fetcher, [this](U64 handle)
        {
            if (Region* region = regionByHandle(handle))
            {
                region->compositionDirty = true;
            }
        });
        return initObjectLayer(error);
    }

    bool Session::Impl::initObjectLayer(std::string& error)
    {
        //LLVolumeMgr::initClass();
        LLVolumeMgr* volume_manager = new LLVolumeMgr();
        volume_manager->useMutex(); // LLApp and LLMutex magic must be manually enabled
        LLPrimitive::setVolumeManager(volume_manager);

        gDirUtilp->setCacheDir(cacheDir);
        if (!gDirUtilp->setSoundCacheDir(gSavedSettings.getString("FSSoundCacheLocation")))
        {
            LL_WARNS("AppCache") << "Unable to set sound cache location" << LL_ENDL;
            gSavedSettings.setString("FSSoundCacheLocation", "");
        }
        static const bool enable_threads = true;
        LLLFSThread::initClass(enable_threads && true);
        cf::audio::create();
        LLVoiceChannel::initClass();
        LLVoiceClient::initParamSingleton(nullptr);
        LLVoiceChannel::setCurrentVoiceChannelChangedCallback( boost::bind( &FSFloaterVoiceControls::sOnCurrentChannelChanged, _1 ), true );
        // </FS:Ansariel> [FS communication UI]

        gMeshRepo.init();
        objectLayerInit = true;

        if (!ui::initClasses(error))
        {
            return false;
        }
        LLAgent::parseTeleportMessages("teleport_strings.xml");

        LLVOVolume::sLODFactor              = llclamp(gSavedSettings.getF32("RenderVolumeLODFactor"), 0.01f, MAX_LOD_FACTOR);
        LLVOVolume::sDistanceFactor         = 1.f-LLVOVolume::sLODFactor * 0.1f;
        LLVOAvatar::sLODFactor              = llclamp(gSavedSettings.getF32("RenderAvatarLODFactor"), 0.f, MAX_AVATAR_LOD_FACTOR);
        LLVOAvatar::sPhysicsLODFactor       = llclamp(gSavedSettings.getF32("RenderAvatarPhysicsLODFactor"), 0.f, MAX_AVATAR_LOD_FACTOR);
        LLVOAvatar::updateImpostorRendering(gSavedSettings.getU32("RenderAvatarMaxNonImpostors"));
        LLVOAvatar::sVisibleInFirstPerson   = gSavedSettings.getBOOL("FirstPersonAvatarVisible");
        gShowObjectUpdates = gSavedSettings.getBOOL("ShowObjectUpdates");
        LLSelectMgr::sRectSelectInclusive   = gSavedSettings.getBOOL("RectangleSelectInclusive");
        LLSelectMgr::sRenderHiddenSelections = gSavedSettings.getBOOL("RenderHiddenSelections");
        LLSelectMgr::sRenderLightRadius = gSavedSettings.getBOOL("RenderLightRadius");
        // Setup settings listeners
        settings_setup_listeners();

        if (!cacheDir.empty())
        {
            LLVOCache::initParamSingleton(false);
            if (purgeCache)
            {
                LLVOCache::getInstance()->removeCache(LL_PATH_CACHE);
            }
            LLVOCache::getInstance()->initCache(LL_PATH_CACHE, 128,
                                                17);
        }

        gPipeline.init();
        LLViewerTextureManager::init();
        LLViewerFetchedTexture::sDefaultImagep = LLViewerTextureManager::getFetchedTexture(IMG_DEFAULT);
        LLGridManager::createInstance();
        if (!ui::initWindow(1920, 1080, error))
        {
            return false;
        }
        port_services::init(&fetcher);
        cf::sky_draw::setFetcher(&fetcher);
        cf::rlv_overlay::setFetcher(&fetcher);
        LLViewerFetchedTexture::sDefaultParticleImagep = LLViewerTextureManager::getFetchedTextureFromFile("pixiesmall.j2c");
        fetcher.setReadyListener([this](const LLUUID& id, S32, bool alpha_changed) { emitter.onTextureReady(id, alpha_changed); });

        // call all self-registered classes
        LLInitClassList::instance().fireCallbacks();

        LLFolderViewItem::initClass(); // SJB: Needs to happen after initWindow(), not sure why but related to fonts

        {
            std::string key_bindings_file = gDirUtilp->add(gDirUtilp->add(config.data_dir, "app_settings"), "key_bindings.xml");
            if (!gViewerInput.loadBindingsXML(key_bindings_file))
            {
                LL_WARNS("InitInfo") << "Unable to open default key bindings from " << key_bindings_file << LL_ENDL;
            }
            LLUrlRegistry::instance().setKeybindingHandler(&gViewerInput);
        }

        LLEnvironment::createInstance();
        LLWorld::createInstance();
        LLSelectMgr::createInstance();
        LLViewerCamera::createInstance();
        LLWorld::getInstance()->setLandHeightFunction([this](U64 handle, F32 x, F32 y, F32& height)
        {
            return landHeight(handle, x, y, height);
        });

        gAgentCamera.init();
        LLDrawable::initClass();
        LLAvatarAppearance::initClass("avatar_lad.xml","avatar_skeleton.xml");
        LLViewerObject::initVOClasses();

        emitter.init(&fetcher, &appearance, config.data_dir);
        particles.init(&fetcher, &emitter, config.data_dir);
        render::setBridge(&emitter);

        if (getenv("CF_VISUAL_PARAMS_SELFTEST"))
        {
            AnimationEmitter::selfTest(appearance);
        }

        gStartTime = totalTime();

        if (getenv("CF_SKY_SELFTEST"))
        {
            LLEnvironment::getInstance()->initSingleton();
            gSky.init();
            const U64 test_handle = to_region_handle(256000.f, 256000.f);
            Region* test_region = addRegion(test_handle, LLHost("127.0.0.1", 13000), 256, true);
            gAgent.setRegion(test_region->viewerRegion);
            LLViewerCamera::getInstance()->setOrigin(LLVector3(128.f, 128.f, 30.f));
            for (S32 i = 0; i < 3; ++i)
            {
                LLEnvironment::instance().update(LLViewerCamera::getInstance());
                gSky.updateSky();
                cf::sky_draw::recordFrame();
            }
            LL_WARNS("SkySelfTest") << "sun tex " << (void*)gSky.mVOSkyp->getSunTex() << " moon tex " << (void*)gSky.mVOSkyp->getMoonTex()
                                    << " cloud tex " << (void*)gSky.mVOSkyp->getCloudNoiseTex() << " bloom " << (void*)gSky.mVOSkyp->getBloomTex()
                                    << " sun draw " << gSky.mVOSkyp->getSun().getDraw() << " moon draw " << gSky.mVOSkyp->getMoon().getDraw()
                                    << " sun up " << LLEnvironment::instance().getIsSunUp()
                                    << " sun face geom " << (gSky.mVOSkyp->mFace[LLVOSky::FACE_SUN] ? gSky.mVOSkyp->mFace[LLVOSky::FACE_SUN]->getGeomCount() : -1)
                                    << " sun id " << LLEnvironment::instance().getCurrentSky()->getSunTextureId()
                                    << " cloud id " << LLEnvironment::instance().getCurrentSky()->getCloudNoiseTextureId() << LL_ENDL;
            cf_sky_frame frame{};
            if (cf::sky_draw::getFrame(&frame, 0))
            {
                LL_WARNS("SkySelfTest") << "light color " << frame.light_color[0] << " " << frame.light_color[1] << " " << frame.light_color[2]
                                        << " dir " << frame.light_dir[0] << " " << frame.light_dir[1] << " " << frame.light_dir[2] << LL_ENDL;
                LL_WARNS("SkySelfTest") << "draws " << frame.draw_count << " dome segments " << frame.dome_count
                                        << " stars " << frame.stars.vertex_count << LL_ENDL;
                LL_WARNS("SkySelfTest") << "water: patches " << frame.water_patch_count << " vertices "
                                        << frame.water.vertex_count << " indices " << frame.water.index_count
                                        << " version " << frame.water.version << " height " << frame.water_height
                                        << " under " << frame.camera_under_water << " transparent "
                                        << frame.transparent_water << LL_ENDL;
                for (S32 i = 0; i < frame.water_patch_count; ++i)
                {
                    const cf_water_patch& w = frame.water_patches[i];
                    LL_WARNS("SkySelfTest") << "water patch " << i << " center " << w.center[0] << " " << w.center[1]
                                            << " " << w.center[2] << " size " << w.size[0] << " x " << w.size[1]
                                            << " edge " << w.edge << " region " << w.region << " vertices "
                                            << w.first_vertex << "+" << w.vertex_count << " indices "
                                            << w.first_index << "+" << w.index_count << LL_ENDL;
                }
                for (S32 i = 0; i < frame.draw_count; ++i)
                {
                    const cf_sky_draw& d = frame.draws[i];
                    std::string names;
                    for (S32 v = 0; v < d.value_count; ++v)
                    {
                        names += std::string(d.values[v].name) + "=" + std::to_string(d.values[v].v[0]) + " ";
                    }
                    for (S32 t = 0; t < d.texture_count; ++t)
                    {
                        LLUUID id;
                        memcpy(id.mData, d.textures[t].texture_id, 16);
                        names += std::string("[") + d.textures[t].name + ":" + id.asString() + "] ";
                    }
                    LL_WARNS("SkySelfTest") << "draw " << i << " kind " << d.kind << " '" << d.program << "' "
                                            << d.value_count << " values: " << names << LL_ENDL;
                }
            }
            else
            {
                LL_WARNS("SkySelfTest") << "no frame" << LL_ENDL;
            }
            {
                const EStartupState saved_state = LLStartUp::getStartupState();
                LLStartUp::setStartupState(STATE_STARTED);
                for (S32 i = 0; i < 40; ++i)
                {
                    test_region->viewerRegion->updateReflectionProbes(i == 0);
                    cf::probes::update(i == 0);
                    cf::probes::publish();
                }
                cf_probe_frame probes{};
                if (cf::probes::getFrame(&probes, 0))
                {
                    S32 complete = 0;
                    U32 serials = 0;
                    for (S32 i = 0; i < probes.probe_count; ++i)
                    {
                        complete += probes.probes[i].complete;
                        serials += probes.probes[i].render_serial;
                    }
                    LL_WARNS("SkySelfTest") << "probes: enabled " << probes.enabled << " resolution " << probes.probe_resolution
                                            << " cubes " << probes.cube_count << " listed " << probes.probe_count
                                            << " complete " << complete << " render serials " << serials
                                            << " refmap_count " << (probes.data ? probes.data->refmap_count : -1)
                                            << " region probes " << test_region->viewerRegion->mReflectionMaps.size() << LL_ENDL;
                }
                else
                {
                    LL_WARNS("SkySelfTest") << "probes: no frame" << LL_ENDL;
                }
                test_region->viewerRegion->mReflectionMaps.clear();
                LLStartUp::setStartupState(saved_state);
            }

            gAgent.setRegion(NULL);
            removeRegion(test_handle);
            gSky.cleanup();
            cf::sky_draw::reset();
            gPipeline.mReflectionMapManager.cleanup();
            cf::probes::reset();
        }
        return true;
    }

    void Session::Impl::idle()
    {
        cf::tick_timing::begin(cf::tick_timing::FRAME_TIMERS);
        // Update frame timers
        LLFrameTimer::updateFrameTime();
        frameClock = motionClock();
        LLFrameTimer::updateFrameCount();
        LLEventTimer::updateClass();
        LLSmoothInterpolation::updateInterpolants();
        F32 dt_raw = idleTimer.getElapsedTimeAndResetF32();
        autopilotYaw = 0.f;

        // Cap out-of-control frame times
        const F32 MIN_FRAME_RATE = 1.f;
        const F32 MAX_FRAME_RATE = 200.f;
        F32 frame_rate_clamped = dt_raw > 0.f ? 1.f / dt_raw : MAX_FRAME_RATE;
        frame_rate_clamped = llclamp(frame_rate_clamped, MIN_FRAME_RATE, MAX_FRAME_RATE);
        gFrameDTClamped = 1.f / frame_rate_clamped;
        // Global frame timer
        // Smoothly weight toward current frame
        gFPSClamped = (frame_rate_clamped + (4.f * gFPSClamped)) / 5.f;


        // <FS:AO> setting to quit after N seconds of being AFK. Note: Server will time us out after 30m regardless
        static LLCachedControl<F32> quitAfterSecondsOfAFK(gSavedSettings, "QuitAfterSecondsOfAFK");
        F32 qas_afk = (F32)quitAfterSecondsOfAFK;
        if (!LLAppViewer::instance()->quitRequested() && qas_afk > 0.f && gAgent.getAFK() && gAgent.getAFKDuration() > qas_afk)
        {
            // go ahead and just quit gracefully
            LL_INFOS() << "Logout, QuitAfterSecondsAFK expired." << LL_ENDL;
            LLAppViewer::instance()->requestQuit();
        }
        // </FS:AO>

        // Must wait until both have avatar object and mute list, so poll
        // here.
        LLIMProcessing::requestOfflineMessages();

        // Special case idle if still starting up
        if (LLStartUp::getStartupState() < STATE_STARTED)
        {
            // Skip rest if idle startup returns false (essentially, no world yet)
            if (!idleStartup())
            {
                return;
            }
        }

        F32 yaw = 0.f;              // radians

        cf::tick_timing::begin(cf::tick_timing::AGENT_UPDATE);
        if (!gDisconnected)
        {

            // Update simulator agent state

            static LLCachedControl<bool> rotateRight(gSavedSettings, "RotateRight");
            if (rotateRight)
            {
                gAgent.moveYaw(-1.f);
            }

            {
                // Handle automatic walking towards points
                gAgent.autoPilot(&yaw);
                autopilotYaw = yaw;
            }

            send_agent_update(false);

            // After calling send_agent_update() in the mainloop we always clear
            // the agent's ephemeral ControlFlags (whether an AgentUpdate was
            // actually sent or not) because these will be recomputed based on
            // real-time key/controller input and resubmitted next frame.
            gAgent.resetControlFlags();
        }

        cf::tick_timing::begin(cf::tick_timing::NETWORK);
        idleNameCache();

        {
            LockMessageChecker lmc(gMessageSystem);
            inNetwork = true;
            while (lmc.checkAllMessages(frame, servicePump.get()))
            {
                if (finishPending && pendingFinishEvent != CF_EVENT_LOGGED_OUT)
                {
                    break;
                }
            }
            lmc.processAcks(ACK_COLLECT_TIME);
            inNetwork = false;
        }
        if (finishPending)
        {
            finishPending = false;
            finish(pendingFinishEvent, pendingFinishReason);
            return;
        }
        // Retransmit unacknowledged packets.
        if (gXferManager)
        {
            gXferManager->retransmitUnackedPackets();
        }
        gAssetStorage->checkForTimeouts();
        gViewerThrottle.setBufferLoadRate(gMessageSystem->getBufferLoadRate());
        gViewerThrottle.updateDynamicThrottle();
        terrain::flushDirty(regions);

        if (!gAgent.getRegion())
        {
            return;
        }

        cf::tick_timing::begin(cf::tick_timing::CALLBACKS);
        LLWorld::getInstance()->requestCacheMisses();

        // Handle the regular UI idle callbacks as well as
        // hover callbacks
        {
            // Do event notifications if necessary.  Yes, we may want to move this elsewhere.
            gEventNotifier.update();

            gIdleCallbacks.callFunctions();
            gInventory.idleNotifyObservers();
            LLAvatarTracker::instance().idleNotifyObservers();
        }

        // be sane and only check for afk 1nce
        idle_afk_check();

        if (gDisconnected)
        {
            return;
        }

        if (gTeleportDisplay)
        {
            if (gAgent.getTeleportState() == LLAgent::TELEPORT_ARRIVING)
            {
                // Teleported, but waiting for things to load, start processing surface data
                {
                    const F32 max_region_update_time = .001f; // 1ms
                    LLWorld::getInstance()->updateRegions(max_region_update_time);
                }
            }

            return;
        }

        // Agent and camera movement
        cf::tick_timing::begin(cf::tick_timing::AGENT);
        LLCoordGL current_mouse = gViewerWindow ? gViewerWindow->getCurrentMouse() : LLCoordGL();

        {
            // After agent and camera moved, figure out if we need to
            // deselect objects.
            LLSelectMgr::getInstance()->deselectAllIfTooFar();

        }

        {
            // Handle pending gesture processing

            gAgent.updateAgentPosition(gFrameDTClamped, yaw, current_mouse.mX, current_mouse.mY);
        }

        cf::tick_timing::begin(cf::tick_timing::OBJECTS);
        gObjectList.update(gAgent);

        // Deletes objects...
        // Has to be done after doing idleUpdates (which can kill objects)
        gObjectList.cleanDeadObjects();
        LLDrawable::cleanupDeadDrawables();

        {
            LLSelectMgr::getInstance()->updateEffects();
            LLHUDManager::getInstance()->cleanupEffects();
            LLHUDManager::getInstance()->sendEffects();
        }

        cf::tick_timing::begin(cf::tick_timing::REGIONS);
        {
            const F32 max_region_update_time = .001f; // 1ms
            LLWorld::getInstance()->updateRegions(max_region_update_time);
        }

        gPipeline.updateMove();

        LLWorld::getInstance()->updateParticles();

        cf::tick_timing::begin(cf::tick_timing::CAMERA);
        updateCamera();

        // objects and camera should be in sync, do LOD calculations now
        gObjectList.updateApparentAngles(gAgent);

        LLLFSThread::updateClass(1);

        cf::audio::idle();
        cf::voice::idle();
    }

    void Session::Impl::doStartupFrame()
    {
        // Until after STATE_AGENT_SEND we don't get very many UDP packets to poll the socket,
        // and after STATE_PRECACHE the LLAppViewer::idleNetwork() will do UDP processing,
        // so we only bother to process between those two states.
        EStartupState state = LLStartUp::getStartupState();
        if (state > STATE_AGENT_SEND && state < STATE_PRECACHE)
        {
            // drain the UDP socket...
            U64 t0 = totalTime();
            constexpr U64 MAX_STARTUP_FRAME_TIME = 2000; // usec
            constexpr U64 MAX_STARTUP_FRAME_MESSAGES = 100;
            S32 num_messages = 0;
            bool needs_drain = false;
            LockMessageChecker lmc(gMessageSystem);
            while (lmc.checkAllMessages(gFrameCount, servicePump.get()))
            {
                if (++num_messages >= MAX_STARTUP_FRAME_MESSAGES
                    || (totalTime() - t0) > MAX_STARTUP_FRAME_TIME)
                {
                    needs_drain = true;
                    break;
                }
            }
            if (needs_drain || gMessageSystem->getNumBufferedPackets() > 0)
            {
                 gMessageSystem->drainUdpSocket();
            }
            lmc.processAcks();
        }
        // ...then call display_startup()
    }

    bool Session::Impl::idleStartup()
    {
        inStartup = true;
        bool result = false;
        try
        {
            result = idleStartupStates();
        }
        catch (...)
        {
            inStartup = false;
            throw;
        }
        inStartup = false;
        if (finishPending)
        {
            finishPending = false;
            finish(pendingFinishEvent, pendingFinishReason);
            return false;
        }
        return result;
    }

    bool Session::Impl::idleStartupStates()
    {
        const F32 PRECACHING_DELAY = gSavedSettings.getF32("PrecachingDelay");
        LLTimer& timeout = startupTimeout;
        bool& gAgentMovementCompleted = agentMovementCompleted;
        std::string& sInitialOutfit = LLStartUp::getInitialOutfitName();
        std::string& sInitialOutfitGender = LLStartUp::getInitialOutfitGender();
        auto do_startup_frame = [this]() { doStartupFrame(); };

        if (LLStartUp::getStartupState() <= STATE_LOGIN_WAIT
            || LLStartUp::getStartupState() == STATE_LOGIN_CONFIRM_NOTIFICATON)
        {
            return false;
        }
        if (LLStartUp::getStartupState() < STATE_AGENT_WAIT)
        {
            return true;
        }

        //---------------------------------------------------------------------
        // Agent Wait
        //---------------------------------------------------------------------
        // UDP CONNECTION STEP 4: Wait for AgentMovementComplete
        // Simulator responds with the agent's confirmed position and look_at
        // direction. Once received, gAgentMovementCompleted is set true and the
        // agent is fully connected to the region.
        if (STATE_AGENT_WAIT == LLStartUp::getStartupState())
        {
            do_startup_frame();

            if (gAgentMovementCompleted)
            {
                // Connection complete - agent is now in-world
                LLStartUp::setStartupState( STATE_INVENTORY_SEND );
            }
            do_startup_frame();

            return false;
        }

        //---------------------------------------------------------------------
        // Inventory Send
        //---------------------------------------------------------------------
        if (STATE_INVENTORY_SEND == LLStartUp::getStartupState())
        {
            LL_PROFILE_ZONE_NAMED("State inventory send")
            do_startup_frame();

            // request mute list

            // Get L$ and ownership credit information
            LL_INFOS() << "Requesting Money Balance" << LL_ENDL;
            LLStatusBar::sendMoneyBalanceRequest();

            // <FS:Ansariel> Moved before inventory creation.
            // request all group information
            LL_INFOS("Agent_GroupData") << "GROUPDEBUG: Requesting Agent Data during startup" << LL_ENDL;
            gAgent.sendAgentDataUpdateRequest();
            // </FS:Ansariel>

            do_startup_frame();

            // Inform simulator of our language preference

            do_startup_frame();
            // unpack thin inventory
            LLSD response = loginResponse;
            //bool dump_buffer = false;

            LLSD inv_lib_root = response["inventory-lib-root"];
            if(inv_lib_root.isDefined())
            {
                // should only be one
                LLSD id = inv_lib_root[0]["folder_id"];
                if(id.isDefined())
                {
                    gInventory.setLibraryRootFolderID(id.asUUID());
                }
            }
            do_startup_frame();

            LLSD inv_lib_owner = response["inventory-lib-owner"];
            if(inv_lib_owner.isDefined())
            {
                // should only be one
                LLSD id = inv_lib_owner[0]["agent_id"];
                if(id.isDefined())
                {
                    gInventory.setLibraryOwnerID(LLUUID(id.asUUID()));
                }
            }
            do_startup_frame();
            LLStartUp::setStartupState(STATE_INVENTORY_SKEL);
            do_startup_frame();
            return false;
        }

        if (STATE_INVENTORY_SKEL == LLStartUp::getStartupState())
        {
            LL_PROFILE_ZONE_NAMED("State inventory load skeleton")

            LLSD response = loginResponse;

            LLSD inv_skel_lib = response["inventory-skel-lib"];
            if (inv_skel_lib.isDefined() && gInventory.getLibraryOwnerID().notNull())
            {
                LL_PROFILE_ZONE_NAMED("load library inv")
                if (!gInventory.loadSkeleton(inv_skel_lib, gInventory.getLibraryOwnerID()))
                {
                    LL_WARNS("AppInit") << "Problem loading inventory-skel-lib" << LL_ENDL;
                }
            }
            do_startup_frame();

            LLSD inv_skeleton = response["inventory-skeleton"];
            if (inv_skeleton.isDefined())
            {
                LL_PROFILE_ZONE_NAMED("load personal inv")
                if (!gInventory.loadSkeleton(inv_skeleton, gAgent.getID()))
                {
                    LL_WARNS("AppInit") << "Problem loading inventory-skel-targets" << LL_ENDL;
                }
            }
            do_startup_frame();
            LLStartUp::setStartupState(STATE_INVENTORY_SEND2);
            do_startup_frame();
            return false;
        }

        if (STATE_INVENTORY_SEND2 == LLStartUp::getStartupState())
        {
            LL_PROFILE_ZONE_NAMED("State inventory send2")

            LLSD response = loginResponse;

            LLSD inv_basic = response["inventory-basic"];
            if(inv_basic.isDefined())
            {
                LL_INFOS() << "Basic inventory root folder id is " << inv_basic["folder_id"] << LL_ENDL;
            }

            LLSD buddy_list = response["buddy-list"];
            if(buddy_list.isDefined())
            {
                LLAvatarTracker::buddy_map_t list;
                // <FS:Ansariel> Reset on each iteration
                //LLUUID agent_id;
                //S32 has_rights = 0, given_rights = 0;
                // </FS:Ansariel>
                for(LLSD::array_const_iterator it = buddy_list.beginArray(),
                    end = buddy_list.endArray(); it != end; ++it)
                {
                    // <FS:Ansariel> Reset on each iteration
                    LLUUID agent_id;
                    S32 has_rights = 0, given_rights = 0;
                    // </FS:Ansariel>

                    LLSD buddy_id = (*it)["buddy_id"];
                    if(buddy_id.isDefined())
                    {
                        agent_id = buddy_id.asUUID();
                    }
                    // <FS:Ansariel> Can't add "friends" that have no ID
                    else continue;

                    LLSD buddy_rights_has = (*it)["buddy_rights_has"];
                    if(buddy_rights_has.isDefined())
                    {
                        has_rights = buddy_rights_has.asInteger();
                    }

                    LLSD buddy_rights_given = (*it)["buddy_rights_given"];
                    if(buddy_rights_given.isDefined())
                    {
                        given_rights = buddy_rights_given.asInteger();
                    }

                    list[agent_id] = new LLRelationship(given_rights, has_rights, false);
                }
                LLAvatarTracker::instance().addBuddyList(list);
                do_startup_frame();
            }

            // <FS:Ansariel> Contact sets
            LGGContactSets* cs_instance = LGGContactSets::getInstance();
            cs_instance->loadFromDisk();
            LLAvatarNameCache::instance().setCustomNameCheckCallback(boost::bind(&LGGContactSets::checkCustomName, cs_instance, _1, _2, _3));
            // </FS:Ansariel>

            FSGroupTitleRegionMgr::getInstance()->loadFromDisk(); // <FS:PP> Region-based group titles

            bool show_hud = false;
            LLSD tutorial_setting = response["tutorial_setting"];
            if(tutorial_setting.isDefined())
            {
                for(LLSD::array_const_iterator it = tutorial_setting.beginArray(),
                    end = tutorial_setting.endArray(); it != end; ++it)
                {
                    LLSD tutorial_url = (*it)["tutorial_url"];
                    if(tutorial_url.isDefined())
                    {
                        // Tutorial floater will append language code
                        gSavedSettings.setString("TutorialURL", tutorial_url.asString());
                    }

                    // For Viewer 2.0 we are not using the web-based tutorial
                    // If we reverse that decision, put this code back and use
                    // login.cgi to send a different URL with content that matches
                    // the Viewer 2.0 UI.
                    //LLSD use_tutorial = (*it)["use_tutorial"];
                    //if(use_tutorial.asString() == "true")
                    //  show_hud = true;
                }
            }
            do_startup_frame();

            // Either we want to show tutorial because this is the first login
            // to a Linden Help Island or the user quit with the tutorial
            // visible.  JC
            if (show_hud || gSavedSettings.getBOOL("ShowTutorial"))
            {
            }
            do_startup_frame();

            LLSD event_notifications = response["event_notifications"];
            if(event_notifications.isDefined())
            {
                gEventNotifier.load(event_notifications);
            }
            do_startup_frame();

            LLSD classified_categories = response["classified_categories"];
            if(classified_categories.isDefined())
            {
                LLClassifiedInfo::loadCategories(classified_categories);
            }
            do_startup_frame();

            // This method MUST be called before gInventory.findCategoryUUIDForType because of
            // gInventory.mIsAgentInvUsable is set to true in the gInventory.buildParentChildMap.
            gInventory.buildParentChildMap();

            // If buildParentChildMap succeeded, inventory will now be in
            // a usable state and gInventory.isInventoryUsable() will be
            // true.

            // if inventory is unusable, show warning.
            if (!gInventory.isInventoryUsable())
            {
            }

            LLInventoryModelBackgroundFetch::instance().start();
            gInventory.createCommonSystemCategories();
            LLStartUp::setStartupState(STATE_INVENTORY_CALLBACKS );
            do_startup_frame();

            return false;
        }

        //---------------------------------------------------------------------
        // STATE_INVENTORY_CALLBACKS
        //---------------------------------------------------------------------
        if (STATE_INVENTORY_CALLBACKS  == LLStartUp::getStartupState())
        {
            if (!LLInventoryModel::isSysFoldersReady())
            {
                do_startup_frame();
                return false;
            }

            LLInventoryModelBackgroundFetch::instance().start();
            LLAppearanceMgr::instance().initCOFID();
            LLUUID cof_id = LLAppearanceMgr::instance().getCOF();
            LLViewerInventoryCategory* cof = gInventory.getCategory(cof_id);
            if (cof
                && cof->getVersion() == LLViewerInventoryCategory::VERSION_UNKNOWN)
            {
                // Special case, dupplicate request prevention.
                // Cof folder will be requested via FetchCOF
                // in appearance manager, prevent recursive fetch
                cof->setFetching(LLViewerInventoryCategory::FETCH_RECURSIVE);
            }


            // It's debatable whether this flag is a good idea - sets all
            // bits, and in general it isn't true that inventory
            // initialization generates all types of changes. Maybe add an
            // INITIALIZE mask bit instead?
            gInventory.addChangedMask(LLInventoryObserver::ALL, LLUUID::null);
            gInventory.notifyObservers();

            do_startup_frame();

            // set up callbacks
            LL_INFOS() << "Registering Callbacks" << LL_ENDL;
            LLMessageSystem* msg = gMessageSystem;
            LL_INFOS() << " Inventory" << LL_ENDL;
            LLInventoryModel::registerCallbacks(msg);
            LL_INFOS() << " Landmark" << LL_ENDL;
            LLLandmark::registerCallbacks(msg);
            do_startup_frame();

            // <FS:Ansariel> Moved before inventory creation.
            //// request all group information
            //LL_INFOS() << "Requesting Agent Data" << LL_ENDL;
            //gAgent.sendAgentDataUpdateRequest();
            //do_startup_frame();
            // </FS:Ansariel>
            // Create the inventory views
            LL_INFOS() << "Creating Inventory Views" << LL_ENDL;
            LLFloaterReg::getInstance("inventory");
            do_startup_frame();

// [RLVa:KB] - Checked: RLVa-1.1.0
            if (RlvHandler::isEnabled())
            {
                // Regularly process a select subset of retained commands during logon
                gIdleCallbacks.addFunction(RlvHandler::onIdleStartup, new LLTimer());
            }
// [/RLVa:KB]

            LLStartUp::setStartupState( STATE_MISC );
            do_startup_frame();

            return false;
        }


        //---------------------------------------------------------------------
        // Misc
        //---------------------------------------------------------------------
        if (STATE_MISC == LLStartUp::getStartupState())
        {
            // We have a region, and just did a big inventory download.
            // We can estimate the user's connection speed, and set their
            // max bandwidth accordingly.  JC
            if (gSavedSettings.getBOOL("FirstLoginThisInstall"))
            {


                // Set the show start location to true, now that the user has logged
                // on with this install.
                gSavedSettings.setBOOL("ShowStartLocation", true);

                // <FS:Ansariel> [FS Communication UI]
                cf::chat::showWindow("fs_im_container", LLSD(), true, true);
                // </FS:Ansariel> [FS Communication UI]
            }

            do_startup_frame();

            // Load stored local environment if needed.
            LLEnvironment::instance().loadFromSettings();

            // *TODO : Uncomment that line once the whole grid migrated to SLM and suppress it from LLAgent::handleTeleportFinished() (llagent.cpp)
            //check_merchant_status();

            do_startup_frame();

            do_startup_frame();


            do_startup_frame();

            LLFloaterReg::showInitialVisibleInstances();
            cf::chat::showInitialVisibleWindows();

            do_startup_frame();


            do_startup_frame();
            // JC: Initializing audio requests many sounds for download.
            init_audio();
            do_startup_frame();

            // JC: Initialize "active" gestures.  This may also trigger
            // many gesture downloads, if this is the user's first
            // time on this machine or -purge has been run.
            LLSD gesture_options
                = loginResponse["gestures"];
            if (gesture_options.isDefined())
            {
                LL_DEBUGS("AppInit") << "Gesture Manager loading " << gesture_options.size()
                    << LL_ENDL;
            }
            do_startup_frame();

            LLMessageSystem* msg = gMessageSystem;
            msg->setHandlerFuncFast(_PREHASH_SoundTrigger,              when_connected<process_sound_trigger>);
            msg->setHandlerFuncFast(_PREHASH_PreloadSound,              when_connected<process_preload_sound>);
            msg->setHandlerFuncFast(_PREHASH_AttachedSound,             when_connected<process_attached_sound>);
            msg->setHandlerFuncFast(_PREHASH_AttachedSoundGainChange,   when_connected<process_attached_sound_gain_change>);

            LL_DEBUGS("AppInit") << "Initialization complete" << LL_ENDL;


            // HACK: Inform simulator of window size.
            // Do this here so it's less likely to race with RegisterNewAgent.
            // TODO: Put this into RegisterNewAgent
            // JC - 7/20/2002



            do_startup_frame();
            //DEV-17797.  get null folder.  Any items found here moved to Lost and Found
            LLInventoryModelBackgroundFetch::instance().findLostItems();
            do_startup_frame();

            // <FS:CR> Load dynamic script library from xml
#ifdef OPENSIM
            if (LLGridManager::getInstance()->isInOpenSim())
            {
                if (!gScriptLibrary.loadLibrary(gDirUtilp->getExpandedFilename(LL_PATH_USER_SETTINGS, "scriptlibrary_ossl.xml")))
                {
                    gScriptLibrary.loadLibrary(gDirUtilp->getExpandedFilename(LL_PATH_APP_SETTINGS, "scriptlibrary_ossl.xml"));
                }
            }
            if (LLGridManager::getInstance()->isInAuroraSim())
            {
                if (!gScriptLibrary.loadLibrary(gDirUtilp->getExpandedFilename(LL_PATH_USER_SETTINGS, "scriptlibrary_aa.xml")))
                {
                    gScriptLibrary.loadLibrary(gDirUtilp->getExpandedFilename(LL_PATH_APP_SETTINGS, "scriptlibrary_aa.xml"));
                }
            }
#endif // OPENSIM
            do_startup_frame();
            // </FS:CR>

            LLStartUp::setStartupState( STATE_PRECACHE );
            timeout.reset();
            return false;
        }

        if (STATE_PRECACHE == LLStartUp::getStartupState())
        {
            do_startup_frame();
            F32 timeout_frac = timeout.getElapsedTimeF32()/PRECACHING_DELAY;

            // We now have an inventory skeleton, so if this is a user's first
            // login, we can start setting up their clothing and avatar
            // appearance.  This helps to avoid the generic "Ruth" avatar in
            // the orientation island tutorial experience. JC
            if (gAgent.isFirstLogin()
                && !sInitialOutfit.empty()    // registration set up an outfit
                && !sInitialOutfitGender.empty() // and a gender
                && isAgentAvatarValid()   // can't wear clothes without object
                && !gAgent.isOutfitChosen()) // nothing already loading
            {
                // Start loading the wearables, textures, gestures
                LLStartUp::loadInitialOutfit( sInitialOutfit, sInitialOutfitGender );
            }
            // If not first login, we need to fetch COF contents and
            // compute appearance from that.
            if (isAgentAvatarValid() && !gAgent.isFirstLogin() && !gAgent.isOutfitChosen())
            {
                gAgentWearables.notifyLoadingStarted();
                gAgent.setOutfitChosen(true);
// <FS:Ansariel> [Legacy Bake]
                //gAgentWearables.sendDummyAgentWearablesUpdate();
                if (LLGridManager::getInstance()->isInSecondLife())
                {
                    gAgentWearables.sendDummyAgentWearablesUpdate();
                }
// </FS:Ansariel> [Legacy Bake]
                callAfterCOFFetch(set_flags_and_update_appearance);
            }

            do_startup_frame();

            // wait precache-delay and for agent's avatar or a lot longer.
            if ((timeout_frac > 1.f) && isAgentAvatarValid())
            {
                LLStartUp::setStartupState( STATE_WEARABLES_WAIT );
            }
            else if (timeout_frac > 10.f)
            {
                // If we exceed the wait above while isAgentAvatarValid is
                // not true yet, we will change startup state and
                // eventually (once avatar does get created) wind up at
                // the gender chooser. This should occur only in very
                // unusual circumstances, so set the timeout fairly high
                // to minimize mistaken hits here.
                LL_WARNS() << "Wait for valid avatar state exceeded "
                        << timeout.getElapsedTimeF32() << " will invoke gender chooser" << LL_ENDL;
                LLStartUp::setStartupState( STATE_WEARABLES_WAIT );
            }
            else
            {
                do_startup_frame();
            }

            return true;
        }

        if (STATE_WEARABLES_WAIT == LLStartUp::getStartupState())
        {
            if (!wearablesTimerStarted)
            {
                wearablesTimerStarted = true;
                wearablesTimer.reset();
            }
            LLFrameTimer& wearables_timer = wearablesTimer;

            const F32 wearables_time = wearables_timer.getElapsedTimeF32();
            const F32 MAX_WEARABLES_TIME = 10.f;

            if (!gAgent.isOutfitChosen() && isAgentAvatarValid())
            {
                // No point in waiting for clothing, we don't even know
                // what outfit we want.  Pop up a gender chooser dialog to
                // ask and proceed to draw the world. JC
                // *NOTE: We might hit this case even if we have an
                // initial outfit, but if the load hasn't started
                // already then something is wrong so fall back
                // to generic outfits. JC
                LLStartUp::setStartupState( STATE_CLEANUP );
            }

            do_startup_frame();

            if (gAgent.isOutfitChosen() && (wearables_time > MAX_WEARABLES_TIME))
            {
                if (gInventory.isInventoryUsable())
                {
                }
                LLStartUp::setStartupState( STATE_CLEANUP );
            }
            else if (gAgent.isFirstLogin()
                    && isAgentAvatarValid()
                    && gAgentAvatarp->isFullyLoaded())
            {
                // wait for avatar to be completely loaded
                if (isAgentAvatarValid()
                    && gAgentAvatarp->isFullyLoaded())
                {
                    LL_DEBUGS("Avatar") << "avatar fully loaded" << LL_ENDL;
                    LLStartUp::setStartupState( STATE_CLEANUP );
                    return true;
                }
            }
            else
            {
                // OK to just get the wearables
                if ( gAgentWearables.areWearablesLoaded() )
                {
                    // We have our clothing, proceed.
                    LL_DEBUGS("Avatar") << "wearables loaded" << LL_ENDL;
                    LLStartUp::setStartupState( STATE_CLEANUP );
                    return true;
                }

                // <FS:Ansariel> Can't fall through here, so return
                return true;
            }
            //fall through this frame to STATE_CLEANUP
        }

        if (STATE_CLEANUP == LLStartUp::getStartupState())
        {
            do_startup_frame();

            if (!mBenefitsSuccessfullyInit)
            {
                LLNotificationsUtil::add("FailedToGetBenefits", LLSD(), LLSD(), boost::bind(on_benefits_failed_callback, _1, _2));
            }



            // <FS:Ansariel> Bypass the calling card sync-crap to create the agent's calling card
            if (!gSavedSettings.getBOOL("FSCreateCallingCards"))
            {
            }

            do_startup_frame();

            // We're not away from keyboard, even though login might have taken
            // a while. JC
            gAgent.clearAFK();

            // Have the agent start watching the friends list so we can update proxies
            gAgent.observeFriends();
            cf::worldmap::startupDone();


            // If we've got a startup URL, dispatch it
            //LLStartUp::dispatchURL();

            // Retrieve information about the land data
            // (just accessing this the first time will fetch it,
            // then the data is cached for the viewer's lifetime)
            LLProductInfoRequestManager::instance();

            // *FIX:Mani - What do I do here?
            // Need we really clear the Auth response data?
            // Clean up the userauth stuff.
            // LLUserAuth::getInstance()->reset();


            LLStartUp::setStartupState( STATE_STARTED );
            do_startup_frame();


            audio_update_volume();


            LLAppViewer::instance()->mOnLoginCompleted();
            // we logged in successfully, so save settings on logout
// [SL:KB] - Patch: Build-ScriptRecover | Checked: 2011-11-24 (Catznip-3.2.0) | Added: Catznip-3.2.0
            LLScriptRecoverQueue::recoverIfNeeded();
// [/SL:KB]
            LL_DEBUGS() << "Login successful, per account settings will be saved on log out." << LL_ENDL;
            savePerAccountSettings = true;


            // <FS:Ansariel> [FS communication UI]
            FSFloaterIM::initIMFloater();
            // </FS:Ansariel> [FS communication UI]
            do_startup_frame();


            if (isAgentAvatarValid())
            {
                gAgentAvatarp->sendHoverHeight();
            }




            //// We're successfully logged in.
            // 2025-06 Moved lower down in the state machine so the Avatar Welcome Pack
            // floater display can be triggered correctly.
            gSavedSettings.setBOOL("FirstLoginThisInstall", false);


            // <FS:PP> Restore open IMs from previous session
            if (gSavedSettings.getBOOL("FSRestoreOpenIMs"))
            {
                FSFloaterIMContainer* floater_imcontainer = FSFloaterIMContainer::getInstance();
                floater_imcontainer->restoreOpenIMs();
            }
            // </FS:PP>

            // <FS:PP> Show home location in the "teleport home" navbar button tooltip
            if (LLNavigationBar::instanceExists())
            {
                LLNavigationBar::getInstance()->setHomeBtnTooltip();
            }
            // <FS:PP>

            return true;
        }

        return true;
    }

    void Session::Impl::display()
    {
        gFrameCount++;

        if (!gAgent.getRegion())
        {
            return;
        }

        cf::tick_timing::begin(cf::tick_timing::PICK);
        if (gViewerWindow)
        {
            gViewerWindow->performPick();
        }

        if (LLStartUp::getStartupState() >= STATE_STARTED)
        {
            if (gTeleportDisplay)
            {
                // Note: false = not minimized, do update the TP screen. HB
                update_tp_display(false);
            }
            update_draw_distance_stepping();
        }

        cf::tick_timing::begin(cf::tick_timing::GEOMETRY);
        const F32 max_geom_update_time = 0.005f*10.f*gFrameIntervalSeconds.value();
        gPipeline.createObjects(max_geom_update_time);
        gPipeline.processPartitionQ();
        gPipeline.updateGeom(max_geom_update_time);

        gPipeline.updateGL();

        //Increment drawable frame counter
        LLDrawable::incrementVisible();

        cf::tick_timing::begin(cf::tick_timing::CULL);
        {
            occlusionFrames.drain([this](std::vector<cf_occlusion_result>& frame)
            {
                emitter.applyOcclusionResults(frame);
            });
            if (const std::vector<U32>* occluded = occludedObjects.acquire())
            {
                emitter.setOccludedObjects(*occluded);
            }
        }

        display_update_camera();
        LLViewerCamera::updateFrustumPlanes(*LLViewerCamera::getInstance());

        const bool world_display = LLStartUp::getStartupState() >= STATE_STARTED;

        if (world_display)
        {
            LLEnvironment::instance().update(LLViewerCamera::getInstance());
        }

        {
            LLHUDManager::getInstance()->updateEffects();
            LLHUDObject::updateAll();
        }
        LLHUDObject::renderAll();
// [RLVa:KB] - Checked: RLVa-2.2 (@setoverlay)
        cf::rlv_overlay::publish();
// [/RLVa:KB]

        LLViewerCamera::sCurCameraID = LLViewerCamera::CAMERA_WORLD;
        gPipeline.updateCull(*LLViewerCamera::getInstance());

        LLViewerCamera::sCurCameraID = LLViewerCamera::CAMERA_WORLD;
        gPipeline.stateSort(*LLViewerCamera::getInstance());

        if (world_display)
        {
            cf::tick_timing::begin(cf::tick_timing::SKY);
            gSky.updateSky();

            gPipeline.calcNearbyLights(*LLViewerCamera::getInstance());
            cf::sky_draw::recordFrame();

            cf::probes::publish();
        }

        cf::tick_timing::begin(cf::tick_timing::OCCLUSION);
        LLViewerCamera::sCurCameraID = LLViewerCamera::CAMERA_WORLD;
        gPipeline.doOcclusion(*LLViewerCamera::getInstance());

        {
            gGLTFMaterialList.flushMaterials();
        }

        LLSelectMgr::getInstance()->updateSilhouettes();

        update_hud_zoom();

        cf::tick_timing::begin(cf::tick_timing::EMIT);
        {
            cf_frame stamp{};
            stamp.time = frameClock;
            stamp.frame = static_cast<uint32_t>(gFrameCount);
            Event event;
            event.type = CF_EVENT_FRAME;
            event.data.resize(sizeof(stamp));
            std::memcpy(event.data.data(), &stamp, sizeof(stamp));
            events().push(std::move(event));
        }
        emitter.setFrameClock(frameClock);
        emitter.flush();
        cf::hover_text_emit::flush(emitter);
        particles.flush();
        emitCamera();

        if (world_display)
        {
            bool any = false;
            for (auto& entry : regions)
            {
                Region& probe_region = *entry.second;
                if (probe_region.viewerRegion)
                {
                    probe_region.viewerRegion->updateReflectionProbes(probe_region.probesDirty);
                    any = any || probe_region.probesDirty;
                }
                probe_region.probesDirty = false;
            }
            cf::probes::update(any);
        }

        gShiftFrame = false;
    }

    void Session::Impl::updateCamera()
    {
        const F32 pending_draw_distance = pendingDrawDistance.exchange(-1.f);
        if (pending_draw_distance > 0.f)
        {
            gSavedSettings.setF32("RenderFarClip", pending_draw_distance);
        }

        const int32_t camera_control = camera_mirror::mode();
        if (camera_control == 2)
        {
            camera_mirror::updateTransitions();
            return;
        }
        if (camera_control != 1)
        {
            gAgentCamera.updateCamera();
            return;
        }

        AgentCamera view = currentCamera();
        if (!view.valid)
        {
            gAgentCamera.updateCamera();
            return;
        }
        LLViewerCamera::getInstance()->setFromRenderer(view.center, view.at, view.up, view.fov,
                                                       LLViewerCamera::getInstance()->getAspect(),
                                                       LLViewerCamera::getInstance()->getViewHeightInPixels(),
                                                       gAgentCamera.mDrawDistance);
    }

    void Session::Impl::emitCamera()
    {
        LLViewerCamera* camera = LLViewerCamera::getInstance();
        cf_camera out{};
        const LLVector3 origin = camera->getOrigin();
        const LLVector3 at = camera->getAtAxis();
        const LLVector3 up = camera->getUpAxis();
        out.position[0] = origin.mV[VX]; out.position[1] = origin.mV[VZ]; out.position[2] = origin.mV[VY];
        out.forward[0] = at.mV[VX]; out.forward[1] = at.mV[VZ]; out.forward[2] = at.mV[VY];
        out.up[0] = up.mV[VX]; out.up[1] = up.mV[VZ]; out.up[2] = up.mV[VY];
        out.vertical_fov = camera->getView();
        out.near_clip = camera->getNear();
        out.far_clip = camera->getFar();
        out.mode = (S32)gAgentCamera.getCameraMode();
        if (frameClock != cameraClock)
        {
            const LLVector3 position(out.position[0], out.position[1], out.position[2]);
            const LLQuaternion q = camera->getQuaternion();
            const LLQuaternion rotation(-q.mQ[VX], -q.mQ[VZ], -q.mQ[VY], q.mQ[VW]);
            const F64 dt = frameClock - cameraClock;
            const bool measured = cameraClock >= 0.0 && dt > 0.0 && dt <= 0.25;
            cameraVelocity = measured ? (position - cameraPosition) * (F32)(1.0 / dt) : LLVector3::zero;
            cameraTurnRate = measured ? unityTurnRate(cameraRotation, rotation, dt) : LLVector3::zero;
            cameraPosition = position;
            cameraRotation = rotation;
            cameraClock = frameClock;
        }
        for (S32 k = 0; k < 3; ++k)
        {
            out.velocity[k] = cameraVelocity.mV[k];
            out.angular_velocity[k] = cameraTurnRate.mV[k];
        }
        lastCamera = out;
        lastCameraValid = true;
        Event event;
        event.type = CF_EVENT_CAMERA;
        event.data.resize(sizeof(out));
        std::memcpy(event.data.data(), &out, sizeof(out));
        events().push(std::move(event));
    }

    bool Session::Impl::landHeight(U64 handle, F32 x, F32 y, F32& height)
    {
        Region* region = regionByHandle(handle);
        if (!region || region->heights.empty())
        {
            return false;
        }
        const S32 pitch = region->pitch();
        const F32 max = static_cast<F32>(region->width) - 1.001f;
        x = llclamp(x, 0.f, max);
        y = llclamp(y, 0.f, max);
        const S32 ix = static_cast<S32>(x);
        const S32 iy = static_cast<S32>(y);
        const F32 fx = x - ix;
        const F32 fy = y - iy;
        const F32* h = region->heights.data();
        const F32 h00 = h[ix + iy * pitch];
        const F32 h10 = h[ix + 1 + iy * pitch];
        const F32 h01 = h[ix + (iy + 1) * pitch];
        const F32 h11 = h[ix + 1 + (iy + 1) * pitch];
        height = (h00 * (1.f - fx) + h10 * fx) * (1.f - fy) + (h01 * (1.f - fx) + h11 * fx) * fy;
        return true;
    }

    void Session::Impl::tick()
    {
        ++frame;

        LLTrace::get_frame_recording().nextPeriod();
        LLTrace::get_thread_recorder()->pullFromChildren();

        cf::tick_timing::begin(cf::tick_timing::COROUTINES);
        LLEventPumps::instance().obtain("mainloop").post(LLSD());
        llcoro::suspend();
        LLCoros::instance().rethrow();
        cf::rethrowCoroExceptions();
        if (state() == CF_STATE_IDLE)
        {
            if (LLStartUp::getStartupState() == STATE_FIRST)
            {
                cf::startup::init();
            }
            cf::startup::tick();
            applyPendingLogin();
            if (cf::startup::loginRequested())
            {
                beginLogin();
            }
        }
        cf::tick_timing::begin(cf::tick_timing::MAINLOOP);
        mainloop->runFor(MAINLOOP_WORK_SLICE);
        cf::tick_timing::begin(cf::tick_timing::INPUT);
        settings_bridge::tick();
        cf::msgapi::tick();

        // Scan keyboard for movement keys.  Command keys and typing
        // are handled by windows callbacks.  Don't do this until we're
        // done initializing.  JC
        if (gViewerWindow
            && LLStartUp::getStartupState() == STATE_STARTED
            && !gProgressViewVisible
            && !gFocusMgr.focusLocked())
        {
            gKeyboard->scanKeyboard();
            gViewerInput.scanMouse();

            // <FS:Ansariel> Chalice Yao's crouch toggle
            static LLCachedControl<bool> fsCrouchToggle(gSavedPerAccountSettings, "FSCrouchToggle");
            static LLCachedControl<bool> fsCrouchToggleStatus(gSavedPerAccountSettings, "FSCrouchToggleStatus");
            if (fsCrouchToggle && fsCrouchToggleStatus)
            {
                gAgent.moveUp(-1);
            }
            // </FS:Ansariel>
        }

        idle();
        cf::tick_timing::begin(cf::tick_timing::UI_UPDATE);
        ui::update();
        display();
        cf::tick_timing::begin(cf::tick_timing::UI_DRAW);
        ui::draw();
        ui::bridge::tick();

        if (dumpAttachments.exchange(false))
        {
            emitter.dumpAttachments();
            LL_INFOS("libcrystalfrost") << "Library frame timing (last second): " << cf::tick_timing::lastSummary() << LL_ENDL;
        }
        cf::tick_timing::begin(cf::tick_timing::FETCHER);
        if (textureBudgetTimer.getElapsedTimeF64() >= 1.0)
        {
            textureBudgetTimer.reset();
            updateTextureBudget();
        }
        fetcher.tick();
        cf::tick_timing::begin(cf::tick_timing::MESH_REPO);
        gMeshRepo.update();
        cf::tick_timing::begin(cf::tick_timing::TERRAIN);
        terrainMaterials.tick();
        scheduleTerrainBakes();

        cf::tick_timing::end();
        cf::teleport_bridge::tick();
        cf::media_bridge::tick();

        switch (state())
        {
        case CF_STATE_CONNECTING_REGION:
            if (stateTimer.getElapsedTimeF64() > REGION_CONNECT_TIMEOUT)
            {
                finish(CF_EVENT_DISCONNECTED, "Timed out connecting to the region");
            }
            break;

        case CF_STATE_CONNECTED:
            if (circuitCheckTimer.getElapsedTimeF64() >= 1.0)
            {
                circuitCheckTimer.reset();
                std::vector<U64> dead;
                for (auto& entry : regions)
                {
                    const bool alive = gMessageSystem->mCircuitInfo.isCircuitAlive(entry.second->host);
                    if (entry.second->viewerRegion)
                    {
                        entry.second->viewerRegion->setAlive(alive);
                    }
                    if (!alive)
                    {
                        dead.push_back(entry.first);
                    }
                }
                for (U64 handle : dead)
                {
                    if (handle == agentHandle)
                    {
                        finish(CF_EVENT_DISCONNECTED, "Lost connection to the region");
                        return;
                    }
                    removeRegion(handle);
                }
            }
            break;

        case CF_STATE_LOGGING_OUT:
            if (stateTimer.getElapsedTimeF64() > LOGOUT_TIMEOUT)
            {
                finish(CF_EVENT_LOGGED_OUT, "Logout reply not received; disconnected");
            }
            break;

        default:
            break;
        }
    }

    void Session::Impl::startLogFile()
    {
        const std::filesystem::path folder = library_log_folder();
        if (folder.empty())
        {
            LL_WARNS("libcrystalfrost") << "No local application data folder: no log file" << LL_ENDL;
            return;
        }
        std::error_code ec;
        std::filesystem::create_directories(folder, ec);
        const std::filesystem::path file = folder / "libcrystalfrost.log";
        if (std::filesystem::exists(file, ec))
        {
            std::filesystem::rename(file, folder / "libcrystalfrost.old.log", ec);
        }
        const std::u8string file_u8 = file.u8string();
        const std::string file_name(file_u8.begin(), file_u8.end());
        auto file_recorder = std::make_shared<FileRecorder>(file);
        if (!file_recorder->okay())
        {
            LL_WARNS("libcrystalfrost") << "Could not open the log file " << file_name << LL_ENDL;
            return;
        }
        fileRecorder = file_recorder;
        LLError::addRecorder(fileRecorder);
        LL_INFOS("libcrystalfrost") << "Logging to " << file_name << LL_ENDL;
    }

    bool Session::Impl::startDiskCache()
    {
        cacheDir = config.cache_dir;
        S32 size_mb = (S32)gSavedSettings.getU32("FSDiskCacheSize");
        if (cacheDir.empty())
        {
            cacheDir = gDirUtilp->add(gDirUtilp->getTempDir(), "libcrystalfrost_cache");
            size_mb = 1024;
            LL_WARNS("libcrystalfrost") << "No disk cache folder configured; meshes are cached in " << cacheDir << LL_ENDL;
        }
        std::error_code error;
        std::filesystem::create_directories(std::filesystem::u8path(cacheDir), error);
        if (error)
        {
            LL_WARNS("libcrystalfrost") << "Cannot create the disk cache folder " << cacheDir << ": "
                                     << error.message() << LL_ENDL;
            cacheDir.clear();
            return false;
        }
        // Purge cache if user requested it
        if (gSavedSettings.getBOOL("PurgeCacheOnStartup") ||
            gSavedSettings.getBOOL("PurgeCacheOnNextStartup"))
        {
            LL_INFOS("AppCache") << "Startup cache purge requested: " << (gSavedSettings.getBOOL("PurgeCacheOnStartup") ? "ALWAYS" : "ONCE") << LL_ENDL;
            gSavedSettings.setBOOL("PurgeCacheOnNextStartup", false);
            LL_INFOS("AppCache") << "Scheduling texture purge, based on PurgeCache* settings." << LL_ENDL;
            purgeCache = true;
        }
        if (!LLDiskCache::instanceExists())
        {
            const uintmax_t bytes = static_cast<uintmax_t>(size_mb) * 1024 * 1024;
            LLDiskCache::initParamSingleton(cacheDir, bytes, false, gSavedSettings.getF32("FSDiskCacheHighWaterPercent"),
                                            gSavedSettings.getF32("FSDiskCacheLowWaterPercent"));
        }
        if (purgeCache)
        {
            LL_INFOS("AppCache") << "Purging Cache and Texture Cache..." << LL_ENDL;
            gDirUtilp->deleteFilesInDir(cacheDir, "*");
            // clear the new C++ file system based cache
            LLDiskCache::getInstance()->clearCache();
        }
        else if (gSavedSettings.getBOOL("PurgeDiskCacheOnStartup"))
        {
            // purge excessive files from the new file system based cache
            LLDiskCache::getInstance()->purge();
        }
        if (!purgeThread)
        {
            purgeThread = std::make_unique<LLPurgeDiskCacheThread>();
            purgeThread->start();
        }
        LL_INFOS("libcrystalfrost") << "Disk cache: " << cacheDir << " (" << size_mb << " MB)" << LL_ENDL;
        return true;
    }

    void Session::Impl::cleanup()
    {
        if (app)
        {
            LLApp::setQuitting();
        }
        if (messagingInit)
        {
            if (state() == CF_STATE_CONNECTED || state() == CF_STATE_CONNECTING_REGION)
            {
                sendLogoutRequest();
                LockMessageChecker lmc(gMessageSystem);
                lmc.processAcks(0.f);
            }
            teardown();
            if (objectLayerInit)
            {
                // call all self-registered classes
                LLDestroyClassList::instance().fireCallbacks();
            }
            cleanup_xfer_manager();
            delete gAssetStorage;
            gAssetStorage = NULL;
            cleanupNameCache();
            end_messaging_system(false);
            messagingInit = false;
        }
        if (objectLayerInit)
        {
            render::setBridge(nullptr);
            cf::audio::destroy();
            if (LLVoiceClient::instanceExists())
            {
                LLVoiceClient::getInstance()->terminate();
            }
            cf::voice::shutdown();
            LLVoiceClient::deleteSingleton();
            LLLFSThread::sLocal->shutdown();
            SUBSYSTEM_CLEANUP(LLLFSThread);
            gMeshRepo.shutdown();
            gMeshRepo.shutdownDecomposition();

            ui::cleanup();

            settings::save();
            settings_bridge::cleanup();

            LL_INFOS() << "Cleaning up Inventory" << LL_ENDL;

            // Cleanup Inventory after the UI since it will delete any remaining observers
            // (Deleted observers should have already removed themselves)
            gInventory.cleanupInventory();

            LL_INFOS() << "Cleaning up Selections" << LL_ENDL;

            // Clean up selection managers after UI is destroyed, as UI may be observing them.
            // Clean up before GL is shut down because we might be holding on to objects with texture references
            LLSelectMgr::cleanupGlobals();

            port_services::shutdown();
            if (LLVOCache::instanceExists())
            {
                LLVOCache::deleteSingleton();
            }
            gPipeline.cleanup();
            LL_INFOS() << "Cleaning up select manager" << LL_ENDL;
            LLSelectMgr::getInstance()->cleanup();
            objectLayerInit = false;
        }
        if (fetcherInit)
        {
            fetcher.shutdown();
            fetcherInit = false;
        }
        if (purgeThread)
        {
            purgeThread->shutdown();
            purgeThread.reset();
        }
        LLInventoryModel::waitForPendingCacheWrites();
        if (httpInit)
        {
            http::shutdown();
            httpInit = false;
        }
        if (general)
        {
            general->close();
            general.reset();
        }
        if (mainloop)
        {
            mainloop->close();
            mainloop.reset();
        }
        if (recorder)
        {
            LLError::removeRecorder(recorder);
            recorder.reset();
        }
        if (fileRecorder)
        {
            LLError::removeRecorder(fileRecorder);
            fileRecorder.reset();
        }
        if (app)
        {
            LLApp::setStopped();
        }
    }


    Region* Session::Impl::addRegion(U64 handle, const LLHost& host, U32 width, bool is_agent)
    {
        if (width < TERRAIN_PATCH_GRIDS || width % TERRAIN_PATCH_GRIDS != 0)
        {
            LL_WARNS("libcrystalfrost") << "Unsupported region width " << width << "; using 256" << LL_ENDL;
            width = 256;
        }
        removeRegion(handle);

        auto region = std::make_unique<Region>();
        region->handle = handle;
        region->host = host;
        region->width = width;
        region->isAgent = is_agent;
        region->initTerrain();
        region->viewerRegion = LLWorld::getInstance()->addRegion(handle, host, width, width);
        Region* raw = region.get();
        regions[handle] = std::move(region);
        emitRegionAdded(*raw);
        return raw;
    }

    void Session::Impl::removeRegion(U64 handle)
    {
        auto it = regions.find(handle);
        if (it == regions.end())
        {
            return;
        }
        std::unique_ptr<Region> region = std::move(it->second);
        regions.erase(it);

        region->eventPoll.reset();
        if (messagingInit && region->host.isOk() && gMessageSystem->mCircuitInfo.findCircuit(region->host))
        {
            gMessageSystem->disableCircuit(region->host);
        }
        terrainMaterials.removeRegion(handle);
        if (region->viewerRegion && LLWorld::instanceExists())
        {
            LLWorld::getInstance()->removeRegion(region->host);
            region->viewerRegion = nullptr;
        }
        terrain::markNeighbourEdges(regions, *region);
        emit(CF_EVENT_REGION_REMOVED, 0, region->name,
             to_json(LLSD().with("handle", handle_string(handle))));
    }

    void Session::Impl::emitRegionAdded(const Region& region)
    {
        U32 agent_x = 0;
        U32 agent_y = 0;
        from_region_handle(agentHandle, &agent_x, &agent_y);

        LLSD offset = LLSD::emptyArray();
        offset.append(static_cast<F64>(static_cast<S64>(region.originX()) - static_cast<S64>(agent_x)));
        offset.append(0.0);
        offset.append(static_cast<F64>(static_cast<S64>(region.originY()) - static_cast<S64>(agent_y)));

        LLSD info = LLSD::emptyMap();
        info["handle"] = handle_string(region.handle);
        info["size"] = static_cast<S32>(region.width);
        info["patches_per_edge"] = region.patchesPerEdge();
        info["offset"] = offset;
        info["is_agent"] = region.isAgent;
        info["origin_x"] = static_cast<S32>(region.originX());
        info["origin_y"] = static_cast<S32>(region.originY());
        info["sim"] = region.host.getIPandPort();
        emit(CF_EVENT_REGION_ADDED, 0, region.name, to_json(info));
    }

    void Session::Impl::connectCircuit(Region& region)
    {
        gMessageSystem->enableCircuit(region.host, true);
        if (region.viewerRegion)
        {
            region.viewerRegion->setAlive(true);
        }

        LLMessageSystem* msg = gMessageSystem;
        msg->newMessageFast(_PREHASH_UseCircuitCode);
        msg->nextBlockFast(_PREHASH_CircuitCode);
        msg->addU32Fast(_PREHASH_Code, msg->mOurCircuitCode);
        msg->addUUIDFast(_PREHASH_SessionID, sessionID);
        msg->addUUIDFast(_PREHASH_ID, agentID);
        msg->sendReliable(region.host, USE_CIRCUIT_CODE_MAX_RETRIES, false,
                          F32Seconds(USE_CIRCUIT_CODE_TIMEOUT),
                          region.isAgent ? on_use_circuit_code_ack : nullptr, nullptr);
    }

    void Session::Impl::scheduleTerrainBakes()
    {
        if (!ramp)
        {
            return;
        }
        auto general = LL::WorkQueue::getInstance("General");
        if (!general)
        {
            return;
        }
        for (auto& entry : regions)
        {
            Region& region = *entry.second;
            const TerrainMaterials::Mode mode = terrainMaterials.mode(region.handle);
            if (!region.compositionDirty || !region.compositionParamsReady
                || mode == TerrainMaterials::Mode::Unknown
                || region.terrainChanged.getElapsedTimeF64() < TERRAIN_BAKE_QUIET_SECONDS)
            {
                continue;
            }
            region.compositionDirty = false;

            composition::BakeJob job;
            job.handle = region.handle;
            job.width = region.width;
            job.originX = region.originX();
            job.originY = region.originY();
            job.heights = region.heights;
            job.params = region.compositionParams;
            job.ramp = ramp;
            job.texelsPerMeter = config.terrain_mask_texels_per_meter;
            job.pbr = (mode == TerrainMaterials::Mode::Pbr);
            general->post([job = std::move(job)]() { composition::bake(job); });
        }
    }

    void Session::Impl::onAgentCapabilities(const LLSD& caps)
    {
        const std::string asset_cap = caps.has("ViewerAsset") ? caps["ViewerAsset"].asString()
                                                               : caps["GetTexture"].asString();
        if (asset_cap.empty())
        {
            LL_WARNS("libcrystalfrost") << "Region offers no texture capability; terrain stays untextured" << LL_ENDL;
            return;
        }
        fetcher.setAssetCapability(asset_cap);
        terrainMaterials.setAssetCapability(asset_cap);
        if (!caps.has("ViewerAsset") && !caps.has("GetMesh2"))
        {
            LL_WARNS("libcrystalfrost") << "Region offers no mesh capability; meshes stay hidden" << LL_ENDL;
        }
        if (!ramp && !rampRequested)
        {
            rampRequested = true;
            fetcher.request(composition::ALPHA_RAMP_TEXTURE, false,
                [this](const LLUUID&, LLPointer<LLImageRaw> raw)
                {
                    rampRequested = false;
                    if (raw.isNull())
                    {
                        LL_WARNS("libcrystalfrost") << "Could not load the terrain alpha ramp" << LL_ENDL;
                        return;
                    }
                    ramp = composition::makeRamp(*raw);
                });
        }
    }


    void Session::Impl::beginLogin()
    {
        if (state() != CF_STATE_IDLE)
        {
            return;
        }
        const U32 gen = ++generation;
        setState(CF_STATE_LOGGING_IN);
        cf::launchCoro("fsLogin", [this, gen]() { loginFlow(gen); });
    }

    void Session::Impl::applyPendingLogin()
    {
        if (!pendingLogin || !FSPanelLogin::isShown())
        {
            return;
        }
        const LoginRequest request = *pendingLogin;
        pendingLogin.reset();
        if (!request.uri.empty())
        {
            std::string grid = LLGridManager::getInstance()->getGrid(request.uri);
            if (grid.empty())
            {
                LLSD by_uri = LLGridManager::getInstance()->getGridByAttribute(GRID_LOGIN_URI_VALUE, request.uri, false);
                grid = by_uri.isDefined() ? by_uri.asString() : request.uri;
            }
            FSPanelLogin::handleRendererOp(LLSD().with("action", "select_grid").with("value", grid));
        }
        LLSD edit = LLSD().with("action", "edit").with("username", request.username).with("password", request.password)
                          .with("remember", request.remember);
        if (!request.start.empty())
        {
            edit["location"] = request.start;
        }
        FSPanelLogin::handleRendererOp(edit);
        FSPanelLogin::handleRendererOp(LLSD().with("action", "connect"));
    }


    void Session::Impl::loadAccountSettings()
    {
        gSavedPerAccountSettings.resetToDefaults();

        LL_INFOS("Settings") << "Attempting to load settings for the group PerAccount - from location Account" << LL_ENDL;

        std::string full_settings_path;
        // try to find filename stored in file_name_setting control
        full_settings_path = gSavedSettings.getString("PerAccountSettingsFile");
        if (full_settings_path.empty())
        {
            return;
        }
        else if (!gDirUtilp->fileExists(full_settings_path))
        {
            // search in default path
            full_settings_path = gDirUtilp->getExpandedFilename(LL_PATH_PER_SL_ACCOUNT, full_settings_path);
        }

        // Be softer for files in the user's folders, user can't just reinstall those
        bool error_when_no_comment = true;

        if(gSavedPerAccountSettings.loadFromFile(full_settings_path, false, true, error_when_no_comment))
        {   // success!
            LL_INFOS("Settings") << "Loaded settings file " << full_settings_path << LL_ENDL;
        }
        else
        {   // failed to load
            // only complain if we actually have a filename at this point
            if (!full_settings_path.empty())
            {
                LL_INFOS("Settings") << "Cannot load " << full_settings_path << " - No settings found." << LL_ENDL;
            }
        }
    }

    void Session::Impl::saveAccountSettings()
    {
        // Store the time of our current logoff
        gSavedPerAccountSettings.setU32("LastLogoff", (U32)time_corrected());

        if (LLEnvironment::instanceExists())
        {
            //Store environment settings if necessary
            LLEnvironment::getInstance()->saveToSettings();
        }

        std::string per_account_settings_file = gSavedSettings.getString("PerAccountSettingsFile");
        // PerAccountSettingsFile should be empty if no user has been logged on.
        // *FIX:Mani This should get really saved in a "logoff" mode.
        // FIRE-4871: use the same file we picked out earlier -- TS
        if (per_account_settings_file.empty())
        {
            LL_INFOS() << "Not saving per-account settings; don't know the account name yet." << LL_ENDL;
        }
        // Only save per account settings if the previous login succeeded, otherwise
        // we might end up with a cleared out settings file in case a previous login
        // failed after loading per account settings.
        else if (!savePerAccountSettings)
        {
            LL_INFOS() << "Not saving per-account settings; last login was not successful." << LL_ENDL;
        }
        else
        {
            gSavedPerAccountSettings.saveToFile(per_account_settings_file, true);
            LL_INFOS() << "Saved per-account settings to " <<
                    per_account_settings_file << LL_ENDL;

        }

        savePerAccountSettings = false;
        gSavedSettings.setString("PerAccountSettingsFile", "");
    }

    void Session::Impl::loginFlow(U32 gen)
    {
        LLAppViewer::instance()->setLogoutRequestSent(false);

        //setup map of datetime strings to codes and slt & local time offset from utc
        // *TODO: Does this need to be here?
        LLStringOps::setupDatetimeInfo(false);

// [RLVa:KB] - Checked: RLVa-0.2.1
        if (gSavedSettings.get<bool>(RlvSettingNames::Main))
        {
            RlvHandler::setEnabled(true);
        }
// [/RLVa:KB]

        cf::startup::cleanupCredential();
        {
            std::string userid = "unknown";
            if (gUserCredential.notNull())
            {
                userid = gUserCredential->userID();
            }
            LL_INFOS("AppInit") << "Attempting login as: " << userid << LL_ENDL;

            // create necessary directories
            // *FIX: these mkdir's should error check
// <FS:CR> Seperate user directories per grid
            //gDirUtilp->setLindenUserDir(userid, gridlabel);
            gDirUtilp->setLindenUserDir(userid, LLGridManager::getInstance()->getGridLabel());
// </FS:CR>
            LLFile::mkdir(gDirUtilp->getLindenUserDir());


            // Set PerAccountSettingsFile to the default value.
            std::string settings_per_account = gDirUtilp->getExpandedFilename(LL_PATH_PER_SL_ACCOUNT, "settings_per_account.xml");
            gSavedSettings.setString("PerAccountSettingsFile", settings_per_account);

            // Note: can't store warnings files per account because some come up before login

            // Overwrite default user settings with user settings
            loadAccountSettings();


            // Need to set the LastLogoff time here if we don't have one.  LastLogoff is used for "Recent Items" calculation
            // and startup time is close enough if we don't have a real value.
            if (gSavedPerAccountSettings.getU32("LastLogoff") == 0)
            {
                gSavedPerAccountSettings.setU32("LastLogoff", (U32)time_corrected());
            }

            //Default the path if one isn't set.
            // *NOTE: unable to check variable differ from "InstantMessageLogPath" because it was
            // provided in pre 2.0 viewer. See EXT-6661
            if (gSavedPerAccountSettings.getString("InstantMessageLogPath").empty())
            {
                gDirUtilp->setChatLogsDir(gDirUtilp->getOSUserAppDir());
                gSavedPerAccountSettings.setString("InstantMessageLogPath", gDirUtilp->getChatLogsDir());
            }
            else
            {
                gDirUtilp->setChatLogsDir(gSavedPerAccountSettings.getString("InstantMessageLogPath"));
            }
            // <FS:KC> FIRE-18247: Handle non-existent chat log location
            if (!gDirUtilp->fileExists(gSavedPerAccountSettings.getString("InstantMessageLogPath")))
            {
                gDirUtilp->setChatLogsDir(gDirUtilp->getOSUserAppDir());
                gSavedPerAccountSettings.setString("InstantMessageLogPath", gDirUtilp->getChatLogsDir());
            }
            // </FS:KC>

// <FS:CR> Seperate user directories per grid
            //gDirUtilp->setPerAccountChatLogsDir(userid);
            gDirUtilp->setPerAccountChatLogsDir(userid, LLGridManager::getInstance()->getGridLabel());
// </FS:CR>
            LLFile::mkdir(gDirUtilp->getChatLogsDir());
            LLFile::mkdir(gDirUtilp->getPerAccountChatLogsDir());

            // Load location history
            LLLocationHistory::getInstance()->load();
        }

// [RLVa:KB] - Checked: RLVa-0.2.1
        if ( (RlvHandler::isEnabled()) && (RlvSettings::getLoginLastLocation()) )
        {
            // Force login at the last location
            LLStartUp::setStartSLURL(LLSLURL(LLSLURL::SIM_LOCATION_LAST));
        }
// [/RLVa:KB]

        LLStartUp::setStartupState(STATE_LOGIN_AUTH_INIT);
        cf::startup::authInit();
        LLStartUp::setStartupState(STATE_LOGIN_CURL_UNSTUCK);
        LLStartUp::setStartupState(STATE_LOGIN_PROCESS_RESPONSE);

        while (!LLLoginInstance::getInstance()->authSuccess() && !LLLoginInstance::getInstance()->authFailure())
        {
            llcoro::suspendUntilTimeout(0.02f);
            if (gen != generation)
            {
                LLLoginInstance::getInstance()->disconnect();
                return;
            }
        }
        if (gen != generation)
        {
            return;
        }

        if (LLLoginInstance::getInstance()->authFailure())
        {
            bool notified = false;
            const std::string message = cf::startup::processFailure(notified);
            const LLSD failure = LLLoginInstance::getInstance()->getResponse();
            LLSD info = LLSD::emptyMap();
            info["reason"] = failure["reason"];
            info["message"] = message;
            emit(CF_EVENT_LOGIN_FAILED, 0, message, to_json(info));
            setState(CF_STATE_IDLE);
            if (!notified)
            {
                cf::startup::backToLoginPanel();
            }
            return;
        }

        const LLSD data = LLLoginInstance::getInstance()->getResponse();

        agentID = data["agent_id"].asUUID();
        sessionID = data["session_id"].asUUID();
        const U32 circuit_code = (U32)data["circuit_code"].asInteger();
        LLHost sim(data["sim_ip"].asString(), (U32)data["sim_port"].asInteger());
        const U64 handle = to_region_handle((U32)data["region_x"].asInteger(), (U32)data["region_y"].asInteger());
        const U32 width = data.has("region_size_x") ? (U32)data["region_size_x"].asInteger() : 256;
        const std::string seed = data["seed_capability"].asString();

        LLStartUp::setStartupState(STATE_LOGIN_PROCESS_RESPONSE);
        loginResponse = data;

        // Options...
        // Each 'option' is an array of submaps.
        // It appears that we only ever use the first element of the array.
        LLUUID inv_root_folder_id = data["inventory-root"][0]["folder_id"];
        if(inv_root_folder_id.notNull())
        {
            gInventory.setRootFolderID(inv_root_folder_id);
            //gInventory.mock(gAgent.getInventoryRootID());
        }

        if (agentID.isNull() || sessionID.isNull() || !circuit_code || sim.isInvalid() || seed.empty()
            || gInventory.getRootFolderID().isNull())
        {
            emit(CF_EVENT_LOGIN_FAILED, 0, "Login response was missing required fields",
                 to_json(LLSD().with("reason", "incomplete").with("message", "Login response was missing required fields")));
            teardown();
            setState(CF_STATE_IDLE);
            cf::startup::backToLoginPanel();
            return;
        }
        cf::startup::processSuccess();
        {
            LLVoiceClient::getInstance()->userAuthorized(gUserCredential->userID(), agentID);
            LLVoiceChannel::initClass();
        }
        gMessageSystem->mOurCircuitCode = circuit_code;

        LLSD look_at;
        std::istringstream look_at_stream(data["look_at"].asString());
        LLSDSerialize::fromNotation(look_at, look_at_stream, data["look_at"].asString().size());

        LLSD info = LLSD::emptyMap();
        info["agent_id"]        = agentID;
        info["first_name"]      = data["first_name"];
        info["last_name"]       = data["last_name"];
        info["sim_ip"]          = data["sim_ip"];
        info["sim_port"]        = data["sim_port"];
        info["region_x"]        = data["region_x"];
        info["region_y"]        = data["region_y"];
        info["region_size_x"]   = data["region_size_x"];
        info["region_size_y"]   = data["region_size_y"];
        info["look_at"]         = look_at;
        info["start_location"]  = data["start_location"];
        info["seconds_since_epoch"] = data["seconds_since_epoch"];
        info["agent_access_max"] = data["agent_access_max"];
        info["inventory_root"]  = data["inventory-root"];
        info["buddy_list"]      = data["buddy-list"];
        info["login_flags"]     = data["login-flags"];
        RlvHandler::instance().startLoginHold();
        emit(CF_EVENT_LOGIN_SUCCEEDED, 0, "Logged in", to_json(info));
        skeleton::emit(config.data_dir);
        appearance.emitMeshes();

        gAgentID = agentID;
        gAgentSessionID = sessionID;
        gAgent.mSecureSessionID = data["secure_session_id"].asUUID();
        {
            LLSD response = data;

            {
                std::string openid_url = response["openid_url"];
                if (!openid_url.empty())
                {
                    std::string openid_token = response["openid_token"];
                    cf::uimodel::publish("web", LLSD().with("kind", "openid").with("url", openid_url)
                                                      .with("token", openid_token));
                }
            }

            // <FS:Ansariel> OpenSim legacy economy support
            //mBenefitsSuccessfullyInit = init_benefits(response);
            if (LLGridManager::instance().isInSecondLife())
            {
                mBenefitsSuccessfullyInit = init_benefits(response);
            }
            else
            {
                mBenefitsSuccessfullyInit = true;
            }
            // </FS:Ansariel>

            {
                std::string text = response["region_size_x"].asString();
                if (!text.empty())
                {
                    U32 first_sim_size_x = strtoul(text.c_str(), NULL, 10);
                    LLViewerParcelMgr::getInstance()->init((F32)first_sim_size_x);
                }
            }
            // </FS:CR> Aurora Sim

            {
                std::string text;
                // this is their actual ability to access content
                text = response["agent_access_max"].asString();
                if (!text.empty())
                {
                    // agent_access can be 'A', 'M', and 'PG'.
                    gAgent.setMaturity(text[0]);
                    //<FS:TS> FIRE-8854: Set the preferred maturity here to the maximum
                    //        in case the sim doesn't send it at login, like OpenSim
                    //        doesn't. If it does, it'll get overridden below.
                    U32 preferredMaturity = (U32)LLAgent::convertTextToMaturity(text[0]);
                    gSavedSettings.setU32("PreferredMaturity", preferredMaturity);
                }

                // this is the value of their preference setting for that content
                // which will always be <= agent_access_max
                text = response["agent_region_access"].asString();
                if (!text.empty())
                {
                    U32 preferredMaturity = (U32)LLAgent::convertTextToMaturity(text[0]);
                    gSavedSettings.setU32("PreferredMaturity", preferredMaturity);
                }
            }

            {
                std::string home_location = response["home"];
                if(!home_location.empty())
                {
                    size_t len = home_location.size();
                    LLMemoryStream mstr((U8*)home_location.c_str(), static_cast<S32>(len));
                    LLSD sd = LLSDSerialize::fromNotation(mstr, len);
                    S32 region_x = sd["region_handle"][0].asInteger();
                    S32 region_y = sd["region_handle"][1].asInteger();
                    U64 region_handle = to_region_handle(region_x, region_y);
                    LLVector3 position = ll_vector3_from_sd(sd["position"]);
                    gAgent.setHomePosRegion(region_handle, position);
                }
            }

            LLSD login_flags = response["login-flags"][0];
            if(login_flags.size())
            {
                std::string flag = login_flags["ever_logged_in"];
                if(!flag.empty())
                {
                    gAgent.setFirstLogin(flag == "N");
                }

                /*  Flag is currently ignored by the viewer.
                flag = login_flags["stipend_since_login"];
                if(flag == "Y")
                {
                    stipend_since_login = true;
                }
                */

                flag = login_flags["gendered"].asString();
                if(flag == "Y")
                {
                    // We don't care about this flag anymore; now base whether
                    // outfit is chosen on COF contents, initial outfit
                    // requested and available, etc.

                    //gAgent.setGenderChosen(true);
                }

                bool pacific_daylight_time = false;
                flag = login_flags["daylight_savings"].asString();
                if(flag == "Y")
                {
                    pacific_daylight_time = (flag == "Y");
                }

                //setup map of datetime strings to codes and slt & local time offset from utc
                LLStringOps::setupDatetimeInfo(pacific_daylight_time);
                // <FS:TJ> [FIRE-34775] Use PST/PDT when logged into OpenSim
                LLStringOps::setupUsingPacificTime(!LLGridManager::getInstance()->isInSecondLife());
                // </FS:TJ>
                // <FS:TJ> [FIRE-36028] Fix OpenSim object permissions
                LLPermissions::setupIsInOpenSim(!LLGridManager::getInstance()->isInSecondLife());
                // </FS:TJ>
            }

            // Initial outfit for the user.
            std::string& sInitialOutfit = LLStartUp::getInitialOutfitName();
            std::string& sInitialOutfitGender = LLStartUp::getInitialOutfitGender();
            LLSD initial_outfit = response["initial-outfit"][0];
            if(initial_outfit.size())
            {
                std::string flag = initial_outfit["folder_name"];
                if(!flag.empty())
                {
                    // Initial outfit is a folder in your inventory,
                    // must be an exact folder-name match.
                    sInitialOutfit = flag;
                }

                flag = initial_outfit["gender"].asString();
                if(!flag.empty())
                {
                    sInitialOutfitGender = flag;
                }
            }

            std::string fake_initial_outfit_name = gSavedSettings.getString("FakeInitialOutfitName");
            if (!fake_initial_outfit_name.empty())
            {
                gAgent.setFirstLogin(true);
                sInitialOutfit = fake_initial_outfit_name;
                if (sInitialOutfitGender.empty())
                {
                    sInitialOutfitGender = "female"; // just guess, will get overridden when outfit is worn anyway.
                }

                LL_WARNS() << "Faking first-time login with initial outfit " << sInitialOutfit << LL_ENDL;
            }

            // set the location of the Agent Appearance service, from which we can request
            // avatar baked textures if they are supported by the current region
            std::string agent_appearance_url = response["agent_appearance_service"];
            if (!agent_appearance_url.empty())
            {
                LLAppearanceMgr::instance().setAppearanceServiceURL(agent_appearance_url);
            }
            else
            {
                LL_WARNS("libcrystalfrost") << "Login response has no agent_appearance_service; avatar bakes cannot load" << LL_ENDL;
            }

            std::string first_name;
            if(response.has("first_name"))
            {
                first_name = response["first_name"].asString();
                LLStringUtil::replaceChar(first_name, '"', ' ');
                LLStringUtil::trim(first_name);
                gAgentUsername = first_name;
            }

            if(response.has("last_name") && !gAgentUsername.empty())
            {
                std::string last_name = response["last_name"].asString();
                if (last_name != "Resident")
                {
                    LLStringUtil::replaceChar(last_name, '"', ' ');
                    LLStringUtil::trim(last_name);
                    gAgentUsername = gAgentUsername + " " + last_name;
                }
            }

            // channel if we need to move to multiple voice servers per grid.
            LLSD voice_config_info = response["voice-config"];
            if(voice_config_info.has("VoiceServerType"))
            {
                gSavedSettings.setString("VoiceServerType", voice_config_info["VoiceServerType"].asString());
            }

            // Request the map server url
            std::string map_server_url = response["map-server-url"];
            if(!map_server_url.empty())
            {
                // We got an answer from the grid -> use that for map for the current session
                gSavedSettings.setString("CurrentMapServerURL", map_server_url);
                LL_INFOS("LLStartUp") << "map-server-url : we got an answer from the grid : " << map_server_url << LL_ENDL;
            }
            else
            {
                // No answer from the grid -> use the default setting for current session
                map_server_url = gSavedSettings.getString("MapServerURL");
                gSavedSettings.setString("CurrentMapServerURL", map_server_url);
                LL_INFOS("LLStartUp") << "map-server-url : no map-server-url answer, we use the default setting for the map : " << map_server_url << LL_ENDL;
            }

            LL_INFOS("libcrystalfrost") << "Login: first login " << gAgent.isFirstLogin() << ", inventory root "
                                     << gInventory.getRootFolderID() << ", initial outfit \"" << sInitialOutfit << "\" ("
                                     << sInitialOutfitGender << ")" << LL_ENDL;
        }
        gDisconnected = false;
        gProgressViewVisible = true;

        agentHandle = handle;
        LLStartUp::setStartupState(STATE_WORLD_INIT);
        gAgent.setAgentOriginGlobal(from_region_handle(handle));
        {
            static bool sAgentInitialized = false;
            if (!sAgentInitialized)
            {
                sAgentInitialized = true;
                gAgent.init();
            }
        }
        gAgentCamera.mDrawDistance = gSavedSettings.getF32("RenderFarClip");
        Region* region = addRegion(handle, sim, width, true);
        region->seedCap = seed;
        gAgent.setRegion(region->viewerRegion);
        // Pre-load floaters, like the world map, that are slow to spawn
        // due to XML complexity.
        ui::initWorldUI();

        setState(CF_STATE_REQUESTING_CAPS);
        if (!requestCapabilities(gen, handle))
        {
            if (gen == generation)
            {
                finish(CF_EVENT_DISCONNECTED, "Could not get region capabilities");
            }
            return;
        }
        region = agentRegion();
        if (gen != generation || !region)
        {
            return;
        }
        emit(CF_EVENT_CAPS, 0, "Capabilities received", to_json(region->caps));
        onAgentCapabilities(region->caps);
        initNameCache();
        if (LLVoiceClient::instanceExists())
        {
            LLVoiceClient::getInstance()->updateSettings();
        }
        // will init images, should be done with caps, but before gSky.init()
        LLEnvironment::getInstance()->initSingleton();

        {
            // <FS:Ansariel> Log getting spammed with experience requests from other grids
            LLExperienceCache::setCurrentGrid(LLGridManager::instance().getGridId(), !LLGridManager::instance().isInSecondLife());

            // Should trigger loading the cache.
            LLExperienceCache::instance().setCapabilityQuery(
                boost::bind(&LLAgent::getRegionCapability, &gAgent, _1));

        }

        if ( gViewerWindow != NULL)
        {   // This isn't the first logon attempt, so show the UI
            gViewerWindow->setNormalControlsVisible( true );
        }
        if (gLoginMenuBarView)
        {
            gLoginMenuBarView->setVisible( false );
            gLoginMenuBarView->setEnabled( false );
        }
        if (region->caps.has("EventQueueGet"))
        {
            region->eventPoll = std::make_unique<LLEventPoll>(region->caps["EventQueueGet"].asString(), region->host);
        }

        gSky.init();

        // <FS:Ansariel> [FS communication UI]
        //LLFloaterIMContainer *im_inst = LLFloaterIMContainer::getInstance();
        FSFloaterIMContainer* floater_imcontainer = FSFloaterIMContainer::getInstance();
        floater_imcontainer->initTabs();

        // <FS:ND> FIRE-3066: Force creation or FSFLoaterContacts here, this way it will register with LLAvatarTracker early enough.
        FSFloaterContacts::getInstance();
        // </FS:ND>
        cf::chat::loginStarted();

        // <FS:Ansariel> [FS communication UI]
        //gCacheName is required for nearby chat history loading
        //so I just moved nearby history loading a few states further
        if (gSavedPerAccountSettings.getBOOL("LogShowHistory"))
        {
            if (FSFloaterNearbyChat* nearby_chat = FSFloaterNearbyChat::getInstance())
                nearby_chat->loadHistory();
        }
        // </FS:Ansariel> [FS communication UI]

        setState(CF_STATE_CONNECTING_REGION);
        connectCircuit(*region);
    }

    void Session::Impl::startRegionCaps(U32 gen, U64 handle)
    {
        cf::launchCoro("fsNeighbourCaps", [this, gen, handle]()
        {
            if (!requestCapabilities(gen, handle))
            {
                return;
            }
            Region* region = regionByHandle(handle);
            if (gen == generation && region)
            {
                terrainMaterials.setModifyRegionCapability(handle, region->caps["ModifyRegion"].asString());
            }
            if (gen == generation && region && region->caps.has("EventQueueGet"))
            {
                region->eventPoll = std::make_unique<LLEventPoll>(region->caps["EventQueueGet"].asString(), region->host);
            }
            if (gen == generation && region && handle == agentHandle)
            {
                emit(CF_EVENT_CAPS, 0, "Capabilities received", to_json(region->caps));
                onAgentCapabilities(region->caps);
            }
        });
    }

    LLViewerRegion* Session::Impl::worldAddRegion(U64 handle, const LLHost& host, U32 width)
    {
        Region* existing = regionByHandle(handle);
        if (existing && existing->host == host && existing->viewerRegion && existing->viewerRegion->isAlive())
        {
            LL_INFOS() << "Region already exists and is alive, using existing region" << LL_ENDL;
            return existing->viewerRegion;
        }
        Region* region = addRegion(handle, host, width, false);
        if (region->viewerRegion && gMessageSystem->mCircuitInfo.isCircuitAlive(host))
        {
            region->viewerRegion->setAlive(true);
        }
        return region->viewerRegion;
    }

    void Session::Impl::setSeedCapability(LLViewerRegion* viewer_region, const std::string& url)
    {
        if (!viewer_region)
        {
            return;
        }
        Region* region = regionByHandle(viewer_region->getHandle());
        if (!region)
        {
            return;
        }
        if (region->seedCap == url)
        {
            LL_WARNS("CrossingCaps") <<  "Received duplicate seed capability, posting to seed " << url << LL_ENDL;
            return;
        }
        region->eventPoll.reset();
        region->caps = LLSD();
        region->seedCap = url;
        viewer_region->setCapability("Seed", url);
        startRegionCaps(generation, region->handle);
    }

    void Session::Impl::agentRegionChanged(LLViewerRegion* viewer_region, const LLVector3& shift, bool is_teleport)
    {
        const U64 old_handle = agentHandle;
        agentHandle = viewer_region->getHandle();
        for (auto& entry : regions)
        {
            entry.second->isAgent = (entry.first == agentHandle);
        }
        LL_INFOS("Teleport") << "Agent region " << old_handle << " -> " << agentHandle << " ("
                             << (is_teleport ? "teleport" : "crossing") << "), shift " << shift << LL_ENDL;

        cameraClock = -1.0;
        emitter.onOriginShift(shift, agentHandle, is_teleport);

        Region* region = agentRegion();
        if (region && region->handshakeDone)
        {
            LLSD info = LLSD::emptyMap();
            info["handle"] = handle_string(region->handle);
            info["is_agent"] = true;
            info["name"] = region->name;
            info["access"] = region->viewerRegion ? (S32)region->viewerRegion->getSimAccess() : 0;
            info["owner"] = region->viewerRegion ? region->viewerRegion->getOwner() : LLUUID::null;
            info["water_height"] = region->waterHeight;
            emit(CF_EVENT_REGION_HANDSHAKE, 0, region->name, to_json(info));
        }
        if (region && region->caps.size() > 0)
        {
            emit(CF_EVENT_CAPS, 0, "Capabilities received", to_json(region->caps));
            onAgentCapabilities(region->caps);
        }
    }

    bool Session::Impl::requestCapabilities(U32 gen, U64 handle)
    {
        static const char* const NAMES[] =
        {
            "AbuseCategories", "AcceptFriendship", "AcceptGroupInvite", "AgentPreferences", "AgentProfile",
            "AgentState", "AttachmentResources", "AvatarPickerSearch", "AvatarRenderInfo", "CharacterProperties",
            "ChatSessionRequest", "CopyInventoryFromNotecard", "CreateInventoryCategory", "DeclineFriendship",
            "DeclineGroupInvite", "DispatchRegionInfo", "DirectDelivery", "EnvironmentSettings", "EstateAccess",
            "DispatchOpenRegionSettings", "EstateChangeInfo", "EventQueueGet", "ExtEnvironment", "FetchLib2",
            "FetchLibDescendents2", "FetchInventory2", "FetchInventoryDescendents2", "IncrementCOFVersion",
            "CreateTaskInventoryItem", "RequestTaskInventory", "InterestList", "InventoryThumbnailUpload",
            "GetDisplayNames", "GetExperiences", "AgentExperiences", "FindExperienceByName", "GetExperienceInfo",
            "GetAdminExperiences", "GetCreatorExperiences", "ExperiencePreferences", "GroupExperiences",
            "UpdateExperience", "IsExperienceAdmin", "IsExperienceContributor", "RegionExperiences",
            "ExperienceQuery", "GetMesh", "GetMesh2", "GetMetadata", "GetObjectCost", "GetObjectPhysicsData",
            "GetTexture", "GroupAPIv1", "GroupMemberData", "GroupProposalBallot", "HomeLocation", "LandResources",
            "LSLSyntax", "MapLayer", "MapLayerGod", "MeshUploadFlag", "ModifyMaterialParams", "ModifyRegion",
            "NavMeshGenerationStatus", "NewFileAgentInventory", "ObjectAnimation", "ObjectMedia",
            "ObjectMediaNavigate", "ObjectNavMeshProperties", "ParcelPropertiesUpdate", "ParcelVoiceInfoRequest",
            "ProductInfoRequest", "ProvisionVoiceAccountRequest", "VoiceSignalingRequest", "ReadOfflineMsgs",
            "RegionObjects", "RegionSchedule", "RemoteParcelRequest", "RenderMaterials", "RequestTextureDownload",
            "ResourceCostSelected", "RetrieveNavMeshSrc", "ScriptDefinitions", "SearchStatRequest",
            "SearchStatTracking", "SendPostcard", "SendUserReport", "SendUserReportWithScreenshot",
            "ServerReleaseNotes", "SetDisplayName", "SimConsoleAsync", "SimulatorFeatures",
            "SpatialVoiceModerationRequest", "StartGroupProposal", "TerrainNavMeshProperties", "TextureStats",
            "UntrustedSimulatorMessage", "UpdateAgentInformation", "UpdateAgentLanguage", "UpdateAvatarAppearance",
            "UpdateGestureAgentInventory", "UpdateGestureTaskInventory", "UpdateNotecardAgentInventory",
            "UpdateNotecardTaskInventory", "UpdateScriptAgent", "UpdateScriptTask", "UpdateSettingsAgentInventory",
            "UpdateSettingsTaskInventory", "UploadAgentProfileImage", "UpdateMaterialAgentInventory",
            "UpdateMaterialTaskInventory", "UploadBakedTexture", "UserInfo", "ViewerAsset", "ViewerBenefits",
            "ViewerMetrics", "ViewerStartAuction", "ViewerStats", "InventoryAPIv3", "LibraryAPIv3", "VETPBR",
        };
        LLSD names = LLSD::emptyArray();
        for (const char* name : NAMES)
        {
            names.append(name);
        }

        auto request = std::make_shared<LLCore::HttpRequest>();
        for (int attempt = 1; attempt <= SEED_CAP_ATTEMPTS; ++attempt)
        {
            Region* region = regionByHandle(handle);
            if (gen != generation || !region || region->seedCap.empty())
            {
                return false;
            }
            const std::string seed = region->seedCap;

            LLCoreHttpUtil::HttpCoroutineAdapter adapter("fsSeedCaps", http::policy(http::POLICY_DEFAULT));
            LLSD result = adapter.postAndSuspend(request, seed, names,
                                                  std::make_shared<LLCore::HttpOptions>(), http::newHeaders());
            region = regionByHandle(handle);
            if (gen != generation || !region)
            {
                return false;
            }
            LLCore::HttpStatus status = LLCoreHttpUtil::HttpCoroutineAdapter::getStatusFromLLSD(
                result[LLCoreHttpUtil::HttpCoroutineAdapter::HTTP_RESULTS]);
            if (status)
            {
                result.erase(LLCoreHttpUtil::HttpCoroutineAdapter::HTTP_RESULTS);
                region->caps = result;
                if (LLViewerRegion* viewer_region = region->viewerRegion)
                {
                    for (LLSD::map_const_iterator cap = result.beginMap(); cap != result.endMap(); ++cap)
                    {
                        viewer_region->setCapability(cap->first, cap->second.asString());
                    }
                    viewer_region->setCapabilitiesReceived(true);
                    if (result.has("SimulatorFeatures"))
                    {
                        const std::string features_url = result["SimulatorFeatures"].asString();
                        cf::launchCoro("fsSimulatorFeatures", [this, gen, handle, features_url]()
                        {
                            requestSimulatorFeatures(gen, handle, features_url);
                        });
                    }
                }
                return true;
            }
            LL_WARNS("libcrystalfrost") << "Seed capability request " << attempt << "/" << SEED_CAP_ATTEMPTS
                                     << " for " << region->host << " failed: " << status.toString() << LL_ENDL;
            llcoro::suspendUntilTimeout(1.f);
        }
        return false;
    }

    void Session::Impl::requestSimulatorFeatures(U32 gen, U64 handle, std::string url)
    {
        auto request = std::make_shared<LLCore::HttpRequest>();
        for (int attempt = 1; attempt <= SEED_CAP_ATTEMPTS; ++attempt)
        {
            LLCoreHttpUtil::HttpCoroutineAdapter adapter("fsSimulatorFeatures", http::policy(http::POLICY_DEFAULT));
            LLSD result = adapter.getAndSuspend(request, url, std::make_shared<LLCore::HttpOptions>(), http::newHeaders());
            Region* region = regionByHandle(handle);
            if (gen != generation || !region || !region->viewerRegion)
            {
                return;
            }
            LLCore::HttpStatus status = LLCoreHttpUtil::HttpCoroutineAdapter::getStatusFromLLSD(
                result[LLCoreHttpUtil::HttpCoroutineAdapter::HTTP_RESULTS]);
            if (status)
            {
                result.erase(LLCoreHttpUtil::HttpCoroutineAdapter::HTTP_RESULTS);
                region->viewerRegion->setSimulatorFeatures(result);
                region->viewerRegion->setSimulatorFeaturesReceived(true);
                return;
            }
            LL_WARNS("libcrystalfrost") << "SimulatorFeatures request " << attempt << " for " << region->host
                                     << " failed: " << status.toString() << LL_ENDL;
            llcoro::suspendUntilTimeout(1.f);
        }
    }


    void Session::Impl::establishAgentCommunication(const LLSD& body)
    {
        const LLHost host(body["sim-ip-and-port"].asString());
        Region* target = regionByHost(host);
        if (target && !target->isAgent && target->seedCap.empty())
        {
            target->seedCap = body["seed-capability"].asString();
            startRegionCaps(generation, target->handle);
        }
    }

    void Session::Impl::beginLogout()
    {
        switch (state())
        {
        case CF_STATE_LOGGING_IN:
        case CF_STATE_REQUESTING_CAPS:
            finish(CF_EVENT_LOGGED_OUT, "Login cancelled");
            break;
        case CF_STATE_CONNECTING_REGION:
        case CF_STATE_CONNECTED:
            for (auto& entry : regions)
            {
                entry.second->eventPoll.reset();
            }
            sendLogoutRequest();
            setState(CF_STATE_LOGGING_OUT);
            break;
        default:
            break;
        }
    }

    void Session::Impl::finish(int32_t event_type, const std::string& reason)
    {
        if (inStartup || inNetwork)
        {
            if (!finishPending)
            {
                finishPending = true;
                pendingFinishEvent = event_type;
                pendingFinishReason = reason;
            }
            return;
        }
        teardown();
        emit(event_type, 0, reason);
        setState(CF_STATE_IDLE);
    }

    void Session::Impl::teardown()
    {
        ++generation;

        if (objectLayerInit)
        {
            if (LLVoiceClient::instanceExists())
            {
                LLVoiceClient::getInstance()->terminate();
            }
            if (LLSelectMgr::instanceExists())
            {
                LLSelectMgr::getInstance()->deselectAll();
            }

            cf::notify::reset();

            cf::chat::logout();
            cf::profile::logout();
            cf::pay::logout();
            cf::group::logout();
            cf::search::logout();
            cf::worldmap::logout();
            cf::toolbars::reset();
            cf::menubar::reset();
            cf::contextmenu::reset();
            cf::statusbar::reset();
            LLTeleportHistory::getInstance()->dump();
            LLLocationHistory::getInstance()->save(); // *TODO: find a better place for doing this
            cf::navbar::reset();
            cf::chiclets::reset();

            // save inventory if appropriate
            if (gInventory.isInventoryUsable()
                && gAgent.getID().notNull()) // Shouldn't be null at this stage
            {
                gInventory.cache(gInventory.getRootFolderID(), gAgent.getID());
                if (gInventory.getLibraryRootFolderID().notNull()
                    && gInventory.getLibraryOwnerID().notNull()
                    && !LLAppViewer::instance()->isSecondInstance()) // agent is unique, library isn't
                {
                    gInventory.cache(
                        gInventory.getLibraryRootFolderID(),
                        gInventory.getLibraryOwnerID());
                }
            }


// [SL:KB] - Patch: Appearance-Misc | Checked: 2013-02-12 (Catznip-3.4)
            // Destroying all objects below will trigger attachment detaching code and attempt to remove the COF links for them
            LLAppearanceMgr::instance().setAttachmentInvLinkEnable(false);
// [/SL:KB]

// [RLVa:KB] - Checked: RLVa-2.3 (Housekeeping)
            const bool was_disconnecting = gDoDisconnect;
            gDoDisconnect = true;
            SUBSYSTEM_CLEANUP(RlvHandler);
            gDoDisconnect = was_disconnecting;
// [/RLVa:KB]

            gAgentWearables.cleanup();
            gSky.cleanup();
            cf::sky_draw::reset();
            cf::probes::reset();
            cf::rlv_overlay::reset();
        }

        if (objectLayerInit)
        {
            gAgent.setRegion(NULL);
        }
        std::vector<U64> handles;
        for (auto& entry : regions)
        {
            handles.push_back(entry.first);
        }
        for (U64 handle : handles)
        {
            removeRegion(handle);
        }
        regions.clear();
        if (objectLayerInit)
        {
            LLHUDManager::getInstance()->cleanupEffects();
            LLHUDObject::cleanupHUDObjects();
            LLViewerPartSim::getInstance()->destroyClass();
            particles.reset();
        }
        if (objectLayerInit)
        {
            gObjectList.killAllObjects();
            cf::audio::reset();
            LLDrawable::cleanupDeadDrawables();
            gAgentAvatarp = NULL;               // ditch LLVOAvatarSelf instance
            emitter.reset();
            cf::hover_text_emit::reset();
            cf::object_description::reset();
            cf::object_tools::reset();
            gPipeline.cleanup();
            gPipeline.init();
            LLViewerRegion::idleCleanup(F32_MAX);
            port_services::reset();
            LLViewerTextureManager::cleanup();
            LLViewerTextureManager::init();
            LLViewerFetchedTexture::sDefaultImagep = LLViewerTextureManager::getFetchedTexture(IMG_DEFAULT);
            LLViewerFetchedTexture::sDefaultParticleImagep = LLViewerTextureManager::getFetchedTextureFromFile("pixiesmall.j2c");

            LLAppearanceMgr::getInstance()->cleanup();
            gAgentWearables.resetForNextLogin();
            LLWearableList::instance().cleanup();
            LLInventoryModelBackgroundFetch::instance().resetForNextLogin();
            gInventory.resetForNextLogin();
            LLInventoryModel::waitForPendingCacheWrites();
            gAgent.setOutfitChosen(false);
            gAgent.setFirstLogin(false);
            LLStartUp::getInitialOutfitName().clear();
            LLStartUp::getInitialOutfitGender().clear();
            saveAccountSettings();
            settings::save();

            gAgent.cleanupTeleport();
            gTeleportDisplay = false;
            gSavedDrawDistance = 0.f;
            gLastDrawDistanceStep = 0.f;
            gAgentID.setNull();
            gAgentSessionID.setNull();
            gAgent.mSecureSessionID.setNull();
            gProgressViewVisible = true;
        }
        fetcher.reset();
        terrainMaterials.reset();
        agentHandle = 0;
        agentID.setNull();
        sessionID.setNull();
        loginResponse.clear();
        gEventNotifier.reset();
        agentMovementCompleted = false;
        wearablesTimerStarted = false;
        LLStartUp::setStartupState(STATE_LOGIN_SHOW);
    }


    static void callback_cache_name(const LLUUID& id, const std::string& full_name, bool is_group)
    {

        // TODO: Actually be intelligent about the refresh.
        // For now, just brute force refresh the dialogs.
        dialog_refresh_all();
    }

    void Session::Impl::initNameCache()
    {
        // Can be called multiple times
        if ( gCacheName ) return;

        gCacheName = new LLCacheName(gMessageSystem);
        gCacheName->addObserver(&callback_cache_name);
        gCacheName->localizeCacheName("waiting", LLTrans::getString("AvatarNameWaiting"));
        gCacheName->localizeCacheName("nobody", LLTrans::getString("AvatarNameNobody"));
        gCacheName->localizeCacheName("none", LLTrans::getString("GroupNameNone"));
        // Load stored cache if possible

        // Start cache in not-running state until we figure out if we have
        // capabilities for display name lookup
        LLAvatarNameCache* cache_inst = LLAvatarNameCache::getInstance();
        cache_inst->setUsePeopleAPI(gSavedSettings.getBOOL("UsePeopleAPI"));
        cache_inst->setUseDisplayNames(gSavedSettings.getBOOL("UseDisplayNames"));
        cache_inst->setUseUsernames(gSavedSettings.getBOOL("NameTagShowUsernames"));

        // <FS:CR> Legacy name/Username format
        LLAvatarName::setUseLegacyFormat(gSavedSettings.getBOOL("FSNameTagShowLegacyUsernames"));
        // <FS:CR> FIRE-6659: Legacy "Resident" name toggle
        LLAvatarName::setTrimResidentSurname(gSavedSettings.getBOOL("FSTrimLegacyNames"));
    }

    namespace
    {
        std::map<LLUUID, F64> sDisplayNameFetched;
        F64 sDisplayNameNextFetch = 0.0;

        void onDisplayNames(const LLSD& result)
        {
            if (!LLAvatarNameCache::instanceExists())
            {
                return;
            }
            const F64 expires = LLFrameTimer::getTotalSeconds() + 3600.0;
            const LLSD& agents = result["agents"];
            for (LLSD::array_const_iterator it = agents.beginArray(); it != agents.endArray(); ++it)
            {
                const LLSD& row = *it;
                LLUUID agent_id = row["id"].asUUID();
                if (agent_id.isNull())
                {
                    continue;
                }
                LLAvatarName av_name;
                av_name.fromLLSD(row);
                av_name.mExpires = expires;
                LLAvatarNameCache::getInstance()->insert(agent_id, av_name);
                LLVOAvatar::invalidateNameTag(agent_id);
            }
        }

        void fetchDisplayNames(LLViewerRegion* region)
        {
            const F64 now = LLFrameTimer::getTotalSeconds();
            if (now < sDisplayNameNextFetch || !LLAvatarName::useDisplayNames())
            {
                return;
            }
            sDisplayNameNextFetch = now + 1.0;
            std::string url = region->getCapability("GetDisplayNames");
            if (url.empty())
            {
                return;
            }
            if (url.back() != '/')
            {
                url += '/';
            }
            std::string query;
            for (LLCharacter* character : LLCharacter::sInstances)
            {
                LLVOAvatar* avatar = (LLVOAvatar*)character;
                if (avatar->isDead() || avatar->isControlAvatar() || avatar->getID().isNull())
                {
                    continue;
                }
                auto found = sDisplayNameFetched.find(avatar->getID());
                if (found != sDisplayNameFetched.end() && now - found->second < 3000.0)
                {
                    continue;
                }
                sDisplayNameFetched[avatar->getID()] = now;
                query += query.empty() ? "?ids=" : "&ids=";
                query += avatar->getID().asString();
                if (query.size() > 3500)
                {
                    break;
                }
            }
            if (!query.empty())
            {
                cf::http::callbackHttpGet(url + query, &onDisplayNames);
            }
        }
    }

    void Session::Impl::idleNameCache()
    {
        if (!gCacheName)
        {
            return;
        }

        // Neither old nor new name cache can function before agent has a region
        LLViewerRegion* region = gAgent.getRegion();
        if (!region)
        {
            return;
        }

        // deal with any queued name requests and replies.
        gCacheName->processPending();

        // Can't run the new cache until we have the list of capabilities
        // for the agent region, and can therefore decide whether to use
        // display names or fall back to the old name system.
        if (!region->capabilitiesReceived())
        {
            return;
        }

        LLAvatarNameCache::getInstance()->idle();
        fetchDisplayNames(region);
    }

    void Session::Impl::cleanupNameCache()
    {
        delete gCacheName;
        gCacheName = NULL;
    }

    void Session::Impl::sendCompleteAgentMovement()
    {
        Region* region = agentRegion();
        if (!region)
        {
            return;
        }
        LLStartUp::setStartupState(STATE_AGENT_SEND);
        LLMessageSystem* msg = gMessageSystem;
        msg->newMessageFast(_PREHASH_CompleteAgentMovement);
        msg->nextBlockFast(_PREHASH_AgentData);
        msg->addUUIDFast(_PREHASH_AgentID, agentID);
        msg->addUUIDFast(_PREHASH_SessionID, sessionID);
        msg->addU32Fast(_PREHASH_CircuitCode, msg->mOurCircuitCode);
        msg->sendReliable(region->host, USE_CIRCUIT_CODE_MAX_RETRIES, false,
                          F32Seconds(USE_CIRCUIT_CODE_TIMEOUT), nullptr, nullptr);
        gAssetStorage->setUpstream(region->host);
        gCacheName->setUpstream(region->host);
        // It is entirely possible that we may get the friends list _before_ we have the callbacks registered to process that.
        // This will lead to the friends list not being processed properly and online statuses not being updated appropriately at login.
        // So, we need to make sure that we have the callbacks registered before we get the friends list.
        // This appears to crop up on some systems somewhere between STATE_AGENT_SEND and STATE_INVENTORY_SEND.  It's happened to me a few times now.
        // -Geenz 2025-03-12
        LL_INFOS() << " AvatarTracker" << LL_ENDL;
        LLAvatarTracker::instance().registerCallbacks(gMessageSystem);

        LLStartUp::setStartupState( STATE_AGENT_WAIT );     // Go to STATE_AGENT_WAIT

        startupTimeout.reset();
    }

    void Session::Impl::sendRegionHandshakeReply(const LLHost& host, U32 flags)
    {
        LLMessageSystem* msg = gMessageSystem;
        msg->newMessage("RegionHandshakeReply");
        msg->nextBlock("AgentData");
        msg->addUUID("AgentID", agentID);
        msg->addUUID("SessionID", sessionID);
        msg->nextBlock("RegionInfo");
        msg->addU32("Flags", flags);
        msg->sendReliable(host, USE_CIRCUIT_CODE_MAX_RETRIES, false,
                          F32Seconds(USE_CIRCUIT_CODE_TIMEOUT), nullptr, nullptr);
    }

    void Session::Impl::sendAgentHeightWidth()
    {
        Region* region = agentRegion();
        if (!region)
        {
            return;
        }
        LLMessageSystem* msg = gMessageSystem;
        msg->newMessageFast(_PREHASH_AgentHeightWidth);
        msg->nextBlockFast(_PREHASH_AgentData);
        msg->addUUIDFast(_PREHASH_AgentID, agentID);
        msg->addUUIDFast(_PREHASH_SessionID, sessionID);
        msg->addU32Fast(_PREHASH_CircuitCode, msg->mOurCircuitCode);
        msg->nextBlockFast(_PREHASH_HeightWidthBlock);
        msg->addU32Fast(_PREHASH_GenCounter, 0);
        msg->addU16Fast(_PREHASH_Height, 1080);
        msg->addU16Fast(_PREHASH_Width, 1920);
        msg->sendReliable(region->host);
    }

    void Session::Impl::sendLogoutRequest()
    {
        Region* region = agentRegion();
        if (!region)
        {
            return;
        }
        LLMessageSystem* msg = gMessageSystem;
        LLAppViewer::instance()->setLogoutRequestSent(true);
        msg->newMessageFast(_PREHASH_LogoutRequest);
        msg->nextBlockFast(_PREHASH_AgentData);
        msg->addUUIDFast(_PREHASH_AgentID, agentID);
        msg->addUUIDFast(_PREHASH_SessionID, sessionID);
        msg->sendReliable(region->host);
    }


    Session& Session::instance()
    {
        static Session sSession;
        return sSession;
    }

    Session::Session()
        : mImpl(std::make_unique<Impl>())
    {
        mImpl->self = this;
    }

    Session::~Session() = default;

    int32_t Session::run(const Config& config, const std::function<void(int32_t)>& ready)
    {
        if (mShutDown)
        {
            ready(CF_ERR_SHUT_DOWN);
            return CF_ERR_SHUT_DOWN;
        }
        if (mStarted)
        {
            ready(CF_ERR_ALREADY);
            return CF_ERR_ALREADY;
        }
        mImpl->config = config;

        std::string error;
        bool ok = false;
        try
        {
            ok = mImpl->initialize(error);
        }
        catch (const std::exception& e)
        {
            error = e.what();
        }
        if (!ok)
        {
            emit(CF_EVENT_FATAL, 0, "libcrystalfrost failed to initialize: " + error);
            try { mImpl->cleanup(); } catch (...) {}
            mShutDown = true;
            ready(CF_ERR_INIT_FAILED);
            return CF_ERR_INIT_FAILED;
        }

        mStarted = true;
        ready(CF_OK);
        frameLoop();
        mShutDown = true;
        return CF_OK;
    }

    void Session::frameLoop()
    {
        try
        {
            while (!mQuit)
            {
                cf::tick_timing::begin(cf::tick_timing::CAMERA_MIRROR);
                camera_mirror::beginFrame(mImpl->emitter, mImpl->autopilotYawRate());
                cf::tick_timing::begin(cf::tick_timing::COMMANDS);
                mCommands.drain([](std::function<void()>& command) { command(); });
                mImpl->tick();
                cf::tick_timing::begin(cf::tick_timing::CAMERA_MIRROR);
                camera_mirror::endFrame(mImpl->emitter, mImpl->autopilotYawRate());
                cf::tick_timing::begin(cf::tick_timing::SLEEP);
                std::this_thread::sleep_for(FRAME_SLEEP);
                cf::tick_timing::endFrame();
                cf::memory_stats::tick(mImpl->fetcher.emittedBytes(), mImpl->fetcher.entryCount());
            }
        }
        catch (const std::exception& e)
        {
            emit(CF_EVENT_FATAL, 0, std::string("libcrystalfrost network thread failed: ") + e.what());
        }
        catch (...)
        {
            emit(CF_EVENT_FATAL, 0, "libcrystalfrost network thread failed with an unknown error");
        }

        try
        {
            mImpl->cleanup();
        }
        catch (...)
        {
        }
        mState = CF_STATE_IDLE;
    }

    void Session::post(std::function<void()> command)
    {
        mCommands.push(std::move(command));
    }

    int32_t Session::login(LoginRequest request)
    {
        if (mShutDown)
        {
            return CF_ERR_SHUT_DOWN;
        }
        if (!mStarted)
        {
            return CF_ERR_NOT_INITIALIZED;
        }
        if (mState != CF_STATE_IDLE)
        {
            return CF_ERR_BUSY;
        }
        post([this, request = std::move(request)]() mutable { mImpl->pendingLogin = std::move(request); });
        return CF_OK;
    }

    int32_t Session::logout()
    {
        if (mShutDown)
        {
            return CF_ERR_SHUT_DOWN;
        }
        if (!mStarted)
        {
            return CF_ERR_NOT_INITIALIZED;
        }
        if (mState == CF_STATE_IDLE || mState == CF_STATE_LOGGING_OUT)
        {
            return CF_ERR_BUSY;
        }
        post([this]() { mImpl->beginLogout(); });
        return CF_OK;
    }

    int32_t Session::state() const
    {
        if (mShutDown)
        {
            return CF_ERR_SHUT_DOWN;
        }
        if (!mStarted)
        {
            return CF_ERR_NOT_INITIALIZED;
        }
        return mState.load();
    }

    void Session::requestQuit()
    {
        mQuit = true;
    }


    void Session::onUseCircuitCodeAck(S32 result)
    {
        if (mState != CF_STATE_CONNECTING_REGION)
        {
            return;
        }
        if (result != LL_ERR_NOERR)
        {
            mImpl->finish(CF_EVENT_DISCONNECTED, "The region did not acknowledge our circuit code");
            return;
        }
        mImpl->sendCompleteAgentMovement();
    }

    void Session::onRegionHandshake()
    {
        LLMessageSystem* msg = gMessageSystem;
        const LLHost sender = msg->getSender();
        Region* region = mImpl->regionByHost(sender);
        if (!region)
        {
            return;
        }

        std::string sim_name;
        U8 sim_access = 0;
        LLUUID sim_owner;
        F32 water_height = 0.f;
        msg->getStringFast(_PREHASH_RegionInfo, _PREHASH_SimName, sim_name);
        msg->getU8Fast(_PREHASH_RegionInfo, _PREHASH_SimAccess, sim_access);
        msg->getUUIDFast(_PREHASH_RegionInfo, _PREHASH_SimOwner, sim_owner);
        msg->getF32Fast(_PREHASH_RegionInfo, _PREHASH_WaterHeight, water_height);

        static const char* const DETAIL[4] = { "TerrainDetail0", "TerrainDetail1", "TerrainDetail2", "TerrainDetail3" };
        static const char* const START[4] = { "TerrainStartHeight00", "TerrainStartHeight01",
                                              "TerrainStartHeight10", "TerrainStartHeight11" };
        static const char* const RANGE[4] = { "TerrainHeightRange00", "TerrainHeightRange01",
                                              "TerrainHeightRange10", "TerrainHeightRange11" };
        for (S32 i = 0; i < 4; ++i)
        {
            LLUUID detail;
            msg->getUUID("RegionInfo", DETAIL[i], detail);
            region->detailTextures[i] = detail.notNull() ? detail : composition::DEFAULT_DETAIL_TEXTURES[i];
            msg->getF32("RegionInfo", START[i], region->compositionParams.startHeight[i]);
            msg->getF32("RegionInfo", RANGE[i], region->compositionParams.heightRange[i]);
        }
        region->compositionParamsReady = true;
        region->compositionDirty = true;

        U32 reply_flags = REGION_HANDSHAKE_SUPPORTS_SELF_APPEARANCE | 0x1 | 0x2;
        if (LLViewerRegion* viewer_region = region->viewerRegion)
        {
            viewer_region->setName(sim_name);
            viewer_region->unpackRegionHandshake();
            reply_flags = viewer_region->getRegionHandshakeReplyFlags();
        }
        mImpl->sendRegionHandshakeReply(sender, reply_flags);
        region->handshakeDone = true;
        region->name = sim_name;
        region->waterHeight = water_height;

        mImpl->terrainMaterials.addRegion(region->handle, region->width, region->detailTextures,
                                          region->caps["ModifyRegion"].asString());

        LLSD info = LLSD::emptyMap();
        info["handle"] = handle_string(region->handle);
        info["is_agent"] = region->isAgent;
        info["name"] = sim_name;
        info["access"] = (S32)sim_access;
        info["owner"] = sim_owner;
        info["water_height"] = water_height;
        emit(CF_EVENT_REGION_HANDSHAKE, 0, sim_name, to_json(info));
    }

    void Session::onEnableSimulator()
    {
        if (mState != CF_STATE_CONNECTED && mState != CF_STATE_CONNECTING_REGION)
        {
            return;
        }
        LLMessageSystem* msg = gMessageSystem;
        U64 handle = 0;
        U32 ip = 0;
        U16 port = 0;
        msg->getU64Fast(_PREHASH_SimulatorInfo, _PREHASH_Handle, handle);
        msg->getIPAddrFast(_PREHASH_SimulatorInfo, _PREHASH_IP, ip);
        msg->getIPPortFast(_PREHASH_SimulatorInfo, _PREHASH_Port, port);
        LLHost host(ip, port);
        if (handle == mImpl->agentHandle || host.isInvalid())
        {
            return;
        }
        Region* existing = mImpl->regionByHandle(handle);
        if (existing && existing->host == host)
        {
            return;
        }

        Region* agent = mImpl->agentRegion();
        const U32 width = agent ? agent->width : 256;
        Region* region = mImpl->addRegion(handle, host, width, false);
        mImpl->connectCircuit(*region);
    }

    void Session::onLayerData()
    {
        LLMessageSystem* msg = gMessageSystem;
        Region* region = mImpl->regionByHost(msg->getSender());
        if (!region)
        {
            return;
        }
        U8 type = 0;
        msg->getU8Fast(_PREHASH_LayerID, _PREHASH_Type, type);
        if (type == '7' || type == '9')
        {
            const S32 wind_size = msg->getSizeFast(_PREHASH_LayerData, _PREHASH_Data);
            if (wind_size > 0)
            {
                std::vector<U8> wind(static_cast<size_t>(wind_size));
                msg->getBinaryDataFast(_PREHASH_LayerData, _PREHASH_Data, wind.data(), wind_size);
                mImpl->particles.onWindLayer(region->handle, wind.data(), wind_size);
            }
            return;
        }
        if (type != terrain::LAND_LAYER_CODE && type != terrain::AURORA_LAND_LAYER_CODE)
        {
            return;
        }
        const S32 size = msg->getSizeFast(_PREHASH_LayerData, _PREHASH_Data);
        if (size <= 0)
        {
            return;
        }
        std::vector<U8> data(static_cast<size_t>(size));
        msg->getBinaryDataFast(_PREHASH_LayerData, _PREHASH_Data, data.data(), size);
        terrain::decodeLand(mImpl->regions, *region, data.data(), size,
                            type == terrain::AURORA_LAND_LAYER_CODE);
        region->compositionDirty = true;
        region->terrainChanged.reset();
        region->probesDirty = true;
    }

    void Session::requestAttachmentDump()
    {
        mImpl->dumpAttachments.store(true);
    }

    void Session::setOcclusionResults(const cf_occlusion_result* results, int32_t count)
    {
        std::vector<cf_occlusion_result> frame;
        if (results && count > 0)
        {
            frame.assign(results, results + count);
        }
        mImpl->occlusionFrames.push(std::move(frame));
    }


    void Session::uiInput(std::string json)
    {
        post([json = std::move(json)]() { ui::bridge::input(json); });
    }

    void Session::setOccludedObjects(const uint32_t* object_ids, int32_t count)
    {
        std::vector<U32>& occluded = mImpl->occludedObjects.back();
        occluded.clear();
        if (object_ids && count > 0)
        {
            occluded.assign(object_ids, object_ids + count);
        }
        mImpl->occludedObjects.publish();
    }

    void Session::setCameraControl(int32_t mode)
    {
        camera_mirror::requestMode(mode == 2 ? 2 : (mode != 0 ? 1 : 0));
    }

    void Session::setCameraState(const cf_camera_state& state)
    {
        camera_mirror::setState(state);
    }

    void Session::cameraPick(const cf_camera_pick_request& request)
    {
        post([request]()
        {
            camera_mirror::pick(request, [](const cf_camera_pick_result& result)
            {
                Event event;
                event.type = CF_EVENT_CAMERA_PICK;
                event.data.resize(sizeof(result));
                std::memcpy(event.data.data(), &result, sizeof(result));
                events().push(std::move(event));
            });
        });
    }

    void Session::setAnimationControl(int32_t mode)
    {
        AnimationEmitter::requestMode(mode);
    }

    void Session::voiceCommand(voice::Command command)
    {
        post([command = std::move(command)]() { voice::apply(command); });
    }

    void Session::requestAnimationAsset(const uint8_t uuid[16])
    {
        LLUUID id;
        std::memcpy(id.mData, uuid, sizeof(id.mData));
        post([this, id]() { mImpl->emitter.animation().requestAsset(id); });
    }

    void Session::setDrawDistance(F32 metres)
    {
        mImpl->pendingDrawDistance.store(std::clamp(metres, 32.f, 1024.f));
    }

    void Session::setCamera(F32 x, F32 y, F32 z, F32 fx, F32 fy, F32 fz, F32 ux, F32 uy, F32 uz, F32 fov_degrees)
    {
        LLVector3 at(fx, fz, fy);
        LLVector3 up(ux, uz, uy);
        if (at.normalize() > 0.f && up.normalize() > 0.f)
        {
            Impl::AgentCamera view;
            view.center.set(x, z, y);
            view.at = at;
            view.up = up;
            view.left = up % at;
            view.left.normalize();
            view.fov = (fov_degrees > 1.f ? fov_degrees : 60.f) * DEG_TO_RAD;
            view.valid = true;
            mImpl->camera.back() = view;
            mImpl->camera.publish();
        }
    }

    void Session::onAgentMovementComplete()
    {
        LLMessageSystem* msg = gMessageSystem;
        const bool first_arrival = (mState == CF_STATE_CONNECTING_REGION);
        LLUUID agent_id;
        LLUUID session_id;
        msg->getUUIDFast(_PREHASH_AgentData, _PREHASH_AgentID, agent_id);
        msg->getUUIDFast(_PREHASH_AgentData, _PREHASH_SessionID, session_id);
        const bool ours = agent_id == mImpl->agentID && session_id == mImpl->sessionID && mImpl->agentID.notNull();
        U64 region_handle = 0;
        msg->getVector3Fast(_PREHASH_Data, _PREHASH_Position, mImpl->position);
        msg->getVector3Fast(_PREHASH_Data, _PREHASH_LookAt, mImpl->lookAt);
        msg->getU64Fast(_PREHASH_Data, _PREHASH_RegionHandle, region_handle);

        if (first_arrival && ours)
        {
            gAgent.setPositionAgent(mImpl->position);
            LLVector3 look_at = mImpl->lookAt;
            look_at.mV[VZ] = 0.f;
            if (look_at.normalize() > 0.f)
            {
                gAgent.resetAxes(look_at);
            }
        }

        process_agent_movement_complete(msg, nullptr);

        if (!ours || mState == CF_STATE_IDLE || !gAgent.getRegion() || gAgent.getRegion()->getHost() != msg->getSender())
        {
            return;
        }
        mImpl->circuitCheckTimer.reset();
        if (first_arrival)
        {
            gViewerWindow->setShowProgress(false, false);
            mImpl->setState(CF_STATE_CONNECTED);

            LLSD position = LLSD::emptyArray();
            position.append(mImpl->position.mV[VX]);
            position.append(mImpl->position.mV[VZ]);
            position.append(mImpl->position.mV[VY]);
            LLSD look_at = LLSD::emptyArray();
            look_at.append(mImpl->lookAt.mV[VX]);
            look_at.append(mImpl->lookAt.mV[VZ]);
            look_at.append(mImpl->lookAt.mV[VY]);

            LLSD info = LLSD::emptyMap();
            info["position"] = position;
            info["look_at"] = look_at;
            info["region_handle"] = handle_string(region_handle);
            emit(CF_EVENT_REGION_CONNECTED, 0, "Connected to region", to_json(info));
        }
    }

    void Session::onLogoutReply()
    {
        LLMessageSystem* msg = gMessageSystem;
        LLUUID agent_id;
        LLUUID session_id;
        msg->getUUIDFast(_PREHASH_AgentData, _PREHASH_AgentID, agent_id);
        msg->getUUIDFast(_PREHASH_AgentData, _PREHASH_SessionID, session_id);
        if (agent_id != mImpl->agentID || session_id != mImpl->sessionID)
        {
            return;
        }

        LLInventoryModel::update_map_t parents;
        S32 count = msg->getNumberOfBlocksFast( _PREHASH_InventoryData );
        for(S32 i = 0; i < count; ++i)
        {
            LLUUID item_id;
            msg->getUUIDFast(_PREHASH_InventoryData, _PREHASH_ItemID, item_id, i);

            if( (1 == count) && item_id.isNull() )
            {
                // Detect dummy item.  Indicates an empty list.
                break;
            }

            // We do not need to track the asset ids, just account for an
            // updated inventory version.
            LL_INFOS("Messaging") << "process_logout_reply itemID=" << item_id << LL_ENDL;
            LLInventoryItem* item = gInventory.getItem( item_id );
            if( item )
            {
                parents[item->getParentUUID()] = 0;
                gInventory.addChangedMask(LLInventoryObserver::INTERNAL, item_id);
            }
            else
            {
                LL_INFOS("Messaging") << "process_logout_reply item not found: " << item_id << LL_ENDL;
            }
        }
        mImpl->finish(CF_EVENT_LOGGED_OUT, "Logged out");
    }

    void Session::onEventQueueMessage(const std::string& sender, const std::string& name, const LLSD& body)
    {
        emit(CF_EVENT_EVENT_QUEUE, 0, name, to_json(body));
    }

    void Session::onEstablishAgentCommunication(const LLSD& body)
    {
        if (mState == CF_STATE_IDLE)
        {
            return;
        }
        mImpl->establishAgentCommunication(body);
    }

    void Session::onForceDisconnect(const std::string& message)
    {
        if (mState == CF_STATE_IDLE)
        {
            return;
        }
        mImpl->finish(CF_EVENT_DISCONNECTED, message);
    }

    void Session::onRequestQuit()
    {
        mImpl->requestQuit();
    }

    void Session::onKicked(const std::string& reason)
    {
        if (mState == CF_STATE_IDLE)
        {
            return;
        }
        mImpl->finish(CF_EVENT_DISCONNECTED, reason.empty() ? std::string("Disconnected by the grid") : reason);
    }

    void Session::onRegionDisabled()
    {
        if (mState == CF_STATE_IDLE)
        {
            return;
        }
        Region* region = mImpl->regionByHost(gMessageSystem->getSender());
        if (!region)
        {
            return;
        }
        if (!region->isAgent)
        {
            mImpl->removeRegion(region->handle);
            return;
        }
        if (mState == CF_STATE_LOGGING_OUT)
        {
            mImpl->finish(CF_EVENT_LOGGED_OUT, "Logged out");
            return;
        }
        mImpl->finish(CF_EVENT_DISCONNECTED, "The region closed the connection");
    }
}

//static
void LLStartUp::loadInitialOutfit( const std::string& outfit_folder_name,
                                   const std::string& gender_name )
{
    LL_DEBUGS() << "starting" << LL_ENDL;

    // Not going through the processAgentInitialWearables path, so need to set this here.
    LLAppearanceMgr::instance().setAttachmentInvLinkEnable(true);
    // Initiate creation of COF, since we're also bypassing that.
    gInventory.ensureCategoryForTypeExists(LLFolderType::FT_CURRENT_OUTFIT);
    LLAppearanceMgr::getInstance()->initCOFID();

    ESex gender;
    if (gender_name == "male")
    {
        LL_DEBUGS() << "male" << LL_ENDL;
        gender = SEX_MALE;
    }
    else
    {
        LL_DEBUGS() << "female" << LL_ENDL;
        gender = SEX_FEMALE;
    }

    if (!isAgentAvatarValid())
    {
        LL_WARNS() << "Trying to load an initial outfit for an invalid agent avatar" << LL_ENDL;
        return;
    }

    gAgentAvatarp->setSex(gender);

    // try to find the requested outfit or folder

    // -- check for existing outfit in My Outfits
    bool do_copy = false;
    LLUUID cat_id = findDescendentCategoryIDByName(
        gInventory.findCategoryUUIDForType(LLFolderType::FT_MY_OUTFITS),
        outfit_folder_name);

    // -- check for existing folder in Library
    if (cat_id.isNull())
    {
        cat_id = findDescendentCategoryIDByName(
            gInventory.getLibraryRootFolderID(),
            outfit_folder_name);
        if (!cat_id.isNull())
        {
            do_copy = true;
        }
    }

    if (cat_id.isNull())
    {
        // -- final fallback: create standard wearables
        LL_DEBUGS() << "standard wearables" << LL_ENDL;
        gAgentWearables.createStandardWearables();
    }
    else
    {
        bool do_append = false;
        LLViewerInventoryCategory *cat = gInventory.getCategory(cat_id);
        // Need to fetch cof contents before we can wear.
        if (do_copy)
        {
            callAfterCOFFetch(boost::bind(&LLAppearanceMgr::wearInventoryCategory, LLAppearanceMgr::getInstance(), cat, do_copy, do_append));
        }
        else
        {
            callAfterCategoryLinksFetch(cat_id, boost::bind(&LLAppearanceMgr::wearInventoryCategory, LLAppearanceMgr::getInstance(), cat, do_copy, do_append));
        }
        LL_DEBUGS() << "initial outfit category id: " << cat_id << LL_ENDL;
    }

    gAgent.setOutfitChosen(true);
// <FS:Ansariel> [Legacy Bake]
#ifdef OPENSIM
    if (LLGridManager::getInstance()->isInSecondLife())
#endif
// </FS:Ansariel> [Legacy Bake]
    gAgentWearables.sendDummyAgentWearablesUpdate();
}


LLHTTPRegistration<cf::LLEstablishAgentCommunication>
    gHTTPRegistrationEstablishAgentCommunication("/message/EstablishAgentCommunication");

namespace cf
{
    void eventQueueMessage(const std::string& sender, const std::string& name, const LLSD& body)
    {
        Session::instance().onEventQueueMessage(sender, name, body);
    }

    namespace teleport
    {
        LLViewerRegion* addRegion(const U64& region_handle, const LLHost& host, U32 region_size_x, U32 region_size_y)
        {
            return Session::instance().impl().worldAddRegion(region_handle, host, region_size_x);
        }

        void setSeedCapability(LLViewerRegion* regionp, const std::string& url)
        {
            Session::instance().impl().setSeedCapability(regionp, url);
        }

        void agentMovementCompleted()
        {
            Session::instance().impl().agentMovementCompleted = true;
        }

        void agentRegionChanged(LLViewerRegion* regionp, const LLVector3& shift, bool is_teleport)
        {
            if (regionp)
            {
                Session::instance().impl().agentRegionChanged(regionp, shift, is_teleport);
            }
        }

        void sendShapeToSim()
        {
            Session::instance().impl().sendAgentHeightWidth();
        }
    }
}
