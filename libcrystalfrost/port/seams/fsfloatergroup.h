/*
 * libcrystalfrost - seam for Firestorm's fsfloatergroup.h (the group profile floater).
 *
 * The floater is the renderer's group window; its model is FSFloaterGroup in port/cf_group_model.cpp (namespace
 * cf::group). This class forwards the static calls the ported code makes.
 *
 * This library is derived from the Firestorm viewer and is licensed under
 * the GNU Lesser General Public License, version 2.1.
 */
#ifndef FS_FLOATERGROUP_H
#define FS_FLOATERGROUP_H

#include "lluuid.h"
#include "llsd.h"
#include "cf_group_model.h"

class FSFloaterGroup
{
public:
    // fsfloatergroup.h: openGroupFloater returns the floater (the renderer's; callers here only open it)
    static void openGroupFloater(const LLUUID& group_id) { cf::group::openGroupFloater(LLSD().with("group_id", group_id)); }
    static void openGroupFloater(const LLSD& params) { cf::group::openGroupFloater(params); }
    static void closeGroupFloater(const LLUUID& group_id) { cf::group::closeGroupFloater(group_id); }
    static bool isFloaterVisible(const LLUUID& group_id) { return cf::group::isGroupFloaterVisible(group_id); }
};

#endif // FS_FLOATERGROUP_H
