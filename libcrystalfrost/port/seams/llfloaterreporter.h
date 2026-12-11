/**
 * libcrystalfrost seam standing in for newview/llfloaterreporter.h.
 *
 * CF-PORT-NEXT(UI): the Report Abuse floater ("reporter") is not registered, so no instance exists.
 *
 * This library is derived from the Firestorm viewer and is licensed under
 * the GNU Lesser General Public License, version 2.1.
 */
#ifndef LL_LLFLOATERREPORTER_H
#define LL_LLFLOATERREPORTER_H

#include "llfloater.h"

// llfloaterreporter.h, verbatim
const U32 COMPLAINT_REPORT_REQUEST  = 0x01 << 1;
const U32 OBJECT_PAY_REQUEST        = 0x01 << 2;

class LLFloaterReporter : public LLFloater
{
public:
    void setPickedObjectProperties(const std::string& object_name, const std::string& owner_name, const LLUUID owner_id) {}
};

#endif // LL_LLFLOATERREPORTER_H
