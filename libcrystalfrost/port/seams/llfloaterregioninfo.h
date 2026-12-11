/**
 * libcrystalfrost seam standing in for newview/llfloaterregioninfo.h.
 *
 * CF-PORT-NEXT(REGIONINFO): the Region/Estate floater is not ported. LLEstateInfoModel tags its estate requests
 * with the floater's request invoice: the two statics, verbatim (sRequestInvoice inline here instead of in
 * llfloaterregioninfo.cpp).
 *
 * This library is derived from the Firestorm viewer and is licensed under
 * the GNU Lesser General Public License, version 2.1.
 */
#ifndef LL_LLFLOATERREGIONINFO_H
#define LL_LLFLOATERREGIONINFO_H

#include "lluuid.h"

class LLFloaterRegionInfo
{
public:
    static const LLUUID& getLastInvoice() { return sRequestInvoice; }
    static void nextInvoice() { sRequestInvoice.generate(); }

private:
    inline static LLUUID sRequestInvoice;
};

#endif // LL_LLFLOATERREGIONINFO_H
