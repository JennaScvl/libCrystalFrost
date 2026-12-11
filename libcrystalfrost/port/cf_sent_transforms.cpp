/*
 * libcrystalfrost - the transforms the viewer sent for its objects (see cf_sent_transforms.h).
 *
 * This library is derived from the Firestorm viewer and is licensed under
 * the GNU Lesser General Public License, version 2.1.
 */
#include "llviewerprecompiledheaders.h"

#include "cf_sent_transforms.h"

#include "llframetimer.h"
#include "llquaternion.h"
#include "lluuid.h"
#include "v3math.h"
#include "llselectmgr.h"   // UPD_POSITION, UPD_ROTATION, UPD_SCALE

#include <cmath>
#include <deque>
#include <unordered_map>

namespace cf
{
namespace sent_transforms
{
    namespace
    {
        // An echo arrives a round trip after the send; anything older than this is no longer awaited.
        constexpr F64 KEEP_SECONDS = 10.0;
        // Per object and kind: a drag sends a few updates a second.
        constexpr size_t KEEP_COUNT = 64;
        // Positions and scales come back as the F32s sent; rotations come back quantized to U16 per component in
        // terse updates (about 3e-5), so a rotation matches within about 0.05 degrees.
        constexpr F32 POSITION_EPSILON = 0.001f;
        constexpr F32 SCALE_EPSILON = 0.0005f;
        constexpr F32 ROTATION_DOT = 1.f - 1e-7f;

        template <typename T>
        struct Sent
        {
            F64 time;
            T value;
        };

        struct Entry
        {
            std::deque<Sent<LLVector3>> positions;
            std::deque<Sent<LLQuaternion>> rotations;
            std::deque<Sent<LLVector3>> scales;
            F64 last = 0.0;
        };

        std::unordered_map<LLUUID, Entry> sEntries;
        F64 sLastPrune = 0.0;

        template <typename T>
        void push(std::deque<Sent<T>>& list, F64 now, const T& value)
        {
            list.push_back({ now, value });
            while (list.size() > KEEP_COUNT || (!list.empty() && now - list.front().time > KEEP_SECONDS))
            {
                list.pop_front();
            }
        }

        void prune(F64 now)
        {
            if (now - sLastPrune < KEEP_SECONDS)
            {
                return;
            }
            sLastPrune = now;
            for (auto it = sEntries.begin(); it != sEntries.end();)
            {
                it = now - it->second.last > KEEP_SECONDS ? sEntries.erase(it) : std::next(it);
            }
        }

        template <typename T, typename Match>
        bool find(const LLUUID& id, Match match)
        {
            auto it = sEntries.find(id);
            if (it == sEntries.end())
            {
                return false;
            }
            const F64 now = LLFrameTimer::getTotalSeconds();
            if (now - it->second.last > KEEP_SECONDS)
            {
                return false;
            }
            return match(it->second, now);
        }

        bool matches(const LLVector3& a, const LLVector3& b, F32 epsilon)
        {
            return fabsf(a.mV[VX] - b.mV[VX]) <= epsilon && fabsf(a.mV[VY] - b.mV[VY]) <= epsilon &&
                   fabsf(a.mV[VZ] - b.mV[VZ]) <= epsilon;
        }

        bool matches(const LLQuaternion& a, const LLQuaternion& b)
        {
            const F32 dot = a.mQ[VX] * b.mQ[VX] + a.mQ[VY] * b.mQ[VY] + a.mQ[VZ] * b.mQ[VZ] + a.mQ[VW] * b.mQ[VW];
            return fabsf(dot) >= ROTATION_DOT;   // q and -q are the same rotation
        }

        template <typename T, typename Near>
        bool contains(const std::deque<Sent<T>>& list, F64 now, Near matches_value)
        {
            for (const Sent<T>& sent : list)
            {
                if (now - sent.time <= KEEP_SECONDS && matches_value(sent.value))
                {
                    return true;
                }
            }
            return false;
        }
    }

    void record(const LLUUID& id, U8 type, const LLVector3& position, const LLQuaternion& rotation,
                const LLVector3& scale)
    {
        if (!(type & (UPD_POSITION | UPD_ROTATION | UPD_SCALE)))
        {
            return;
        }
        const F64 now = LLFrameTimer::getTotalSeconds();
        prune(now);
        Entry& entry = sEntries[id];
        entry.last = now;
        if (type & UPD_POSITION)
        {
            push(entry.positions, now, position);
        }
        if (type & UPD_ROTATION)
        {
            LLQuaternion normalized = rotation;
            normalized.normQuat();
            push(entry.rotations, now, normalized);
        }
        if (type & UPD_SCALE)
        {
            push(entry.scales, now, scale);
        }
    }

    bool isSentPosition(const LLUUID& id, const LLVector3& position_parent)
    {
        return find<LLVector3>(id, [&](const Entry& entry, F64 now) {
            return contains(entry.positions, now,
                            [&](const LLVector3& sent) { return matches(sent, position_parent, POSITION_EPSILON); });
        });
    }

    bool isSentRotation(const LLUUID& id, const LLQuaternion& rotation)
    {
        return find<LLQuaternion>(id, [&](const Entry& entry, F64 now) {
            return contains(entry.rotations, now, [&](const LLQuaternion& sent) { return matches(sent, rotation); });
        });
    }

    bool isSentScale(const LLUUID& id, const LLVector3& scale)
    {
        return find<LLVector3>(id, [&](const Entry& entry, F64 now) {
            return contains(entry.scales, now,
                            [&](const LLVector3& sent) { return matches(sent, scale, SCALE_EPSILON); });
        });
    }
}
}
