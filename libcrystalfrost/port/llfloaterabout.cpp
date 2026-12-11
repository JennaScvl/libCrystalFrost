/**
 * @file llfloaterabout.cpp
 * @author James Cook
 * @brief The about box from Help->About
 *
 * $LicenseInfo:firstyear=2001&license=viewerlgpl$
 * Second Life Viewer Source Code
 * Copyright (C) 2010, Linden Research, Inc.
 *
 * This library is free software; you can redistribute it and/or
 * modify it under the terms of the GNU Lesser General Public
 * License as published by the Free Software Foundation;
 * version 2.1 of the License only.
 *
 * This library is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the GNU
 * Lesser General Public License for more details.
 *
 * You should have received a copy of the GNU Lesser General Public
 * License along with this library; if not, write to the Free Software
 * Foundation, Inc., 51 Franklin Street, Fifth Floor, Boston, MA  02110-1301  USA
 *
 * Linden Research, Inc., 945 Battery Street, San Francisco, CA  94111  USA
 * $/LicenseInfo$
 *
 * libcrystalfrost: ported from Firestorm (the class is in seams/llfloaterabout.h). The renderer draws the floater
 * (port/cf_about_model.h). LLAppViewer::getViewerInfo() and getViewerInfoString() (llappviewer.cpp) are here as
 * LLFloaterAbout::getViewerInfo() / getViewerInfoString(). CF-DEVIATION: the Info tab's text starts with who makes
 * the viewer and LL's disclaimer (LL's Third-Party Viewer Policy 1.c.1 and 5.e.i).
 */

#include "llviewerprecompiledheaders.h"
#include <iostream>
#include <fstream>

#include "llfloaterabout.h"

#include "cf_about_model.h"
#include "../../client/cf_coro.h"   // libcrystalfrost: cf::launchCoro (the library's coroutines)
#include "../../client/cf_http.h"   // cf::http::newHeaders()

// Viewer includes
#include "llagent.h"
#include "llagentui.h"
#include "llappviewer.h"
#include "llslurl.h"
#include "llstartup.h"
#include "llvoiceclient.h"
#include "lluictrlfactory.h"
#include "llviewertexteditor.h"
#include "llviewercontrol.h"
#include "llviewerregion.h"
#include "llviewerthrottle.h"
#include "llversioninfo.h"
#include "llweb.h"
#include "rlvactions.h"
#include "rlvcommon.h"
#include "rlvhandler.h"

// Linden library includes
#include "llaudioengine.h"
#include "llbutton.h"
#include "llcorehttputil.h"
#include "lldir.h"
#include "lldiskcache.h"
#include "llfloater.h"
#include "llfloaterreg.h"
#include "llimagej2c.h"
#include "llmemory.h"
#include "llsdutil_math.h"
#include "llsys.h"
#include "lltrans.h"
#include "lluri.h"
#include "stringize.h"

#include <boost/regex.hpp>
#include <thread>

namespace
{
    // libcrystalfrost: the renderer's graphics device (setRendererInfo), in place of Firestorm's GL queries
    LLSD sRendererInfo = LLSD::emptyMap();
    // libcrystalfrost: LLAppViewer::mServerReleaseNotesURL (setServerReleaseNotesURL), which the seam doesn't have
    std::string sServerReleaseNotesURL;

    // libcrystalfrost (CF-DEVIATION): the first lines of the Info tab's text. LL's Third-Party Viewer Policy:
    // "About This Viewer" must give true information about the viewer's source (5.e.i), and the viewer carries the
    // disclaimer (1.c.1).
    const char* PROVENANCE =
        "Killer Frost is made by Moon Bunny Games. It is based on the Firestorm viewer (The Phoenix Firestorm "
        "Project, Inc.) and on Linden Lab's Second Life viewer source code.\n"
        "This software is not provided or supported by Linden Lab, the makers of Second Life.\n\n";
}

///----------------------------------------------------------------------------
/// Class LLFloaterAbout
///----------------------------------------------------------------------------

CF_RENDERER_DRAWN_DEFS(LLFloaterAbout, LLFloater, cf::about_ui::rendererOwns())

// Default constructor
LLFloaterAbout::LLFloaterAbout(const LLSD& key)
:   LLFloater(key)
{

}

// Destroys the object
LLFloaterAbout::~LLFloaterAbout()
{
}

void LLFloaterAbout::draw()
{
    CF_RENDERER_DRAWN_MUTE(cf::about_ui::rendererOwns());
    LLFloater::draw();
}

bool LLFloaterAbout::postBuild()
{
    center();
    LLViewerTextEditor *support_widget =
        getChild<LLViewerTextEditor>("support_editor", true);

    LLViewerTextEditor *contrib_names_widget =
        getChild<LLViewerTextEditor>("contrib_names", true);

    LLViewerTextEditor *licenses_widget =
        getChild<LLViewerTextEditor>("licenses_editor", true);

    getChild<LLUICtrl>("copy_btn")->setCommitCallback(
        boost::bind(&LLFloaterAbout::onClickCopyToClipboard, this));

    static const LLUIColor about_color = LLUIColorTable::instance().getColor("TextFgReadOnlyColor");

    if (gAgent.getRegion())
    {
        // start fetching server release notes URL
        setSupportText(LLTrans::getString("RetrievingData"));
        startFetchServerReleaseNotes();
    }
    else // not logged in
    {
        LL_DEBUGS("ViewerInfo") << "cannot display region info when not connected" << LL_ENDL;
        setSupportText(LLTrans::getString("NotConnected"));
    }

    support_widget->blockUndo();

    // Fix views
    support_widget->setEnabled(false);
    support_widget->startOfDoc();

    // Get the names of contributors, extracted from .../doc/contributions.txt by viewer_manifest.py at build time
    std::string contributors_path = gDirUtilp->getExpandedFilename(LL_PATH_APP_SETTINGS,"contributors.txt");
    llifstream contrib_file;
    std::string contributors;
    contrib_file.open(contributors_path.c_str());       /* Flawfinder: ignore */
    if (contrib_file.is_open())
    {
        std::getline(contrib_file, contributors); // all names are on a single line
        contrib_file.close();
    }
    else
    {
        LL_WARNS("AboutInit") << "Could not read contributors file at " << contributors_path << LL_ENDL;
    }
    contrib_names_widget->setText(contributors);
    contrib_names_widget->setEnabled(false);
    contrib_names_widget->startOfDoc();

    // Get the Versions and Copyrights, created at build time
    std::string licenses_path = gDirUtilp->getExpandedFilename(LL_PATH_APP_SETTINGS,"packages-info.txt");
    llifstream licenses_file;
    licenses_file.open(licenses_path.c_str());      /* Flawfinder: ignore */
    if (licenses_file.is_open())
    {
        std::string license_line;
        licenses_widget->clear();
        while ( std::getline(licenses_file, license_line) )
        {
            licenses_widget->appendText(license_line+"\n", false,
                                        LLStyle::Params() .color(about_color));
        }
        licenses_file.close();
    }
    else
    {
        // this case will use the (out of date) hard coded value from the XUI
        LL_INFOS("AboutInit") << "Could not read licenses file at " << licenses_path << LL_ENDL;
    }
    licenses_widget->setEnabled(false);
    licenses_widget->startOfDoc();

    return true;
}

LLSD LLFloaterAbout::getInfo()
{
    return getViewerInfo();
}

/*static*/
void LLFloaterAbout::startFetchServerReleaseNotes()
{
    LLViewerRegion* region = gAgent.getRegion();
    if (!region) return;

    // We cannot display the URL returned by the ServerReleaseNotes capability
    // because opening it in an external browser will trigger a warning about untrusted
    // SSL certificate.
    // So we query the URL ourselves, expecting to find
    // an URL suitable for external browsers in the "Location:" HTTP header.
    std::string cap_url = region->getCapability("ServerReleaseNotes");
    if (cap_url.empty())
    {
        // libcrystalfrost: OpenSim regions may not have the capability
        handleServerReleaseNotes(LLSD());
        return;
    }

    // libcrystalfrost: cf::launchCoro for LLCoros::instance().launch
    cf::launchCoro("fetchServerReleaseNotesCoro", boost::bind(&LLFloaterAbout::fetchServerReleaseNotesCoro, cap_url));
}

/*static*/
void LLFloaterAbout::fetchServerReleaseNotesCoro(const std::string cap_url)
{
    LLCoreHttpUtil::HttpCoroutineAdapter::ptr_t
        httpAdapter = std::make_shared<LLCoreHttpUtil::HttpCoroutineAdapter>("fetchServerReleaseNotesCoro", LLCore::HttpRequest::DEFAULT_POLICY_ID);
    LLCore::HttpRequest::ptr_t httpRequest = std::make_shared<LLCore::HttpRequest>();
    LLCore::HttpOptions::ptr_t httpOpts = std::make_shared<LLCore::HttpOptions>();

    httpOpts->setWantHeaders(true);
    httpOpts->setFollowRedirects(false);
    httpOpts->setSSLVerifyPeer(false); // We want this data even if SSL verification fails

    // libcrystalfrost: cf::http::newHeaders() (the User-Agent)
    LLSD result = httpAdapter->getAndSuspend(httpRequest, cap_url, httpOpts, cf::http::newHeaders());

    LLSD httpResults = result[LLCoreHttpUtil::HttpCoroutineAdapter::HTTP_RESULTS];
    LLCore::HttpStatus status = LLCoreHttpUtil::HttpCoroutineAdapter::getStatusFromLLSD(httpResults);
    if (!status)
    {
        handleServerReleaseNotes(httpResults);
    }
    else
    {
        handleServerReleaseNotes(result);
    }
}

/*static*/
void LLFloaterAbout::handleServerReleaseNotes(LLSD results)
{
    LLSD http_headers;
    if (results.has(LLCoreHttpUtil::HttpCoroutineAdapter::HTTP_RESULTS))
    {
        LLSD http_results = results[LLCoreHttpUtil::HttpCoroutineAdapter::HTTP_RESULTS];
        http_headers = http_results[LLCoreHttpUtil::HttpCoroutineAdapter::HTTP_RESULTS_HEADERS];
    }
    else
    {
        http_headers = results[LLCoreHttpUtil::HttpCoroutineAdapter::HTTP_RESULTS_HEADERS];
    }

    std::string location = http_headers[HTTP_IN_HEADER_LOCATION].asString();
    if (location.empty())
    {
        location = LLTrans::getString("ErrorFetchingServerReleaseNotesURL");
    }
    sServerReleaseNotesURL = location;  // libcrystalfrost: LLAppViewer::instance()->setServerReleaseNotesURL(location)

    LLFloaterAbout* floater_about = LLFloaterReg::findTypedInstance<LLFloaterAbout>("sl_about");
    if (floater_about)
    {
        floater_about->setSupportText(location);
    }
}

void LLFloaterAbout::onClickCopyToClipboard()
{
    LLViewerTextEditor *support_widget =
        getChild<LLViewerTextEditor>("support_editor", true);
    support_widget->selectAll();
    support_widget->copy();
    support_widget->deselect();
}

void LLFloaterAbout::setSupportText(const std::string& server_release_notes_url)
{
    // CF-CUT(MISC): the window's busy cursor (Windows only, incremented and decremented at once)
    LLViewerTextEditor *support_widget =
        getChild<LLViewerTextEditor>("support_editor", true);

    LLUIColor about_color = LLUIColorTable::instance().getColor("TextFgReadOnlyColor");
    support_widget->clear();
    support_widget->appendText(PROVENANCE + getViewerInfoString(),
                               false, LLStyle::Params() .color(about_color));
}

/*static*/
void LLFloaterAbout::setRendererInfo(const LLSD& info)
{
    sRendererInfo = info.isMap() ? info : LLSD::emptyMap();
}

// llappviewer.cpp LLAppViewer::getViewerInfo(). CF-CUT(GL): the GL vendor, renderer, version and VRAM come from the
// renderer (setRendererInfo: Unity's graphics device); the Windows driver version (LLDXHardware) is not read.
// CF-CUT(MISC): Dullahan/CEF and LibVLC versions (the renderer's browser and media are not Firestorm's), the window
// size (no viewer window), the viewer stats' packet counts (the library keeps no LLViewerStats recording; the message
// system's counts are used instead).
/*static*/
LLSD LLFloaterAbout::getViewerInfo()
{
    LLSD info;
    auto& versionInfo(LLVersionInfo::instance());
    // With GitHub builds, the build number is too big to fit in a 32-bit int,
    // and LLSD doesn't deal with integers wider than int. Use string.
    info["VIEWER_VERSION"] = llsd::array(versionInfo.getMajor(), versionInfo.getMinor(),
                                         versionInfo.getPatch(), stringize(versionInfo.getBuild()));
    info["VIEWER_VERSION_STR"] = versionInfo.getVersion();
    // libcrystalfrost: LLVersionInfo::getLLViewerVersion(): LL_VIEWER_VERSION_LL, newview/VIEWER_VERSION.txt (CMakeLists.txt)
    info["VIEWER_VERSION_LL"] = LL_VIEWER_VERSION_LL;
    info["BUILD_DATE"] = __DATE__;
    info["BUILD_TIME"] = __TIME__;
    info["CHANNEL"] = versionInfo.getChannel();
    info["ADDRESS_SIZE"] = ADDRESS_SIZE;
    info["ARCHITECTURE"] = "x86";
#ifdef USE_AVX2_OPTIMIZATION
    info["SIMD"] = "AVX2";
#elif USE_AVX_OPTIMIZATION
    info["SIMD"] = "AVX";
#else
    info["SIMD"] = "SSE2";
#endif

// <FS:CR> FIRE-8273: Add Open-sim indicator to About floater
#if defined OPENSIM
    info["BUILD_TYPE"] = LLTrans::getString("FSWithOpensim");
#else
    info["BUILD_TYPE"] = std::string();
#endif // OPENSIM
// </FS:CR>
    info["SKIN"] = gSavedSettings.getString("FSInternalSkinCurrent");
    info["THEME"] = gSavedSettings.getString("FSInternalSkinCurrentTheme");

    //[FIRE 3113 : SJ] Added Font and fontsize to info
    std::string font_name;
    std::string fsInternalFontSettingsFile = gSavedSettings.getString("FSInternalFontSettingsFile");
    if (LLTrans::findString(font_name, "font_" + fsInternalFontSettingsFile))
    {
        info["FONT"] = font_name;
    }
    else
    {
        info["FONT"] = LLTrans::getString("font_unknown");
    }
    info["FONT_SIZE"] = gSavedSettings.getF32("FSFontSizeAdjustment");
    info["FONT_SCREEN_DPI"] = gSavedSettings.getF32("FontScreenDPI");

    // <FS:PP> FIRE-15714: UI Scaling in SysInfo
    info["UI_SCALE_FACTOR"] = gSavedSettings.getF32("UIScaleFactor");

    //[FIRE-3923 : SJ] Added Drawdistance, bandwidth and LOD to info
    info["DRAW_DISTANCE"] = gSavedSettings.getF32("RenderFarClip");
    info["BANDWIDTH"] = LLViewerThrottle::getMaxBandwidthKbps();
    info["LOD"] = gSavedSettings.getF32("RenderVolumeLODFactor");

    //[FIRE 3113 : SJ] Added Settingsfile to info
    std::string mode_name;
    std::string sessionSettingsFile = gSavedSettings.getString("SessionSettingsFile");
    if (LLTrans::findString(mode_name, "mode_" + sessionSettingsFile))
    {
        info["MODE"] = mode_name;
    }
    else
    {
        info["MODE"] = LLTrans::getString("mode_unknown");
    }

    // <FS:Ansariel> FIRE-13993: Create URL in the form of https://wiki.firestormviewer.org/firestorm_change_log_x.y.z.rev
    std::string url = LLTrans::getString("RELEASE_NOTES_BASE_URL") + LLURI::escape(versionInfo.getVersion());
    info["VIEWER_RELEASE_NOTES_URL"] = url;
    // </FS:Ansariel>

#if LL_MSVC
    info["COMPILER"] = "MSVC";
    info["COMPILER_VERSION"] = _MSC_VER;
#elif LL_CLANG  // <FS:CR> Clang identification
    info["COMPILER"] = "Clang";
    info["COMPILER_VERSION"] = CLANG_VERSION_STRING;
#elif LL_GNUC
    info["COMPILER"] = "GCC";
    info["COMPILER_VERSION"] = GCC_VERSION;
#endif

    // Position
    LLViewerRegion* region = gAgent.getRegion();
    if (region)
    {
// [RLVa:KB] - Checked: 2014-02-24 (RLVa-1.4.10)
        if (RlvActions::canShowLocation())
        {
// [/RLVa:KB]
            LLVector3d pos = gAgent.getPositionGlobal();
            info["POSITION"] = ll_sd_from_vector3d(pos);
            info["POSITION_LOCAL"] = ll_sd_from_vector3(gAgent.getPosAgentFromGlobal(pos));
            info["REGION"] = region->getName();
            // libcrystalfrost (CF-DEVIATION): the simulator's address; Firestorm shows its host name
            // (LLViewerRegion::getSimHostName, a reverse lookup the seam doesn't make)
            info["HOSTNAME"] = region->getHost().getIPString();
            LLSLURL slurl;
            LLAgentUI::buildSLURL(slurl);
            info["SLURL"] = slurl.getSLURLString();
// [RLVa:KB] - Checked: 2014-02-24 (RLVa-1.4.10)
        }
        else
        {
            info["REGION"] = RlvStrings::getString(RlvStringKeys::Hidden::Region);
        }
        info["SERVER_VERSION"] = gLastVersionChannel;
// [/RLVa:KB]
    }

    // CPU
    static const LLCPUInfo cpu;         // libcrystalfrost: gSysCPU
    static const LLMemoryInfo memory;   // libcrystalfrost: gSysMemory
    LLMemory::updateMemoryInfo();
    info["CPU"] = cpu.getCPUString();
    info["MEMORY_MB"] = LLSD::Integer(memory.getPhysicalMemoryKB().valueInUnits<LLUnits::Megabytes>());
    info["USED_RAM"] = LLSD::Real(LLMemory::getAllocatedMemKB().valueInUnits<LLUnits::Megabytes>());
    info["CONCURRENCY"] = LLSD::Integer(std::thread::hardware_concurrency());    // <FS:Beq> Add hardware concurrency to info
    info["OS_VERSION"] = LLOSInfo::instance().getOSString();
    info["GRAPHICS_CARD_VENDOR"] = sRendererInfo["vendor"].asString();
    info["GRAPHICS_CARD"] = sRendererInfo["name"].asString();
    info["GRAPHICS_CARD_MEMORY"] = sRendererInfo["memory_mb"].asInteger();
    info["GRAPHICS_CARD_MEMORY_DETECTED"] = sRendererInfo["memory_mb"].asInteger();

// [RLVa:KB] - Checked: 2010-04-18 (RLVa-1.2.0)
    info["RLV_VERSION"] = (rlv_handler_t::isEnabled()) ? RlvStrings::getVersionAbout() : LLTrans::getString("RLVaStatusDisabled");
// [/RLVa:KB]
    info["GRAPHICS_API"] = sRendererInfo["api"].asString();    // libcrystalfrost: in place of OPENGL_VERSION
    info["LIBCURL_VERSION"] = LLCore::LLHttp::getCURLVersion();
    // libcrystalfrost: the renderer's web browser and media player are not Dullahan/CEF and LibVLC
    info["LIBCEF_VERSION"] = std::string("Web browser: provided by the renderer");
    info["LIBVLC_VERSION"] = LLTrans::getString("none_text");

    // Libraries

    info["J2C_VERSION"] = LLImageJ2C::getEngineInfo();
    bool want_fullname = true;
    info["AUDIO_DRIVER_VERSION"] = gAudiop ? LLSD(gAudiop->getDriverName(want_fullname)) : "Undefined";
    std::string voice_version;
    if (LLStartUp::getStartupState() == STATE_STARTED && LLVoiceClient::instanceExists()) // <FS:Beq/> Calling this too earli leads to a nasty crash loop
    {
        LLVoiceVersionInfo version = LLVoiceClient::getInstance()->getVersion();
        if (!version.serverVersion.empty() || !version.mBuildVersion.empty())
        {
            std::ostringstream version_string;
            if (version.mBuildVersion.size() >= version.serverVersion.size()
                && std::equal(version.serverVersion.begin(), version.serverVersion.end(), version.mBuildVersion.begin()))
            {  // Normal case: Show type and build version.
                version_string << version.voiceServerType << " " << version.mBuildVersion << std::endl;
            }
            else
            {  // Mismatch: Show both versions.
                version_string << version.voiceServerType << " " << version.serverVersion << "/" << version.mBuildVersion << std::endl;
            }
            voice_version = version_string.str();
        }
    }
    info["VOICE_VERSION"] = voice_version.empty() ? LLTrans::getString("NotConnected") : voice_version;

    if (gMessageSystem && gMessageSystem->mPacketsIn > 0)
    {
        info["PACKETS_LOST"] = (S32)gMessageSystem->getTotalNumDroppedPackets();
        info["PACKETS_IN"] = (S32)gMessageSystem->mPacketsIn;
        info["PACKETS_PCT"] = 100.f*info["PACKETS_LOST"].asReal() / info["PACKETS_IN"].asReal();
    }

    if (sServerReleaseNotesURL.empty())
    {
        if (gAgent.getRegion())
        {
            info["SERVER_RELEASE_NOTES_URL"] = LLTrans::getString("RetrievingData");
        }
        else
        {
            info["SERVER_RELEASE_NOTES_URL"] = LLTrans::getString("NotConnected");
        }
    }
    else if (LLStringUtil::startsWith(sServerReleaseNotesURL, "http")) // it's an URL
    {
        info["SERVER_RELEASE_NOTES_URL"] = "[" + LLWeb::escapeURL(sServerReleaseNotesURL) + " " + LLTrans::getString("ReleaseNotes") + "]";
    }
    else
    {
        info["SERVER_RELEASE_NOTES_URL"] = sServerReleaseNotesURL;
    }

    // populate field for new local disk cache with some details
    if (auto cache = LLDiskCache::getInstance(); cache)
    {
        info["DISK_CACHE_INFO"] = cache->getCacheInfo();
    }

    // <FS:PP> FIRE-4785: Current render quality setting in sysinfo / about floater
    switch (gSavedSettings.getU32("RenderQualityPerformance"))
    {
        case 0: info["RENDERQUALITY"] = LLTrans::getString("render_quality_low"); break;
        case 1: info["RENDERQUALITY"] = LLTrans::getString("render_quality_mediumlow"); break;
        case 2: info["RENDERQUALITY"] = LLTrans::getString("render_quality_medium"); break;
        case 3: info["RENDERQUALITY"] = LLTrans::getString("render_quality_mediumhigh"); break;
        case 4: info["RENDERQUALITY"] = LLTrans::getString("render_quality_high"); break;
        case 5: info["RENDERQUALITY"] = LLTrans::getString("render_quality_highultra"); break;
        case 6: info["RENDERQUALITY"] = LLTrans::getString("render_quality_ultra"); break;
        default: info["RENDERQUALITY"] = LLTrans::getString("render_quality_unknown"); break;
    }
    // </FS:PP>

    // <FS:Ansariel> Include VRAM budget
    if (gSavedSettings.getBOOL("FSLimitTextureVRAMUsage"))
    {
        auto budget = gSavedSettings.getU32("RenderMaxVRAMBudget");
        info["VRAM_BUDGET"] = std::to_string(budget) + " MB";
    }
    else
    {
        info["VRAM_BUDGET"] = LLTrans::getString("Unlimited");
    }
    // </FS:Ansariel>

    return info;
}

// llappviewer.cpp LLAppViewer::getViewerInfoString(), verbatim except: CF-CUT(GL) AboutDriver; "Graphics API" in
// place of AboutOGL ("OpenGL Version": the renderer is not OpenGL); CF-CUT(MISC) AboutOSXHiDPI (Windows only).
/*static*/
std::string LLFloaterAbout::getViewerInfoString(bool default_string)
{
    std::ostringstream support;

    LLSD info(getViewerInfo());

    // Render the LLSD from getInfo() as a format_map_t
    LLStringUtil::format_map_t args;

    // allow the "Release Notes" URL label to be localized
    args["ReleaseNotes"] = LLTrans::getString("ReleaseNotes", default_string);

    for (LLSD::map_const_iterator ii(info.beginMap()), iend(info.endMap());
        ii != iend; ++ii)
    {
        if (! ii->second.isArray())
        {
            // Scalar value
            if (ii->second.isUndefined())
            {
                args[ii->first] = LLTrans::getString("none_text", default_string);
            }
            else if (ii->second.isBoolean())
            {
                args[ii->first] = LLTrans::getString(ii->second.asBoolean() ? "Yes" : "No");
            }
            else
            {
                // don't forget to render value asString()
                args[ii->first] = ii->second.asString();
            }
        }
        else
        {
            // array value: build KEY_0, KEY_1 etc. entries
            for (LLSD::Integer n(0), size(static_cast<LLSD::Integer>(ii->second.size())); n < size; ++n)
            {
                args[STRINGIZE(ii->first << '_' << n)] = ii->second[n].asString();
            }
        }
    }

    // Now build the various pieces
    support << LLTrans::getString("AboutHeader", args, default_string);
    if (info.has("REGION"))
    {
// [RLVa:KB] - Checked: 2014-02-24 (RLVa-1.4.10)
        support << "\n\n" << LLTrans::getString( (RlvActions::canShowLocation()) ? "AboutPosition" : "AboutPositionRLVShowLoc", args, default_string);
// [/RLVa:KB]
    }
    support << "\n\n" << LLTrans::getString("AboutSystem", args, default_string);
    support << "\n";
    support << "\nGraphics API: " << info["GRAPHICS_API"].asString();
    support << "\n\n" << LLTrans::getString("AboutLibs", args, default_string);
    // <FS> Custom sysinfo
    if (info.has("BANDWIDTH")) //For added info in help floater
    {
        support << "\n" << LLTrans::getString("AboutSettings", args, default_string);
    }
    if (info.has("DISK_CACHE_INFO"))
    {
        support << "\n" << LLTrans::getString("AboutCache", args, default_string);
    }
    // </FS>
    if (info.has("COMPILER"))
    {
        support << "\n" << LLTrans::getString("AboutCompiler", args, default_string);
    }
    if (info.has("PACKETS_IN"))
    {
        support << '\n' << LLTrans::getString("AboutTraffic", args, default_string);
    }

    // SLT timestamp
    LLSD substitution;
    substitution["datetime"] = (S32)time(NULL);//(S32)time_corrected();
    support << "\n" << LLTrans::getString("AboutTime", substitution, default_string);

    return support.str();
}
