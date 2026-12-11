/**
 * libcrystalfrost seam standing in for newview/llavataractions.h.
 *
 * Firestorm's LLAvatarActions is the hub for everything you can do to an
 * avatar (IM, call, pay, profile, teleports, sharing, blocking...). Most of
 * those open floaters that aren't ported yet. Kept verbatim
 * (port/seams/llavataractions.cpp): the friendship queries, the add/remove
 * friend dialogs and their responses, the teleport request, startIM (which
 * opens nothing until IM is ported), the contact-set and profile floater
 * calls (LLFloaterReg warns while those floaters aren't registered).
 * CF-PORT-NEXT(AVATAR-ACTIONS): the rest, marked in the .cpp.
 *
 * This library is derived from the Firestorm viewer and is licensed under
 * the GNU Lesser General Public License, version 2.1.
 */
#ifndef LL_LLAVATARACTIONS_H
#define LL_LLAVATARACTIONS_H

#include "llsd.h"
#include "lluuid.h"
#include "llavatarname.h"

#include <set>
#include <string>
#include <vector>

class LLAvatarName;
class LLFloater;
class LLView;
class LLInventoryPanel;

// llavataractions.h, verbatim
std::string getProfileURL(const std::string& agent_name, bool feed_only = false);

class LLAvatarActions
{
public:
    static void requestFriendshipDialog(const LLUUID& id, const std::string& name);
    static void requestFriendshipDialog(const LLUUID& id);
    static void removeFriendDialog(const LLUUID& id);
    static void removeFriendsDialog(const uuid_vec_t& ids);
    static void offerTeleport(const LLUUID& invitee);
    static void offerTeleport(const uuid_vec_t& ids);
    static void startIM(const LLUUID& id);
    static void endIM(const LLUUID& id);
    static const LLUUID startConference(const uuid_vec_t& ids, const LLUUID& floater_id = LLUUID::null);
    static void showProfile(const LLUUID& avatar_id);
    // llavataractions.h, verbatim: the profile floater's calls (the renderer's profile window, port/cf_profile_model.h)
    static bool profileVisible(const LLUUID& avatar_id);
    static void hideProfile(const LLUUID& avatar_id);
    static bool myProfileVisible();
    static bool myPicksTabVisible();
    static void showPicks(const LLUUID& avatar_id);
    static void showPick(const LLUUID& avatar_id, const LLUUID& pick_id);
    static void createPick();
    static bool isPickTabSelected(const LLUUID& avatar_id);
    static void showClassifieds(const LLUUID& avatar_id);
    static void showClassified(const LLUUID& avatar_id, const LLUUID& classified_id, bool edit = false);
    static void createClassified();
    static void showOnMap(const LLUUID& id);
    static void pay(const LLUUID& id);
    static void teleportRequest(const LLUUID& id);
    static void teleport_request_callback(const LLSD& notification, const LLSD& response);
    static bool isFriend(const LLUUID& id);
    static bool canOfferTeleport(const LLUUID& id);
    static bool canOfferTeleport(const uuid_vec_t& ids);
    static bool canRequestTeleport(const LLUUID& id);
    static void viewChatHistory(const LLUUID& id);
    static void addToContactSet(const LLUUID& agent_id);
    static void addToContactSet(const uuid_vec_t& agent_ids);
    static bool canZoomIn(const LLUUID& id);
    static void zoomIn(const LLUUID& id);
    static void teleportTo(const LLUUID& id);
    static void track(const LLUUID& id);

    // llavataractions.cpp, verbatim (see the .cpp)
    static bool isBlocked(const LLUUID& id);
    static bool isVoiceMuted(const LLUUID& id);                    // llavataractions.h, verbatim
    static void toggleMute(const LLUUID& id, U32 flags);           // llavataractions.h, verbatim
    static void toggleMuteVoice(const LLUUID& id);                  // llavataractions.h, verbatim (the voice volume floater)
    static std::set<LLUUID> getInventorySelectedUUIDs(LLInventoryPanel* active_panel = NULL);
    static bool canShareSelectedItems(LLInventoryPanel* inv_panel = NULL);
    // CF-PORT-NEXT(GIVE-INVENTORY): sharing opens the avatar picker (LLFloaterAvatarPicker), which is not ported
    static void shareWithAvatars(LLView * panel) { }
    static void shareWithAvatars(const uuid_set_t inventory_selected_uuids, LLFloater* root_floater) { }
    static bool canBlock(const LLUUID& id);

    // CF-PORT-NEXT(AVATAR-ACTIONS): the rest of the mini map's avatar menu (llnetmap.cpp). Voice, sharing,
    // blocking, reporting, group invites, script info, land and estate tools, and derendering open floaters or
    // reach systems that are not ported: these do nothing, and the checks say "no".
    static void startCall(const LLUUID& id);                       // llavataractions.h, verbatim
    static bool canCall();                                          // llavataractions.h, verbatim (no voice: false)
    static const LLUUID startAdhocCall(const uuid_vec_t& ids, const LLUUID& floater_id = LLUUID::null);
    // llavataractions.h, verbatim
    static void buildResidentsString(std::vector<LLAvatarName> avatar_names, std::string& residents_string, bool complete_name = false);
    static void buildResidentsString(const uuid_vec_t& avatar_uuids, std::string& residents_string);
    static void share(const LLUUID& id) { }
    static bool toggleBlock(const LLUUID& id);                      // llavataractions.cpp, verbatim
    static void report(const LLUUID& idAgent) { }
    static void inviteToGroup(const LLUUID& id);    // llavataractions.cpp, verbatim but for the group picker (the renderer's)
    static void getScriptInfo(const LLUUID& idAgent) { }
    static bool canLandFreezeOrEject(const LLUUID& idAgent) { return false; }
    static void landEject(const LLUUID& idAgent) { }
    static void landFreeze(const LLUUID& idAgent) { }
    static bool canEstateKickOrTeleportHome(const LLUUID& idAgent) { return false; }
    static void estateKick(const LLUUID& idAgent) { }
    static void estateTeleportHome(const LLUUID& idAgent) { }
    static void estateBan(const LLUUID& idAgent) { }
    static void derender(const LLUUID& agent_id, bool permanent) { }

private:
    static void callback_invite_to_group(LLUUID group_id, LLUUID id);    // llavataractions.h, verbatim
    static bool handlePay(const LLSD& notification, const LLSD& response, LLUUID avatar_id);   // llavataractions.h, verbatim
    static bool callbackAddFriendWithMessage(const LLSD& notification, const LLSD& response);
    static bool handleRemove(const LLSD& notification, const LLSD& response);
    static void requestFriendship(const LLUUID& target_id, const std::string& target_name, const std::string& message);
};

#endif // LL_LLAVATARACTIONS_H
