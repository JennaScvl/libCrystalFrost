/**
 * libcrystalfrost seam standing in for newview/llfloatergroupinvite.h.
 *
 * The group invite window is the renderer's; LLFloaterGroupInvite / LLPanelGroupInvite are ported as models
 * (port/cf_group_windows.cpp, namespace cf::group; channel "group_invite", and the earlier open request
 * {"kind":"invite", id, ids} on "group", port/cf_group_model.h). This class forwards the static call.
 *
 * This library is derived from the Firestorm viewer and is licensed under
 * the GNU Lesser General Public License, version 2.1.
 */
#ifndef LL_LLFLOATERGROUPINVITE_H
#define LL_LLFLOATERGROUPINVITE_H

#include "lluuid.h"
#include "llsd.h"
#include "cf_group_model.h"

class LLFloaterGroupInvite
{
public:
    static void showForGroup(const LLUUID &group_id, uuid_vec_t *agent_ids = NULL, bool request_update = true)
    {
        cf::group::showInviteForGroup(group_id, agent_ids, request_update);
    }
};

#endif
