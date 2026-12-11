/**
 * libcrystalfrost seam standing in for newview/llfloatermarketplacelistings.h.
 *
 * CF-PORT-NEXT(marketplace): the Marketplace Listings floater is not
 * ported. LLMultiItemProperties (the tabbed host for several item
 * properties panels, declared in this header upstream) is verbatim
 * (seams/cf_inventory_floaters.cpp); with nothing to host it closes itself
 * when opened.
 *
 * This library is derived from the Firestorm viewer and is licensed under
 * the GNU Lesser General Public License, version 2.1.
 */
#ifndef LL_LLFLOATERMARKETPLACELISTINGS_H
#define LL_LLFLOATERMARKETPLACELISTINGS_H

#include "llmultifloater.h"
#include "lluuid.h"

// CF-PORT-NEXT(marketplace): the listing association floater is not registered; show() opens nothing.
class LLFloaterAssociateListing
{
public:
    static LLFloaterAssociateListing* show(const LLUUID& folder_id) { return nullptr; }
};

class LLMultiItemProperties : public LLMultiFloater
{
public:
    LLMultiItemProperties(const LLSD& key);
};

#endif // LL_LLFLOATERMARKETPLACELISTINGS_H
