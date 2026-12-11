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
        // The cap is approximate with several producers (each may pass the check before the others count), which
        // is fine: it only stops unbounded growth when the owner thread has stopped draining.
        if (mCount.load(std::memory_order_relaxed) >= MAX_EVENTS)
        {
            // Drop rather than grow forever, with one warning per overflow (the first producer to get here).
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
        // Re-arm the warning once there is room again; only written when it changes (keeps the hot path to loads).
        if (mOverflowed.load(std::memory_order_relaxed))
        {
            mOverflowed.store(false, std::memory_order_relaxed);
        }
        mCount.fetch_add(1, std::memory_order_relaxed);
        if (event.type == CF_EVENT_UI_MODEL)
        {
            mIncomingUi.push(std::move(event));     // the UI lane (cf_event_queue.h)
            return;
        }
        mIncoming.push(std::move(event));
    }

    bool EventQueue::pop(Event& out)
    {
        // clear() from any thread: carried out here, where the deque is ours. The acquire pairs with clear()'s
        // release, so everything pushed before the clear() is in mIncoming by now and drained below.
        if (mClearRequested.load(std::memory_order_relaxed)
            && mClearRequested.exchange(false, std::memory_order_acquire))
        {
            size_t dropped = mReady.size() + mReadyUi.size();
            mReady.clear();
            mReadyUi.clear();
            mIncoming.drain([&dropped](Event&) { ++dropped; });
            mIncomingUi.drain([&dropped](Event&) { ++dropped; });
            mCount.fetch_sub(dropped, std::memory_order_relaxed);
        }

        // the UI lane first: a window's reply never waits behind uploads
        if (mReadyUi.empty() && !mIncomingUi.empty())
        {
            mIncomingUi.drain([this](Event& event) { mReadyUi.push_back(std::move(event)); });
        }
        if (!mReadyUi.empty())
        {
            out = std::move(mReadyUi.front());
            mReadyUi.pop_front();
            mCount.fetch_sub(1, std::memory_order_relaxed);
            return true;
        }

        if (mReady.empty())
        {
            if (mIncoming.empty())
            {
                return false;   // nothing new: one load, no read-modify-write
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
