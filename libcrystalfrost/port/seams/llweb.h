/**
 * libcrystalfrost seam standing in for newview/llweb.h.
 *
 * Opening URLs: loadURL()/loadURLExternal() are Firestorm's (port/seams/llweb.cpp). The external browser is the
 * renderer's (LLWindow::spawnWebBrowser in client/cf_ui.cpp tells it to open the system browser).
 * The internal browser (LLFloaterWebContent) is the renderer's: loadURLInternal() tells it to show the page in its own
 * web window (CF_EVENT_OPEN_URL, code 1). useExternalBrowser() picks one by PreferredBrowserBehavior, as Firestorm.
 *
 * This library is derived from the Firestorm viewer and is licensed under
 * the GNU Lesser General Public License, version 2.1.
 */
#ifndef LL_LLWEB_H
#define LL_LLWEB_H

#include <string>
#include "llsd.h"
#include "llstring.h"

class LLWeb
{
public:
    // llweb.h, verbatim
    enum e_browser_type
    {
        BROWSER_EXTERNAL_ONLY = 0,
        BROWSER_INT_LL_EXT_OTHERS = 1,
        BROWSER_INTERNAL_ONLY = 2
    };

    // llweb.h, verbatim (port/seams/llweb.cpp)
    static std::string escapeURL(const std::string& url);
    static std::string expandURLSubstitutions(const std::string &url, const LLSD &default_subs);

    // llweb.h, verbatim (port/seams/llweb.cpp)
    static void loadURL(const std::string& url, const std::string& target = std::string(), const std::string& uuid = std::string());
    static void loadURLExternal(const std::string& url, const std::string& uuid = std::string());
    static void loadURLExternal(const std::string& url, bool async, const std::string& uuid = std::string());
    static void loadURLInternal(const std::string &url, const std::string& target = LLStringUtil::null, const std::string& uuid = LLStringUtil::null, bool dev_mode = false);
    // llweb.cpp (port/seams/llweb.cpp): true when the URL goes to the system browser
    static bool useExternalBrowser(const std::string& url);
};

#endif // LL_LLWEB_H
