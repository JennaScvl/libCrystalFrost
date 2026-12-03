/*
 * libcrystalfrost - cf::LatestValue: a wait-free "latest value" hand-off between
 * exactly one writer thread and exactly one reader thread (a triple buffer).
 *
 * Why: Unity's main thread must never wait on a lock the library's threads can
 * hold. A triple buffer lets the writer publish whole values (a frame, a
 * camera, a list) and the reader pick up the newest one, both without waiting:
 * each side owns one slot outright, and the third ("middle") slot is swapped
 * in and out with a single atomic exchange. Values the reader never acquired
 * are simply overwritten (the reader only ever wants the newest).
 *
 *   Writer:  T& slot = latest.back();  ...edit slot in place...;  latest.publish();
 *   Reader:  if (const T* fresh = latest.acquire()) { ...newest value... }
 *            else { const T* last = latest.current(); ...the last one acquired... }
 *
 * The slot back() returns is the writer's private slot until publish(); after
 * publish() back() is a different slot holding an OLDER value (whatever the
 * reader handed back, or default-constructed), so a writer that edits in place
 * must rewrite every field it publishes. Keeping the old contents lets a writer
 * reuse their capacity (vectors) or skip copying parts that did not change
 * (compare a version stored in the slot).
 *
 * The pointer acquire() / current() return points at the reader's private slot
 * and stays valid (and unchanged) until the reader's next acquire().
 *
 * One writer thread and one reader thread at a time. Either role may move to
 * another thread when the hand-over itself is synchronized (e.g. a value read
 * on the library thread during init, before Unity is allowed to read).
 *
 * This library is derived from the Firestorm viewer and is licensed under
 * the GNU Lesser General Public License, version 2.1.
 */
#pragma once

#include <atomic>
#include <cstdint>

namespace cf
{
    template <class T>
    class LatestValue
    {
    public:
        LatestValue() = default;
        LatestValue(const LatestValue&) = delete;
        LatestValue& operator=(const LatestValue&) = delete;


        T& back()
        {
            return mSlots[mBack];
        }

        void publish()
        {
            const uint8_t previous = mMiddle.exchange(static_cast<uint8_t>(mBack | FRESH), std::memory_order_acq_rel);
            mBack = static_cast<uint8_t>(previous & INDEX_MASK);
        }


        const T* acquire()
        {
            if ((mMiddle.load(std::memory_order_relaxed) & FRESH) == 0)
            {
                return nullptr;
            }
            const uint8_t previous = mMiddle.exchange(mFront, std::memory_order_acq_rel);
            mFront = static_cast<uint8_t>(previous & INDEX_MASK);
            return &mSlots[mFront];
        }

        const T* current() const
        {
            return &mSlots[mFront];
        }

    private:
        static constexpr uint8_t INDEX_MASK = 0x3;
        static constexpr uint8_t FRESH = 0x4;

        T                    mSlots[3]{};
        std::atomic<uint8_t> mMiddle{ 1 };
        uint8_t              mBack = 0;
        uint8_t              mFront = 2;
    };
}
