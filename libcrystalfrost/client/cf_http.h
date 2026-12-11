/*
 * libcrystalfrost - llcorehttp service setup (headless replacement for
 * newview's LLAppCoreHttp).
 *
 * This library is derived from the Firestorm viewer and is licensed under
 * the GNU Lesser General Public License, version 2.1.
 */
#pragma once

#include <functional>
#include <string>

#include "httpheaders.h"
#include "httprequest.h"

class LLSD;

namespace LLCore
{
    // port/upstream/llcorehttp/_httpoprequest.cpp: the User-Agent a request starts with (setUserAgent sets it)
    void cfSetDefaultUserAgent(const std::string& user_agent);
}

namespace cf::http
{
    enum Policy
    {
        POLICY_DEFAULT = 0,
        POLICY_LONG_POLL,   // event queue; matches AP_LONG_POLL
        POLICY_TEXTURE,     // texture fetch; matches AP_TEXTURE
        POLICY_MESH,        // mesh fetch; matches AP_MESH2
        POLICY_COUNT
    };

    // Creates the HTTP service, applies global and per-class options and
    // starts the servicing thread. Call once, on the network thread.
    bool init(const std::string& ca_file, std::string& error);

    LLCore::HttpRequest::policy_t policy(Policy which);

    // User-Agent for every request: the header newHeaders() carries, and the
    // default CURLOPT_USERAGENT of a request with no such header (upstream
    // llcorehttp sends Firestorm's APP_NAME; the library builds its own copy
    // of _httpoprequest.cpp, port/upstream/llcorehttp).
    void setUserAgent(const std::string& user_agent);
    const std::string& userAgent();

    // Fresh header set already carrying the configured User-Agent.
    LLCore::HttpHeaders::ptr_t newHeaders();

    // libcrystalfrost equivalents of LLCoreHttpUtil::HttpCoroutineAdapter's static helpers (llcorehttputil.h /
    // .cpp: callbackHttpGet, callbackHttpPost, messageHttpPost). Bodies copied from upstream; the only change is
    // that every request carries newHeaders() (upstream's coroutines send default-constructed headers, so
    // llcorehttp would send its built-in User-Agent). Ported code calls these instead of the upstream statics.
    typedef std::function<void(const LLSD &)> completionCallback_t;  // HttpCoroutineAdapter::completionCallback_t

    void callbackHttpGet(const std::string &url, LLCore::HttpRequest::policy_t policyId, completionCallback_t success = nullptr, completionCallback_t failure = nullptr);
    inline void callbackHttpGet(const std::string &url, completionCallback_t success = nullptr, completionCallback_t failure = nullptr)
    {
        callbackHttpGet(url, LLCore::HttpRequest::DEFAULT_POLICY_ID, success, failure);
    }
    void callbackHttpPost(const std::string &url, LLCore::HttpRequest::policy_t policyId, const LLSD &postData, completionCallback_t success = nullptr, completionCallback_t failure = nullptr);
    inline void callbackHttpPost(const std::string &url, const LLSD &postData, completionCallback_t success = nullptr, completionCallback_t failure = nullptr)
    {
        callbackHttpPost(url, LLCore::HttpRequest::DEFAULT_POLICY_ID, postData, success, failure);
    }
    void messageHttpPost(const std::string &url, const LLSD &postData, const std::string &success, const std::string &failure);

    // Stops the servicing thread (waiting briefly) and destroys the service.
    void shutdown();
}
