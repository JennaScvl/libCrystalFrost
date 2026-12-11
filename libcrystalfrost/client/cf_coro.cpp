/*
 * libcrystalfrost - starting the library's coroutines (see cf_coro.h).
 *
 * This library is derived from the Firestorm viewer and is licensed under
 * the GNU Lesser General Public License, version 2.1.
 */
#include "linden_common.h"

#include "cf_coro.h"

#include "llcoros.h"
#include "llexception.h"

#include <deque>
#include <exception>
#include <mutex>

namespace cf
{
    namespace
    {
        std::mutex                       sMutex;
        std::deque<std::exception_ptr>   sExceptions;
    }

    std::string launchCoro(const std::string& name, std::function<void()> callable)
    {
        return LLCoros::instance().launch(name, [name, callable = std::move(callable)]()
        {
            try
            {
                callable();
            }
            catch (const LLContinueError&)
            {
                throw;      // LLCoros' own handling (LLCoros::Stop is an LLContinueError)
            }
            catch (...)
            {
                LL_WARNS("LLCoros") << "Capturing uncaught exception in coroutine " << name << LL_ENDL;
                std::lock_guard<std::mutex> lock(sMutex);
                sExceptions.push_back(std::current_exception());
            }
        });
    }

    void rethrowCoroExceptions()
    {
        std::exception_ptr exception;
        {
            std::lock_guard<std::mutex> lock(sMutex);
            if (sExceptions.empty())
            {
                return;
            }
            exception = sExceptions.front();
            sExceptions.pop_front();
        }
        std::rethrow_exception(exception);
    }
}
