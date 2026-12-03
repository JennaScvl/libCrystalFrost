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
        std::vector<uint8_t> data;
    };

    class EventQueue
    {
    public:
        void push(int32_t type, int32_t code, std::string text, std::string json = std::string());
        void push(Event&& event);
        bool pop(Event& out);
        void clear();

    private:
        static constexpr size_t MAX_EVENTS = 200000;

        MpscList<Event>     mIncoming;
        std::deque<Event>   mReady;
        std::atomic<size_t> mCount{ 0 };
        std::atomic<bool>   mOverflowed{ false };
        std::atomic<bool>   mClearRequested{ false };
    };

    EventQueue& events();
}
