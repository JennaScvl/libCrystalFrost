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
#include "llpreviewscript.h"          // LLLiveLSLEditor::processScriptRunningReply
#include "fsscriptlibrary.h"         // gScriptLibrary (the OpenSim script functions)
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
#include "cf_viewer_stats.h"
#include "cf_startup_login.h"     // llstartup.cpp's login states (port/)
#include "fspanellogin.h"
#include "lllogininstance.h"
#include "llsecapi.h"
#include <optional>
#include "cf_notify_bridge.h"
#include "cf_chat_model.h"
#include "cf_profile_model.h"        // libcrystalfrost: the profile windows (logout)
#include "llclassifiedinfo.h"
#include "llfloaterpay.h"            // libcrystalfrost: the pay windows (logout)
#include "llremoteparcelrequest.h"
#include "llstatusbar.h"
#include "fsfloatercontacts.h"
#include "fsfloaterim.h"
#include "fsfloaterimcontainer.h"
#include "fsfloaternearbychat.h"
#include "cf_camera_mirror.h"
#include "cf_tick_timing.h"
#include "cf_memory_stats.h"
#include "cf_msgapi.h"              // API 65: the generic message API
#include "cf_teleport_bridge.h"     // API 65: the C# teleport code's native half
#include "cf_media_bridge.h"        // API 67: the C# media code's native half
#include "cf_inventory_bridge.h"    // API 70: the C# LLInventoryModel mirror's native half
#include "cf_wearable_bridge.h"     // API 71: the C# appearance editor's native half
#include "cf_outfit_bridge.h"       // API 72: the C# outfit logic's native half

#include <algorithm>
#include <atomic>
#include <memory>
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
#include "fsfloatervoicecontrols.h"   // FSFloaterVoiceControls::sOnCurrentChannelChanged (llappviewer.cpp)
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

// The ported Firestorm object layer (port/, port/seams/).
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
#include "llviewermenu.h"   // dialog_refresh_all()
#include "llcallingcard.h"
#include "llgroupmgr.h"
#include "llagentbenefits.h"
#include "llproductinforequest.h"
#include "llexperiencecache.h"
#include "fsgrouptitleregionmgr.h"
#include "cf_group_model.h"     // the group windows' message handlers (port/cf_group_model.h)
#include "cf_search_model.h"    // the search window's reply handlers (port/cf_search_model.h)
#include "cf_world_map_model.h" // the world map (port/cf_world_map_model.h)
#include "cf_teleport.h"        // teleports and region crossings (port/cf_teleport.h)
#include "cf_toolbar_model.h"   // the toolbars (port/cf_toolbar_model.h)
#include "cf_menubar_model.h"
#include "cf_context_menu_model.h"   // the right-click menus (port/cf_context_menu_model.h)
#include "cf_statusbar_model.h" // the status bar (port/cf_statusbar_model.h)
#include "cf_navbar_model.h"    // the navigation bar (port/cf_navbar_model.h)
#include "llnavigationbar.h"
#include "lllocationhistory.h"
#include "llteleporthistory.h"
#include "cf_chiclet_model.h"   // the chiclet bar (port/cf_chiclet_model.h)
#include "lllandmark.h"         // LLLandmark::registerCallbacks
#include "lltracker.h"          // process_agent_movement_complete: the beacon's arrival
#include "llworldmapmessage.h"  // MapBlockReply, MapItemReply
#include "llmemorystream.h"     // the login response's home location
#include "llsdutil_math.h"
#include "llfloateravatarpicker.h"  // LLFloaterAvatarPicker::processAvatarPickerReply
#include "lleventnotifier.h"    // gEventNotifier (event reminders, EventInfoReply)
#include "lllogininstance.h"    // LLLoginInstance: the login response for ported code (port/seams/lllogininstance.h)
#include "lggcontactsets.h"
#include "llappearancemgr.h"
#include "llappviewer.h"
#include "llfloaterscriptrecover.h"  // libcrystalfrost: LLScriptRecoverQueue::recoverIfNeeded() (login complete)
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
#include "llviewertexlayer.h"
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
    // llgl.cpp LLGLManager::initGL() takes gGLManager.mVRAM from LLDXHardware (DXGI): the largest adapter's
    // dedicated video memory. libcrystalfrost has no GL context, so it asks DXGI itself (the texture budget slider's
    // maximum, Preferences > Graphics, and Firestorm's budget when FSLimitTextureVRAMUsage is off).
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
        // dxgi.dll stays loaded (as it does in Firestorm's process)
#endif
        gGLManager.mVRAM = vram_mb;
        gGLManager.mVRAMDetected = static_cast<S32>(vram_mb);
        LL_INFOS("libcrystalfrost") << "Video memory: " << vram_mb << " MB" << LL_ENDL;
    }

    // llviewermessage.cpp, verbatim but for the land holdings floater
    void process_places_reply(LLMessageSystem* msg, void** data)
    {
        LLUUID query_id;

        msg->getUUID("AgentData", "QueryID", query_id);
        if (query_id.isNull())
        {
            // CF-PORT-NEXT(LAND): LLFloaterLandHoldings::processPlacesReply(msg, data);
        }
        else if(gAgent.isInGroup(query_id))
        {
            cf::group::processPlacesReply(msg, data);  // LLPanelGroupLandMoney::processPlacesReply
        }
        else
        {
            LL_WARNS("Messaging") << "Got invalid PlacesReply message" << LL_ENDL;
        }
    }

    // llstartup.cpp, verbatim: whether the login response's benefits were read (process_login_success_response)
    bool mBenefitsSuccessfullyInit = false;

    // llstartup.cpp, verbatim
    void on_benefits_failed_callback(const LLSD& notification, const LLSD& response)
    {
        LL_WARNS("Benefits") << "Failed to load benefits information" << LL_ENDL;
    }

    // llstartup.cpp, verbatim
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

    // libcrystalfrost: logs the calling thread's stack (symbols from the DLLs' .pdb files beside them) when an LL_ERRS
    // or llassert ends a thread, so a failure in the field can be placed.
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
        // Mirrors gSavedSettings defaults used on this path.
        constexpr S32   USE_CIRCUIT_CODE_MAX_RETRIES = 3;      // UseCircuitCodeMaxRetries
        constexpr F32   USE_CIRCUIT_CODE_TIMEOUT     = 5.f;    // UseCircuitCodeTimeout
        constexpr F32   ACK_COLLECT_TIME             = 0.1f;   // AckCollectTime
        constexpr S32   COROUTINE_STACK_SIZE         = 524288; // CoroutineStackSize
        constexpr F32   CIRCUIT_HEARTBEAT_SECONDS    = 5.f;
        constexpr F32   CIRCUIT_TIMEOUT_SECONDS      = 100.f;
        constexpr F64   AGENT_UPDATE_INTERVAL        = 1.0;    // keep-alive rate when idle
        constexpr F64   REGION_CONNECT_TIMEOUT       = 120.0;
        constexpr F64   LOGOUT_TIMEOUT               = 6.0;    // LOGOUT_REQUEST_TIME
        constexpr int   SEED_CAP_ATTEMPTS            = 4;      // MAX_CAP_REQUEST_ATTEMPTS
        constexpr auto  FRAME_SLEEP                  = std::chrono::milliseconds(5);

        // Motion (CF_EVENT_FRAME): seconds on the renderer's clock. MSVC's steady_clock is QueryPerformanceCounter
        // scaled to nanoseconds, so this is QPC / QPF, as Unity's Stopwatch.GetTimestamp() / Frequency.
        F64 motionClock()
        {
            return std::chrono::duration<F64>(std::chrono::steady_clock::now().time_since_epoch()).count();
        }
        constexpr auto  MAINLOOP_WORK_SLICE          = std::chrono::milliseconds(5);
        constexpr F64   TERRAIN_BAKE_QUIET_SECONDS   = 0.5;    // wait for LayerData bursts to settle
        constexpr S32   MIN_DECODE_THREADS           = 2; // decode + BC encode + mesh unpack
        constexpr S32   MAX_DECODE_THREADS           = 6;

        // llstartup.cpp, verbatim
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

        // libcrystalfrost: the renderer's wording for warnings that only say "not ported yet" (a widget or panel class,
        // or a control's handler, that the port has not registered) or that Firestorm also logs on a normal run.
        // The log file keeps Firestorm's text. message: LLError's header (level, tags) then ": " then the text.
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

            if (starts("Could not create widget "))    // lluictrlfactory.cpp createChildren
            {
                static const std::regex re(R"re(^Could not create widget (\S+) with name (.*?) for (.*) \(line no\. (\d+)\)$)re");
                if (std::regex_match(text, m, re))
                {
                    const std::string where = m[2].length() ? m[2].str() + " in " + m[3].str() : "in " + m[3].str();
                    return header + "Not ported yet: widget type '" + m[1].str() + "' (" + where + ", line " + m[4].str() + ")";
                }
            }
            else if (starts("Panel class \""))          // llpanel.cpp
            {
                static const std::regex re(R"re(^Panel class "(.*)" not registered\.$)re");
                if (std::regex_match(text, m, re))
                {
                    return header + "Not ported yet: panel class '" + m[1].str() + "'";
                }
            }
            else if (starts("No callback found for: ")) // lluictrl.cpp initCommitCallback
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
            else if (text == "no settings found; loaded example.") // llautoreplace.cpp
            {
                return header + "AutoReplace: no saved settings yet, using the example list (expected on first run)";
            }
            return message;
        }

        // Forwards Firestorm's log output to the owner thread as events: cf_config.log_level and above (the default
        // level is at most INFO for the log file, see FileRecorder).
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

        // libcrystalfrost: the library's log file (Firestorm's RecordToFile, gDirUtilp's LL_PATH_LOGS/Firestorm.log):
        // INFO and above, each line stamped with UTC time to the millisecond, then level, tags, location and
        // function as Firestorm's log. LLError calls recorders one message at a time (its recorder mutex).
        class FileRecorder : public LLError::Recorder
        {
        public:
            explicit FileRecorder(const std::filesystem::path& path)
                : mFile(path, std::ios_base::out | std::ios_base::trunc)
            {
                showTime(false); // stamped here (LLError's utcTime has whole seconds)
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

        // libcrystalfrost: %LOCALAPPDATA%\CrystalFrost\logs (the folder beside the default disk cache,
        // %LOCALAPPDATA%\CrystalFrost\cache); the cache folder itself is configurable, so not derived from it.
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

        // Firestorm code checks LLApp's status (e.g. LLCoros stops every
        // coroutine while it reads "stopped", which is the default without
        // an instance). The viewer is an LLApp; we provide a minimal one.
        class HeadlessApp : public LLApp
        {
        public:
            bool init() override { return true; }
            bool cleanup() override { return true; }
            bool frame() override { return true; }
        };

        // LL_ERRS normally crashes the process. Throw instead so the network
        // thread can report the failure without taking Unity down with it.
        struct FatalError : public std::runtime_error
        {
            using std::runtime_error::runtime_error;
        };

        void emit(int32_t type, int32_t code, const std::string& text, const std::string& json = std::string())
        {
            events().push(type, code, text, json);
        }

        // ---- UDP / template message handlers (network thread) ----------

        void handle_region_handshake(LLMessageSystem*, void**)
        {
            Session::instance().onRegionHandshake();
        }

        // llstartup.cpp registers process_agent_movement_complete (port/cf_teleport_messages.cpp); the session keeps
        // its login bookkeeping around it (Session::onAgentMovementComplete).
        void handle_agent_movement_complete(LLMessageSystem*, void**)
        {
            Session::instance().onAgentMovementComplete();
        }

        // llappviewer.cpp, verbatim apart from the marked Crystal Frost option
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
            // Crystal Frost: anti-idle (CFAntiIdle, on by default) never sets Away from idling. RLVa's @allowidle=n
            // still enforces its 30 minutes, as below.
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

        // llworld.cpp LLEstablishAgentCommunication (verbatim validation): an event queue message; the session's
        // regions take the neighbour's seed capability.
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

        // The object and appearance handlers are Firestorm's (port/cf_object_messages.cpp). They only run
        // while a session has regions (an ObjectUpdate before the agent region exists has nowhere to go).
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

    // ====================================================================
    // Impl: everything that lives on the network thread.
    // ====================================================================
    struct Session::Impl
    {
        Session*                 self = nullptr;
        Config                   config;

        // Subsystems
        std::unique_ptr<HeadlessApp>       app;
        std::shared_ptr<LLError::Recorder> recorder;
        std::shared_ptr<LLError::Recorder> fileRecorder;      // libcrystalfrost.log
        std::unique_ptr<LL::WorkQueue>     mainloop;
        std::unique_ptr<LL::ThreadPool>    general;
        std::unique_ptr<LLPumpIO>          servicePump;
        bool                               commonInit = false;
        bool                               httpInit = false;
        bool                               messagingInit = false;
        bool                               objectLayerInit = false;  // the ported classes (see initObjectLayer)
        S64                                frame = 0;
        textures::Fetcher                  fetcher;
        Appearance                         appearance;        // system avatar body definitions
        RenderEmitter                      emitter;           // the render bridge
        ParticleEmitter                    particles;         // the particle sources, for the renderer
        LLTimer                            idleTimer;         // LLAppViewer::idle()'s idle_timer
        std::string                        cacheDir;          // the disk cache in use (configured or temporary)
        bool                               purgeCache = false; // LLAppViewer::mPurgeCache (PurgeCacheOnNextStartup)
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
        F64                      frameClock = 0.0;          // motionClock() at this frame's LLFrameTimer update
        F64                      cameraClock = -1.0;        // the frame clock of cameraPosition / cameraRotation
        LLVector3                cameraPosition;            // last frame's camera, Unity axes (measured rates)
        LLQuaternion             cameraRotation;
        LLVector3                cameraVelocity;            // how the camera moved over the last frame
        LLVector3                cameraTurnRate;
        // cf_set_camera_control is camera_mirror::mode() (cf_camera_mirror.h), as of this frame.
        F32                      autopilotYaw = 0.f;        // idle(): LLAgent::autoPilot()'s turn this frame, radians
        // The renderer camera's CF_EVENT_CAMERA_WORLD: how fast the autopilot turns the agent (radians/s, 0 when off).
        F32 autopilotYawRate() const
        {
            return (gAgent.getAutoPilot() && gFrameDTClamped > 0.f) ? autopilotYaw / gFrameDTClamped : 0.f;
        }
        bool                               fetcherInit = false;
        std::shared_ptr<const composition::Ramp> ramp;  // kept across sessions
        bool                               rampRequested = false;

        // Session (reset by teardown())
        U32                      generation = 0;
        LLUUID                   agentID;
        LLUUID                   sessionID;
        U64                      agentHandle = 0;
        RegionTable              regions;
        LLVector3                position;
        LLVector3                lookAt;
        LLTimer                  stateTimer;

        // llstartup.cpp's post-arrival states (idleStartup()), per login.
        LLSD                     loginResponse;                     // LLLoginInstance::getResponse()
        bool                     agentMovementCompleted = false;    // llstartup.cpp gAgentMovementCompleted
        LLTimer                  startupTimeout;                    // idle_startup()'s static LLTimer timeout
        LLFrameTimer             wearablesTimer;                    // STATE_WEARABLES_WAIT's static wearables_timer
        bool                     wearablesTimerStarted = false;
        bool                     savePerAccountSettings = false;    // LLAppViewer::mSavePerAccountSettings
        bool                     inStartup = false;                 // inside idleStartup() (see finish())
        bool                     inNetwork = false;                 // inside idle()'s message loop (see finish())
        bool                     finishPending = false;
        int32_t                  pendingFinishEvent = 0;
        std::string              pendingFinishReason;
        bool idleStartup();
        bool idleStartupStates();
        void doStartupFrame();
        void loadAccountSettings();
        void saveAccountSettings();

        // The renderer's draw distance (cf_set_draw_distance, any thread), applied on the main loop as the
        // RenderFarClip setting (its listener, handleRenderFarClipChanged, sets gAgentCamera.mDrawDistance).
        // < 0: none pending.
        std::atomic<F32>         pendingDrawDistance{ -1.f };
        std::atomic<bool>        dumpAttachments{ false };

        // Occlusion answers from the renderer, handed to the emitter each frame through lock-free hand-offs (the
        // renderer's thread never waits on this one): every rendered frame's answers in order (any thread), and the
        // newest occluded-object list (one writer thread; acquired = changed).
        cf::MpscList<std::vector<cf_occlusion_result>> occlusionFrames;     // one entry per rendered frame
        cf::LatestValue<std::vector<U32>>              occludedObjects;

        // Camera for AgentUpdate, SL axes, agent-region local (owner thread writes).
        struct AgentCamera
        {
            LLVector3 center;
            LLVector3 at{ 1.f, 0.f, 0.f };
            LLVector3 left{ 0.f, 1.f, 0.f };
            LLVector3 up{ 0.f, 0.f, 1.f };
            F32       fov = DEFAULT_FIELD_OF_VIEW;  // vertical, radians
            bool      valid = false;
        };
        bool landHeight(U64 handle, F32 x, F32 y, F32& height);
        // Written by setCamera() (one thread), read here: a wait-free triple buffer, so the writer never waits.
        cf::LatestValue<AgentCamera> camera;

        // Network thread: the newest camera the renderer reported (the last one when none arrived since).
        AgentCamera currentCamera()
        {
            const AgentCamera* fresh = camera.acquire();
            return fresh ? *fresh : *camera.current();
        }

        LLTimer                  circuitCheckTimer;
        LLTimer                  textureBudgetTimer;
        bool                     configCompress = true; // cf_config.texture_format: RGBA8 forces compression off

        // Firestorm's texture memory settings, read live (Preferences > Graphics): RenderMaxVRAMBudget while
        // FSLimitTextureVRAMUsage is on (else detected VRAM / RenderTextureVRAMDivisor), and
        // RenderCompressTextures. Each object's on-screen area is refreshed for the fetcher's sizing.
        void updateTextureBudget()
        {
            static LLCachedControl<bool> limit(gSavedSettings, "FSLimitTextureVRAMUsage", true);
            static LLCachedControl<U32> budget_mb(gSavedSettings, "RenderMaxVRAMBudget", 0);
            static LLCachedControl<bool> compress(gSavedSettings, "RenderCompressTextures", true);
            static LLCachedControl<U32> divisor(gSavedSettings, "RenderTextureVRAMDivisor", 1);
            // llviewertexture.cpp updateClass(): RenderMaxVRAMBudget when limited, else VRAM / RenderTextureVRAMDivisor
            // (at least 1024 MB); no VRAM figure: no budget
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

        // ---- lifecycle ----------------------------------------------------

        bool initialize(std::string& error);
        void tick();
        void cleanup();

        // ---- state --------------------------------------------------------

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
                // LLAppViewer::requestQuit(): the logout it asked for is over (cleanly, timed out or cut off), so the
                // viewer quits. The host owns the process.
                LLAppViewer::instance()->clearQuitRequested();
                emit(CF_EVENT_QUIT, 0, "quit");
            }
        }

        // LLAppViewer::requestQuit() (port/seams/llappviewer.cpp): log out, then quit (setState above).
        void requestQuit()
        {
            switch (state())
            {
            case CF_STATE_IDLE:
                setState(CF_STATE_IDLE);    // nothing to log out of: quit now
                break;
            case CF_STATE_LOGGING_OUT:
                break;                      // already on its way
            default:
                beginLogout();
                break;
            }
        }

        // ---- regions ------------------------------------------------------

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
        // Teleports and crossings (port/cf_teleport.h): LLWorld::addRegion() with Firestorm's reuse rule,
        // LLViewerRegion::setSeedCapability(), and the agent's move into another region.
        LLViewerRegion* worldAddRegion(U64 handle, const LLHost& host, U32 width);
        void    setSeedCapability(LLViewerRegion* viewer_region, const std::string& url);
        void    agentRegionChanged(LLViewerRegion* viewer_region, const LLVector3& shift, bool is_teleport);
        void    emitRegionAdded(const Region& region);
        void    connectCircuit(Region& region);
        void    scheduleTerrainBakes();
        void    onAgentCapabilities(const LLSD& caps);

        // ---- session flow -------------------------------------------------

        void beginLogin();
        // cf_login() (the test harness): fills the login panel and clicks Log In once the panel is shown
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

        // ---- outgoing messages -------------------------------------------

        void sendCompleteAgentMovement();
        void initNameCache();
        void idleNameCache();
        void cleanupNameCache();
        void sendRegionHandshakeReply(const LLHost& host, U32 flags);
        void sendAgentHeightWidth();
        void sendLogoutRequest();
    };

    // ---- lifecycle ----------------------------------------------------------

    bool Session::Impl::initialize(std::string& error)
    {
        LLError::initForApplication(config.data_dir, config.data_dir, false);
        // libcrystalfrost: INFO (Firestorm's default) at least, for the log file; the renderer still gets
        // config.log_level and above (EventRecorder).
        LLError::setDefaultLevel(std::min(LLError::LEVEL_INFO, to_ll_level(config.log_level)));
        startLogFile();
        // Every UDP message we don't handle yet would otherwise log a warning
        // from LLTemplateMessageReader::decodeData. On Windows LLError strips
        // the class from __FUNCTION__, so the key is the bare function name.
        LLError::setFunctionLevel("decodeData", LLError::LEVEL_ERROR);
        // ThreadPool asks the viewer's settings for pool sizes; there are none.
        LLError::setFunctionLevel("getConfiguredWidth", LLError::LEVEL_ERROR);
        // llcorehttp warns about every failed request; probing terrain IDs as
        // texture-or-material makes 403s expected. Our callers report real
        // failures (with the status) themselves.
        LLError::setFunctionLevel("stageAfterCompletion", LLError::LEVEL_ERROR);
        LLError::setFunctionLevel("onCompleted", LLError::LEVEL_ERROR);
        recorder = std::make_shared<EventRecorder>(to_ll_level(config.log_level));
        LLError::addRecorder(recorder);
        LLError::setFatalFunction([](const std::string& message)
        {
            logFatalStack();    // libcrystalfrost: where it failed (the renderer only sees the message)
            throw FatalError(message);
        });
        // llappviewer.cpp initLoggingAndGetLastDuration(): LLError::LLUserWarningMsg::setHandler(errorHandler). Firestorm's
        // handler shows an OS message box (missing files, out of memory) before the LL_ERRS that follows; the library
        // logs it, and the LL_ERRS ends initialization through the fatal function above.
        LLError::LLUserWarningMsg::setHandler([](const std::string& title, const std::string& message, S32 error_code)
        {
            LL_WARNS() << (title.empty() ? std::string("Fatal error") : title) << ": " << message << LL_ENDL;
        });

        app = std::make_unique<HeadlessApp>(); // sets status RUNNING, calls LLCommon::initClass()
        commonInit = true;
        if (!on_main_thread())
        {
            error = "Firestorm code ran on another thread before the network thread started";
            return false;
        }

        LLCoros::instance().setStackSize(COROUTINE_STACK_SIZE);
        // llappviewer.cpp: WorkQueue gMainloopWork("mainloop", 1024*1024);
        // "We don't want anyone, especially threads working on the graphics pipeline,
        // to have to block due to this WorkQueue being full."
        mainloop = std::make_unique<LL::WorkQueue>("mainloop", 1024 * 1024);
        general = std::make_unique<LL::ThreadPool>("General", 2);
        general->start();
        servicePump = std::make_unique<LLPumpIO>(gAPRPoolp);

        // LLAppViewer::init(): the per-user folders (Firestorm: %APPDATA%\Firestorm_x64; libcrystalfrost, the user's
        // choice: %APPDATA%\CrystalFrost) with user_settings and logs, before the settings load from them.
        // LL_PATH_CHARACTER is <app read-only data>/character (the data dir ships character/).
        gDirUtilp->initAppDirs("CrystalFrost", config.data_dir);

        // LLAppViewer::initConfiguration(): Firestorm's settings (gSavedSettings, the "Global" group, and the
        // gSavedPerAccountSettings defaults) first; the object layer, LLWorld, LLVOCache and gAgentCamera read them.
        if (!settings::load(config.data_dir, config.settings_overrides))
        {
            error = "Missing or unreadable app_settings/settings.xml or settings_per_account.xml in " + config.data_dir;
            return false;
        }
        // LLAppViewer::init(): tell the Coprocedure manager how to discover and store the pool sizes
        // (LLViewerAssetStorage's "AssetStorage" pool reads PoolSizeAssetStorage).
        LLCoprocedureManager::getInstance()->setPropertyMethods(
            std::bind(&LLControlGroup::getU32, std::ref(gSavedSettings), std::placeholders::_1),
            std::bind(&LLControlGroup::declareU32, std::ref(gSavedSettings), std::placeholders::_1, std::placeholders::_2, std::placeholders::_3, LLControlVariable::PERSIST_ALWAYS));
        // libcrystalfrost: STATE_FIRST until the first tick runs the login part of LLAppViewer::init() / STATE_FIRST
        // (cf::startup::init(), port/cf_startup_login.cpp)
        // llmessage's LLAvatarNameCache reads this one from the "Global" group.
        if (!gSavedSettings.controlExists("FSLegacyNameCacheExpiration"))
        {
            gSavedSettings.declareBOOL("FSLegacyNameCacheExpiration", false, "", LLControlVariable::PERSIST_NO);
        }

        // llversioninfo: the host's channel and version (RLVa reports them, @versionnew and the about text)
        LLVersionInfo::instance().set(config.channel, config.version_major, config.version_minor,
                                      config.version_patch, (U64)config.version_build);
        // llappviewer.cpp initWindow(): gWindowTitle (the app name; here the host's channel)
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

        // llstartup.cpp (STATE_FIRST): Load the throttle settings
        gViewerThrottle.load();

        // llstartup.cpp (STATE_FIRST): <FS:Ansariel> Notification not showing if hiding the UI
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
        // libcrystalfrost: the generic message API (API 65) reads the same templates; the teleport bridge's ops
        cf::msgapi::init(template_file);
        cf::teleport_bridge::init();
        cf::media_bridge::init();
        cf::inventory_bridge::init();
        cf::wearable_bridge::init();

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
        // llstartup.cpp register_viewer_callbacks(), after EnableSimulator / DisableSimulator (port/cf_teleport_messages.cpp)
        gMessageSystem->setHandlerFuncFast(_PREHASH_CrossedRegion,             process_crossed_region);
        // CF-CUT(TELEPORT-CS): process_teleport_finish moved to C# (unity/Runtime/Teleport/TeleportMessages.cs): the
        // client claims TeleportFinish with cf_msg_subscribe; until it does, the message is only logged
        gMessageSystem->setHandlerFuncFast(_PREHASH_TeleportFinish,            cf::msgapi::unclaimedHandler);
        gMessageSystem->setHandlerFuncFast(_PREHASH_LayerData, handle_layer_data);
        // llstartup.cpp register_viewer_callbacks()
        gMessageSystem->setHandlerFuncFast(_PREHASH_RegionInfo,                LLViewerRegion::processRegionInfo);
        gMessageSystem->setHandlerFuncFast(_PREHASH_SimulatorViewerTimeMessage,process_time_synch);
        // llstartup.cpp register_viewer_callbacks()
        gMessageSystem->setHandlerFuncFast(_PREHASH_ViewerEffect,              LLHUDManager::processViewerEffect);
        gMessageSystem->setHandlerFuncFast(_PREHASH_ObjectUpdate, when_connected<process_object_update>);
        gMessageSystem->setHandlerFuncFast(_PREHASH_ObjectUpdateCompressed, when_connected<process_compressed_object_update>);
        gMessageSystem->setHandlerFuncFast(_PREHASH_ObjectUpdateCached, when_connected<process_cached_object_update>);
        gMessageSystem->setHandlerFuncFast(_PREHASH_ImprovedTerseObjectUpdate, when_connected<process_terse_object_update_improved>);
        gMessageSystem->setHandlerFunc("KillObject", when_connected<process_kill_object>, NULL);
        gMessageSystem->setHandlerFuncFast(_PREHASH_AvatarAnimation, when_connected<process_avatar_animation>);
        gMessageSystem->setHandlerFuncFast(_PREHASH_ObjectAnimation, when_connected<process_object_animation>);
        gMessageSystem->setHandlerFuncFast(_PREHASH_AvatarAppearance, when_connected<process_avatar_appearance>);
        // llstartup.cpp register_viewer_callbacks(), in its order (restored with the right-click menus: sitting)
        gMessageSystem->setHandlerFuncFast(_PREHASH_CameraConstraint,          process_camera_constraint);
        gMessageSystem->setHandlerFuncFast(_PREHASH_AvatarSitResponse,         process_avatar_sit_response);
        gMessageSystem->setHandlerFuncFast(_PREHASH_SetFollowCamProperties,    process_set_follow_cam_properties);
        gMessageSystem->setHandlerFuncFast(_PREHASH_ClearFollowCamProperties,  process_clear_follow_cam_properties);
        {
            // llstartup.cpp register_viewer_callbacks(), in its order: the remaining handlers that are ported. (The
            // inventory handlers are LLInventoryModel::registerCallbacks(), STATE_INVENTORY_CALLBACKS.)
            LLMessageSystem* msg = gMessageSystem;
            msg->setHandlerFuncFast(_PREHASH_ChatFromSimulator,         process_chat_from_simulator);
            msg->setHandlerFuncFast(_PREHASH_ImprovedInstantMessage,    process_improved_im);
            msg->setHandlerFuncFast(_PREHASH_ScriptQuestion,            process_script_question);
            msg->setHandlerFuncFast(_PREHASH_ScriptRunningReply,        LLLiveLSLEditor::processScriptRunningReply);   // the script editors (port/llpreviewscript.cpp)
            // <FS:Techwolf Lupindo> area search
            //msg->setHandlerFuncFast(_PREHASH_ObjectProperties,            LLSelectMgr::processObjectProperties);
            msg->setHandlerFuncFast(_PREHASH_ObjectProperties,          process_object_properties, NULL);
            // </FS:Techwolf Lupindo> area search
            // <FS:Ansariel> Anti spam
            //msg->setHandlerFuncFast(_PREHASH_ObjectPropertiesFamily,  LLSelectMgr::processObjectPropertiesFamily);
            msg->setHandlerFuncFast(_PREHASH_ObjectPropertiesFamily,    process_object_properties_family, NULL);
            // libcrystalfrost: the renderer's description requests answered as CF_EVENT_OBJECT_DESCRIPTION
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
            msg->setHandlerFuncFast(_PREHASH_ReplyTaskInventory,        LLViewerObject::processTaskInv,  NULL);   // llstartup.cpp register_viewer_callbacks: the objects' contents

            msg->setHandlerFuncFast(_PREHASH_MoneyBalanceReply,         process_money_balance_reply);   // port/cf_money_messages.cpp
            msg->setHandlerFuncFast(_PREHASH_AvatarPropertiesReply, LLAvatarPropertiesProcessor::processAvatarLegacyPropertiesReply);
            msg->setHandlerFuncFast(_PREHASH_AvatarInterestsReply,  LLAvatarPropertiesProcessor::processAvatarInterestsReply);
            msg->setHandlerFuncFast(_PREHASH_AvatarGroupsReply,     LLAvatarPropertiesProcessor::processAvatarGroupsReply);
            msg->setHandlerFuncFast(_PREHASH_AvatarNotesReply,      LLAvatarPropertiesProcessor::processAvatarNotesReply);
            msg->setHandlerFuncFast(_PREHASH_AvatarPicksReply,      LLAvatarPropertiesProcessor::processAvatarPicksReply);
            msg->setHandlerFuncFast(_PREHASH_AvatarClassifiedReply, LLAvatarPropertiesProcessor::processAvatarClassifiedsReply);
            msg->setHandlerFuncFast(_PREHASH_UserInfoReply,                 process_user_info_reply);

            // llstartup.cpp register_viewer_callbacks(), after RegionHandshake (port/cf_teleport_messages.cpp)
            // CF-CUT(TELEPORT-CS): process_teleport_start / progress / failed / local moved to C#
            // (unity/Runtime/Teleport/TeleportMessages.cs): the client claims them with cf_msg_subscribe (client/cf_msgapi.h)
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
            // the group windows (port/cf_group_model.h): LLPanelGroupLandMoney's and LLPanelGroupNotices' handlers
            msg->setHandlerFuncFast(_PREHASH_GroupAccountSummaryReply,      cf::group::processGroupAccountSummaryReply);
            msg->setHandlerFuncFast(_PREHASH_GroupAccountDetailsReply,      cf::group::processGroupAccountDetailsReply);
            msg->setHandlerFuncFast(_PREHASH_GroupAccountTransactionsReply, cf::group::processGroupAccountTransactionsReply);
            msg->setHandlerFuncFast(_PREHASH_PlacesReply,                   process_places_reply);
            msg->setHandlerFuncFast(_PREHASH_GroupNoticesListReply,         cf::group::processGroupNoticesListReply);

            msg->setHandlerFuncFast(_PREHASH_AvatarPickerReply,             LLFloaterAvatarPicker::processAvatarPickerReply);

            // libcrystalfrost: Firestorm registers LLPanelDirBrowser::processDir*Reply, which hand each reply to the
            // legacy search's panel first (FSPanelSearch*::processSearchReply), then to LLFloaterDirectory's
            // ("legacy_search", not ported: port/cf_search_model.h)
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
            // llviewermessage.cpp process_script_teleport_request (llMapDestination): port/cf_world_map_model.h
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

        // llstartup.cpp, message system init: the xfer system, then the asset storage. Firestorm does this once
        // per run, as here (the message system lives as long as the library).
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
                region->compositionDirty = true; // bake with the decided weight rule
            }
        });
        return initObjectLayer(error);
    }

    // Firestorm's object layer, created once per process in the order LLAppViewer::init() and llstartup.cpp
    // (STATE_WORLD_INIT) create it. Firestorm runs the llstartup part once per login, but a Firestorm relog is
    // a new process; here the library outlives sessions, so it runs once and each logout resets per-session
    // state instead (see teardown()).
    bool Session::Impl::initObjectLayer(std::string& error)
    {
        // initConfiguration(): the volume manager.
        //LLVolumeMgr::initClass();
        LLVolumeMgr* volume_manager = new LLVolumeMgr();
        volume_manager->useMutex(); // LLApp and LLMutex magic must be manually enabled
        LLPrimitive::setVolumeManager(volume_manager);

        // gDirUtilp: LL_PATH_CACHE is the disk cache folder (the app folders were set up before the settings).
        gDirUtilp->setCacheDir(cacheDir);
        // llappviewer.cpp initConfiguration(): <FS:Ansariel> Sound cache
        if (!gDirUtilp->setSoundCacheDir(gSavedSettings.getString("FSSoundCacheLocation")))
        {
            LL_WARNS("AppCache") << "Unable to set sound cache location" << LL_ENDL;
            gSavedSettings.setString("FSSoundCacheLocation", "");
        }
        // initThreads(): the local file system thread (the audio decode manager writes its decoded sounds, the
        // .dsf files, through LLLFSThread::sLocal). Once per process (see cleanup()).
        static const bool enable_threads = true;
        LLLFSThread::initClass(enable_threads && true);
        // llstartup.cpp STATE_FIRST: the audio engine (client/cf_audio.cpp)
        cf::audio::create();
        // llappviewer.cpp LLAppViewer::init(): LLVoiceChannel::initClass(); LLVoiceClient::initParamSingleton(gServicePump);
        // LLVoiceClient's constructor runs LLWebRTCVoiceClient::init() -> initWebRTC(): llwebrtc::init(), the audio
        // device module and the "VoiceWebRTC" work queue (pumped by gIdleCallbacks). The pump is the Vivox module's
        // (OpenSim): its SLVoice socket reader runs on it, pumped by checkAllMessages() as in Firestorm. Without it
        // LLVivoxVoiceClient::connectToDaemon() waits for a pump forever.
        LLVoiceChannel::initClass();
        LLVoiceClient::initParamSingleton(servicePump.get());
        // <FS:Ansariel> [FS communication UI] (llappviewer.cpp, verbatim)
        LLVoiceChannel::setCurrentVoiceChannelChangedCallback( boost::bind( &FSFloaterVoiceControls::sOnCurrentChannelChanged, _1 ), true );
        // </FS:Ansariel> [FS communication UI]

        // initThreads(): mesh streaming and caching. Once per process: the repository thread runs until
        // LLApp::isExiting() (see cleanup()).
        gMeshRepo.init();
        objectLayerInit = true;     // from here on cleanup() shuts the object layer down

        // LLAppViewer::init(), after initThreads(): LLUI, the strings, LLWearableType's translation bridge (through
        // LLTrans), notifications (client/cf_ui.cpp).
        if (!ui::initClasses(error))
        {
            return false;
        }
        // LLAppViewer::init(), "Load settings files": the teleport screen's and failures' strings
        LLAgent::parseTeleportMessages("teleport_strings.xml");

        // settings_to_globals()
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

        // initCache(): the object cache, in <cache dir>/objectcache.
        if (!cacheDir.empty())
        {
            LLVOCache::initParamSingleton(false);   // read_only = mSecondInstance
            if (purgeCache)
            {
                // purgeCache(): LLVOCache::getInstance()->removeCache(LL_PATH_CACHE);
                LLVOCache::getInstance()->removeCache(LL_PATH_CACHE);
            }
            LLVOCache::getInstance()->initCache(LL_PATH_CACHE, 128, // CACHE_NUMBER_OF_REGIONS_FOR_OBJECTS
                                                17);                // getObjectCacheVersion()
        }

        // initWindow(): the pipeline and the texture manager (LLViewerWindow::initGLDefaults()).
        gPipeline.init();
        LLViewerTextureManager::init();
        LLViewerFetchedTexture::sDefaultImagep = LLViewerTextureManager::getFetchedTexture(IMG_DEFAULT);
        // libcrystalfrost: Firestorm's LLGridManager exists from the start (LLAppViewer::init, before the window); the
        // menus built with the UI ask it which grid this is (init_menus: isInSLBeta).
        LLGridManager::createInstance();
        // The rest of LLViewerWindow's construction and initBase(), the UI part: the UI images, the root view, the
        // chat console, main_view.xml (client/cf_ui.cpp). CF-PORT-NEXT(UI): the window size comes from Unity
        // through the UI bridge; until then the views are laid out for 1920x1080.
        if (!ui::initWindow(1920, 1080, error))
        {
            return false;
        }
        port_services::init(&fetcher);
        cf::sky_draw::setFetcher(&fetcher);   // the sky's textures
        cf::rlv_overlay::setFetcher(&fetcher); // RLVa @setoverlay's images
        // LLViewerTextureList::doPreloadImages(): the default particle image (the skins are known from initWindow())
        LLViewerFetchedTexture::sDefaultParticleImagep = LLViewerTextureManager::getFetchedTextureFromFile("pixiesmall.j2c");
        fetcher.setReadyListener([this](const LLUUID& id, S32, bool alpha_changed) { emitter.onTextureReady(id, alpha_changed); });

        // LLAppViewer::init(), after initWindow():
        // call all self-registered classes
        LLInitClassList::instance().fireCallbacks();

        LLFolderViewItem::initClass(); // SJB: Needs to happen after initWindow(), not sure why but related to fonts

        // LLAppViewer::loadKeyBindings(), verbatim but for the paths: Load User's bindings
        // (CF-PORT-NEXT(SETTINGS-PERSIST): no user settings folder: the default key_bindings.xml under data_dir)
        {
            std::string key_bindings_file = gDirUtilp->add(gDirUtilp->add(config.data_dir, "app_settings"), "key_bindings.xml");
            if (!gViewerInput.loadBindingsXML(key_bindings_file))
            {
                LL_WARNS("InitInfo") << "Unable to open default key bindings from " << key_bindings_file << LL_ENDL;
            }
            LLUrlRegistry::instance().setKeybindingHandler(&gViewerInput);
        }

        // LLAppViewer::init(): the simpletons.
        LLEnvironment::createInstance();
        LLWorld::createInstance();
        // CF-CUT(STATS): LLViewerStatsRecorder::createInstance();
        LLSelectMgr::createInstance();
        LLViewerCamera::createInstance();
        LLWorld::getInstance()->setLandHeightFunction([this](U64 handle, F32 x, F32 y, F32& height)
        {
            return landHeight(handle, x, y, height);
        });

        // llstartup.cpp STATE_WORLD_INIT
        gAgentCamera.init();
        LLDrawable::initClass();
        LLAvatarAppearance::initClass("avatar_lad.xml","avatar_skeleton.xml");
        LLViewerObject::initVOClasses();

        // The render bridge, before any drawable exists.
        emitter.init(&fetcher, &appearance, config.data_dir);
        particles.init(&fetcher, &emitter, config.data_dir);
        render::setBridge(&emitter);

        // libcrystalfrost test hook: CF_VISUAL_PARAMS_SELFTEST=1 builds the renderer visual parameter table
        // (CF_EVENT_VISUAL_PARAMS) from the avatar definitions, no avatar needed, and logs its counts.
        if (getenv("CF_VISUAL_PARAMS_SELFTEST"))
        {
            AnimationEmitter::selfTest(appearance);
        }

        gStartTime = totalTime();

        // libcrystalfrost test hook: CF_SKY_SELFTEST=1 builds the default sky (no region) and records one frame of it
        if (getenv("CF_SKY_SELFTEST"))
        {
            LLEnvironment::getInstance()->initSingleton();   // as llstartup.cpp STATE_SEED_CAP_GRANTED
            gSky.init();
            // a stand-in agent region (no circuit): the sky pass reads it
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
                // the water (API 56): the stand-in region's water, the hole water around it and the edge patches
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
            // the reflection probes (CF_SKY_SELFTEST): the stand-in region's terrain / water probes and the default
            // probe through Firestorm's manager, as a STATE_STARTED frame runs them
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

    // LLAppViewer::idle(), the parts that drive the object layer, in Firestorm's order.
    void Session::Impl::idle()
    {
        cf::tick_timing::begin(cf::tick_timing::FRAME_TIMERS);
        // Update frame timers
        LLFrameTimer::updateFrameTime();
        frameClock = motionClock();     // libcrystalfrost: the time this frame's motion is computed for (CF_EVENT_FRAME)
        LLFrameTimer::updateFrameCount();
        LLEventTimer::updateClass();
        LLSmoothInterpolation::updateInterpolants();
        F32 dt_raw = idleTimer.getElapsedTimeAndResetF32();
        autopilotYaw = 0.f;     // libcrystalfrost: the autopilot's turn this frame (CF_EVENT_CAMERA_WORLD), set below

        // Cap out-of-control frame times
        const F32 MIN_FRAME_RATE = 1.f;
        const F32 MAX_FRAME_RATE = 200.f;
        F32 frame_rate_clamped = dt_raw > 0.f ? 1.f / dt_raw : MAX_FRAME_RATE;
        frame_rate_clamped = llclamp(frame_rate_clamped, MIN_FRAME_RATE, MAX_FRAME_RATE);
        gFrameDTClamped = 1.f / frame_rate_clamped;
        // Global frame timer
        // Smoothly weight toward current frame
        gFPSClamped = (frame_rate_clamped + (4.f * gFPSClamped)) / 5.f;

        // CF-CUT(MISC): QuitAfterSeconds (a debug setting that quits after N seconds)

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

        ///////////////////////////////////
        //
        // Special case idle if still starting up
        //
        if (LLStartUp::getStartupState() < STATE_STARTED)
        {
            // Skip rest if idle startup returns false (essentially, no world yet)
            // CF-CUT(GL): gGLActive = true; / false
            if (!idleStartup())
            {
                return;
            }
        }

        F32 yaw = 0.f;              // radians

        cf::tick_timing::begin(cf::tick_timing::AGENT_UPDATE);
        if (!gDisconnected)
        {
            // CF-CUT(MISC): LLWorld::setSpaceTimeUSec() (Update spaceserver timeinfo)

            //////////////////////////////////////
            //
            // Update simulator agent state
            //

            static LLCachedControl<bool> rotateRight(gSavedSettings, "RotateRight");
            if (rotateRight)
            {
                gAgent.moveYaw(-1.f);
            }

            {
                // Handle automatic walking towards points
                // CF-CUT(MISC): gAgentPilot.updateTarget(); (the recorded agent pilot)
                gAgent.autoPilot(&yaw);
                autopilotYaw = yaw;     // libcrystalfrost: see above
            }

            send_agent_update(false);

            // After calling send_agent_update() in the mainloop we always clear
            // the agent's ephemeral ControlFlags (whether an AgentUpdate was
            // actually sent or not) because these will be recomputed based on
            // real-time key/controller input and resubmitted next frame.
            gAgent.resetControlFlags();

            // llappviewer.cpp idle(): "Update session stats every large chunk of time" (send_viewer_stats(false) every
            // SEND_STATS_PERIOD; LL's Third-Party Viewer Policy 2.h)
            cf::viewer_stats::idle();
        }

        cf::tick_timing::begin(cf::tick_timing::NETWORK);
        // llappviewer.cpp idle(): "Network processing": idleNameCache(); idleNetwork();
        idleNameCache();

        // idleNetwork(): message processing (object updates and cache probes run inside it).
        {
            LockMessageChecker lmc(gMessageSystem);
            inNetwork = true;
            while (lmc.checkAllMessages(frame, servicePump.get()))
            {
                // llappviewer.cpp idleNetwork(): if (gDoDisconnect) break; (a forced disconnect stops processing).
                // libcrystalfrost: a handler that ended the session (finish(), deferred below) is the disconnect. The
                // logout reply is not: Firestorm's process_logout_reply() only calls forceQuit(), so the frame's
                // remaining messages are still processed for the session.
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
            // libcrystalfrost: Firestorm's disconnect or quit ends the process here; the session ends once the message
            // loop is done, and nothing below runs on the torn-down world.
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
        // Hand any terrain changed this frame to the renderer, batched (gVLManager's job in Firestorm).
        terrain::flushDirty(regions);

        if (!gAgent.getRegion())
        {
            return;     // no session: nothing below has a world to run on
        }

        cf::tick_timing::begin(cf::tick_timing::CALLBACKS);
        // update_statistics() -> LLWorld::requestCacheMisses()
        LLWorld::getInstance()->requestCacheMisses();

        ////////////////////////////////////////
        //
        // Handle the regular UI idle callbacks as well as
        // hover callbacks
        //
        {
            // Do event notifications if necessary.  Yes, we may want to move this elsewhere.
            gEventNotifier.update();

            // LLAttachmentsMgr::onIdle and LLAppearanceMgr::onIdle (LLAppearanceMgr's constructor), the inventory
            // background fetch, doOnIdle*() callbacks.
            gIdleCallbacks.callFunctions();
            gInventory.idleNotifyObservers();
            LLAvatarTracker::instance().idleNotifyObservers();
        }

        // llappviewer.cpp idle(): Check for away from keyboard, kick idle agents.
        // be sane and only check for afk 1nce
        idle_afk_check();

        if (gDisconnected)
        {
            return;
        }

        // llappviewer.cpp idle(), verbatim but for the cut
        if (gTeleportDisplay)
        {
            if (gAgent.getTeleportState() == LLAgent::TELEPORT_ARRIVING)
            {
                // Teleported, but waiting for things to load, start processing surface data
                // CF-CUT(MISC): gVLManager.unpackData(); (the session decodes LayerData as it arrives)
                {
                    const F32 max_region_update_time = .001f; // 1ms
                    LLWorld::getInstance()->updateRegions(max_region_update_time);
                }
            }

            return;
        }

        ///////////////////////////////////////
        // Agent and camera movement
        //
        cf::tick_timing::begin(cf::tick_timing::AGENT);
        LLCoordGL current_mouse = gViewerWindow ? gViewerWindow->getCurrentMouse() : LLCoordGL();

        {
            // After agent and camera moved, figure out if we need to
            // deselect objects.
            LLSelectMgr::getInstance()->deselectAllIfTooFar();

        }

        {
            // Handle pending gesture processing
            // CF-PORT-NEXT(gestures): LLGestureMgr::instance().update();

            gAgent.updateAgentPosition(gFrameDTClamped, yaw, current_mouse.mX, current_mouse.mY);
        }

        cf::tick_timing::begin(cf::tick_timing::OBJECTS);
        gObjectList.update(gAgent);

        // Deletes objects...
        // Has to be done after doing idleUpdates (which can kill objects)
        gObjectList.cleanDeadObjects();
        LLDrawable::cleanupDeadDrawables();

        // llappviewer.cpp idle(): "Update/send HUD effects" (at this point, HUD effects may clean up some references
        // to dead objects)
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
        // CF-CUT(MISC): gAgentPilot's camera; CF-CUT(JOYSTICK): the flycam (LLViewerJoystick::moveFlycam())
        // gAgentCamera.updateCamera() (or the renderer's debug free camera: see updateCamera())
        updateCamera();

        // objects and camera should be in sync, do LOD calculations now
        gObjectList.updateApparentAngles(gAgent);

        // llappviewer.cpp mainloop: LLLFSThread::updateClass(1) every frame. Its thread sleeps until this wakes it
        // (LLQueuedThread::updateQueue() unpauses it while requests are pending): the decoded sounds' .dsf writes.
        LLLFSThread::updateClass(1);

        // llappviewer.cpp "audio update": volumes, the listener, gAudiop->idle() (CF_EVENT_SOUNDS)
        cf::audio::idle();
        // voice for the renderer: status, devices, participants and the state snapshot (client/cf_voice.cpp)
        cf::voice::idle();
    }

    // llstartup.cpp do_startup_frame(), verbatim minus display_startup().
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
            while (lmc.checkAllMessages(gFrameCount, servicePump.get()))   // libcrystalfrost: gServicePump is the session's
            {
                // CF-CUT(MISC): if (gDoDisconnect) break; (LLAppViewer's forced disconnect; the session ends a session
                //               through finish(), deferred to the end of idleStartup())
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
        // CF-CUT(GL): display_startup(); (draws the login progress screen)
    }

    // LLAppViewer::idle()'s idle_startup() call. libcrystalfrost: a handler run by do_startup_frame() may end the session
    // (kicked, region closed, logout reply). Firestorm's disconnect ends the process; here finish() (teardown) waits
    // until the state's body has returned, so the body never runs on a torn-down session.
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

    // llstartup.cpp idle_startup(), the states from STATE_AGENT_WAIT on, verbatim minus UI, RLVa and stats (marked).
    // Returns false to skip other idle processing. Should only return true when all initialization done.
    bool Session::Impl::idleStartupStates()
    {
        // libcrystalfrost: llstartup.cpp's globals and statics, and the session's equivalents of what they come from.
        const F32 PRECACHING_DELAY = gSavedSettings.getF32("PrecachingDelay");
        LLTimer& timeout = startupTimeout;                          // static LLTimer timeout;
        bool& gAgentMovementCompleted = agentMovementCompleted;     // llstartup.cpp global
        std::string& sInitialOutfit = LLStartUp::getInitialOutfitName();
        std::string& sInitialOutfitGender = LLStartUp::getInitialOutfitGender();
        auto do_startup_frame = [this]() { doStartupFrame(); };

        // libcrystalfrost: the states before STATE_AGENT_WAIT are the session's own login flow (loginFlow(), the seed
        // capability request, the circuit handlers and sendCompleteAgentMovement()); the rest of idle() runs for them.
        // libcrystalfrost: no session (STATE_LOGIN_WAIT: before the first login, after a failed login and after each
        // logout). Firestorm's idle_startup() returns false at the login screen, so nothing else in idle() runs, the
        // message loop included: late packets from the last session's sims are not processed for a session that is gone.
        if (LLStartUp::getStartupState() <= STATE_LOGIN_WAIT
            || LLStartUp::getStartupState() == STATE_LOGIN_CONFIRM_NOTIFICATON)   // a failed login's notification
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

            // libcrystalfrost: the STATE_AGENT_WAIT_TIMEOUT (240 s) logout is the session's REGION_CONNECT_TIMEOUT (120 s,
            // tick()), which ends the login first.
            // CF-CUT(UI): the LoginPacketNeverReceived notifications.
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
            // CF-PORT-NEXT(mutes): LL_INFOS() << "Requesting Mute List" << LL_ENDL;
            //             LLMuteList::getInstance()->requestFromServer(gAgent.getID());

            // Get L$ and ownership credit information
            LL_INFOS() << "Requesting Money Balance" << LL_ENDL;
            LLStatusBar::sendMoneyBalanceRequest();
            // CF-CUT(UI): LLBuyCurrencyHTML::checkFeatureFlag();

            // <FS:Ansariel> Moved before inventory creation.
            // request all group information
            LL_INFOS("Agent_GroupData") << "GROUPDEBUG: Requesting Agent Data during startup" << LL_ENDL;
            gAgent.sendAgentDataUpdateRequest();
            // </FS:Ansariel>

            do_startup_frame();

            // Inform simulator of our language preference
            // CF-PORT-NEXT(agent): LLAgentLanguage::update();

            do_startup_frame();
            // unpack thin inventory
            LLSD response = loginResponse;  // LLLoginInstance::getInstance()->getResponse();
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

            LLSD response = loginResponse;  // LLLoginInstance::getInstance()->getResponse();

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

            LLSD response = loginResponse;  // LLLoginInstance::getInstance()->getResponse();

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
                    //{
                    //  show_hud = true;
                    //}
                }
            }
            do_startup_frame();

            // Either we want to show tutorial because this is the first login
            // to a Linden Help Island or the user quit with the tutorial
            // visible.  JC
            if (show_hud || gSavedSettings.getBOOL("ShowTutorial"))
            {
                // CF-CUT(UI): LLFloaterReg::showInstance("hud", LLSD(), false);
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
                // CF-CUT(UI): LLNotificationsUtil::add("InventoryUnusable");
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
            // (libcrystalfrost: as Firestorm, so that LLSidepanelInventory::postBuild hooks updateInbox to the login
            // completed signal: the Received Items list is set up when login completes)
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
                // CF-CUT(NETMAP): the connection-speed estimate (LLLoginInstance::getLastTransferRateBPS() ->
                //                 gViewerThrottle.setMaxBandwidth(); the login transfer rate is not measured)

                // CF-CUT(UI): if (gSavedSettings.getBOOL("ShowHelpOnFirstLogin")) gSavedSettings.setBOOL("HelpFloaterOpen", true);

                // Set the show start location to true, now that the user has logged
                // on with this install.
                gSavedSettings.setBOOL("ShowStartLocation", true);

                // <FS:Ansariel> [FS Communication UI]
                // libcrystalfrost: LLFloaterReg::toggleInstanceOrBringToFront("fs_im_container"); -> the renderer's
                // conversations window (port/cf_chat_model.h)
                cf::chat::showWindow("fs_im_container", LLSD(), true, true);
                // </FS:Ansariel> [FS Communication UI]
            }

            do_startup_frame();

            // Load stored local environment if needed.
            LLEnvironment::instance().loadFromSettings();

            // *TODO : Uncomment that line once the whole grid migrated to SLM and suppress it from LLAgent::handleTeleportFinished() (llagent.cpp)
            //check_merchant_status();

            do_startup_frame();

            // CF-CUT(UI): <FS:CR> FSFirstRunAfterSettingsRestore: the conversation-log setting conversion
            //             (LogInstantMessages -> KeepConversationLogTranscript)
            do_startup_frame();

            // CF-CUT(UI): if (gSavedSettings.getBOOL("HelpFloaterOpen")) LLViewerHelp::instance().showTopic("");

            do_startup_frame();

            LLFloaterReg::showInitialVisibleInstances();
            // libcrystalfrost: the same for the renderer's windows (not in LLFloaterReg's build map; port/cf_chat_model.h)
            cf::chat::showInitialVisibleWindows();
            // CF-CUT(UI): LLFloaterGridStatus::getInstance()->startGridStatusTimer();

            do_startup_frame();

            // CF-CUT(UI): <FS:Ansariel> [FS Login Panel] NextLoginLocation: cleared and gSavedSettings saved to
            //             ClientSettingsFile (the library does not keep the user's global settings file)

            do_startup_frame();
            // JC: Initializing audio requests many sounds for download.
            init_audio();
            do_startup_frame();

            // JC: Initialize "active" gestures.  This may also trigger
            // many gesture downloads, if this is the user's first
            // time on this machine or -purge has been run.
            LLSD gesture_options
                = loginResponse["gestures"];    // LLLoginInstance::getInstance()->getResponse("gestures");
            if (gesture_options.isDefined())
            {
                LL_DEBUGS("AppInit") << "Gesture Manager loading " << gesture_options.size()
                    << LL_ENDL;
                // CF-PORT-NEXT(gestures): for each {item_id, asset_id} (both not null):
                //             LLGestureMgr::instance().activateGestureWithAsset(item_id, asset_id, no_inform_server = false,
                //             no_deactivate_similar = false); then LLGestureMgr::instance().setFetchIDs(item_ids) and
                //             startFetch() (LLGestureMgr is a seam).
            }
            // CF-CUT(GL): gDisplaySwapBuffers = true;
            do_startup_frame();

            LLMessageSystem* msg = gMessageSystem;
            msg->setHandlerFuncFast(_PREHASH_SoundTrigger,              when_connected<process_sound_trigger>);
            msg->setHandlerFuncFast(_PREHASH_PreloadSound,              when_connected<process_preload_sound>);
            msg->setHandlerFuncFast(_PREHASH_AttachedSound,             when_connected<process_attached_sound>);
            msg->setHandlerFuncFast(_PREHASH_AttachedSoundGainChange,   when_connected<process_attached_sound_gain_change>);

            LL_DEBUGS("AppInit") << "Initialization complete" << LL_ENDL;

            // CF-CUT(STATS): "Scene Load Started", gRenderStartTime.reset(); gForegroundTime.reset();

            // HACK: Inform simulator of window size.
            // Do this here so it's less likely to race with RegisterNewAgent.
            // TODO: Put this into RegisterNewAgent
            // JC - 7/20/2002
            // libcrystalfrost: gViewerWindow->sendShapeToSim() is the session's sendAgentHeightWidth(), sent on arrival
            //               (onAgentMovementComplete()).

            // CF-CUT(UI): LLPresetsManager::getInstance()->createMissingDefault(PRESETS_CAMERA);

            // CF-CUT(UI): if (!gAgent.isFirstLogin()): RestoreCameraPosOnLogin (the camera is the renderer's) and the
            //             AvatarMovedDesired / AvatarMovedHome / AvatarMovedLast notifications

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
                // CF-CUT(GL): update_texture_fetch(); (the library's texture fetcher runs every frame, tick())
                // CF-CUT(UI): set_startup_status(0.60f + 0.30f * timeout_frac, LLTrans::getString("LoginPrecaching"), gAgent.mMOTD);
                do_startup_frame();
            }

            return true;
        }

        if (STATE_WEARABLES_WAIT == LLStartUp::getStartupState())
        {
            // libcrystalfrost: Firestorm's "static LLFrameTimer wearables_timer;" starts the first time this state runs (once
            // per process, i.e. once per login); the library's is restarted at each login's first run.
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
                //
                // *NOTE: We might hit this case even if we have an
                // initial outfit, but if the load hasn't started
                // already then something is wrong so fall back
                // to generic outfits. JC
                // CF-CUT(UI): LLNotificationsUtil::add("WelcomeChooseSex", LLSD(), LLSD(), callback_choose_gender);
                //             (the answer calls LLStartUp::loadInitialOutfit() with DefaultMaleAvatar / DefaultFemaleAvatar)
                LLStartUp::setStartupState( STATE_CLEANUP );
            }

            do_startup_frame();

            if (gAgent.isOutfitChosen() && (wearables_time > MAX_WEARABLES_TIME))
            {
                if (gInventory.isInventoryUsable())
                {
                    // CF-CUT(UI): LLNotificationsUtil::add("ClothingLoading");
                }
                // CF-CUT(STATS): record(LLStatViewer::LOADING_WEARABLES_LONG_DELAY, wearables_time);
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
            // CF-CUT(UI): set_startup_status(1.0, "", "");
            do_startup_frame();

            if (!mBenefitsSuccessfullyInit)
            {
                LLNotificationsUtil::add("FailedToGetBenefits", LLSD(), LLSD(), boost::bind(on_benefits_failed_callback, _1, _2));
            }

            // CF-CUT(MISC): <FS:TT> Client LSL Bridge (UseLSLBridge -> FSLSLBridge::instance().initBridge())

            // CF-CUT(UI): <FS:Ansariel> Favorite Wearables: FSFloaterWearableFavorites::initCategory();

            // <FS:Ansariel> Bypass the calling card sync-crap to create the agent's calling card
            if (!gSavedSettings.getBOOL("FSCreateCallingCards"))
            {
                // CF-PORT-NEXT(friends): LLFriendCardsManager::createAgentCallingCard();
            }

            // CF-CUT(UI): the world map's inventory and friends observers; the viewer window's cursor, busy count,
            //             setStartupComplete() and progress cancel button
            do_startup_frame();

            // We're not away from keyboard, even though login might have taken
            // a while. JC
            gAgent.clearAFK();

            // Have the agent start watching the friends list so we can update proxies
            gAgent.observeFriends();
            // libcrystalfrost: llstartup.cpp's "Let the map know about the inventory" (observeInventory / observeFriends;
            // Firestorm does it a few lines up, after the calling card) - port/cf_world_map_model.h
            cf::worldmap::startupDone();

            // CF-CUT(MISC): StatsAutoRun / gAgentPilot playback
            // CF-CUT(UI): show_debug_menus();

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

            // CF-CUT(UI): <FS:PP> Group favorites / pinning: FSFavoriteGroups::getInstance()->loadFavorites();

            LLStartUp::setStartupState( STATE_STARTED );
            do_startup_frame();

            // CF-CUT(MISC): <FS:Ansariel> Draw Distance stepping (FSRenderFarClipStepping): the draw distance is the
            //               renderer's (cf_set_draw_distance)

            audio_update_volume();

            // CF-CUT(UI): gFocusMgr.setKeyboardFocus(NULL);

            // LLAppViewer::instance()->handleLoginComplete(): the login completed signal (RLVa's onLoginComplete())
            LLAppViewer::instance()->mOnLoginCompleted();
            // LLAppViewer::instance()->handleLoginComplete(), its non-UI line:
            // we logged in successfully, so save settings on logout
            // LLAppViewer::handleLoginComplete(), verbatim:
// [SL:KB] - Patch: Build-ScriptRecover | Checked: 2011-11-24 (Catznip-3.2.0) | Added: Catznip-3.2.0
            LLScriptRecoverQueue::recoverIfNeeded();
// [/SL:KB]
            LL_DEBUGS() << "Login successful, per account settings will be saved on log out." << LL_ENDL;
            savePerAccountSettings = true;

            // CF-CUT(UI): LLAgentPicksInfo::getInstance()->requestNumberOfPicks();

            // <FS:Ansariel> [FS communication UI]
            FSFloaterIM::initIMFloater();
            // </FS:Ansariel> [FS communication UI]
            do_startup_frame();

            // CF-CUT(MISC): LLPathfindingManager::getInstance()->initSystem();

            // libcrystalfrost: Firestorm calls it unguarded (the agent's avatar always exists by now there).
            if (isAgentAvatarValid())
            {
                gAgentAvatarp->sendHoverHeight();
            }

            // CF-CUT(UI): look for parcels we own (send_places_query(..., DFQ_AGENT_OWNED, ...))

            // CF-CUT(STATS): LLUIUsage::instance().clear(); LLPerfStats::StatsRecorder::setAutotuneInit();

            // CF-CUT(UI): Display Avatar Welcome Pack the first time a user logs in

            //// We're successfully logged in.
            // 2025-06 Moved lower down in the state machine so the Avatar Welcome Pack
            // floater display can be triggered correctly.
            gSavedSettings.setBOOL("FirstLoginThisInstall", false);

            // CF-CUT(UI): FIRE-6643 MOTD to nearby chat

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
            // CF-CUT(MISC): AutoQueryGridStatus (grid status RSS)

            return true;
        }

        return true;
    }

    // llviewerdisplay.cpp display(), the parts that drive the object layer, in Firestorm's order.
    void Session::Impl::display()
    {
        gFrameCount++;

        if (!gAgent.getRegion())
        {
            return;
        }

        cf::tick_timing::begin(cf::tick_timing::PICK);
        // llviewerdisplay.cpp display(): "Picking" (the picks the tools scheduled: LLViewerWindow::pickAsync())
        if (gViewerWindow)
        {
            gViewerWindow->performPick();
        }

        // llviewerdisplay.cpp display(), after the startup bail-out (STATE_STARTED): "Display start screen if we're
        // teleporting" (the progress screen is the renderer's, port/cf_progress_model.h), then the draw distance
        // stepping after a teleport. CF-PORT-NEXT(UI): the logout and RestoreGL branches of the same chain are the
        // progress screen owner's.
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
        // "Update Geom": 50 ms/second update time
        const F32 max_geom_update_time = 0.005f*10.f*gFrameIntervalSeconds.value();
        gPipeline.createObjects(max_geom_update_time);
        gPipeline.processPartitionQ();
        gPipeline.updateGeom(max_geom_update_time);

        gPipeline.updateGL();

        //Increment drawable frame counter
        LLDrawable::incrementVisible();

        cf::tick_timing::begin(cf::tick_timing::CULL);
        // libcrystalfrost: the renderer's occlusion answers since the last frame (cf_set_occlusion_results,
        // cf_set_occluded_objects), before the cull reads them.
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

        // llviewerdisplay.cpp display(): display_update_camera(), then LLViewerCamera::setPerspective() for the
        // world camera (CF-CUT(GL): its GL matrices; the frustum planes the culls read)
        display_update_camera();
        LLViewerCamera::updateFrustumPlanes(*LLViewerCamera::getInstance());

        // llviewerdisplay.cpp display() bails out before STATE_STARTED (display_startup()): the environment and the
        // sky are only updated and drawn from then on (libcrystalfrost drives the object layer above earlier)
        const bool world_display = LLStartUp::getStartupState() >= STATE_STARTED;

        if (world_display)
        {
            // llviewerdisplay.cpp display(): "Env Update", update all the sky/atmospheric/water settings
            LLEnvironment::instance().update(LLViewerCamera::getInstance());
        }

        // llviewerdisplay.cpp display(): "HUD Update"
        {
            LLHUDManager::getInstance()->updateEffects();
            LLHUDObject::updateAll();
        }
        // llviewerdisplay.cpp render_ui() -> LLHUDObject::renderAll() (libcrystalfrost: nothing is drawn; an effect's
        // render() is where it ends, and its particles are the renderer's)
        LLHUDObject::renderAll();
// [RLVa:KB] - Checked: RLVa-2.2 (@setoverlay)
        // llviewerdisplay.cpp render_ui(): runEffect(EVisualEffect::RlvOverlay) (libcrystalfrost: published for the renderer)
        cf::rlv_overlay::publish();
// [/RLVa:KB]

        LLViewerCamera::sCurCameraID = LLViewerCamera::CAMERA_WORLD;
        gPipeline.updateCull(*LLViewerCamera::getInstance());

        LLViewerCamera::sCurCameraID = LLViewerCamera::CAMERA_WORLD;
        gPipeline.stateSort(*LLViewerCamera::getInstance());

        // llviewerdisplay.cpp display(): "do render-to-texture stuff here", LLViewerDynamicTexture::updateAllInstances()
        // (libcrystalfrost: the agent's avatar composites, rendered on the CPU for the legacy bake upload)
        LLViewerTexLayerSetBuffer::updateAllInstances();

        if (world_display)
        {
            cf::tick_timing::begin(cf::tick_timing::SKY);
            // llviewerdisplay.cpp display(): "update sky"
            gSky.updateSky();

            // LLPipeline::renderGeomDeferred(): calcNearbyLights(camera), then the sky pool's draws and the lighting
            // (libcrystalfrost: recorded for the renderer)
            gPipeline.calcNearbyLights(*LLViewerCamera::getInstance());
            cf::sky_draw::recordFrame();

            // LLPipeline::renderGeomDeferred(): mReflectionMapManager.updateUniforms() (libcrystalfrost: published with
            // the probes for the renderer)
            cf::probes::publish();
        }

        cf::tick_timing::begin(cf::tick_timing::OCCLUSION);
        // LLPipeline::renderGeomDeferred(): doOcclusion() while rendering the world camera's frame (the renderer
        // tests the boxes, cf_render_bridge.h).
        LLViewerCamera::sCurCameraID = LLViewerCamera::CAMERA_WORLD;
        gPipeline.doOcclusion(*LLViewerCamera::getInstance());

        {
            // llviewerdisplay.cpp display(): "GLTF Materials Cleanup", remove dead gltf materials
            gGLTFMaterialList.flushMaterials();
        }

        // llviewerwindow.cpp renderSelections() (render_ui_3d, "Call this once and only once"): syncs the rectangle
        // selection's highlights (mRectSelectedObjects) into mHighlightedObjects, which selectHighlightedObjects()
        // reads and the outline draws (CF_EVENT_SELECTION_MESH). Its silhouette generation is CF-CUT(GL).
        LLSelectMgr::getInstance()->updateSilhouettes();

        // render_hud_attachments(): the HUD zoom
        update_hud_zoom();

        cf::tick_timing::begin(cf::tick_timing::EMIT);
        // libcrystalfrost: where Firestorm renders, the render bridge hands the frame's changes to Unity. The frame's
        // time comes first: the records after it are as of that time (Motion).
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
        cf::hover_text_emit::flush(emitter);   // llSetText hover text (CF_EVENT_HOVER_TEXT)
        particles.flush();      // the particle sources (after the frame keys they follow are out)
        emitCamera();

        // llsurface.cpp LLSurface::idleUpdate() (from idle(), before display()): the regions' terrain / water
        // reflection probes; then llappviewer.cpp, after display(): gPipeline.mReflectionMapManager.update()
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

    // gAgentCamera.updateCamera() + LLViewerCamera::updateCameraLocation() / setPerspective(): the camera is
    // Unity's (cf_set_camera), in agent space. Until Unity reports one, Firestorm's default third-person view:
    // behind the agent at its look-at, looking at it.
    void Session::Impl::updateCamera()
    {
        // cf_set_draw_distance(): the renderer changed the draw distance; it is the RenderFarClip setting (saved, and
        // its listener handleRenderFarClipChanged() sets gAgentCamera.mDrawDistance), as the preferences change it.
        const F32 pending_draw_distance = pendingDrawDistance.exchange(-1.f);
        if (pending_draw_distance > 0.f)
        {
            gSavedSettings.setF32("RenderFarClip", pending_draw_distance);
        }

        const int32_t camera_control = camera_mirror::mode();
        if (camera_control == 2)
        {
            // libcrystalfrost: the renderer runs Firestorm's camera (cf_set_camera_control(2)): its state was adopted at
            // the frame's start (camera_mirror::beginFrame()); updateCamera()'s mode transitions stay the library's.
            camera_mirror::updateTransitions();
            return;
        }
        if (camera_control != 1)
        {
            // llappviewer.cpp idle(): Firestorm's camera
            gAgentCamera.updateCamera();
            return;
        }

        // libcrystalfrost: the renderer flies the camera (cf_set_camera_control(1), its debug free camera), as
        // Firestorm's joystick flycam does: the camera is where the renderer says (cf_set_camera).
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

    // CF_EVENT_CAMERA: the camera the renderer draws with, when it changed (Unity axes, agent region relative,
    // absolute height).
    void Session::Impl::emitCamera()
    {
        LLViewerCamera* camera = LLViewerCamera::getInstance();
        cf_camera out{};
        const LLVector3 origin = camera->getOrigin();
        const LLVector3 at = camera->getAtAxis();
        const LLVector3 up = camera->getUpAxis();
        // SL (x east, y north, z up) -> Unity (x east, y up, z north)
        out.position[0] = origin.mV[VX]; out.position[1] = origin.mV[VZ]; out.position[2] = origin.mV[VY];
        out.forward[0] = at.mV[VX]; out.forward[1] = at.mV[VZ]; out.forward[2] = at.mV[VY];
        out.up[0] = up.mV[VX]; out.up[1] = up.mV[VZ]; out.up[2] = up.mV[VY];
        out.vertical_fov = camera->getView();
        out.near_clip = camera->getNear();
        out.far_clip = camera->getFar();
        out.mode = (S32)gAgentCamera.getCameraMode();
        // Motion: Firestorm's camera (its smoothing, the avatar it follows) has no velocity of its own; how it moved
        // and turned over the last frame carries it to the renderer's frame.
        if (frameClock != cameraClock)
        {
            const LLVector3 position(out.position[0], out.position[1], out.position[2]);
            const LLQuaternion q = camera->getQuaternion();
            const LLQuaternion rotation(-q.mQ[VX], -q.mQ[VZ], -q.mQ[VY], q.mQ[VW]);   // SL -> Unity (a reflection)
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
        // Sent every frame, changed or not: the renderer carries the camera only from the latest library frame, so a
        // frame without it would put the camera back to its last record (a camera that just stopped turning).
        lastCamera = out;
        lastCameraValid = true;
        Event event;
        event.type = CF_EVENT_CAMERA;
        event.data.resize(sizeof(out));
        std::memcpy(event.data.data(), &out, sizeof(out));
        events().push(std::move(event));
    }

    // Terrain height for LLWorld::resolveLandHeightGlobal (Firestorm: LLSurface::resolveHeightRegion, bilinear).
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

        // llappviewer.cpp doFrame(): "df LLTrace"
        LLTrace::get_frame_recording().nextPeriod();
        LLTrace::get_thread_recorder()->pullFromChildren();

        cf::tick_timing::begin(cf::tick_timing::COROUTINES);
        // Drive coroutines and llcorehttp the way LLAppViewer::doFrame does.
        LLEventPumps::instance().obtain("mainloop").post(LLSD());
        llcoro::suspend();
        LLCoros::instance().rethrow();
        cf::rethrowCoroExceptions();    // libcrystalfrost: what the library's coroutines left (cf_coro.h)
        // llstartup.cpp idle_startup(): the login states before a login (port/cf_startup_login.cpp): the grid list,
        // the login panel, and its Log In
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
        // libcrystalfrost: the settings the renderer claimed (cf_settings_claim) get their values
        cf::tick_timing::begin(cf::tick_timing::INPUT);
        settings_bridge::tick();
        // libcrystalfrost (API 65): the client's subscriptions, messages and teleport ops, in the order it made them
        cf::msgapi::tick();

        // llappviewer.cpp doFrame(): "Main:JoystickKeyboard"
        // Scan keyboard for movement keys.  Command keys and typing
        // are handled by windows callbacks.  Don't do this until we're
        // done initializing.  JC
        if (gViewerWindow
            // CF-CUT(WINDOW): the window's visibility, activity and minimization (Unity's window)
            && LLStartUp::getStartupState() == STATE_STARTED
            && !gProgressViewVisible   // gViewerWindow->getShowProgress()
            && !gFocusMgr.focusLocked())
        {
            // CF-CUT(JOYSTICK): joystick->scanJoystick();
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

        // LLAppViewer::doFrame(): idle(), display(), then the texture threads and the mesh repository.
        idle();
        // LLAppViewer::idle() ends with gViewerWindow->updateUI(), connected or not (idle() above returns early
        // without a session).
        cf::tick_timing::begin(cf::tick_timing::UI_UPDATE);
        ui::update();
        display();
        cf::tick_timing::begin(cf::tick_timing::UI_DRAW);
        // display() -> render_ui() -> gViewerWindow->draw(): the UI's draw pass into the UI draw list, then the UI
        // bridge publishes what changed (libcrystalfrost: Unity draws it).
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
        // libcrystalfrost (API 65): the C# teleport code's snapshot, when it changed
        cf::teleport_bridge::tick();
        // libcrystalfrost (API 67): the C# media code's ops and snapshot
        cf::media_bridge::tick();
        // libcrystalfrost (API 70): the C# inventory model's dump / ops
        cf::inventory_bridge::tick();
        // libcrystalfrost (API 71): the C# appearance editor's ops, local composites, worn list
        cf::wearable_bridge::tick();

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
                        entry.second->viewerRegion->setAlive(alive); // LLViewerRegion::updateNetStats()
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
        // libcrystalfrost: as LLAppViewer::initLoggingAndGetLastDuration() keeps one previous log (Firestorm.old), the
        // last run's log is kept as libcrystalfrost.old.log.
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
        // LLAppViewer::initCache: LLDiskCache sized by FSDiskCacheSize with Firestorm's high/low-water purge
        // (FSDiskCacheHighWaterPercent, FSDiskCacheLowWaterPercent), the purge the preferences' "Clear Cache"
        // asks for, and the background purge thread checking every minute.
        // Firestorm always has a disk cache: the mesh repository keeps every mesh it loads there (LLFileSystem,
        // AT_MESH) and the object cache lives beside it. Without a configured folder, a private temporary one
        // is used (textures are then not kept on disk, as before).
        cacheDir = config.cache_dir;
        // const unsigned int disk_cache_mb = gSavedSettings.getU32("FSDiskCacheSize"); (libcrystalfrost: the
        // preference sizes it; cf_config.cache_size_mb is no longer used)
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
            // purgeCache(): the cache folder's files (CF-CUT: the texture cache, shader cache and CEF caches are
            // not ported; the object cache goes when it starts), then the file system based cache
            LL_INFOS("AppCache") << "Purging Cache and Texture Cache..." << LL_ENDL;
            gDirUtilp->deleteFilesInDir(cacheDir, "*");   // LL_PATH_CACHE (set to it just below)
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
            // Like the viewer's shutdown: lets ThreadPools and coroutines wind down.
            LLApp::setQuitting();
        }
        if (messagingInit)
        {
            if (state() == CF_STATE_CONNECTED || state() == CF_STATE_CONNECTING_REGION)
            {
                // Best effort: tell the sim we're leaving.
                sendLogoutRequest();
                LockMessageChecker lmc(gMessageSystem);
                lmc.processAcks(0.f);
            }
            teardown();
            if (objectLayerInit)
            {
                // LLAppViewer::disconnectViewer(), after the world is gone:
                // call all self-registered classes
                LLDestroyClassList::instance().fireCallbacks();
            }
            // LLAppViewer::disconnectViewer() then cleanup(): the xfer system, then the asset storage, before
            // the message system ends.
            cleanup_xfer_manager();
            delete gAssetStorage;
            gAssetStorage = NULL;
            // LLAppViewer::cleanup(): after the asset storage
            cleanupNameCache();
            end_messaging_system(false);
            messagingInit = false;
        }
        if (objectLayerInit)
        {
            // LLAppViewer::cleanup(), the object layer's part. LLApp is quitting, so the mesh repository's
            // thread (which runs until LLApp::isExiting()) stops.
            render::setBridge(nullptr);
            // LLAppViewer::cleanup(): "Cleaning up audio" (gAudiop->shutdown(), delete gAudiop)
            cf::audio::destroy();
            // LLAppViewer::cleanup(): "Main:TerminateVoice" LLVoiceClient::getInstance()->terminate()
            // (llwebrtc::terminate(); a no-op if the logout already terminated it), then LLVoiceClient::deleteSingleton()
            if (LLVoiceClient::instanceExists())
            {
                LLVoiceClient::getInstance()->terminate();
            }
            cf::voice::shutdown();
            LLVoiceClient::deleteSingleton();
            // LLAppViewer::cleanup(): LLLFSThread::sLocal->shutdown(), then SUBSYSTEM_CLEANUP(LLLFSThread)
            LLLFSThread::sLocal->shutdown();
            SUBSYSTEM_CLEANUP(LLLFSThread);
            gMeshRepo.shutdown();
            gMeshRepo.shutdownDecomposition();

            // LLViewerWindow::shutdownViews(), before the inventory ("Cleanup Inventory after the UI").
            ui::cleanup();

            // LLAppViewer::cleanup(), "Saving Data": after all panels have been deleted (they save their rects)
            settings::save();
            settings_bridge::cleanup();     // libcrystalfrost: the renderer's setting connections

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
                LLVOCache::deleteSingleton();   // writes the cache header
            }
            gPipeline.cleanup();
            // llviewerwindow.cpp LLViewerWindow::shutdownGL()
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
            purgeThread->shutdown(); // LLApp is quitting: its sleep returns at once
            purgeThread.reset();
        }
        // LLAppViewer::cleanup(): the inventory cache compression threads (gInventory.cache() at logout) finish before
        // the process ends. (teardown() already waited for them; this is Firestorm's own call.)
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
            // libcrystalfrost: released here, as LLAppViewer's destructor releases its main loop queue, not by the
            // session's static destructor (which can run after the WorkQueue instance tracker is gone).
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

    // ---- regions ---------------------------------------------------------

    Region* Session::Impl::addRegion(U64 handle, const LLHost& host, U32 width, bool is_agent)
    {
        if (width < TERRAIN_PATCH_GRIDS || width % TERRAIN_PATCH_GRIDS != 0)
        {
            LL_WARNS("libcrystalfrost") << "Unsupported region width " << width << "; using 256" << LL_ENDL;
            width = 256;
        }
        removeRegion(handle); // replace like LLWorld::addRegion

        auto region = std::make_unique<Region>();
        region->handle = handle;
        region->host = host;
        region->width = width;
        region->isAgent = is_agent;
        region->initTerrain();
        // Firestorm's region object (llstartup.cpp / process_enable_simulator: LLWorld::addRegion()).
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

        region->eventPoll.reset(); // ~LLEventPoll() stops the poll
        if (messagingInit && region->host.isOk() && gMessageSystem->mCircuitInfo.findCircuit(region->host))
        {
            gMessageSystem->disableCircuit(region->host);
        }
        terrainMaterials.removeRegion(handle);
        // LLWorld::removeRegion(): deleting the LLViewerRegion kills its objects and saves its object cache.
        // It refuses the agent's region while gAgent still points at it (teardown() clears that first).
        if (region->viewerRegion && LLWorld::instanceExists())
        {
            LLWorld::getInstance()->removeRegion(region->host);
            region->viewerRegion = nullptr;
        }
        // Neighbours' edge patches stop stitching to this region.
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
            region.viewerRegion->setAlive(true);  // LLViewerRegion::updateNetStats(): the circuit exists
        }

        LLMessageSystem* msg = gMessageSystem;
        msg->newMessageFast(_PREHASH_UseCircuitCode);
        msg->nextBlockFast(_PREHASH_CircuitCode);
        msg->addU32Fast(_PREHASH_Code, msg->mOurCircuitCode);
        msg->addUUIDFast(_PREHASH_SessionID, sessionID);
        msg->addUUIDFast(_PREHASH_ID, agentID);
        // Only the agent region continues into CompleteAgentMovement.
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
            job.heights = region.heights; // snapshot; the worker never touches Region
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
        // Meshes: LLMeshRepository reads the agent region's ViewerAsset (or legacy GetMesh2) capability itself.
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

    // ---- session flow ---------------------------------------------------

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
            // a grid's name, or its login URI (an unknown one is added as FSPanelLogin's server combo would)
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


    // llappviewer.cpp LLAppViewer::loadSettingsFromDirectory("Account"), for that group's one file
    // (app_settings/settings_files.xml: "Account", path_index 3 = LL_PATH_PER_SL_ACCOUNT, "PerAccount" from the
    // file named by PerAccountSettingsFile, not required).
    void Session::Impl::loadAccountSettings()
    {
        // libcrystalfrost: the library outlives logins; start from the defaults, as a fresh process would.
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
        bool error_when_no_comment = true;  // !set_defaults && location_key != "User"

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

    // llappviewer.cpp LLAppViewer::cleanup(), "Saving Data", the per-account part. libcrystalfrost: at every logout
    // (teardown()); Firestorm's logout ends the process.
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

            // CF-CUT(MEDIA): LLViewerParcelAskPlay::getInstance()->saveSettings();
        }

        // libcrystalfrost: the next login may be another account's.
        savePerAccountSettings = false;
        gSavedSettings.setString("PerAccountSettingsFile", "");
    }

    void Session::Impl::loginFlow(U32 gen)
    {
        // llstartup.cpp STATE_LOGIN_CLEANUP (the panel's Log In set the state: login_callback())
        // libcrystalfrost: a new session (Firestorm's next run starts with mLogoutRequestSent false)
        LLAppViewer::instance()->setLogoutRequestSent(false);

        // llstartup.cpp STATE_LOGIN_SHOW
        //setup map of datetime strings to codes and slt & local time offset from utc
        // *TODO: Does this need to be here?
        LLStringOps::setupDatetimeInfo(false);

// [RLVa:KB] - Checked: RLVa-0.2.1
        if (gSavedSettings.get<bool>(RlvSettingNames::Main))
        {
            RlvHandler::setEnabled(true);
        }
// [/RLVa:KB]

        cf::startup::cleanupCredential();   // FSPanelLogin::getFields(gUserCredential, gRememberPassword), RememberPassword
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

            // CF-CUT(UI): LLPersistentNotificationStorage / LLDoNotDisturbNotificationStorage (notification storages)

            // Set PerAccountSettingsFile to the default value.
            // libcrystalfrost: LLAppViewer::getSettingsFilename("Default", "PerAccount") is settings_files.xml's
            // "settings_per_account.xml".
            std::string settings_per_account = gDirUtilp->getExpandedFilename(LL_PATH_PER_SL_ACCOUNT, "settings_per_account.xml");
            gSavedSettings.setString("PerAccountSettingsFile", settings_per_account);
            // CF-CUT(MISC): gDebugInfo["PerAccountSettingsFilename"] = settings_per_account; (crash reporter)

            // Note: can't store warnings files per account because some come up before login

            // Overwrite default user settings with user settings
            loadAccountSettings();  // LLAppViewer::instance()->loadSettingsFromDirectory("Account");

            // CF-CUT(UI): the bottom toolbar layout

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

            // CF-CUT(UI): <FS:LO> FIRE-22853 snapshot paths (SnapshotBaseDir / SnapshotBaseName)
// <FS:CR> Seperate user directories per grid
            //gDirUtilp->setPerAccountChatLogsDir(userid);
            gDirUtilp->setPerAccountChatLogsDir(userid, LLGridManager::getInstance()->getGridLabel());
// </FS:CR>
            LLFile::mkdir(gDirUtilp->getChatLogsDir());
            LLFile::mkdir(gDirUtilp->getPerAccountChatLogsDir());

            // CF-CUT(UI): NaCl antispam, user fonts folder, asset blacklist, fsdata agents, URL history, the login
            //             progress screen
            // Load location history
            LLLocationHistory::getInstance()->load();
        }

        // llstartup.cpp STATE_LOGIN_CLEANUP: choose the start location
// [RLVa:KB] - Checked: RLVa-0.2.1
        if ( (RlvHandler::isEnabled()) && (RlvSettings::getLoginLastLocation()) )
        {
            // Force login at the last location
            LLStartUp::setStartSLURL(LLSLURL(LLSLURL::SIM_LOCATION_LAST));
        }
// [/RLVa:KB]

        // STATE_AGENTS_WAIT: CF-CUT(MISC): FSData's agents.xml (FSData is a seam)
        LLStartUp::setStartupState(STATE_LOGIN_AUTH_INIT);
        cf::startup::authInit();    // LLLoginInstance::connect(gUserCredential)
        LLStartUp::setStartupState(STATE_LOGIN_CURL_UNSTUCK);
        LLStartUp::setStartupState(STATE_LOGIN_PROCESS_RESPONSE);

        // STATE_LOGIN_PROCESS_RESPONSE runs each frame until LLLoginInstance is done; its ToS, critical message and
        // MFA prompts reconnect from their callbacks in the meantime.
        while (!LLLoginInstance::getInstance()->authSuccess() && !LLLoginInstance::getInstance()->authFailure())
        {
            llcoro::suspendUntilTimeout(0.02f);
            if (gen != generation)
            {
                LLLoginInstance::getInstance()->disconnect();
                return; // cancelled while waiting
            }
        }
        if (gen != generation)
        {
            return; // cancelled while waiting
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
                // no notification will call login_alert_done(): back to the panel now (the ToS / MFA was declined)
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
        loginResponse = data;   // LLLoginInstance::getResponse(), read by the post-arrival states

        // llstartup.cpp process_login_success_response():
        // Options...
        // Each 'option' is an array of submaps.
        // It appears that we only ever use the first element of the array.
        LLUUID inv_root_folder_id = data["inventory-root"][0]["folder_id"];
        if(inv_root_folder_id.notNull())
        {
            gInventory.setRootFolderID(inv_root_folder_id);
            //gInventory.mock(gAgent.getInventoryRootID());
        }

        // process_login_success_response()'s success test includes the inventory root.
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
        // llstartup.cpp STATE_LOGIN_PROCESS_RESPONSE after process_login_success_response(): the MFA hash,
        // LastConnectedGrid, saving the credential (FSRememberUsername / RememberPassword)
        cf::startup::processSuccess();
        // llstartup.cpp STATE_LOGIN_PROCESS_RESPONSE, after process_login_success_response() succeeds:
        // "Pass the user information to the voice chat server interface." (connects the region-changed callback that
        // joins spatial voice; restarts llwebrtc after a logout terminated it), then "create the default proximal
        // channel". gUserCredential->userID() is "<first>_<last>", lower case (unused by the WebRTC module).
        {
            LLVoiceClient::getInstance()->userAuthorized(gUserCredential->userID(), agentID);
            LLVoiceChannel::initClass();
        }
        gMessageSystem->mOurCircuitCode = circuit_code;

        // look_at arrives as LLSD notation text, e.g. "[r0,r1,r0]".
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
        // RLVa's login hold (Kokua's blind startup) from the moment the login is accepted, so the renderer is blank
        // before anything of the world arrives
        RlvHandler::instance().startLoginHold();
        emit(CF_EVENT_LOGIN_SUCCEEDED, 0, "Logged in", to_json(info));
        skeleton::emit(config.data_dir); // before any avatar
        appearance.emitMeshes();

        // llstartup.cpp process_login_success_response(), the parts for the subsystems the library runs (the agent's
        // IDs, the inventory root above, the login flags, the initial outfit and the appearance service). The grid
        // (LLGridManager) was chosen before the login request (selectGrid()).
        gAgentID = agentID;
        gAgentSessionID = sessionID;
        gAgent.mSecureSessionID = data["secure_session_id"].asUUID();
        {
            LLSD response = data;   // LLLoginInstance::getInstance()->getResponse();

            // llstartup.cpp process_login_success_response(): "Start the process of fetching the OpenID session
            // cookie for this user login" (LLViewerMedia::openIDSetup). libcrystalfrost: the built-in browser is the
            // renderer's, so it gets the URL and token on the "web" channel (port/cf_ui_model.h) and has its browser
            // POST the token itself, which keeps the session cookie in the browser's own cookie store.
            {
                std::string openid_url = response["openid_url"];
                if (!openid_url.empty())
                {
                    std::string openid_token = response["openid_token"];
                    cf::uimodel::publish("web", LLSD().with("kind", "openid").with("url", openid_url)
                                                      .with("token", openid_token));
                }
            }

            // llstartup.cpp process_login_success_response(): the account's benefits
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

            // <FS:CR> Aurora Sim (llstartup.cpp, verbatim but for first_sim_size_x, a local here): this is also where
            // the parcel manager is created, so its overlay buffer exists before the first ParcelOverlay message.
            {
                std::string text = response["region_size_x"].asString();
                if (!text.empty())
                {
                    U32 first_sim_size_x = strtoul(text.c_str(), NULL, 10);
                    LLViewerParcelMgr::getInstance()->init((F32)first_sim_size_x);
                }
            }
            // </FS:CR> Aurora Sim

            // llstartup.cpp process_login_success_response(), verbatim: the maturity values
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

            // llstartup.cpp process_login_success_response(), verbatim: the home location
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
                // libcrystalfrost: diagnostics
                LL_WARNS("libcrystalfrost") << "Login response has no agent_appearance_service; avatar bakes cannot load" << LL_ENDL;
            }

            // llstartup.cpp process_login_success_response(): the agent's user name (the inventory filter's
            // "my items" creator test)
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

            // llstartup.cpp process_login_success_response(), verbatim: set up the voice configuration.
            // Ultimately, we should pass this up as part of each voice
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
        gProgressViewVisible = true;     // the login screen shows until the agent arrives

        // The agent region is the renderer's origin.
        agentHandle = handle;
        // llstartup.cpp STATE_WORLD_INIT: the agent origin first (objects created before it would cache a bad
        // agent position), then the first region, then the agent's region.
        LLStartUp::setStartupState(STATE_WORLD_INIT);
        gAgent.setAgentOriginGlobal(from_region_handle(handle));    // gAgent.initOriginGlobal()
        // llstartup.cpp STATE_WORLD_INIT: gAgent.init(); (libcrystalfrost: once per process, as initWorldUI: the agent
        // outlives sessions and init() connects setting listeners)
        {
            static bool sAgentInitialized = false;
            if (!sAgentInitialized)
            {
                sAgentInitialized = true;
                gAgent.init();
            }
        }
        // llstartup.cpp STATE_WORLD_INIT: gAgentCamera.init(); (libcrystalfrost: once, at the library's init) reads the
        // draw distance; per login here, so a change made before logging in applies.
        gAgentCamera.mDrawDistance = gSavedSettings.getF32("RenderFarClip");
        Region* region = addRegion(handle, sim, width, true);
        region->seedCap = seed;
        gAgent.setRegion(region->viewerRegion);
        // Pre-load floaters, like the world map, that are slow to spawn
        // due to XML complexity.
        ui::initWorldUI();      // gViewerWindow->initWorldUI();

        // Same order as the viewer: seed capabilities first, then UDP.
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
        // llstartup.cpp STATE_SEED_CAP_GRANTED: LLStartUp::initNameCache(); (before the agent is sent to the region)
        initNameCache();
        // llstartup.cpp STATE_SEED_CAP_GRANTED, verbatim: update the voice settings *after* gCacheName initialization
        // so that we can construct voice UI that relies on the name cache (LLWebRTCVoiceClient::updateSettings():
        // setVoiceEnabled(EnableVoiceChat) starts voiceConnectionCoro)
        if (LLVoiceClient::instanceExists())
        {
            LLVoiceClient::getInstance()->updateSettings();
        }
        // llstartup.cpp STATE_SEED_CAP_GRANTED
        // will init images, should be done with caps, but before gSky.init()
        LLEnvironment::getInstance()->initSingleton();

        // llstartup.cpp STATE_SEED_CAP_GRANTED, after the agent's region is set: LLStartUp::initExperiences()
        {
            // <FS:Ansariel> Log getting spammed with experience requests from other grids
            LLExperienceCache::setCurrentGrid(LLGridManager::instance().getGridId(), !LLGridManager::instance().isInSecondLife());

            // Should trigger loading the cache.
            LLExperienceCache::instance().setCapabilityQuery(
                boost::bind(&LLAgent::getRegionCapability, &gAgent, _1));

            // CF-PORT-NEXT(EXPERIENCES): LLExperienceLog::instance().initialize();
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
            // LLViewerRegion::setCapability("EventQueueGet"): delete mImpl->mEventPoll; new LLEventPoll(url, getHost())
            region->eventPoll = std::make_unique<LLEventPoll>(region->caps["EventQueueGet"].asString(), region->host);
        }

        // llstartup.cpp STATE_SEED_CAP_GRANTED: "Initializing sky..." (after the camera reset, before STATE_WORLD_WAIT)
        gSky.init();

        // llstartup.cpp STATE_SEED_CAP_GRANTED, after the sky: the conversations window's tabs and the contacts (the
        // seams that observe the IM sessions and the friends list from now on; port/cf_chat_model.h), then the nearby
        // chat history (gCacheName is required for it)
        // <FS:Ansariel> [FS communication UI]
        //LLFloaterIMContainer *im_inst = LLFloaterIMContainer::getInstance();
        FSFloaterIMContainer* floater_imcontainer = FSFloaterIMContainer::getInstance();
        floater_imcontainer->initTabs();

        // <FS:ND> FIRE-3066: Force creation or FSFLoaterContacts here, this way it will register with LLAvatarTracker early enough.
        FSFloaterContacts::getInstance();
        // </FS:ND>
        cf::chat::loginStarted();   // libcrystalfrost: the chat model's first messages (colours, groups, contact sets)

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
                // LLViewerRegion::setCapability("EventQueueGet")
                region->eventPoll = std::make_unique<LLEventPoll>(region->caps["EventQueueGet"].asString(), region->host);
            }
            if (gen == generation && region && handle == agentHandle)
            {
                // libcrystalfrost: the agent's region after a teleport or crossing got its capabilities (the asset
                // fetchers follow the agent region's ViewerAsset, as Firestorm's fetches read gAgent.getRegion()'s)
                emit(CF_EVENT_CAPS, 0, "Capabilities received", to_json(region->caps));
                onAgentCapabilities(region->caps);
            }
        });
    }

    // libcrystalfrost: LLWorld::getInstance()->addRegion(handle, host, size_x, size_y) for process_teleport_finish and
    // process_crossed_region (port/cf_teleport.h). Firestorm's LLWorld::addRegion() returns an alive region on the same
    // host as it is (a teleport or crossing into a neighbour already connected); otherwise the session replaces its
    // record, which replaces the LLViewerRegion through LLWorld::addRegion().
    LLViewerRegion* Session::Impl::worldAddRegion(U64 handle, const LLHost& host, U32 width)
    {
        Region* existing = regionByHandle(handle);
        if (existing && existing->host == host && existing->viewerRegion && existing->viewerRegion->isAlive())
        {
            LL_INFOS() << "Region already exists and is alive, using existing region" << LL_ENDL;
            return existing->viewerRegion;
        }
        Region* region = addRegion(handle, host, width, false);
        // The viewer trusts the simulator (process_teleport_finish enabled the circuit; a crossing's neighbour was
        // already connected): the region is alive with its circuit (LLViewerRegion::updateNetStats()).
        if (region->viewerRegion && gMessageSystem->mCircuitInfo.isCircuitAlive(host))
        {
            region->viewerRegion->setAlive(true);
        }
        return region->viewerRegion;
    }

    // libcrystalfrost: llviewerregion.cpp LLViewerRegion::setSeedCapability(url), on the session's region record: a
    // duplicate seed changes nothing (CF-CUT(MISC): Firestorm then posts to the seed again only to log a comparison
    // of the two capability sets); a new seed stops the event queue, drops the capabilities and requests them again
    // (requestBaseCapabilitiesCoro: the capabilities, then the event queue).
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
        region->eventPoll.reset();      // delete mImpl->mEventPoll;
        region->caps = LLSD();          // mImpl->mCapabilities.clear();
        region->seedCap = url;          // setCapability("Seed", url);
        viewer_region->setCapability("Seed", url);
        startRegionCaps(generation, region->handle);
    }

    // libcrystalfrost: process_agent_movement_complete() moved the agent into another region (a teleport or a crossing):
    // after gAgent.setRegion() and gObjectList.shiftObjects(), the session's agent region follows, and the renderer
    // is told its origin (the agent region's) moved (CF_EVENT_ORIGIN_SHIFT).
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

        // The camera jumped with the origin: its measured motion starts again (no velocity across the shift).
        cameraClock = -1.0;
        emitter.onOriginShift(shift, agentHandle, is_teleport);

        Region* region = agentRegion();
        if (region && region->handshakeDone)
        {
            // libcrystalfrost: the renderer's agent-region facts (the water height) follow the agent: its handshake
            // again, now as the agent's (CF_EVENT_REGION_HANDSHAKE is_agent)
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
        // LLViewerRegionImpl::buildCapabilityNames(): every capability Firestorm asks for (AISAPI::getCapNames:
        // InventoryAPIv3, LibraryAPIv3; OpenSim's VETPBR), so the ported code finds the ones it uses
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
                // LLViewerRegionImpl's seed capability response: every capability, then CAPABILITIES_STATE_RECEIVED.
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

    // llviewerregion.cpp requestSimulatorFeatureCoro(): GET the region's SimulatorFeatures, then
    // setSimulatorFeatures() and setSimulatorFeaturesReceived(true) (LLVOAvatar reads bakes on mesh and hover).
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
        // A neighbour's seed capability (llworld.cpp LLEstablishAgentCommunication::post(): the session's regions
        // stand in for LLWorld's, so the session takes the seed capability and requests the region's caps).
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
            // Stop long polls first so the sim closing them isn't an error.
            for (auto& entry : regions)
            {
                entry.second->eventPoll.reset(); // ~LLEventPoll() stops the poll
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
            // libcrystalfrost: a handler run by do_startup_frame() or idle()'s message loop ended the session;
            // idleStartup() / idle() finish it once the startup state's body or the message loop has returned.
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
        ++generation; // stops coroutines belonging to the old session

        if (objectLayerInit)
        {
            // llappviewer.cpp LLAppViewer::mainLoop() (gDoDisconnect) and llstartup.cpp reset_login(), before
            // disconnectViewer(): LLVoiceClient::getInstance()->terminate(). Leaves the voice channels and stops
            // llwebrtc; the next login's userAuthorized() starts it again.
            if (LLVoiceClient::instanceExists())
            {
                LLVoiceClient::getInstance()->terminate();
            }
            // llappviewer.cpp LLAppViewer::disconnectViewer()
            if (LLSelectMgr::instanceExists())
            {
                LLSelectMgr::getInstance()->deselectAll();
            }

            // libcrystalfrost: Firestorm's notifications end with its process; the library outlives sessions, so the
            // session's notification windows (script dialogs, toasts, alerts) are dismissed at every logout.
            cf::notify::reset();

            // libcrystalfrost: the chat windows' sessions end with the session (Firestorm's quit closes the
            // conversations container: FSFloaterIMContainer::onClose(true) saves the open IMs, saved with the
            // per-account settings below); the renderer gets "reset" (port/cf_chat_model.h)
            cf::chat::logout();
            // libcrystalfrost: the profile and pay windows close with the session; "reset" (port/cf_profile_model.h)
            cf::profile::logout();
            cf::pay::logout();
            // libcrystalfrost: the group windows too (port/cf_group_model.h)
            cf::group::logout();
            // libcrystalfrost: the search window and the avatar pickers too (port/cf_search_model.h)
            cf::search::logout();
            // libcrystalfrost: the world map closes, tracking stops, its region data goes (port/cf_world_map_model.h)
            cf::worldmap::logout();
            // libcrystalfrost: the toolbars are saved (Firestorm: ~LLToolBarView at quit); a drag in progress ends
            // (port/cf_toolbar_model.h)
            cf::toolbars::reset();
            cf::menubar::reset();
            cf::contextmenu::reset();
            cf::statusbar::reset();
            // libcrystalfrost: the navigation bar's state is published again (port/cf_navbar_model.h); llappviewer.cpp
            // LLAppViewer::idleShutdown saves the typed locations (Firestorm: at quit; here at every logout)
            LLTeleportHistory::getInstance()->dump();
            LLLocationHistory::getInstance()->save(); // *TODO: find a better place for doing this
            cf::navbar::reset();
            // libcrystalfrost: the chiclet bar's state is published again (port/cf_chiclet_model.h)
            cf::chiclets::reset();

            // llappviewer.cpp LLAppViewer::disconnectViewer(), the inventory and appearance part, before the world goes
            // away (Firestorm: at quit; the library outlives sessions, so at every logout):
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

            // CF-CUT(UI): the name cache, the experience cache, LLSidepanelInventory::cleanup()

// [SL:KB] - Patch: Appearance-Misc | Checked: 2013-02-12 (Catznip-3.4)
            // Destroying all objects below will trigger attachment detaching code and attempt to remove the COF links for them
            LLAppearanceMgr::instance().setAttachmentInvLinkEnable(false);
// [/SL:KB]

// [RLVa:KB] - Checked: RLVa-2.3 (Housekeeping)
            // libcrystalfrost: Firestorm cleans RLVa up only while quitting (LLApp::isExiting()) or disconnecting
            // (gDoDisconnect): RlvHandler::cleanup() asserts it, and its commands skip restoring the settings
            // they changed. A library logout is that quit (the library outlives sessions; LLApp stays running), so
            // the session is marked disconnecting for the cleanup.
            const bool was_disconnecting = gDoDisconnect;
            gDoDisconnect = true;
            SUBSYSTEM_CLEANUP(RlvHandler);
            gDoDisconnect = was_disconnecting;
// [/RLVa:KB]

            gAgentWearables.cleanup();
            cf::outfit_bridge::cleanup();          // API 72: the held seam callbacks, a pending set_worn
            // libcrystalfrost: gAgentCamera.cleanup() and gAgent.cleanup() (seams) are the session's resets below.
            gSky.cleanup(); // mVOSkyp is an inworld object.  (llstartup.cpp reset_login())
            cf::sky_draw::reset();
            cf::probes::reset();
            cf::rlv_overlay::reset();
        }

        // The object layer's per-session state (LLAppViewer::cleanup() does this at quit; the library outlives
        // sessions, so it happens at every logout). The agent leaves its region first: LLWorld::removeRegion()
        // refuses the agent's region and killObject() spares gAgentAvatarp while gAgent has one.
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
            removeRegion(handle);   // ~LLViewerRegion kills the region's objects and saves its object cache
        }
        regions.clear();
        if (objectLayerInit)
        {
            // llappviewer.cpp cleanup(): the HUD effects (their particle sources with them)
            LLHUDManager::getInstance()->cleanupEffects();
            LLHUDObject::cleanupHUDObjects();
            // llworld.cpp LLWorld::resetClass(): the particle sources go after the regions
            LLViewerPartSim::getInstance()->destroyClass();
            particles.reset();
        }
        if (objectLayerInit)
        {
            gObjectList.killAllObjects();       // what is left: the agent's own avatar
            cf::audio::reset();                 // the session's sounds stop (their sources went with the objects)
            LLDrawable::cleanupDeadDrawables();
            gAgentAvatarp = NULL;               // ditch LLVOAvatarSelf instance
            emitter.reset();                    // the removals reach the renderer; geometry keys start over
            cf::hover_text_emit::reset();       // hover text: forgotten, an empty set sent
            cf::object_description::reset();    // description requests: forgotten
            cf::object_tools::reset();          // renderer object tools: pending scripts forgotten
            gPipeline.cleanup();                // queued drawables of the old session
            gPipeline.init();
            LLViewerRegion::idleCleanup(F32_MAX); // the saved regions' cache entries
            port_services::reset();
            LLViewerTextureManager::cleanup();  // the texture stand-ins of the old session
            LLViewerTextureManager::init();
            LLViewerFetchedTexture::sDefaultImagep = LLViewerTextureManager::getFetchedTexture(IMG_DEFAULT);
            LLViewerFetchedTexture::sDefaultParticleImagep = LLViewerTextureManager::getFetchedTextureFromFile("pixiesmall.j2c");

            // The inventory and appearance layer's per-login state. Firestorm's relog is a new process; the library
            // returns these to a fresh process's state:
            LLAppearanceMgr::getInstance()->cleanup();  // llstartup.cpp reset_login(): the COF id, pending bake requests
            gAgentWearables.resetForNextLogin();        // libcrystalfrost (port/llagentwearables.h)
            // llviewerwindow.cpp shutdownGL(): "MUST clean up pipeline before cleaning up wearables" (above)
            LLWearableList::instance().cleanup();
            LLInventoryModelBackgroundFetch::instance().resetForNextLogin();    // libcrystalfrost
            gInventory.resetForNextLogin();             // libcrystalfrost (port/llinventorymodel.h)
            // libcrystalfrost: the next login reads the cache files this logout wrote (Firestorm waits at quit, cleanup()).
            LLInventoryModel::waitForPendingCacheWrites();
            gAgent.setOutfitChosen(false);
            gAgent.setFirstLogin(false);
            LLStartUp::getInitialOutfitName().clear();
            LLStartUp::getInitialOutfitGender().clear();
            saveAccountSettings();                      // llappviewer.cpp cleanup(), "Saving Data"
            settings::save();                           // libcrystalfrost: the user's settings too, at every logout

            // llagent.cpp LLAgent::cleanup(): the teleport request; the teleport screen is down (a teleport cut short
            // by the logout leaves nothing behind for the next login)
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
        // libcrystalfrost: the event reminders end with the session (Firestorm's end with its process)
        gEventNotifier.reset();
        agentMovementCompleted = false;
        wearablesTimerStarted = false;
        // libcrystalfrost: the library outlives sessions: back to the login panel (Firestorm quits after a logout)
        LLStartUp::setStartupState(STATE_LOGIN_SHOW);
    }

    // ---- outgoing messages -------------------------------------------

    // llstartup.cpp callback_cache_name(), the observer initNameCache() adds.
    static void callback_cache_name(const LLUUID& id, const std::string& full_name, bool is_group)
    {
        // CF-PORT-NEXT(UI): LLNameBox::refreshAll(id, full_name, is_group); LLNameEditor::refreshAll(id, full_name,
        // is_group); (the name widgets are not ported)

        // TODO: Actually be intelligent about the refresh.
        // For now, just brute force refresh the dialogs.
        dialog_refresh_all();
    }

    // llstartup.cpp LLStartUp::initNameCache(), verbatim but for the stored cache.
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
        // CF-PORT-NEXT(SETTINGS-PERSIST): LLAppViewer::instance()->loadNameCache(); (no per-user cache files)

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

    // libcrystalfrost: display names. LLAppViewer::updateNameLookupUrl() (the GetDisplayNames capability) is not called:
    // LLAvatarNameCache's own capability request uses llcorehttp's default headers (the hardcoded "Firestorm" user
    // agent, libcrystalfrost-build-notes), and the upstream modules stay unmodified. So the cache keeps the legacy UDP
    // lookup, and this fetches the display names of the avatars around from the same capability with our headers
    // (cf::http), putting them in the cache as LLAvatarNameCache::handleAvNameCacheSuccess() does. The name tags
    // (LLVOAvatar::fsNameTagJson) rebuild when one arrives.
    namespace
    {
        std::map<LLUUID, F64> sDisplayNameFetched;   // agent -> when its display name was last asked for (main loop)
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
                return;   // display names not available on this region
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
                    continue;   // asked recently (the reply lasts an hour)
                }
                sDisplayNameFetched[avatar->getID()] = now;
                query += query.empty() ? "?ids=" : "&ids=";
                query += avatar->getID().asString();
                if (query.size() > 3500)
                {
                    break;   // the rest next time (llavatarnamecache.cpp NAME_URL_SEND_THRESHOLD)
                }
            }
            if (!query.empty())
            {
                cf::http::callbackHttpGet(url + query, &onDisplayNames);
            }
        }
    }

    // llappviewer.cpp LLAppViewer::idleNameCache(), verbatim (and the display names above).
    void Session::Impl::idleNameCache()
    {
        // libcrystalfrost: the agent has a region before its seed capabilities, where initNameCache() runs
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

    // llstartup.cpp LLStartUp::cleanupNameCache(), verbatim.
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
        // llstartup.cpp STATE_AGENT_SEND
        LLStartUp::setStartupState(STATE_AGENT_SEND);
        LLMessageSystem* msg = gMessageSystem;
        msg->newMessageFast(_PREHASH_CompleteAgentMovement);
        msg->nextBlockFast(_PREHASH_AgentData);
        msg->addUUIDFast(_PREHASH_AgentID, agentID);
        msg->addUUIDFast(_PREHASH_SessionID, sessionID);
        msg->addU32Fast(_PREHASH_CircuitCode, msg->mOurCircuitCode);
        msg->sendReliable(region->host, USE_CIRCUIT_CODE_MAX_RETRIES, false,
                          F32Seconds(USE_CIRCUIT_CODE_TIMEOUT), nullptr, nullptr);
        // llstartup.cpp STATE_AGENT_SEND: send_complete_agent_movement() then the asset storage's upstream host.
        gAssetStorage->setUpstream(region->host);
        gCacheName->setUpstream(region->host);
        // It is entirely possible that we may get the friends list _before_ we have the callbacks registered to process that.
        // This will lead to the friends list not being processed properly and online statuses not being updated appropriately at login.
        // So, we need to make sure that we have the callbacks registered before we get the friends list.
        // This appears to crop up on some systems somewhere between STATE_AGENT_SEND and STATE_INVENTORY_SEND.  It's happened to me a few times now.
        // -Geenz 2025-03-12
        LL_INFOS() << " AvatarTracker" << LL_ENDL;
        LLAvatarTracker::instance().registerCallbacks(gMessageSystem);
        // CF-CUT(HUD): the login effect spiral (not on first login)

        LLStartUp::setStartupState( STATE_AGENT_WAIT );     // Go to STATE_AGENT_WAIT

        startupTimeout.reset();     // timeout.reset();
    }

    // The tail of LLViewerRegion::unpackRegionHandshake().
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
        // LLAppViewer::sendLogoutRequest(): mLogoutRequestSent = true;
        LLAppViewer::instance()->setLogoutRequestSent(true);
        msg->newMessageFast(_PREHASH_LogoutRequest);
        msg->nextBlockFast(_PREHASH_AgentData);
        msg->addUUIDFast(_PREHASH_AgentID, agentID);
        msg->addUUIDFast(_PREHASH_SessionID, sessionID);
        msg->sendReliable(region->host);
    }

    // ====================================================================
    // Session: owner-thread API
    // ====================================================================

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
                // The renderer camera (cf_set_camera_control(2)): the renderer's newest camera is adopted before
                // anything in the frame reads it, the commands below (UI input, picks) included.
                cf::tick_timing::begin(cf::tick_timing::CAMERA_MIRROR);
                camera_mirror::beginFrame(mImpl->emitter, mImpl->autopilotYawRate());
                // Everything posted so far, in order; commands posted while these run wait for the next loop.
                cf::tick_timing::begin(cf::tick_timing::COMMANDS);
                mCommands.drain([](std::function<void()>& command) { command(); });
                mImpl->tick();
                // The renderer camera: what this frame's library code changed, and the facts the camera reads.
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
        // the login panel's fields and its Log In, once the panel is shown (applyPendingLogin())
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

    // ---- network-thread callbacks -----------------------------------------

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

        // Terrain texturing inputs (LLViewerRegion::unpackRegionHandshake).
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

        // process_region_handshake -> LLViewerRegion::unpackRegionHandshake(): the cache ID, region ID and bake
        // version, the object cache loaded from disk, and the reply flags that say what the cache holds.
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

        // Neighbours on Second Life share the agent region's size.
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
        // llvlmanager.cpp: WIND_LAYER_CODE '7', <FS:CR> Aurora Sim AURORA_WIND_LAYER_CODE '9' -> LLWind::decompress()
        // (the particles' wind, LL_PART_WIND_MASK)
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
            return; // cloud / water layers are not rendered yet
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


    namespace
    {
        // A pointer move waiting in the command queue: later moves from the same thread replace its position until the
        // network thread takes it (lock-free; the renderer never waits). json: the latest move, or TAKEN once run.
        struct PendingMove
        {
            std::atomic<std::string*> json{ nullptr };
            ~PendingMove()
            {
                std::string* p = json.load(std::memory_order_acquire);
                if (p && p != taken())
                {
                    delete p;
                }
            }
            static std::string* taken() { return reinterpret_cast<std::string*>(uintptr_t(1)); }
        };

        // The calling thread's move still queued (order is kept per thread: any other input closes it)
        thread_local std::shared_ptr<PendingMove> tOpenMove;

        bool isPointerMove(const std::string& json)
        {
            static const char PREFIX[] = "{\"op\":\"mouse\",\"event\":\"move\"";
            return json.compare(0, sizeof(PREFIX) - 1, PREFIX) == 0;
        }
    }

    void Session::uiInput(std::string json)
    {
        // Pointer moves are coalesced: a library frame that runs late handles one move to the latest position, not
        // every frame's move in turn (renderer-side input must never pile up behind a slow library frame).
        if (!isPointerMove(json))
        {
            tOpenMove.reset();
            post([json = std::move(json)]() { ui::bridge::input(json); });
            return;
        }
        std::string* fresh = new std::string(std::move(json));
        if (tOpenMove)
        {
            std::string* old = tOpenMove->json.load(std::memory_order_acquire);
            while (old != PendingMove::taken())
            {
                if (tOpenMove->json.compare_exchange_weak(old, fresh, std::memory_order_acq_rel, std::memory_order_acquire))
                {
                    delete old;     // not taken yet: replaced
                    return;
                }
            }
        }
        auto slot = std::make_shared<PendingMove>();
        slot->json.store(fresh, std::memory_order_release);
        tOpenMove = slot;
        post([slot]()
        {
            std::string* move = slot->json.exchange(PendingMove::taken(), std::memory_order_acq_rel);
            if (move && move != PendingMove::taken())
            {
                ui::bridge::input(*move);
                delete move;
            }
        });
    }

    void Session::setOccludedObjects(const uint32_t* object_ids, int32_t count)
    {
        // The writer's slot holds an older list: rewrite it (keeping its capacity), then publish.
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
        camera_mirror::requestMode(mode == 2 ? 2 : (mode != 0 ? 1 : 0));   // any other non-zero: 1, as before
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
                // CF_EVENT_CAMERA_PICK: the one answer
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
        // Unity (x east, y up, z north) -> SL (x east, y north, z up).
        LLVector3 at(fx, fz, fy);
        LLVector3 up(ux, uz, uy);
        if (at.normalize() > 0.f && up.normalize() > 0.f)
        {
            Impl::AgentCamera view;
            view.center.set(x, z, y);
            view.at = at;
            view.up = up;
            view.left = up % at; // right-handed: at x left = up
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
            // libcrystalfrost: the login's start position and facing (llstartup.cpp sets them from the login response's
            // values, gAgent.setPositionAgent(agent_start_position_region) / resetAxes(gAgentStartLookAt)), before
            // Firestorm's handler runs.
            gAgent.setPositionAgent(mImpl->position);
            LLVector3 look_at = mImpl->lookAt;
            look_at.mV[VZ] = 0.f;
            if (look_at.normalize() > 0.f)
            {
                gAgent.resetAxes(look_at);
            }
        }

        // llviewermessage.cpp process_agent_movement_complete(), verbatim (port/cf_teleport_messages.cpp): the login
        // arrival, a teleport's arrival or a region crossing
        process_agent_movement_complete(msg, nullptr);

        // libcrystalfrost: the session's state after an arrival the handler accepted (the agent is in the sender's
        // region now)
        if (!ours || mState == CF_STATE_IDLE || !gAgent.getRegion() || gAgent.getRegion()->getHost() != msg->getSender())
        {
            return;
        }
        mImpl->circuitCheckTimer.reset();
        if (first_arrival)
        {
            // llviewerdisplay.cpp: the login progress screen hides once the agent is in the world (display()'s
            // TELEPORT_NONE: gViewerWindow->setShowProgress(false, false)). LLLoginInstance::connect() showed it.
            gViewerWindow->setShowProgress(false, false);
            mImpl->setState(CF_STATE_CONNECTED);

            // Unity space: x east, y up, z north.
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

        // llviewermessage.cpp process_logout_reply(), verbatim from here (the items the sim changed at logout, so
        // the inventory cache saved at teardown is current).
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
        // LLAppViewer::instance()->forceQuit();
        // libcrystalfrost: the session ends instead, once idle()'s message loop is done (finish() defers it there).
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
            mImpl->removeRegion(region->handle); // a neighbour went away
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

// llstartup.cpp, verbatim (declared in seams/llstartup.h). STATE_PRECACHE runs it on a first login with an initial
// outfit (Impl::idleStartupStates()).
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


// llworld.cpp: LLHTTPRegistration<LLEstablishAgentCommunication> gHTTPRegistrationEstablishAgentCommunication(...)
LLHTTPRegistration<cf::LLEstablishAgentCommunication>
    gHTTPRegistrationEstablishAgentCommunication("/message/EstablishAgentCommunication");

namespace cf
{
    // port/cf_event_queue_hook.h
    void eventQueueMessage(const std::string& sender, const std::string& name, const LLSD& body)
    {
        Session::instance().onEventQueueMessage(sender, name, body);
    }

    // port/cf_teleport.h: the session's side of the teleport and crossing handlers (network thread)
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
            // llstartup.cpp gAgentMovementCompleted (STATE_AGENT_WAIT moves on to STATE_INVENTORY_SEND)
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
