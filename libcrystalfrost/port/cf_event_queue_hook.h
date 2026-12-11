/*
 * libcrystalfrost - the session's view of the event queue (port/lleventpoll.cpp).
 *
 * LLEventPollImpl::handleMessage() dispatches each event as Firestorm does
 * (LLMessageSystem::dispatch), then tells the session, which forwards it to
 * the renderer as CF_EVENT_EVENT_QUEUE. Defined in client/cf_session.cpp.
 *
 * This library is derived from the Firestorm viewer and is licensed under
 * the GNU Lesser General Public License, version 2.1.
 */
#ifndef CF_EVENT_QUEUE_HOOK_H
#define CF_EVENT_QUEUE_HOOK_H

#include <string>

class LLSD;

namespace cf
{
    void eventQueueMessage(const std::string& sender, const std::string& name, const LLSD& body);
}

#endif // CF_EVENT_QUEUE_HOOK_H
