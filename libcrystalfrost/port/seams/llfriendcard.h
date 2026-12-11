/**
 * libcrystalfrost seam standing in for newview/llfriendcard.h.
 *
 * CF-PORT-NEXT(FRIENDCARDS): Firestorm's friend card manager (the Calling
 * Cards / Friends folders it keeps in sync with the friends list) is not
 * ported. No folder counts as a friends folder here.
 *
 * This library is derived from the Firestorm viewer and is licensed under
 * the GNU Lesser General Public License, version 2.1.
 */
#ifndef LL_LLFRIENDCARD_H
#define LL_LLFRIENDCARD_H

#include "llsingleton.h"
#include "lluuid.h"
#include <set>

class LLInventoryObject;
class LLViewerInventoryCategory;

class LLFriendCardsManager : public LLSingleton<LLFriendCardsManager>
{
    LLSINGLETON_EMPTY_CTOR(LLFriendCardsManager);
public:
    bool isObjDirectDescendentOfCategory(const LLInventoryObject* obj, const LLViewerInventoryCategory* cat) const { return false; }
    bool isCategoryInFriendFolder(const LLViewerInventoryCategory* cat) const { return false; }
    bool isAnyFriendCategory(const LLUUID& catID) const { return false; }
    // llfriendcard.h, verbatim. CF-PORT-NEXT(FRIENDCARDS): the calling card folders aren't synchronized, so no buddy
    // data is ever stored (putAvatarData()).
    bool isAvatarDataStored(const LLUUID& avatarID) const
    {
        return (mBuddyIDSet.end() != mBuddyIDSet.find(avatarID));
    }
private:
    std::set<LLUUID> mBuddyIDSet;   // llfriendcard.h: avatar_uuid_set_t
};

#endif // LL_LLFRIENDCARD_H
