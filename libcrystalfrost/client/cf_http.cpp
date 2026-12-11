/*
 * libcrystalfrost - llcorehttp service setup
 *
 * Adapted from indra/newview/llappcorehttp.cpp (LLAppCoreHttp::init,
 * requestStop, cleanup), without the settings/UI plumbing.
 *
 * This library is derived from the Firestorm viewer and is licensed under
 * the GNU Lesser General Public License, version 2.1.
 */
#include "linden_common.h"

#include "cf_http.h"
#include "cf_coro.h"

#include <atomic>

#include <boost/bind/bind.hpp>

#include "httpcommon.h"
#include "httphandler.h"
#include "httpoptions.h"
#include "llcorehttputil.h"
#include "llcoros.h"
#include "llfile.h"
#include "llhttpconstants.h"
#include "llsd.h"
#include "lltimer.h"

namespace cf::http
{
    namespace
    {
        struct PolicyInit
        {
            long connections;
            long per_host;
            const char* usage;
        };

        // Mirrors the relevant rows of init_data[] in llappcorehttp.cpp.
        const PolicyInit POLICY_INIT[POLICY_COUNT] =
        {
            { 8,  8,  "other" },
            { 32, 32, "long poll" },
            { 8,  8,  "texture fetch" },
            { 8,  8,  "mesh fetch" },
        };

        LLCore::HttpRequest::policy_t sPolicies[POLICY_COUNT] =
        {
            LLCore::HttpRequest::DEFAULT_POLICY_ID,
            LLCore::HttpRequest::DEFAULT_POLICY_ID,
            LLCore::HttpRequest::DEFAULT_POLICY_ID,
            LLCore::HttpRequest::DEFAULT_POLICY_ID,
        };

        bool sStarted = false;
        std::string sUserAgent = "libcrystalfrost";

        class StopHandler : public LLCore::HttpHandler
        {
        public:
            void onCompleted(LLCore::HttpHandle, LLCore::HttpResponse*) override
            {
                mStopped = true;
            }
            std::atomic<bool> mStopped{ false };
        };

        void set_class_limits(LLCore::HttpRequest::policy_t pclass, const PolicyInit& init)
        {
            LLCore::HttpStatus status = LLCore::HttpRequest::setStaticPolicyOption(
                LLCore::HttpRequest::PO_CONNECTION_LIMIT, pclass, init.connections, nullptr);
            if (status)
            {
                status = LLCore::HttpRequest::setStaticPolicyOption(
                    LLCore::HttpRequest::PO_PER_HOST_CONNECTION_LIMIT, pclass, init.per_host, nullptr);
            }
            if (!status)
            {
                LL_WARNS("libcrystalfrost") << "Could not set connection limits for HTTP policy '"
                                         << init.usage << "': " << status.toString() << LL_ENDL;
            }
        }
    }

    bool init(const std::string& ca_file, std::string& error)
    {
        LLCore::LLHttp::initialize();

        LLCore::HttpStatus status = LLCore::HttpRequest::createService();
        if (!status)
        {
            error = "Failed to create HTTP service: " + status.toString();
            return false;
        }

        if (!LLFile::isfile(ca_file))
        {
            error = "Missing CA bundle: " + ca_file;
            return false;
        }
        status = LLCore::HttpRequest::setStaticPolicyOption(
            LLCore::HttpRequest::PO_CA_FILE, LLCore::HttpRequest::GLOBAL_POLICY_ID, ca_file, nullptr);
        if (!status)
        {
            error = "Failed to set CA bundle: " + status.toString();
            return false;
        }

        for (int i = 0; i < POLICY_COUNT; ++i)
        {
            if (i != POLICY_DEFAULT)
            {
                sPolicies[i] = LLCore::HttpRequest::createPolicyClass();
                if (sPolicies[i] == LLCore::HttpRequest::INVALID_POLICY_ID)
                {
                    LL_WARNS("libcrystalfrost") << "Failed to create HTTP policy '" << POLICY_INIT[i].usage
                                             << "'; using default" << LL_ENDL;
                    sPolicies[i] = LLCore::HttpRequest::DEFAULT_POLICY_ID;
                    continue;
                }
            }
            set_class_limits(sPolicies[i], POLICY_INIT[i]);
        }

        status = LLCore::HttpRequest::startThread();
        if (!status)
        {
            error = "Failed to start HTTP thread: " + status.toString();
            return false;
        }
        sStarted = true;
        return true;
    }

    LLCore::HttpRequest::policy_t policy(Policy which)
    {
        return sPolicies[which];
    }

    void setUserAgent(const std::string& user_agent)
    {
        if (!user_agent.empty())
        {
            sUserAgent = user_agent;
            // also the default of a request whose headers set none (port/upstream/llcorehttp/_httpoprequest.cpp)
            LLCore::cfSetDefaultUserAgent(user_agent);
        }
    }

    const std::string& userAgent()
    {
        return sUserAgent;
    }

    LLCore::HttpHeaders::ptr_t newHeaders()
    {
        auto headers = std::make_shared<LLCore::HttpHeaders>();
        headers->append(HTTP_OUT_HEADER_USER_AGENT, sUserAgent);
        return headers;
    }

    // ---- llcorehttputil.cpp HttpCoroutineAdapter static helpers (see cf_http.h) ----------------------------

    namespace
    {
        // llcorehttputil.cpp, verbatim
        void logMessageSuccess(std::string logAuth, std::string url, std::string message)
        {
            LL_INFOS() << logAuth << " Success '" << message << "' for " << url << LL_ENDL;
        }

        // llcorehttputil.cpp, verbatim
        void logMessageFail(std::string logAuth, std::string url, std::string message)
        {
            LL_WARNS("CoreHTTP") << logAuth << " Possible failure '" << message << "' for " << url << LL_ENDL;
        }

        // llcorehttputil.cpp HttpCoroutineAdapter::trivialGetCoro(), verbatim except the headers.
        void trivialGetCoro(std::string url, LLCore::HttpRequest::policy_t policyId, completionCallback_t success, completionCallback_t failure)
        {
            LLCoreHttpUtil::HttpCoroutineAdapter::ptr_t
                httpAdapter = std::make_shared<LLCoreHttpUtil::HttpCoroutineAdapter>("genericGetCoro", policyId);
            LLCore::HttpRequest::ptr_t httpRequest = std::make_shared<LLCore::HttpRequest>();
            LLCore::HttpOptions::ptr_t httpOpts = std::make_shared<LLCore::HttpOptions>();

            httpOpts->setWantHeaders(true);

            LL_INFOS("HttpCoroutineAdapter", "genericGetCoro") << "Generic GET for " << url << LL_ENDL;

            // libcrystalfrost: was getAndSuspend(httpRequest, url, httpOpts) (default-constructed headers).
            LLSD result = httpAdapter->getAndSuspend(httpRequest, url, httpOpts, newHeaders());

            LLSD httpResults = result[LLCoreHttpUtil::HttpCoroutineAdapter::HTTP_RESULTS];
            LLCore::HttpStatus status = LLCoreHttpUtil::HttpCoroutineAdapter::getStatusFromLLSD(httpResults);

            if (!status)
            {
                if (failure)
                {
                    failure(httpResults);
                }
            }
            else
            {
                if (success)
                {
                    success(result);
                }
            }
        }

        // llcorehttputil.cpp HttpCoroutineAdapter::trivialPostCoro(), verbatim except the headers.
        void trivialPostCoro(std::string url, LLCore::HttpRequest::policy_t policyId, LLSD postData, completionCallback_t success, completionCallback_t failure)
        {
            LLCoreHttpUtil::HttpCoroutineAdapter::ptr_t
                httpAdapter = std::make_shared<LLCoreHttpUtil::HttpCoroutineAdapter>("genericPostCoro", policyId);
            LLCore::HttpRequest::ptr_t httpRequest = std::make_shared<LLCore::HttpRequest>();
            LLCore::HttpOptions::ptr_t httpOpts = std::make_shared<LLCore::HttpOptions>();

            httpOpts->setWantHeaders(true);

            LL_INFOS("HttpCoroutineAdapter", "genericPostCoro") << "Generic POST for " << url << LL_ENDL;

            // libcrystalfrost: was postAndSuspend(httpRequest, url, postData, httpOpts) (default-constructed headers).
            LLSD result = httpAdapter->postAndSuspend(httpRequest, url, postData, httpOpts, newHeaders());

            LLSD httpResults = result[LLCoreHttpUtil::HttpCoroutineAdapter::HTTP_RESULTS];
            LLCore::HttpStatus status = LLCoreHttpUtil::HttpCoroutineAdapter::getStatusFromLLSD(httpResults);

            if (!status)
            {
                // If a failure routine is provided do it.
                if (failure)
                {
                    failure(httpResults);
                }
            }
            else
            {
                // If a success routine is provided do it.
                if (success)
                {
                    success(result);
                }
            }
        }
    }

    // llcorehttputil.cpp HttpCoroutineAdapter::callbackHttpGet(), verbatim (launches the libcrystalfrost coroutine).
    void callbackHttpGet(const std::string &url, LLCore::HttpRequest::policy_t policyId, completionCallback_t success, completionCallback_t failure)
    {
        cf::launchCoro("HttpCoroutineAdapter::genericGetCoro",
            boost::bind(&trivialGetCoro, url, policyId, success, failure));
    }

    // llcorehttputil.cpp HttpCoroutineAdapter::callbackHttpPost(), verbatim (launches the libcrystalfrost coroutine).
    void callbackHttpPost(const std::string &url, LLCore::HttpRequest::policy_t policyId, const LLSD &postData, completionCallback_t success, completionCallback_t failure)
    {
        cf::launchCoro("HttpCoroutineAdapter::genericPostCoro",
            boost::bind(&trivialPostCoro, url, policyId, postData, success, failure));
    }

    // llcorehttputil.cpp HttpCoroutineAdapter::messageHttpPost(), verbatim.
    void messageHttpPost(const std::string &url, const LLSD &postData, const std::string &success, const std::string &failure)
    {
        completionCallback_t cbSuccess = (success.empty()) ? nullptr :
            static_cast<completionCallback_t>(boost::bind(&logMessageSuccess, "HttpCoroutineAdapter", url, success));
        completionCallback_t cbFailure = (failure.empty()) ? nullptr :
            static_cast<completionCallback_t>(boost::bind(&logMessageFail, "HttpCoroutineAdapter", url, failure));

        callbackHttpPost(url, postData, cbSuccess, cbFailure);
    }

    void shutdown()
    {
        if (!sStarted)
        {
            return;
        }
        sStarted = false;

        constexpr F64 MAX_THREAD_WAIT_SECONDS = 10.0;
        auto handler = std::make_shared<StopHandler>();
        LLCore::HttpRequest request;
        LLCore::HttpHandle handle = request.requestStopThread(handler);
        if (handle != LLCORE_HTTP_HANDLE_INVALID)
        {
            const F64 deadline = LLTimer::getTotalSeconds() + MAX_THREAD_WAIT_SECONDS;
            while (!handler->mStopped && LLTimer::getTotalSeconds() < deadline)
            {
                request.update(200000);
                ms_sleep(50);
            }
        }
        if (!handler->mStopped)
        {
            LL_WARNS("libcrystalfrost") << "HTTP thread did not stop cleanly" << LL_ENDL;
        }

        LLCore::HttpStatus status = LLCore::HttpRequest::destroyService();
        if (!status)
        {
            LL_WARNS("libcrystalfrost") << "Failed to destroy HTTP service: " << status.toString() << LL_ENDL;
        }
        LLCore::LLHttp::cleanup();
    }
}
