/**
 * libcrystalfrost seam standing in for newview/llgroupactions.h.
 *
 * Firestorm's LLGroupActions opens the group floaters and IM sessions and
 * sends the group requests. Verbatim (port/seams/llgroupactions.cpp): activate,
 * join, leave, the group IM actions (startIM, leaveIM, snoozeIM, endIM), and the
 * standalone group floater calls (show, createGroup, refresh, refresh_notices,
 * closeGroup: the renderer's group windows, port/cf_group_model.h).
 * startCall (verbatim). CF-PORT-NEXT(INSPECTORS): inspect asks the
 * renderer (the group inspector is not ported).
 *
 * This library is derived from the Firestorm viewer and is licensed under
 * the GNU Lesser General Public License, version 2.1.
 */
#ifndef LL_LLGROUPACTIONS_H
#define LL_LLGROUPACTIONS_H

#include "lluuid.h"
#include "llsd.h"
#include <string>
#include <vector>

class LLGroupActions
{
public:
    // llgroupactions.h, verbatim (port/seams/llgroupactions.cpp); show / createGroup / search ask the renderer for
    // its group windows (UI model channels "group", "group_create", "search")
    static void search();
    static void join(const LLUUID& group_id);
    static void inspect(const LLUUID& group_id);
    static void refresh(const LLUUID& group_id);
    static void refresh_notices(const LLUUID& group_id = LLUUID::null);
    static void closeGroup(const LLUUID& group_id);
    static void leave(const LLUUID& group_id);
    static void activate(const LLUUID& group_id);
    static void show(const LLUUID& group_id, bool expand_notices_tab = false);
    static void createGroup();
    static void processLeaveGroupDataResponse(const LLUUID group_id);
    // llgroupactions.h, verbatim (port/seams/llgroupactions.cpp)
    static LLUUID startIM(const LLUUID& group_id);
    static void leaveIM(const LLUUID& group_id);
    static void snoozeIM(const LLUUID& group_id);
    static void endIM(const LLUUID& group_id);

    // llgroupactions.h, verbatim (port/seams/llgroupactions.cpp)
    static bool isInGroup(const LLUUID& group_id);
    static bool isAvatarMemberOfGroup(const LLUUID& group_id, const LLUUID& avatar_id);
    static bool canEjectFromGroup(const LLUUID& idGroup, const LLUUID& idAgent);
    static void ejectFromGroup(const LLUUID& idGroup, const LLUUID& idAgent);
    static bool callbackEject(const LLSD& notification, const LLSD& response);  // <FS:CR> FIRE-8499 - Eject from group confirmation
    static bool canBanFromAnyGroup(const LLUUID& idAgent);
    static void banFromAllGroups(const LLUUID& idAgent);
    static void unbanFromAllGroups(const LLUUID& idAgent);
    static bool isBanFromAllGroupsRunning();

private:
    static bool onJoinGroup(const LLSD& notification, const LLSD& response);
    static bool onLeaveGroup(const LLSD& notification, const LLSD& response);
    // <FS:PP> Ban or unban from all groups
    static void confirmBanFromAllGroups(const LLUUID& idAgent, bool ban);
    static bool callbackBanFromAllGroups(const LLSD& notification, const LLSD& response);
    static void banFromAllGroupsCoro(uuid_vec_t group_ids, std::vector<std::string> group_names, LLUUID idAgent, bool ban);
    static S32 sBanFromAllGroupsRuns;
    // </FS:PP>
public:
    // llgroupactions.h, verbatim (port/seams/llgroupactions.cpp)
    static void startCall(const LLUUID& group_id);
};

#endif // LL_LLGROUPACTIONS_H
