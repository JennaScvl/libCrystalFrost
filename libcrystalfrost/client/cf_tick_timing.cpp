/*
 * libcrystalfrost - where the library frame's time goes (see cf_tick_timing.h)
 *
 * This library is derived from the Firestorm viewer and is licensed under
 * the GNU Lesser General Public License, version 2.1.
 */
#include "linden_common.h"

#include "cf_tick_timing.h"

#include <algorithm>
#include <chrono>
#include <cstdio>

#include "cf_event_queue.h"
#include "libcrystalfrost.h"

namespace cf::tick_timing
{
    namespace
    {
        using Clock = std::chrono::steady_clock;

        constexpr double SLOW_FRAME_MS = 200.0;     // a frame this slow logs its own breakdown

        const char* const PHASE_NAMES[PHASE_COUNT] =
        {
            "commands", "cammirror", "coros", "mainloop", "input", "frametimers", "agentupd", "network",
            "callbacks", "agent", "objects", "regions", "camera", "uiupdate", "pick", "geometry", "cull", "sky",
            "occlusion", "emit", "uidraw", "fetcher", "meshrepo", "terrain", "sleep",
        };

        int               sCurrent = -1;            // the running phase, or -1
        Clock::time_point sPhaseStart;
        Clock::time_point sFrameStart;
        bool              sFrameStarted = false;
        double            sFrame[PHASE_COUNT] = {}; // this frame, ms per phase

        Clock::time_point sWindowStart;
        int               sWindowFrames = 0;
        double            sSum[PHASE_COUNT + 1] = {};   // the window, ms; [PHASE_COUNT] = other
        double            sMax[PHASE_COUNT + 1] = {};
        double            sFrameSum = 0.0;
        double            sFrameMax = 0.0;
        std::string       sSummary;

        double ms(Clock::duration d) { return std::chrono::duration<double, std::milli>(d).count(); }

        void close(Clock::time_point now)
        {
            if (sCurrent >= 0)
            {
                sFrame[sCurrent] += ms(now - sPhaseStart);
                sCurrent = -1;
            }
        }

        void publish(Clock::time_point now)
        {
            const double seconds = ms(now - sWindowStart) / 1000.0;
            const double frames = sWindowFrames > 0 ? sWindowFrames : 1;
            int order[PHASE_COUNT + 1];
            for (int i = 0; i <= PHASE_COUNT; ++i)
            {
                order[i] = i;
            }
            std::sort(order, order + PHASE_COUNT + 1, [](int a, int b) { return sSum[a] > sSum[b]; });

            char buffer[96];
            std::string line;
            line.reserve(512);
            std::snprintf(buffer, sizeof(buffer), "frames %d (%.1f/s) | frame avg %.1f max %.1f |",
                          sWindowFrames, seconds > 0.0 ? sWindowFrames / seconds : 0.0, sFrameSum / frames, sFrameMax);
            line += buffer;
            for (int i = 0; i <= PHASE_COUNT; ++i)
            {
                const int p = order[i];
                const double average = sSum[p] / frames;
                if (average < 0.05 && sMax[p] < 0.5)
                {
                    continue;
                }
                std::snprintf(buffer, sizeof(buffer), " %s %.1f/%.1f", p == PHASE_COUNT ? "other" : PHASE_NAMES[p],
                              average, sMax[p]);
                line += buffer;
            }
            sSummary = line;
            events().push(CF_EVENT_LIBRARY_TIMING, 0, line);

            sWindowStart = now;
            sWindowFrames = 0;
            std::fill(sSum, sSum + PHASE_COUNT + 1, 0.0);
            std::fill(sMax, sMax + PHASE_COUNT + 1, 0.0);
            sFrameSum = 0.0;
            sFrameMax = 0.0;
        }
    }

    void begin(Phase phase)
    {
        const Clock::time_point now = Clock::now();
        if (!sFrameStarted)
        {
            sFrameStarted = true;
            sFrameStart = now;
            sWindowStart = now;
        }
        close(now);
        sCurrent = phase;
        sPhaseStart = now;
    }

    void end()
    {
        close(Clock::now());
    }

    void endFrame()
    {
        const Clock::time_point now = Clock::now();
        close(now);
        if (!sFrameStarted)
        {
            return;
        }
        const double frame = ms(now - sFrameStart);
        double timed = 0.0;
        for (int p = 0; p < PHASE_COUNT; ++p)
        {
            timed += sFrame[p];
            sSum[p] += sFrame[p];
            sMax[p] = std::max(sMax[p], sFrame[p]);
        }
        const double other = std::max(0.0, frame - timed);
        sSum[PHASE_COUNT] += other;
        sMax[PHASE_COUNT] = std::max(sMax[PHASE_COUNT], other);
        sFrameSum += frame;
        sFrameMax = std::max(sFrameMax, frame);
        ++sWindowFrames;

        if (frame >= SLOW_FRAME_MS)
        {
            std::string line;
            char buffer[64];
            for (int p = 0; p < PHASE_COUNT; ++p)
            {
                if (sFrame[p] >= 1.0)
                {
                    std::snprintf(buffer, sizeof(buffer), " %s %.1f", PHASE_NAMES[p], sFrame[p]);
                    line += buffer;
                }
            }
            std::snprintf(buffer, sizeof(buffer), " other %.1f", other);
            line += buffer;
            LL_INFOS("libcrystalfrost") << "Slow library frame " << (int)frame << " ms:" << line << LL_ENDL;
        }

        std::fill(sFrame, sFrame + PHASE_COUNT, 0.0);
        sFrameStart = now;
        if (ms(now - sWindowStart) >= 1000.0)
        {
            publish(now);
        }
    }

    const std::string& lastSummary()
    {
        return sSummary;
    }
}
