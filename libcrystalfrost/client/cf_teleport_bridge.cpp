/*
 * libcrystalfrost - the teleport bridge (API 65). See cf_teleport_bridge.h.
 *
 * This library is derived from the Firestorm viewer and is licensed under
 * the GNU Lesser General Public License, version 2.1.
 */
#include "llviewerprecompiledheaders.h"

#include "cf_teleport_bridge.h"

#include <atomic>
#include <chrono>

#include <boost/json.hpp>

#include "cf_json.h"
#include "llsdjson.h"     // LlsdFromJson
#include "cf_latest.h"
#include "cf_msgapi.h"
#include "cf_session.h"
#include "../port/cf_teleport.h"

#include "llagent.h"
#include "llagentcamera.h"
#include "llagentui.h"
#include "llappviewer.h"
#include "llenvironment.h"
#include "llfirstuse.h"
#include "llfloaterreg.h"
#include "llhudeffecttrail.h"   // LLHUDEffectSpiral
#include "llhudmanager.h"
#include "llinstantmessage.h"
#include "lllandmarkactions.h"
#include "llmutelist.h"
#include "llavatarnamecache.h"
#include "llstartup.h"
#include "lltracker.h"
#include "lltrans.h"
#include "llui.h"               // make_ui_sound
#include "lluiusage.h"
#include "llviewercamera.h"
#include "llviewercontrol.h"
#include "llviewerdisplay.h"    // gTeleportDisplay, gTeleportDisplayTimer, gSavedDrawDistance, gLastDrawDistanceStep
#include "llviewerjoystick.h"
#include "llviewermediafocus.h"
#include "llviewermessage.h"
#include "llviewernetwork.h"
#include "llviewerobjectlist.h"
#include "llviewerparcelmgr.h"
#include "llviewerregion.h"
#include "llviewerwindow.h"
#include "llvoavatarself.h"
#include "llvoiceclient.h"
#include "llwindow.h"
#include "llworldmap.h"
#include "fscommon.h"
#include "fslslbridge.h"
#include "llparcel.h"
#include "message.h"
#include "net.h"
#include "rlvcommon.h"
#include "rlvhandler.h"
#include "rlvhelper.h"

// port/cf_im_messages.cpp (llviewermessage.cpp's, not in its header)
void send_lures(const LLSD& notification, const LLSD& response);

namespace cf
{
namespace teleport_bridge
{
namespace
{
    namespace json = boost::json;

    // ---- the snapshot (library thread writes, the client's one reader thread reads) -------------------------------
    struct Snapshot
    {
        uint32_t    serial = 0;
        std::string json;
    };
    LatestValue<Snapshot> gSnapshot;
    std::string           gLastSnapshotBody;        // library thread: what the last publish held (minus the serial)
    uint32_t              gSnapshotSerial = 0;      // library thread
    bool                  gSnapshotDirty = true;    // library thread
    std::chrono::steady_clock::time_point gLastBuild;
    S32                   gLastTeleportState = -1;

    // ---- the requests (library thread -> the client) ----
    PollQueue gRequests("cf_teleport_poll_request");

    // ---- the C#'s request status (the client's thread writes, the library reads) ----
    enum : uint32_t
    {
        TP_STATUS_PENDING            = 1u << 0,
        TP_STATUS_FAILED             = 1u << 1,
        TP_STATUS_RESTARTABLE_FAILED = 1u << 2,
        TP_STATUS_CAN_RESTORE        = 1u << 3,
    };
    std::atomic<uint32_t> gStatus{ 0 };
    std::atomic<bool>     gParcelAudioPlaying{ false };   // the C# parcel music (op music_state)
    bool                  gAudioTeleportHooks = false;    // library thread: LLViewerAudio's teleport hooks connected
    uint64_t              gOpsDone = 0;             // library thread: teleport ops run (snapshot teleport_ops_done)

    // Every setting the moved code (unity/Runtime/Teleport) reads: global, then per-account.
    const char* const GLOBAL_SETTINGS[] =
    {
        "FSAlwaysShowTPCancel",             // process_teleport_start / progress
        "FSDisableBeaconAfterTeleport",     // process_teleport_finish
        "FSFlyAfterTeleport",               // process_teleport_finish / local
        "FSResetCameraOnTP",                // process_teleport_local
        "FSDoNotHideMapOnTeleport",         // teleportCore
        "FSRenderFarClipStepping",          // teleportCore
        "RenderFarClip",                    // teleportCore
        "FSSavedRenderFarClip",             // teleportCore (written)
        "SwitchToSharedEnvAfterTeleport",   // handleTeleportFinished
        "PreferredMaturity",                // the maturity callbacks, mature_lure_callback
        "FSFlashOnMessage",                 // the lure offer / teleport request (flash the window)
        "FSShowBackSLURL",                  // (contract; read by the native arrival)
        "AutoAcceptNewInventory",           // (contract)
        "FreezeTime",                       // setTeleportState (native; for completeness)
        "UseAntiSpam",                      // llimprocessing prologue (native; for completeness)
        // parcel music (unity/Runtime/Audio): LLViewerParcelMgr / LLViewerAudio / LLViewerParcelMedia /
        // audio_update_volume / StreamTitleDisplay / FSStreamTitleManager
        "AudioStreamingMusic",
        "FSParcelMusicAutoPlay",
        "MediaTentativeAutoPlay",
        "FSFadeAudioStream",
        "FSAudioMusicFadeIn",
        "FSAudioMusicFadeOut",
        "MediaEnableFilter",
        "MediaFilterSinglePrompt",
        "ShowStreamMetadata",
        "StreamMetadataAnnounceToChat",
        "StreamMetadataAnnounceChannel",
        "FSStreamList",
        "FSStreamtitleHistoryLength",
        "AudioLevelMaster",
        "AudioLevelMusic",
        "MuteAudio",
        "MuteMusic",
        "MuteWhenMinimized",
        "FMODResampleMethod",               // LLAudioEngine_FMODSTUDIO::init (the music's own FMOD system)
    };
    const char* const ACCOUNT_SETTINGS[] =
    {
        "FSRejectTeleportOffersMode",               // gAgent.getRejectTeleportOffers()
        "FSDontRejectTeleportOffersFromFriends",    // the lure offer
        "FSSendAwayAvatarResponse",                 // the lure offer's autoresponse
        "FSSendMutedAvatarResponse",                // llimprocessing prologue
        "VoiceCallsFriendsOnly",                    // llimprocessing (commented-out lure branch)
        "DoNotDisturbModeResponse",                 // getAutoresponseTextForAvatar
        "FSAutorespondModeResponse",
        "FSAutorespondNonFriendsResponse",
        "FSAwayAvatarResponse",
        "FSRejectTeleportOffersResponse",           // send_rejecting_tp_offers_message
    };

    json::array vec3(const LLVector3& v)   { return json::array{ v.mV[0], v.mV[1], v.mV[2] }; }
    json::array vec3d(const LLVector3d& v) { return json::array{ v.mdV[0], v.mdV[1], v.mdV[2] }; }

    json::value fromLLSD(const LLSD& sd)
    {
        boost::system::error_code ec;
        json::value v = json::parse(cf::to_json(sd), ec);
        return ec ? json::value() : v;
    }

    const char* behaviourName(ERlvBehaviour behaviour)
    {
        const RlvBehaviourInfo* info = RlvBehaviourDictionary::instance().getBehaviourInfo(behaviour, RLV_TYPE_ADD);
        return info ? info->getBehaviour().c_str() : "";
    }

    json::object rlvState()
    {
        json::object rlv;
        rlv["enabled"] = rlv_handler_t::isEnabled();
        rlv["can_cancel_tp"] = gRlvHandler.getCanCancelTp();
        rlv["force_tp"] = RlvUtil::isForceTp();
        rlv["current_object"] = gRlvHandler.getCurrentObject().asString();
        if (!rlv_handler_t::isEnabled())
        {
            rlv["behaviours"] = json::array();
            rlv["exceptions"] = json::array();
            rlv["active"] = json::array();
            return rlv;
        }

        // every active command, raw (each object's command list: restrictions and exception options alike)
        json::array behaviours;
        for (const auto& entry : gRlvHandler.getObjectMap())
        {
            for (const RlvCommand& command : entry.second.getCommandList())
            {
                json::object b;
                b["name"] = command.getBehaviour();
                b["option"] = command.getOption();
                b["object"] = entry.first.asString();
                b["type"] = (S32)command.getBehaviourType();
                b["strict"] = command.isStrict();
                behaviours.push_back(std::move(b));
            }
        }
        rlv["behaviours"] = std::move(behaviours);

        // the exceptions RLVa recorded (RlvHandler::m_Exceptions)
        json::array exceptions;
        for (const auto& entry : gRlvHandler.getExceptionMap())
        {
            const RlvHandler::RlvException& ex = entry.second;
            json::object e;
            e["name"] = behaviourName(ex.eBehaviour);
            e["type"] = (S32)ex.eBehaviour;
            e["object"] = ex.idObject.asString();
            const RlvExceptionOption& opt = ex.varOption;
            if (const LLUUID* id = boost::get<LLUUID>(&opt))
                e["option"] = id->asString();
            else if (const std::string* s = boost::get<std::string>(&opt))
                e["option"] = *s;
            else if (const S32* n = boost::get<S32>(&opt))
                e["option"] = std::to_string(*n);
            else if (const ERlvBehaviour* b = boost::get<ERlvBehaviour>(&opt))
                e["option"] = behaviourName(*b);
            exceptions.push_back(std::move(e));
        }
        rlv["exceptions"] = std::move(exceptions);

        // gRlvHandler.hasBehaviour(type) for every type (the restriction counts, exceptions not counted)
        json::array active;
        for (S32 i = 0; i < RLV_BHVR_COUNT; ++i)
        {
            if (gRlvHandler.hasBehaviour((ERlvBehaviour)i))
            {
                active.push_back(json::string(behaviourName((ERlvBehaviour)i)));
            }
        }
        rlv["active"] = std::move(active);

        json::object modifiers;
        if (RlvBehaviourModifier* m = RlvBehaviourDictionary::instance().getModifier(RLV_MODIFIER_SITTPDIST))
            modifiers["sittpdist"] = m->getValue<F32>();
        if (RlvBehaviourModifier* m = RlvBehaviourDictionary::instance().getModifier(RLV_MODIFIER_TPLOCALDIST))
            modifiers["tplocaldist"] = m->getValue<F32>();
        modifiers["tplocal_max"] = RLV_MODIFIER_TPLOCAL_MAX;
        rlv["modifiers"] = std::move(modifiers);
        return rlv;
    }

    // The snapshot's body (everything but the serial).
    std::string buildSnapshot()
    {
        json::object s;
        s["agent_id"] = gAgent.getID().asString();
        s["teleport_ops_done"] = gOpsDone;
        s["session_id"] = gAgent.getSessionID().asString();
        s["circuit_code"] = gMessageSystem ? gMessageSystem->mOurCircuitCode : 0u;
        s["startup_started"] = LLStartUp::getStartupState() >= STATE_STARTED;
        s["startup_state"] = (S32)LLStartUp::getStartupState();
        s["logged_in"] = cf::Session::instance().state() == CF_STATE_CONNECTED;

        LLViewerRegion* region = gAgent.getRegion();
        if (region)
        {
            json::object r;
            r["handle"] = std::to_string(region->getHandle());
            r["id"] = region->getRegionID().asString();
            r["name"] = region->getName();
            r["access"] = (S32)region->getSimAccess();
            r["block_fly"] = region->getBlockFly();
            r["origin_global"] = vec3d(region->getOriginGlobal());
            r["width"] = region->getWidth();
            r["host"] = region->getHost().getIPandPort();
            r["capabilities_received"] = region->capabilitiesReceived();
            s["region"] = std::move(r);
        }
        else
        {
            s["region"] = nullptr;
        }
        s["position_global"] = vec3d(gAgent.getPositionGlobal());
        s["position_agent"] = vec3(gAgent.getPositionAgent());
        s["godlike"] = gAgent.isGodlike();
        s["is_teen"] = gAgent.isTeen();
        s["is_mature"] = gAgent.isMature();
        s["is_adult"] = gAgent.isAdult();
        s["prefers_pg"] = gAgent.prefersPG();
        s["prefers_mature"] = gAgent.prefersMature();
        s["prefers_adult"] = gAgent.prefersAdult();
        s["maturity_synced"] = gAgent.isMaturityPreferenceSyncedWithServer();
        const bool avatar = isAgentAvatarValid();
        s["sitting"] = avatar && gAgentAvatarp->isSitting();
        s["sitting_on_object"] = avatar && gAgentAvatarp->getParent() && gAgentAvatarp->isSitting();
        s["can_fly"] = gAgent.canFly();
        s["flying"] = gAgent.getFlying();
        s["do_not_disturb"] = gAgent.isDoNotDisturb();
        s["autorespond"] = gAgent.getAutorespond();
        s["afk"] = gAgent.getAFK();
        s["rejecting_tp_offers"] = gAgent.getRejectTeleportOffers();
        // the raw LLAgent::mTeleportState (getTeleportState()'s kFailed override is the C#'s own request status)
        s["teleport_state"] = (S32)gAgent.getTeleportStateRaw();
        s["teleport_display"] = gTeleportDisplay;
        s["teleport_keeps_look_at"] = gAgent.getTeleportKeepsLookAt();
        s["tp_needs_nearby_chat_separator"] = gAgent.getTPNeedsNearbyChatSeparator();
        s["joystick_override_camera"] = LLViewerJoystick::getInstance()->getOverrideCamera();
        s["follow_cam_locked"] = gAgentCamera.isfollowCamLocked();
        s["in_second_life"] = LLGridManager::instance().isInSecondLife();
        s["bridge_can_use"] = FSLSLBridge::instance().canUseBridge();
        s["grid"] = LLGridManager::instance().getGrid();
        s["camera_at"] = vec3(LLViewerCamera::getInstance()->getAtAxis());
        std::string full_name;
        LLAgentUI::buildFullname(full_name);
        s["agent_name"] = full_name;

        json::object settings;
        for (const char* name : GLOBAL_SETTINGS)
        {
            if (LLControlVariable* control = gSavedSettings.getControl(name))
            {
                settings[name] = fromLLSD(control->getValue());
            }
        }
        for (const char* name : ACCOUNT_SETTINGS)
        {
            if (LLControlVariable* control = gSavedPerAccountSettings.getControl(name))
            {
                settings[name] = fromLLSD(control->getValue());
            }
        }
        s["settings"] = std::move(settings);
        // parcel music (unity/Runtime/Audio): the warning setting filterAudioUrl reads, the agent parcel's music URL
        // (LLViewerMedia::getParcelAudioURL), the progress view (audio_update_volume mutes under it) and the folder
        // per-account medialist.xml lives in (LLViewerParcelMedia's domain list)
        {
            json::object warnings;
            // always published (the C# reads a missing value as true and would show the first-use prompt)
            LLControlVariable* first_media_filter = gWarningSettings.getControl("FirstMediaFilter");
            warnings["FirstMediaFilter"] = first_media_filter ? fromLLSD(first_media_filter->getValue())
                                                              : json::value(false);
            s["warnings"] = std::move(warnings);
            LLParcel* agent_parcel = LLViewerParcelMgr::instanceExists()
                ? LLViewerParcelMgr::getInstance()->getAgentParcel() : nullptr;
            s["has_agent_parcel"] = agent_parcel != nullptr;
            s["parcel_music_url"] = agent_parcel ? agent_parcel->getMusicURL() : std::string();
            s["progress_visible"] = gViewerWindow && gViewerWindow->getShowProgress();
            s["user_settings_dir"] = gDirUtilp->getExpandedFilename(LL_PATH_USER_SETTINGS, "");
            // Firestorm's medialist.xml lives in the per-account folder (empty before login)
            s["per_account_dir"] = gDirUtilp->getLindenUserDir().empty() ? std::string()
                : gDirUtilp->getExpandedFilename(LL_PATH_PER_SL_ACCOUNT, "");
        }
        s["rlv"] = rlvState();
        return json::serialize(s);
    }

    void publishSnapshot(bool force)
    {
        const auto now = std::chrono::steady_clock::now();
        const S32 state = (S32)gAgent.getTeleportStateRaw();
        if (!force && !gSnapshotDirty && state == gLastTeleportState
            && now - gLastBuild < std::chrono::milliseconds(50))
        {
            return;
        }
        gLastBuild = now;
        gLastTeleportState = state;
        gSnapshotDirty = false;
        std::string body = buildSnapshot();
        if (body == gLastSnapshotBody)
        {
            return;
        }
        gLastSnapshotBody = body;
        ++gSnapshotSerial;
        Snapshot& slot = gSnapshot.back();
        slot.serial = gSnapshotSerial;
        // {"serial":N, ...body}
        slot.json = "{\"serial\":" + std::to_string(gSnapshotSerial) + "," + body.substr(1);
        gSnapshot.publish();
    }

    // ---- op helpers ----
    const json::value* field(const json::object& o, const char* name)
    {
        auto it = o.find(name);
        return it != o.end() ? &it->value() : nullptr;
    }
    bool getBool(const json::object& o, const char* name, bool def)
    {
        const json::value* v = field(o, name);
        if (!v) return def;
        if (v->is_bool()) return v->as_bool();
        if (v->is_int64()) return v->as_int64() != 0;
        if (v->is_uint64()) return v->as_uint64() != 0;
        return def;
    }
    F64 getNum(const json::object& o, const char* name, F64 def)
    {
        const json::value* v = field(o, name);
        if (!v) return def;
        if (v->is_double()) return v->as_double();
        if (v->is_int64()) return (F64)v->as_int64();
        if (v->is_uint64()) return (F64)v->as_uint64();
        if (v->is_string()) return std::atof(v->as_string().c_str());
        return def;
    }
    U64 getU64(const json::object& o, const char* name)
    {
        const json::value* v = field(o, name);
        if (!v) return 0;
        if (v->is_string()) return std::strtoull(v->as_string().c_str(), nullptr, 10);
        if (v->is_uint64()) return v->as_uint64();
        if (v->is_int64()) return (U64)v->as_int64();
        if (v->is_double()) return (U64)v->as_double();
        return 0;
    }
    std::string getStr(const json::object& o, const char* name, const std::string& def = std::string())
    {
        const json::value* v = field(o, name);
        return (v && v->is_string()) ? std::string(v->as_string().c_str()) : def;
    }
    LLUUID getUUID(const json::object& o, const char* name)
    {
        return LLUUID(getStr(o, name));
    }
    LLVector3 getVec3(const json::object& o, const char* name)
    {
        const json::value* v = field(o, name);
        LLVector3 out;
        if (v && v->is_array())
        {
            const json::array& a = v->as_array();
            for (size_t i = 0; i < 3 && i < a.size(); ++i)
            {
                const json::value& e = a[i];
                out.mV[i] = (F32)(e.is_double() ? e.as_double() : e.is_int64() ? (F64)e.as_int64()
                                : e.is_uint64() ? (F64)e.as_uint64() : 0.0);
            }
        }
        return out;
    }
    LLVector3d getVec3d(const json::object& o, const char* name)
    {
        const json::value* v = field(o, name);
        LLVector3d out;
        if (v && v->is_array())
        {
            const json::array& a = v->as_array();
            for (size_t i = 0; i < 3 && i < a.size(); ++i)
            {
                const json::value& e = a[i];
                out.mdV[i] = e.is_double() ? e.as_double() : e.is_int64() ? (F64)e.as_int64()
                           : e.is_uint64() ? (F64)e.as_uint64() : 0.0;
            }
        }
        return out;
    }

    // process_teleport_finish's spiral (verbatim)
    void hudSpiral()
    {
        LLHUDEffectSpiral *effectp = (LLHUDEffectSpiral *)LLHUDManager::getInstance()->createViewerEffect(LLHUDObject::LL_HUD_EFFECT_POINT, true);
        effectp->setPositionGlobal(gAgent.getPositionGlobal());
        effectp->setColor(LLColor4U(gAgent.getEffectColor()));
        LLHUDManager::getInstance()->sendEffects();
    }

    void setSetting(const json::object& o)
    {
        const std::string name = getStr(o, "name");
        const std::string group = getStr(o, "group");
        LLControlGroup& controls = (group == "account" || group == "per_account") ? gSavedPerAccountSettings
                                 : (group == "warning") ? gWarningSettings
                                                        : gSavedSettings;
        LLControlVariable* control = controls.getControl(name);
        if (!control && group.empty())
        {
            control = gSavedPerAccountSettings.getControl(name);
        }
        const json::value* v = field(o, "value");
        if (!control || !v)
        {
            LL_WARNS("Teleport") << "set_setting: unknown setting \"" << name << "\"" << LL_ENDL;
            return;
        }
        LLSD value;
        // the C#'s "type" (U32, S32, F32, BOOL, String) is informative: the control's own type decides
        switch (control->type())
        {
        case TYPE_BOOLEAN: value = getBool(o, "value", false); break;
        case TYPE_U32:
        case TYPE_S32:     value = (S32)getNum(o, "value", 0); break;
        case TYPE_F32:     value = getNum(o, "value", 0); break;
        case TYPE_STRING:  value = getStr(o, "value"); break;
        default:           value = LlsdFromJson(*v); break;
        }
        control->setValue(value);
    }

    void handoff(const json::object& o)
    {
        // process_teleport_finish(), from "LLHost sim_host(sim_ip, sim_port);" to setSeedCapability, verbatim but for
        // the parts the C# asks for by flag (they sit between these lines in Firestorm)
        LLMessageSystem* msg = gMessageSystem;
        const std::string ip = getStr(o, "sim_ip");
        const U32 sim_ip = ip.empty() ? (U32)getU64(o, "sim_ip") : ip_string_to_u32(ip.c_str());
        const U16 sim_port = (U16)getNum(o, "sim_port", 0);
        const U64 region_handle = getU64(o, "handle");
        const U32 region_size_x = (U32)getNum(o, "size_x", 256);
        const U32 region_size_y = (U32)getNum(o, "size_y", 256);
        const std::string seedCap = getStr(o, "seed_cap");

        LLHost sim_host(sim_ip, sim_port);

        // Viewer trusts the simulator.
        gMessageSystem->enableCircuit(sim_host, true);
        // libcrystalfrost: LLWorld::getInstance()->addRegion() through the session (port/cf_teleport.h)
        LLViewerRegion* regionp =  cf::teleport::addRegion(region_handle, sim_host, region_size_x, region_size_y);

        // Ansariel: Disable teleport beacon after teleport
        if (getBool(o, "stop_tracking", false))
        {
            LLTracker::stopTracking((void *)(intptr_t)true);
            LLWorldMap::getInstance()->cancelTracking();
        }

        // Make sure we're standing
        if (getBool(o, "stand_up", false))
        {
            gAgent.standUp();
        }

        // now, use the circuit info to tell simulator about us!
        LL_INFOS("Teleport","Messaging") << "process_teleport_finish() sending UseCircuitCode to enable sim_host "
                << sim_host << " with code " << msg->mOurCircuitCode << LL_ENDL;
        msg->newMessageFast(_PREHASH_UseCircuitCode);
        msg->nextBlockFast(_PREHASH_CircuitCode);
        msg->addU32Fast(_PREHASH_Code, msg->getOurCircuitCode());
        msg->addUUIDFast(_PREHASH_SessionID, gAgent.getSessionID());
        msg->addUUIDFast(_PREHASH_ID, gAgent.getID());
        msg->sendReliable(sim_host);

        LL_INFOS("Teleport") << "Calling send_complete_agent_movement() and setting state to TELEPORT_MOVING" << LL_ENDL;
        send_complete_agent_movement(sim_host);
        if (getBool(o, "moving", false))
        {
            gAgent.setTeleportState( LLAgent::TELEPORT_MOVING );
            gAgent.setTeleportMessage(field(o, "moving_message") ? getStr(o, "moving_message")
                                                                 : LLAgent::sTeleportProgressMessages["contacting"]);
        }

        LL_DEBUGS("CrossingCaps") << "Calling setSeedCapability(). Seed cap == " << seedCap << LL_ENDL;
        // libcrystalfrost: regionp->setSeedCapability(seedCap) through the session (port/cf_teleport.h)
        cf::teleport::setSeedCapability(regionp, seedCap);
    }

    // teleportCore()'s draw distance stepping, verbatim
    void drawDistanceStep()
    {
        // <FS:Ansariel> Draw Distance stepping; originally based on SpeedRez by Henri Beauchamp, licensed under LGPL
        if (gSavedSettings.getBOOL("FSRenderFarClipStepping"))
        {
            // CF-CUT(UI): LLPresetsManager::instance().setIsDrawDistanceSteppingActive(true); (the graphics presets'
            //             "stepping" mark)
            F32 draw_distance = gSavedSettings.getF32("RenderFarClip");
            if (gSavedDrawDistance < draw_distance)
            {
                gSavedDrawDistance = draw_distance;
            }
            gSavedSettings.setF32("FSSavedRenderFarClip", gSavedDrawDistance);
            gSavedSettings.setF32("RenderFarClip", 32.0f);
            gLastDrawDistanceStep = 32.0f;
        }
        // </FS:Ansariel>
    }

    // handleTeleportFinished()'s capabilities part, verbatim
    void capsAfterTeleport()
    {
        LLViewerRegion* mRegionp = gAgent.getRegion();
        if (mRegionp)
        {
            if (mRegionp->capabilitiesReceived())
            {
                LL_DEBUGS("Teleport") << "capabilities have been received for region handle "
                                      << mRegionp->getHandle()
                                      << " id " << mRegionp->getRegionID()
                                      << ", calling onCapabilitiesReceivedAfterTeleport()"
                                      << LL_ENDL;
                LLAgent::onCapabilitiesReceivedAfterTeleport();
            }
            else
            {
                LL_DEBUGS("Teleport") << "Capabilities not yet received for region handle "
                                      << mRegionp->getHandle()
                                      << " id " << mRegionp->getRegionID()
                                      << LL_ENDL;
                mRegionp->setCapabilitiesReceivedCallback(boost::bind(&LLAgent::onCapabilitiesReceivedAfterTeleport));
            }
        }
    }

    void runOp(const std::string& text)
    {
        boost::system::error_code ec;
        json::value root = json::parse(text, ec);
        if (ec || !root.is_object())
        {
            LL_WARNS("Teleport") << "cf_teleport_op: not a JSON object: " << text << LL_ENDL;
            return;
        }
        const json::object& o = root.as_object();
        const std::string op = getStr(o, "op");

        if (op == "set_state")
        {
            // Firestorm only ever sets gTeleportDisplay = true beside a state change (update_tp_display clears it
            // at TELEPORT_NONE): "display":false must not switch it off mid-teleport
            if (getBool(o, "display", false))
            {
                gTeleportDisplay = true;
            }
            gAgent.setTeleportState((LLAgent::ETeleportState)(S32)getNum(o, "state", 0));
            if (getBool(o, "display_timer_reset", false))
            {
                gTeleportDisplayTimer.reset();
            }
        }
        else if (op == "display")
        {
            // the C# sends "display"; "value" is accepted too
            // "keep": only the timer (Firestorm resets gTeleportDisplayTimer on its own in places)
            if (!getBool(o, "keep", false))
            {
                gTeleportDisplay = field(o, "display") ? getBool(o, "display", true) : getBool(o, "value", true);
            }
            if (getBool(o, "timer_reset", false))
            {
                gTeleportDisplayTimer.reset();
            }
        }
        else if (op == "ui_sound")
        {
            make_ui_sound(getStr(o, "name").c_str());
        }
        else if (op == "progress_cancel")
        {
            const bool visible = getBool(o, "visible", false);
            if (visible)
                gViewerWindow->setProgressCancelButtonVisible(true, getStr(o, "label", LLTrans::getString("Cancel")));
            else
                gViewerWindow->setProgressCancelButtonVisible(false);
        }
        else if (op == "progress_message")
        {
            if (field(o, "key"))
                gAgent.setTeleportMessage(LLAgent::sTeleportProgressMessages[getStr(o, "key")]);
            else
                gAgent.setTeleportMessage(getStr(o, "text"));
        }
        else if (op == "started_signal")
        {
            LLViewerMessage::getInstance()->mTeleportStartedSignal();
        }
        else if (op == "hud_spiral")
        {
            hudSpiral();
        }
        else if (op == "set_home")
        {
            gAgent.setHomePosRegion(getU64(o, "handle"), getVec3(o, "pos"));
        }
        else if (op == "post_teleport_notifiers")
        {
            cf::teleport::startPostTeleportNotifiers();
        }
        else if (op == "stop_tracking")
        {
            LLTracker::stopTracking((void *)(intptr_t)true);
            LLWorldMap::getInstance()->cancelTracking();
        }
        else if (op == "set_flying")
        {
            gAgent.setFlying(getBool(o, "value", false));
        }
        else if (op == "stop_typing")
        {
            gAgent.stopTyping();
        }
        else if (op == "stand_up")
        {
            gAgent.standUp();
        }
        else if (op == "get_off_object")
        {
            // teleportCore(): force stand up and stop a sitting animation (if any), see MAINT-3969
            if (isAgentAvatarValid() && gAgentAvatarp->getParent() && gAgentAvatarp->isSitting())
            {
                gAgentAvatarp->getOffObject();
            }
        }
        else if (op == "parcel_teleport_failed")
        {
            LLViewerParcelMgr::getInstance()->onTeleportFailed();
        }
        else if (op == "parcel_teleport_finished")
        {
            const LLVector3d pos_global = field(o, "pos_agent") ? gAgent.getPosGlobalFromAgent(getVec3(o, "pos_agent"))
                                                                : getVec3d(o, "pos_global");
            LLViewerParcelMgr::getInstance()->onTeleportFinished(getBool(o, "local", false), pos_global);
        }
        else if (op == "local_arrive")
        {
            // process_teleport_local(), verbatim but for the reset_view decision (the C#'s)
            const LLVector3 pos = getVec3(o, "pos");
            gAgent.setPositionAgent(pos);
            gAgentCamera.slamLookAt(getVec3(o, "look_at"));
            // !(gAgent.getTeleportKeepsLookAt() && LLViewerJoystick::getInstance()->getOverrideCamera()) &&
            // FSResetCameraOnTP: the C# sends the setting as reset_view and the look-at flag as keeps_look_at_check
            const bool joystick_keeps = getBool(o, "keeps_look_at_check", false)
                                        && LLViewerJoystick::getInstance()->getOverrideCamera();
            if (!joystick_keeps && getBool(o, "reset_view", false))
            {
                gAgentCamera.resetView(true, true);
            }
            // send camera update to new region
            gAgentCamera.updateCamera();
            send_agent_update(true, true);
        }
        else if (op == "handoff")
        {
            handoff(o);
        }
        else if (op == "set_setting")
        {
            setSetting(o);
        }
        else if (op == "voice_hidden")
        {
            if (LLVoiceClient::instanceExists())
            {
                LLVoiceClient::getInstance()->setHidden(getBool(o, "value", false));
            }
        }
        else if (op == "derender_reset")
        {
            gObjectList.resetDerenderList();
        }
        else if (op == "draw_distance_step")
        {
            drawDistanceStep();
        }
        else if (op == "reset_view")
        {
            gAgentCamera.resetView(getBool(o, "reset", getBool(o, "reset_camera", true)), getBool(o, "change_camera", false));
        }
        else if (op == "env_shared")
        {
            LLEnvironment::instance().setSharedEnvironment();
        }
        else if (op == "nearby_chat_separator")
        {
            if (getBool(o, "add", true))
            {
                // parcel is ready at this point
                LLAgent::addTPNearbyChatSeparator();
            }
            gAgent.setTPNeedsNearbyChatSeparator(false);
        }
        else if (op == "reset_early_appearance")
        {
            LLVOAvatar::resetEarlyAppearanceList();
        }
        else if (op == "caps_after_teleport")
        {
            capsAfterTeleport();
        }
        else if (op == "music_state")
        {
            // the C# parcel music's LLAudioEngine::isInternetStreamPlaying() == AUDIO_PLAYING, for LLStatusBar
            gParcelAudioPlaying.store(getBool(o, "playing", false), std::memory_order_release);
        }
        else if (op == "report_nearby_chat")
        {
            // FSCommon::report_to_nearby_chat(text, or LLTrans::getString(key, args))
            std::string text = getStr(o, "text");
            const std::string key = getStr(o, "key");
            if (!key.empty())
            {
                LLStringUtil::format_map_t args;
                if (const json::value* a = field(o, "args"); a && a->is_object())
                {
                    for (const auto& kv : a->as_object())
                    {
                        args["[" + std::string(kv.key()) + "]"] = kv.value().is_string()
                            ? std::string(kv.value().as_string()) : json::serialize(kv.value());
                    }
                }
                text = LLTrans::getString(key, args);
            }
            FSCommon::report_to_nearby_chat(text);
        }
        else if (op == "script_channel")
        {
            // FSCommon::send_message_to_script_channel
            FSCommon::send_message_to_script_channel(getStr(o, "text"), (S32)getNum(o, "channel", 0));
        }
        else if (op == "log")
        {
            const std::string level = getStr(o, "level", "info");
            const std::string line = getStr(o, "text");
            if (level == "warn" || level == "warning")
                LL_WARNS("Teleport") << line << LL_ENDL;
            else if (level == "debug")
                LL_DEBUGS("Teleport") << line << LL_ENDL;
            else
                LL_INFOS("Teleport") << line << LL_ENDL;
        }
        else if (op == "mute")
        {
            LLMuteList::getInstance()->add(LLMute(getUUID(o, "id"), getStr(o, "name"),
                                                  (LLMute::EType)(S32)getNum(o, "type", LLMute::AGENT)));
        }
        else if (op == "im_simple")
        {
            send_simple_im(getUUID(o, "to"), getStr(o, "message"),
                           (EInstantMessage)(S32)getNum(o, "dialog", IM_NOTHING_SPECIAL), getUUID(o, "id"));
        }
        else if (op == "im_reply")
        {
            std::string from_name = getStr(o, "from_name");
            if (!field(o, "from_name"))
            {
                LLAgentUI::buildFullname(from_name);
            }
            const std::string bucket = getStr(o, "bucket");
            const std::string text = field(o, "text") ? getStr(o, "text") : getStr(o, "message");
            const LLUUID session = field(o, "session") ? getUUID(o, "session") : getUUID(o, "id");
            pack_instant_message(gMessageSystem, gAgentID, false, gAgentSessionID, getUUID(o, "to"), from_name,
                                 text, (U8)getNum(o, "offline", IM_ONLINE),
                                 (EInstantMessage)(S32)getNum(o, "dialog", IM_NOTHING_SPECIAL), session,
                                 0, LLUUID::null, LLVector3::zero, NO_TIMESTAMP,
                                 bucket.empty() ? (const U8*)EMPTY_BINARY_BUCKET : (const U8*)bucket.c_str(),
                                 bucket.empty() ? EMPTY_BINARY_BUCKET_SIZE : (S32)bucket.size() + 1);
            gAgent.sendReliableMessage();
        }
        else if (op == "hide_floater")
        {
            LLFloaterReg::hideInstance(getStr(o, "name"));
        }
        else if (op == "show_floater")
        {
            const json::value* key = field(o, "key");
            LLFloaterReg::showInstance(getStr(o, "name"), key ? LlsdFromJson(*key) : LLSD());
        }
        else if (op == "deselect_land")
        {
            LLViewerParcelMgr::getInstance()->deselectLand();
        }
        else if (op == "media_clear_focus")
        {
            LLViewerMediaFocus::getInstance()->clearFocus();
        }
        else if (op == "not_using_destination_guide")
        {
            LLFirstUse::notUsingDestinationGuide(false);
        }
        else if (op == "core_ui")
        {
            // teleportCore(), verbatim
            // <FS:Ansariel> FIRE-17779: Option to not close world map on teleport (the C# decides: hide_world_map)
            if (getBool(o, "hide_world_map", true))
                LLFloaterReg::hideInstance("world_map");

            // hide land floater too - it'll be out of date
            LLFloaterReg::hideInstance("about_land");

            // hide the Region/Estate floater
            LLFloaterReg::hideInstance("region_info");

            LLViewerParcelMgr::getInstance()->deselectLand();
            LLViewerMediaFocus::getInstance()->clearFocus();
        }
        else if (op == "keeps_look_at")
        {
            // doTeleportViaLocationLookAt(): mbTeleportKeepsLookAt = look_at.isExactlyZero(); then the camera detach
            gAgent.setTeleportKeepsLookAt(getBool(o, "value", false));
            if (getBool(o, "focus_off_avatar", false) && !gAgentCamera.isfollowCamLocked())
            {
                gAgentCamera.setFocusOnAvatar(false, ANIMATE);  // detach camera form avatar, so it keeps direction
            }
        }
        else if (op == "set_keeps_look_at")
        {
            gAgent.setTeleportKeepsLookAt(getBool(o, "value", false));
        }
        else if (op == "focus_off_avatar")
        {
            // doTeleportViaLocationLookAt()
            if(!gAgentCamera.isfollowCamLocked())
            {
                gAgentCamera.setFocusOnAvatar(false, ANIMATE);  // detach camera form avatar, so it keeps direction
            }
        }
        else if (op == "rlv_set_can_cancel_tp")
        {
            gRlvHandler.setCanCancelTp(getBool(o, "value", true));
        }
        else if (op == "rlv_busy_message")
        {
            RlvUtil::sendBusyMessage(getUUID(o, "to"), getStr(o, "text"));
        }
        else if (op == "send_do_not_disturb")
        {
            send_do_not_disturb_message(gMessageSystem, getUUID(o, "to"), getUUID(o, "session_id"));
        }
        else if (op == "send_rejecting_tp_offers")
        {
            send_rejecting_tp_offers_message(gMessageSystem, getUUID(o, "to"));
        }
        else if (op == "send_lures")
        {
            LLSD notification;
            if (const json::value* ids = field(o, "ids"))
            {
                notification["payload"]["ids"] = LlsdFromJson(*ids);
                // LLSD from JSON gives strings: make them UUIDs as the notification payload holds them
                for (LLSD::array_iterator it = notification["payload"]["ids"].beginArray();
                     it != notification["payload"]["ids"].endArray(); ++it)
                {
                    *it = LLUUID(it->asString());
                }
            }
            // teleport_request_callback(): if(LLMuteList::getInstance()->isMuted(from_id) &&
            // !LLMuteList::isLinden(av_name.getUserName())) return false; (the mute list is the library's)
            if (getBool(o, "check_mute", false) && notification["payload"]["ids"].size() > 0)
            {
                const LLUUID from_id = notification["payload"]["ids"][0].asUUID();
                LLAvatarName av_name;
                LLAvatarNameCache::get(from_id, &av_name);
                if (LLMuteList::getInstance()->isMuted(from_id) && !LLMuteList::isLinden(av_name.getUserName()))
                {
                    return;
                }
            }
            LLSD response;
            response["message"] = getStr(o, "message");
            send_lures(notification, response);
        }
        else if (op == "flash_window" || op == "flash_icon")
        {
            LLWindow* viewer_window = gViewerWindow ? gViewerWindow->getWindow() : nullptr;
            if (viewer_window)
            {
                viewer_window->flashIcon((F32)getNum(o, "seconds", 5.0));
            }
        }
        else if (op == "slurl_from_pos_global")
        {
            // answered on the request queue as {"op":"slurl","token","slurl"} (teleport_region_info_cb's caller)
            const json::value token = field(o, "token") ? *field(o, "token") : json::value(nullptr);
            LLLandmarkActions::getSLURLfromPosGlobal(getVec3d(o, "pos_global"), [token](const std::string& slurl)
            {
                json::object r;
                r["op"] = "slurl";
                r["token"] = token;
                r["slurl"] = slurl;
                cf::teleport_bridge::request(json::serialize(r));
            });
        }
        else if (op == "ui_usage")
        {
            LLUIUsage::instance().logCommand(getStr(o, "command"));
        }
        else if (op == "bridge_teleport")
        {
            gAgent.teleportBridgeGlobal(getVec3d(o, "pos_global"));
        }
        else
        {
            LL_WARNS("Teleport") << "cf_teleport_op: unknown op \"" << op << "\"" << LL_ENDL;
        }
        ++gOpsDone;     // every op counts (the C# matches its op serials against teleport_ops_done)
        gSnapshotDirty = true;
    }
}

// ---- library thread ---------------------------------------------------------------------------------------------

void init()
{
    cf::msgapi::setOpHandler(runOp);
}

void tick()
{
    // LLViewerAudio's teleport hooks (llvieweraudio.cpp constructor): the C# parcel music hears them as requests
    if (!gAudioTeleportHooks && LLViewerParcelMgr::instanceExists() && LLViewerMessage::instanceExists())
    {
        gAudioTeleportHooks = true;
        LLViewerMessage::getInstance()->setTeleportStartedCallback([]()
            { request("{\"op\":\"audio_teleport_started\"}"); });
        LLViewerParcelMgr::getInstance()->setTeleportFinishedCallback([](const LLVector3d&, const bool& local)
            { request(local ? "{\"op\":\"audio_teleport_finished\",\"local\":true}"
                            : "{\"op\":\"audio_teleport_finished\",\"local\":false}"); });
        LLViewerParcelMgr::getInstance()->setTeleportFailedCallback([]()
            { request("{\"op\":\"audio_teleport_failed\"}"); });
    }
    publishSnapshot(false);
}

bool hasParcelAudio()
{
    // LLViewerMedia::hasParcelAudio(): !getParcelAudioURL().empty()
    LLParcel* parcel = LLViewerParcelMgr::instanceExists() ? LLViewerParcelMgr::getInstance()->getAgentParcel() : nullptr;
    return parcel && !parcel->getMusicURL().empty();
}

bool isParcelAudioPlaying()
{
    // LLViewerMedia::isParcelAudioPlaying(): hasParcelAudio() && the stream is AUDIO_PLAYING (the C#'s music_state)
    return hasParcelAudio() && gParcelAudioPlaying.load(std::memory_order_acquire);
}

void request(const std::string& json, bool publish_snapshot)
{
    if (publish_snapshot)
    {
        publishSnapshot(true);
    }
    gRequests.push(std::string(json));
}

bool hasPendingRequest()            { return (gStatus.load(std::memory_order_acquire) & TP_STATUS_PENDING) != 0; }
bool requestFailed()                { return (gStatus.load(std::memory_order_acquire) & TP_STATUS_FAILED) != 0; }
bool hasRestartableFailedRequest()  { return (gStatus.load(std::memory_order_acquire) & TP_STATUS_RESTARTABLE_FAILED) != 0; }
bool canRestoreCanceled()           { return (gStatus.load(std::memory_order_acquire) & TP_STATUS_CAN_RESTORE) != 0; }

// ---- any thread -------------------------------------------------------------------------------------------------

void op(const char* json)
{
    cf::msgapi::enqueueOp(json);
}

int32_t pollRequest(char* buffer, int32_t capacity)
{
    return gRequests.poll(buffer, capacity);
}

void publishStatus(const char* text)
{
    if (!text)
    {
        return;
    }
    boost::system::error_code ec;
    json::value root = json::parse(text, ec);
    if (ec || !root.is_object())
    {
        return;
    }
    const json::object& o = root.as_object();
    uint32_t bits = 0;
    if (getBool(o, "pending", false))            bits |= TP_STATUS_PENDING;
    if (getBool(o, "restartable_failed", false)) bits |= TP_STATUS_RESTARTABLE_FAILED | TP_STATUS_FAILED;
    if (getBool(o, "failed", false))             bits |= TP_STATUS_FAILED;
    if (getBool(o, "can_restore_canceled", false)) bits |= TP_STATUS_CAN_RESTORE;
    gStatus.store(bits, std::memory_order_release);
}

int32_t readSnapshot(char* buffer, int32_t capacity, uint32_t have_serial, uint32_t* serial)
{
    gSnapshot.acquire();
    const Snapshot* current = gSnapshot.current();
    if (current->serial == 0 || current->serial == have_serial)
    {
        return 0;
    }
    const int32_t size = (int32_t)current->json.size();
    if (!buffer || capacity < size)
    {
        return -size;
    }
    std::memcpy(buffer, current->json.data(), size);
    if (serial)
    {
        *serial = current->serial;
    }
    return size;
}

}
}
