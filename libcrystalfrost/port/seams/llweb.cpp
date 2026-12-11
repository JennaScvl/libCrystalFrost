/**
 * libcrystalfrost - LLWeb's URL helpers (see llweb.h).
 *
 * This library is derived from the Firestorm viewer and is licensed under
 * the GNU Lesser General Public License, version 2.1.
 */
#include "llviewerprecompiledheaders.h"
#include "llweb.h"

#include "llagent.h"
#include "llparcel.h"
#include "llsys.h"
#include "llui.h"
#include "llversioninfo.h"
#include "llviewernetwork.h"
#include "llviewerparcelmgr.h"
#include "llviewerregion.h"
#include "llnotificationsutil.h"
#include "llviewercontrol.h"
#include "llviewerwindow.h"
#include "llwindow.h"
#include "lluri.h"
#include "cf_notify_bridge.h"

#include <regex>

// llweb.cpp, verbatim
bool on_load_url_external_response(const LLSD& notification, const LLSD& response, bool async );

// llweb.cpp loadURL(), verbatim
// static
void LLWeb::loadURL(const std::string& url, const std::string& target, const std::string& uuid)
{
    if(target == "_internal")
    {
        // Force load in the internal browser, as if with a blank target.
        loadURLInternal(url, "", uuid);
    }

    else if (useExternalBrowser(url) || (target == "_external"))
    {
        loadURLExternal(url);
    }
    else
    {
        loadURLInternal(url, target, uuid);
    }
}

// static
// Explicitly open a Web URL using the Web content floater or Marketplace floater
// libcrystalfrost: LLFloaterWebContent / LLFloaterMarketplace are the renderer's web window
// (cf::notify::openUrl(url, true) -> CF_EVENT_OPEN_URL code 1). target, uuid and dev_mode are not passed on yet.
void LLWeb::loadURLInternal(const std::string &url, const std::string& target, const std::string& uuid, bool dev_mode)
{
    cf::notify::openUrl(url, true);
}

// llweb.cpp useExternalBrowser(). libcrystalfrost: LLURI::hostName() and std::regex in place of LLUriParser and
// boost::regex (same patterns, FIRE-20796's included); EXTERNAL_TOS is not defined.
// static
bool LLWeb::useExternalBrowser(const std::string &url)
{
    if (gSavedSettings.getU32("PreferredBrowserBehavior") == BROWSER_EXTERNAL_ONLY)
    {
        return true;
    }
    else if (gSavedSettings.getU32("PreferredBrowserBehavior") == BROWSER_INT_LL_EXT_OTHERS)
    {
        std::string uri_string = LLURI(url).hostName();
        static const std::regex pattern("\b(lindenlab.com|secondlife.com|secondlife.io|secondlifegrid.net|secondlife-status.statuspage.io)$",
                                        std::regex::ECMAScript | std::regex::icase);
        return !std::regex_search(uri_string, pattern);
    }
    else
    {
        static const std::regex pattern("^mailto:", std::regex::ECMAScript | std::regex::icase);
        return std::regex_search(url, pattern);
    }
}

// static
void LLWeb::loadURLExternal(const std::string& url, const std::string& uuid)
{
    loadURLExternal(url, true, uuid);
}

// static
void LLWeb::loadURLExternal(const std::string& url, bool async, const std::string& uuid)
{
    // Act like the proxy window was closed, since we won't be able to track targeted windows in the external browser.
    // CF-PORT-NEXT(MEDIA): LLViewerMedia::getInstance()->proxyWindowClosed(uuid);

    if(gSavedSettings.getBOOL("DisableExternalBrowser"))
    {
        // Don't open an external browser under any circumstances.
        LL_WARNS() << "Blocked attempt to open external browser." << LL_ENDL;
        return;
    }

    LLSD payload;
    payload["url"] = url;
    LLSD args;
    args["UNTRUSTED_URL"] = url;
    LLNotificationsUtil::add( "WebLaunchExternalTarget", args, payload, boost::bind(on_load_url_external_response, _1, _2, async));
}

// static
bool on_load_url_external_response(const LLSD& notification, const LLSD& response, bool async )
{
    S32 option = LLNotificationsUtil::getSelectedOption(notification, response);
    if ( 0 == option )
    {
        LLSD payload = notification["payload"];
        std::string url = payload["url"].asString();
        std::string escaped_url = LLWeb::escapeURL(url);
        if (gViewerWindow)
        {
            gViewerWindow->getWindow()->spawnWebBrowser(escaped_url, async);
        }
    }
    return false;
}

// llweb.cpp, verbatim
std::string LLWeb::escapeURL(const std::string& url)
{
    // The CURL curl_escape() function escapes colons, slashes,
    // and all characters but A-Z and 0-9.  Do a cheesy mini-escape.
    std::string escaped_url;
    auto len = url.length();
    for (size_t i = 0; i < len; i++)
    {
        char c = url[i];
        if (c == ' ')
        {
            escaped_url += "%20";
        }
        else if (c == '\\')
        {
            escaped_url += "%5C";
        }
        else
        {
            escaped_url += c;
        }
    }
    return escaped_url;
}

//static
std::string LLWeb::expandURLSubstitutions(const std::string &url,
                                          const LLSD &default_subs)
{
    LLSD substitution = default_subs;
    substitution["VERSION"] = LLVersionInfo::instance().getVersion();
    substitution["VERSION_MAJOR"] = LLVersionInfo::instance().getMajor();
    substitution["VERSION_MINOR"] = LLVersionInfo::instance().getMinor();
    substitution["VERSION_PATCH"] = LLVersionInfo::instance().getPatch();
    substitution["VERSION_BUILD"] = std::to_string(LLVersionInfo::instance().getBuild());
    substitution["CHANNEL"] = LLVersionInfo::instance().getChannel();
    substitution["GRID"] = LLGridManager::getInstance()->getGridId();
    substitution["GRID_LOWERCASE"] = utf8str_tolower(LLGridManager::getInstance()->getGridId());
    substitution["OS"] = LLOSInfo::instance().getOSStringSimple();
    substitution["SESSION_ID"] = gAgent.getSessionID();
    substitution["FIRST_LOGIN"] = gAgent.isFirstLogin();

    // work out the current language
    std::string lang = LLUI::getLanguage();
    if (lang == "en-us")
    {
        // *HACK: the correct fix is to change English.lproj/language.txt,
        // but we're late in the release cycle and this is a less risky fix
        lang = "en";
    }
    substitution["LANGUAGE"] = lang;

    // find the region ID
    LLUUID region_id;
    LLViewerRegion *region = gAgent.getRegion();
    if (region)
    {
        region_id = region->getRegionID();
    }
    substitution["REGION_ID"] = region_id;

    // find the parcel local ID
    S32 parcel_id = 0;
    LLParcel* parcel = LLViewerParcelMgr::getInstance()->getAgentParcel();
    if (parcel)
    {
        parcel_id = parcel->getLocalID();
    }
    substitution["PARCEL_ID"] = llformat("%d", parcel_id);

#ifdef OPENSIM // <FS:AW optional opensim support>
    substitution["SLURL_TYPE"] = "hop"; // <FS:AW  provide SLURL_TYPE url substitution>
#endif // </FS:AW optional opensim support>

    // find the grid
    std::string current_grid = LLGridManager::getInstance()->getGridId();
    std::transform(current_grid.begin(), current_grid.end(), current_grid.begin(), ::tolower);
    if (current_grid == "damballah")
    {
      // Staging grid has its own naming scheme.
      substitution["GRID"] = "secondlife-staging.com";
    }
    else
    {
        substitution["GRID"] = "secondlife.com";
    }

    // expand all of the substitution strings and escape the url
    std::string expanded_url = url;
    LLStringUtil::format(expanded_url, substitution);

    return LLWeb::escapeURL(expanded_url);
}
