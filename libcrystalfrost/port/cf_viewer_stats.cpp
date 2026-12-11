/**
 * libcrystalfrost: see cf_viewer_stats.h.
 *
 * send() is llviewerstats.cpp send_viewer_stats(false) with the fields the library has. CF-CUT(GL): the GPU,
 * OpenGL and shader fields and the Vulkan probe (the renderer is Unity's, not LL's GL pipeline). CF-CUT(MISC): the
 * frame-time jitter and variance figures, sim_fps and the translation settings (the library keeps no frame-time
 * recording), regions_visited (not tracked), UI usage (Firestorm already sends none).
 *
 * This library is derived from the Firestorm viewer and is licensed under
 * the GNU Lesser General Public License, version 2.1.
 */
#include "llviewerprecompiledheaders.h"

#include "cf_viewer_stats.h"

#include "../../client/cf_http.h"   // cf::http::messageHttpPost (the User-Agent)
#include "cf_statusbar_model.h"
#include "llagent.h"
#include "llagentdata.h"
#include "llappviewer.h"
#include "llcircuit.h"
#include "llframetimer.h"
#include "llinventorymodel.h"
#include "llmd5.h"
#include "llmemory.h"
#include "llmeshrepository.h"
#include "llstartup.h"
#include "llsys.h"
#include "llui.h"
#include "llviewercontrol.h"
#include "llviewernetwork.h"   // MAC_ADDRESS_BYTES
#include "llversioninfo.h"
#include "llviewerregion.h"
#include "llvoavatar.h"
#include "message.h"

#include <ctime>
#include <thread>

#if LL_WINDOWS
#include "llwin32headers.h"
#endif

namespace
{
    constexpr F32 SEND_STATS_PERIOD = 300.f;    // llappviewer.h

    std::string generateSerialNumber()
    {
        // llappviewerwin32.cpp LLAppViewerWin32::generateSerialNumber(), verbatim
        char serial_md5[MD5HEX_STR_SIZE];       // Flawfinder: ignore
        serial_md5[0] = 0;
#if LL_WINDOWS
        DWORD serial = 0;
        DWORD flags = 0;
        BOOL success = GetVolumeInformation(
                L"C:\\",
                NULL,       // volume name buffer
                0,          // volume name buffer size
                &serial,    // volume serial
                NULL,       // max component length
                &flags,     // file system flags
                NULL,       // file system name buffer
                0);         // file system name buffer size
        if (success)
        {
            LLMD5 md5;
            md5.update( (unsigned char*)&serial, sizeof(DWORD));
            md5.finalize();
            md5.hex_digest(serial_md5);
        }
        else
        {
            LL_WARNS() << "GetVolumeInformation failed" << LL_ENDL;
        }
#endif
        return serial_md5;
    }
}

const std::string& cf::viewer_stats::serialNumber()
{
    static const std::string serial = generateSerialNumber();
    return serial;
}

void cf::viewer_stats::idle()
{
    // llappviewer.cpp idle(): the timer starts already elapsed so the first report goes out at once
    static LLFrameTimer viewer_stats_timer;
    static bool sent_once = false;
    if (gDisconnected || LLStartUp::getStartupState() < STATE_STARTED)
    {
        return;
    }
    if (!sent_once || viewer_stats_timer.getElapsedTimeF32() >= SEND_STATS_PERIOD)
    {
        LL_INFOS() << "Transmitting sessions stats" << LL_ENDL;
        send();
        sent_once = true;
        viewer_stats_timer.reset();
    }
}

void cf::viewer_stats::send()
{
    // Only send stats if the agent is connected to a region.
    LLViewerRegion* region = gAgent.getRegion();
    if (!region || gDisconnected)
    {
        return;
    }

    std::string url = region->getCapability("ViewerStats");
    if (url.empty())
    {
        LL_WARNS() << "Could not get ViewerStats capability" << LL_ENDL;
        return;
    }

    LLSD body;
    LLSD &agent = body["agent"];

    time_t ltime;
    time(&ltime);
    F32 run_time = F32(LLFrameTimer::getElapsedSeconds());

    agent["start_time"] = S32(ltime - S32(run_time));

    // The first stat set must have a 0 run time if it doesn't actually contain useful data in terms of FPS, etc.
    agent["run_time"] = run_time < (SEND_STATS_PERIOD / 2) ? 0.0f : run_time;
    agent["foreground_time"] = run_time;

    float fps = 0.f;
    int refresh_rate = 0;
    bool focused = false, visible = false;
    cf::statusbar::rendererFrameRate(fps, refresh_rate, focused, visible);
    agent["fps"] = fps;

    // llversioninfo.cpp getChannelAndVersion(): "<channel> <version>"
    agent["version"] = LLVersionInfo::instance().getChannel() + " " + LLVersionInfo::instance().getVersion();
    agent["language"] = LLUI::getLanguage();
    agent["agents_in_view"] = LLVOAvatar::sNumVisibleAvatars;
    LLCircuitData* circuit = gMessageSystem ? gMessageSystem->mCircuitInfo.findCircuit(region->getHost()) : nullptr;
    agent["ping"] = circuit ? (F32)circuit->getPingDelayAveraged().value() : 0.f;
    agent["meters_traveled"] = gAgent.getDistanceTraveled();
    agent["mem_use"] = LLMemory::getCurrentRSS() / 1024.0;

    LLSD &system = body["system"];

    static const LLCPUInfo cpu;
    static const LLMemoryInfo memory;
    system["ram"] = (S32) memory.getPhysicalMemoryKB().value();
    system["os"] = LLOSInfo::instance().getOSStringSimple();
    system["cpu"] = cpu.getCPUString();
    system["cpu_sse"] = cpu.getSSEVersions();
    system["cpu_simd"] = cpu.getSIMDVersions();
    system["cpu_mhz"] = cpu.getMHz();
    system["address_size"] = ADDRESS_SIZE;
    system["os_bitness"] = LLOSInfo::instance().getOSBitness();
    system["hardware_concurrency"] = (LLSD::Integer) std::thread::hardware_concurrency();
    unsigned char MACAddress[MAC_ADDRESS_BYTES];
    LLUUID::getNodeID(MACAddress);
    system["mac_address"] = llformat("%02x-%02x-%02x-%02x-%02x-%02x",
                                     MACAddress[0], MACAddress[1], MACAddress[2],
                                     MACAddress[3], MACAddress[4], MACAddress[5]);
    system["serial_number"] = serialNumber();
    system["ram_avail_mb"] = (S32Megabytes)(LLMemory::getAvailableMemKB()).value();
    system["ram_allocated_mb"] = (S32Megabytes)(LLMemory::getAllocatedMemKB()).value();

    LLSD &download = body["downloads"];
    download["mesh_kbytes"] = LLMeshRepository::sBytesReceived / 1024.0;

    if (gMessageSystem)
    {
        LLSD &in = body["stats"]["net"]["in"];
        in["kbytes"] = gMessageSystem->mTotalBytesIn / 1024.0;
        in["packets"] = (S32) gMessageSystem->mPacketsIn;
        in["compressed_packets"] = (S32) gMessageSystem->mCompressedPacketsIn;
        in["savings"] = (gMessageSystem->mUncompressedBytesIn - gMessageSystem->mCompressedBytesIn) / 1024.0;

        LLSD &out = body["stats"]["net"]["out"];
        out["kbytes"] = gMessageSystem->mTotalBytesOut / 1024.0;
        out["packets"] = (S32) gMessageSystem->mPacketsOut;
        out["compressed_packets"] = (S32) gMessageSystem->mCompressedPacketsOut;
        out["savings"] = (gMessageSystem->mUncompressedBytesOut - gMessageSystem->mCompressedBytesOut) / 1024.0;

        LLSD &fail = body["stats"]["failures"];
        fail["send_packet"] = (S32) gMessageSystem->mSendPacketFailureCount;
        fail["dropped"] = (S32) gMessageSystem->getTotalNumDroppedPackets();
        fail["resent"] = (S32) gMessageSystem->mResentPackets;
        fail["failed_resends"] = (S32) gMessageSystem->mFailedResendPackets;
        fail["off_circuit"] = (S32) gMessageSystem->mOffCircuitPackets;
        fail["invalid"] = (S32) gMessageSystem->mInvalidOnCircuitPackets;
        fail["missing_updater"] = true;
    }

    LLSD &inventory = body["inventory"];
    inventory["usable"] = gInventory.isInventoryUsable();
    if (gInventory.mValidationInfo)
    {
        gInventory.mValidationInfo->asLLSD(inventory["validation_info"]);
    }

    LLSD &misc = body["stats"]["misc"];
    misc["string_1"] = llformat("Unused");
    misc["string_2"] = llformat("Unused");
    misc["int_1"] = LLSD::Integer(0);
    misc["int_2"] = LLSD::Integer(0);

    body["DisplayNamesEnabled"] = gSavedSettings.getBOOL("UseDisplayNames");
    body["DisplayNamesShowUsername"] = gSavedSettings.getBOOL("NameTagShowUsernames");
    body["MinimalSkin"] = false;

    LL_INFOS("LogViewerStatsPacket") << "Sending viewer statistics: " << body << LL_ENDL;

    // The session ID token must never appear in logs
    body["session_id"] = gAgentSessionID;

    // libcrystalfrost: cf::http (the User-Agent) for LLCoreHttpUtil::HttpCoroutineAdapter::messageHttpPost
    cf::http::messageHttpPost(url, body, "Statistics posted to sim", "Failed to post statistics to sim");
}
