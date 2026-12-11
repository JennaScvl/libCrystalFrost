/**
 * libcrystalfrost seam standing in for newview/llviewerassetstats.h.
 *
 * Firestorm's LLViewerAssetStats collects per-region asset fetch metrics for
 * the ViewerMetrics capability report. CF-CUT(STATS): libcrystalfrost sends no
 * metrics, so the recorders the asset storage calls are no-ops. The types and
 * get_timestamp() are verbatim so LLViewerAssetRequest compiles unchanged.
 *
 * This library is derived from the Firestorm viewer and is licensed under
 * the GNU Lesser General Public License, version 2.1.
 */
#ifndef LL_LLVIEWERASSETSTATS_H
#define LL_LLVIEWERASSETSTATS_H

#include "llassettype.h"
#include "lltimer.h"
#include "llunits.h"

class LLViewerAssetStats
{
public:
    typedef U64Microseconds duration_t;    // verbatim
};

namespace LLViewerAssetStatsFF
{
// verbatim
inline LLViewerAssetStats::duration_t get_timestamp()
{
    return LLTimer::getTotalTime();
}

// CF-CUT(STATS): the event and duration loggers.
inline void record_enqueue(LLAssetType::EType, bool /*with_http*/, bool /*is_temp*/) {}
inline void record_dequeue(LLAssetType::EType, bool /*with_http*/, bool /*is_temp*/) {}
inline void record_response(LLAssetType::EType, bool /*with_http*/, bool /*is_temp*/,
                            LLViewerAssetStats::duration_t /*duration*/, F64 /*bytes*/ = 0) {}
} // namespace LLViewerAssetStatsFF

#endif // LL_LLVIEWERASSETSTATS_H
