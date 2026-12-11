/*
 * libcrystalfrost - starting the library's coroutines.
 *
 * LLCoros::toplevel() on Windows (llcoros.cpp sehandle()/cpphandle()) catches
 * only LLCoros::Stop and LLContinueError: any other exception escapes the
 * coroutine and terminates the process. In Firestorm that is an LL_ERRS
 * crashing the viewer; in the library it would take the host (Unity) down.
 * launchCoro() starts the coroutine through LLCoros and keeps any other
 * exception, as llcoros.cpp's non-Windows path does (saveException()), for
 * the main fiber: rethrowCoroExceptions(), each frame beside
 * LLCoros::rethrow(), raises it where the frame loop reports it as
 * CF_EVENT_FATAL.
 *
 * This library is derived from the Firestorm viewer and is licensed under
 * the GNU Lesser General Public License, version 2.1.
 */
#ifndef CF_CORO_H
#define CF_CORO_H

#include <functional>
#include <string>

namespace cf
{
    std::string launchCoro(const std::string& name, std::function<void()> callable);

    // The main fiber: rethrows the first exception a coroutine started by launchCoro() left.
    void rethrowCoroExceptions();
}

#endif // CF_CORO_H
