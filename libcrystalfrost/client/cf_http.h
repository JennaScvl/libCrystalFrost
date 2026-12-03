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

namespace cf::http
{
    enum Policy
    {
        POLICY_DEFAULT = 0,
        POLICY_LONG_POLL,
        POLICY_TEXTURE,
        POLICY_MESH,
        POLICY_COUNT
    };

    bool init(const std::string& ca_file, std::string& error);

    LLCore::HttpRequest::policy_t policy(Policy which);

    void setUserAgent(const std::string& user_agent);
    const std::string& userAgent();

    LLCore::HttpHeaders::ptr_t newHeaders();

    typedef std::function<void(const LLSD &)> completionCallback_t;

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

    void shutdown();
}
