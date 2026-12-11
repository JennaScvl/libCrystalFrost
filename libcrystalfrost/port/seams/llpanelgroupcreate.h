/**
 * libcrystalfrost seam standing in for newview/llpanelgroupcreate.h.
 *
 * The group creation panel is ported as a model (port/cf_group_model.cpp, namespace cf::group); this class forwards
 * the static call LLGroupMgr makes when the group was created.
 *
 * This library is derived from the Firestorm viewer and is licensed under
 * the GNU Lesser General Public License, version 2.1.
 */
#ifndef LL_LLPANELGROUPCREATE_H
#define LL_LLPANELGROUPCREATE_H

#include "lluuid.h"
#include "cf_group_model.h"

class LLPanelGroupCreate
{
public:
    static void refreshCreatedGroup(const LLUUID& group_id) { cf::group::refreshCreatedGroup(group_id); }
};

#endif
