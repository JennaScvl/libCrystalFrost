/*
 * libcrystalfrost - lock-free event queue (see cf_event_queue.h)
 *
 * This library is derived from the Firestorm viewer and is licensed under
 * the GNU Lesser General Public License, version 2.1.
 */
#include "cf_event_queue.h"

#include "libcrystalfrost.h"

namespace cf
{
    void EventQueue::push(int32_t type, int32_t code, std::string text, std::string json)
    {
        Event event;
        event.type = type;
        event.code = code;
        event.text = std::move(text);
        event.json = std::move(json);
        push(std::move(event));
    }

    void EventQueue::push(Event&& event)
    {
        if (mCount.load(std::memory_order_relaxed) >= MAX_EVENTS)
        {
            if (!mOverflowed.exchange(true, std::memory_order_relaxed))
            {
                Event warning;
                warning.type = CF_EVENT_LOG;
                warning.code = CF_LOG_WARN;
                warning.text = "libcrystalfrost: event queue full, dropping events";
                mCount.fetch_add(1, std::memory_order_relaxed);
                mIncoming.push(std::move(warning));
            }
            return;
        }
        if (mOverflowed.load(std::memory_order_relaxed))
        {
            mOverflowed.store(false, std::memory_order_relaxed);
        }
        mCount.fetch_add(1, std::memory_order_relaxed);
        mIncoming.push(std::move(event));
    }

    bool EventQueue::pop(Event& out)
    {
        if (mClearRequested.load(std::memory_order_relaxed)
            && mClearRequested.exchange(false, std::memory_order_acquire))
        {
            size_t dropped = mReady.size();
            mReady.clear();
            mIncoming.drain([&dropped](Event&) { ++dropped; });
            mCount.fetch_sub(dropped, std::memory_order_relaxed);
        }

        if (mReady.empty())
        {
            if (mIncoming.empty())
            {
                return false;
            }
            mIncoming.drain([this](Event& event) { mReady.push_back(std::move(event)); });
            if (mReady.empty())
            {
                return false;
            }
        }
        out = std::move(mReady.front());
        mReady.pop_front();
        mCount.fetch_sub(1, std::memory_order_relaxed);
        return true;
    }

    void EventQueue::clear()
    {
        mClearRequested.store(true, std::memory_order_release);
    }

    EventQueue& events()
    {
        static EventQueue sQueue;
        return sQueue;
    }
}
