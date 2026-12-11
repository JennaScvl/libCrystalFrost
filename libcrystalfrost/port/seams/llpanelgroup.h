/*
 * libcrystalfrost - seam for Firestorm's llpanelgroup.h (the group profile panel).
 *
 * The panel is ported as a model (port/cf_group_model.cpp, namespace cf::group). LLPanelGroup::showNotice() shows a
 * received group notice in the group's open profile window; the notice toast itself is the "GroupNotice"
 * notification.
 *
 * This library is derived from the Firestorm viewer and is licensed under
 * the GNU Lesser General Public License, version 2.1.
 */
#ifndef LL_LLPANELGROUP_H
#define LL_LLPANELGROUP_H

#include <string>
#include "lluuid.h"
#include "cf_group_model.h"

class LLOfferInfo;

class LLPanelGroup
{
public:
    static void showNotice(const std::string& subject,
                           const std::string& message,
                           const LLUUID& group_id,
                           const bool& has_inventory,
                           const std::string& inventory_name,
                           LLOfferInfo* inventory_offer)
    {
        cf::group::showNotice(subject, message, group_id, has_inventory, inventory_name, inventory_offer);
    }
};

#endif // LL_LLPANELGROUP_H
