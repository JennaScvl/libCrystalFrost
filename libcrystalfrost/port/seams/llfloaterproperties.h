/**
 * libcrystalfrost seam standing in for newview/llfloaterproperties.h.
 *
 * CF-PORT-NEXT(UI): Firestorm's legacy item properties floater is not
 * registered. LLMultiProperties (the tabbed host for several) is verbatim
 * (seams/cf_inventory_floaters.cpp); with nothing to host it closes itself
 * when opened.
 *
 * This library is derived from the Firestorm viewer and is licensed under
 * the GNU Lesser General Public License, version 2.1.
 */
#ifndef LL_LLFLOATERPROPERTIES_H
#define LL_LLFLOATERPROPERTIES_H

#include "llmultifloater.h"

class LLMultiProperties : public LLMultiFloater
{
public:
    LLMultiProperties();
};

#endif // LL_LLFLOATERPROPERTIES_H
