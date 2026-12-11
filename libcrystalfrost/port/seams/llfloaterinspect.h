/**
 * libcrystalfrost seam standing in for newview/llfloaterinspect.h.
 *
 * CF-PORT-NEXT(UI): the Inspect floater ("inspect") is not registered, so no instance exists.
 *
 * This library is derived from the Firestorm viewer and is licensed under
 * the GNU Lesser General Public License, version 2.1.
 */
#ifndef LL_LLFLOATERINSPECT_H
#define LL_LLFLOATERINSPECT_H

#include "llfloater.h"

class LLFloaterInspect : public LLFloater
{
public:
    void dirty() {}
    LLUUID getSelectedUUID() { return LLUUID::null; }
};

#endif // LL_LLFLOATERINSPECT_H
