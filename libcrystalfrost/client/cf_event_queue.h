/*
 * libcrystalfrost - lock-free event queue (library threads -> owner thread)
 *
 * Producers: the library thread and the texture decode pool threads (any
 * thread). Consumer: one thread at a time, normally Unity's main thread
 * through cf_core_poll_event(). The consumer must never wait on a lock the
 * library's threads can hold, so producers push onto a lock-free list
 * (cf::MpscList) and pop() serves from a consumer-private deque, refilling it
 * with one atomic exchange of the whole list when it runs dry.
 *
 * UI LANE: the renderer's UI model messages (CF_EVENT_UI_MODEL) travel on their own list and pop() always serves
 * them first, so a window's reply is never queued behind a burst of texture and mesh uploads (the renderer drains
 * the queue on a time budget). Their order among themselves is kept; relative to other events it is not.
 *
 * This library is derived from the Firestorm viewer and is licensed under
 * the GNU Lesser General Public License, version 2.1.
 */
#pragma once

#include <atomic>
#include <cstdint>
#include <deque>
#include <string>
#include <vector>

#include "cf_mpsc.h"

namespace cf
{
    struct Event
    {
        int32_t              type = 0;
        int32_t              code = 0;
        std::string          text;
        std::string          json;
        std::vector<uint8_t> data;   // optional binary payload
    };

    class EventQueue
    {
    public:
        // Any thread.
        void push(int32_t type, int32_t code, std::string text, std::string json = std::string());
        void push(Event&& event);
        // The consumer thread only.
        bool pop(Event& out);
        // Any thread. The consumer's deque is its own, so this is a request the consumer carries out at its next
        // pop(): everything pushed before the call is dropped then (and anything pushed in between, too).
        void clear();

    private:
        static constexpr size_t MAX_EVENTS = 200000;

        MpscList<Event>     mIncoming;              // producers -> consumer
        std::deque<Event>   mReady;                 // consumer only: taken from mIncoming, not yet popped
        MpscList<Event>     mIncomingUi;            // the UI lane (CF_EVENT_UI_MODEL): served before the rest
        std::deque<Event>   mReadyUi;
        std::atomic<size_t> mCount{ 0 };            // pushed and not yet popped or cleared (for the cap)
        std::atomic<bool>   mOverflowed{ false };   // the "dropping events" warning is queued
        std::atomic<bool>   mClearRequested{ false };
    };

    EventQueue& events();
}
