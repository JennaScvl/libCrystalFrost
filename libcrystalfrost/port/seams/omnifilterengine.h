/*
 * libcrystalfrost - seam for Firestorm's omnifilterengine.h (the Omnifilter message filter).
 *
 * The Omnifilter isn't ported (OmnifilterEnabled is off by default): nothing ever matches.
 * The Haystack/Needle types are verbatim so the callers compile unchanged.
 * CF-PORT-NEXT(OMNIFILTER): port omnifilterengine.cpp.
 *
 * This library is derived from the Firestorm viewer and is licensed under
 * the GNU Lesser General Public License, version 2.1.
 */
#ifndef OMNIFILTERENGINE_H
#define OMNIFILTERENGINE_H

#include <set>
#include <string>
#include "llsingleton.h"
#include "lluuid.h"

class OmnifilterEngine : public LLSingleton<OmnifilterEngine>
{
    LLSINGLETON_EMPTY_CTOR(OmnifilterEngine);
public:
    // omnifilterengine.h, verbatim
    enum eType
    {
        NearbyChat,
        GroupChat,
        GroupNotice,
        GroupInvite,
        InstantMessage,
        ObjectChat,
        ObjectInstantMessage,
        ScriptError,
        ScriptDialog,
        FriendshipOffer,
        InventoryOffer,
        Lure,
        TeleportRequest,
        URLRequest,
        TYPES_MAX
    };

    enum eMatchType
    {
        Exact,
        Substring,
        Regex,
        MATCH_TYPES_MAX
    };

    class Haystack
    {
        public:
            // Set all the default values
            std::string mSenderName = "";
            std::string mContent = "";
            std::string mRegionName = "";
            LLUUID mOwnerID = LLUUID::null;
            eType mType = TYPES_MAX;
    };

    class Needle
    {
        public:
            // Set all the default values
            std::string mSenderName = "";
            std::string mContent = "";
            std::string mRegionName = "";
            std::string mChatReplace = "";
            std::string mButtonReply = "";
            std::string mTextBoxReply = "";
            F32 mReplyDelay = 0.0f;
            eMatchType mSenderNameMatchType = eMatchType::Substring;
            eMatchType mContentMatchType = eMatchType::Substring;
            LLUUID mOwnerID = LLUUID::null;
            std::set<eType> mTypes;
            bool mEnabled = false;
            bool mSenderNameCaseInsensitive = false;
            bool mContentCaseInsensitive = false;
    };

    // CF-PORT-NEXT(OMNIFILTER): no rules are loaded, so nothing matches
    const Needle* match(const Haystack& haystack) { return nullptr; }
};

#endif // OMNIFILTERENGINE_H
