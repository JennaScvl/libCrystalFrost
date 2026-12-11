/**
 * libcrystalfrost seam standing in for newview/llexperiencelog.h.
 *
 * CF-PORT-NEXT(EXPERIENCES): the experience log (script experience permission
 * events, from the ExperienceLog capability's notifications) is not ported;
 * its update signal never fires.
 *
 * This library is derived from the Firestorm viewer and is licensed under
 * the GNU Lesser General Public License, version 2.1.
 */
#ifndef LL_LLEXPERIENCELOG_H
#define LL_LLEXPERIENCELOG_H

#include "llsd.h"
#include "llsingleton.h"

#include <boost/signals2.hpp>

class LLExperienceLog : public LLSingleton<LLExperienceLog>
{
    LLSINGLETON_EMPTY_CTOR(LLExperienceLog);
public:
    // llexperiencelog.h, verbatim
    typedef boost::signals2::signal<void(LLSD&)>
        callback_signal_t;
    typedef callback_signal_t::slot_type callback_slot_t;
    typedef boost::signals2::connection callback_connection_t;
    callback_connection_t addUpdateSignal(const callback_slot_t& cb) { return mSignals.connect(cb); }

private:
    callback_signal_t mSignals;
};

#endif // LL_LLEXPERIENCELOG_H
