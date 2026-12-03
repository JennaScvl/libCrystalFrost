/**
 * libcrystalfrost seam standing in for newview/llmarketplacefunctions.h.
 *
 * CF-PORT-NEXT(marketplace): Firestorm's Second Life Marketplace (SLM)
 * listings are not ported. The codes are verbatim; LLMarketplaceData knows
 * no listings (every folder is unlisted, no update is pending) and its
 * changes do nothing.
 *
 * This library is derived from the Firestorm viewer and is licensed under
 * the GNU Lesser General Public License, version 2.1.
 */
#ifndef LL_LLMARKETPLACEFUNCTIONS_H
#define LL_LLMARKETPLACEFUNCTIONS_H

#include "llsingleton.h"
#include "lluuid.h"

#include <string>

namespace MarketplaceErrorCodes
{
    enum eCode
    {
        IMPORT_DONE = 200,
        IMPORT_PROCESSING = 202,
        IMPORT_REDIRECT = 302,
        IMPORT_BAD_REQUEST = 400,
        IMPORT_AUTHENTICATION_ERROR = 401,
        IMPORT_FORBIDDEN = 403,
        IMPORT_NOT_FOUND = 404,
        IMPORT_DONE_WITH_ERRORS = 409,
        IMPORT_JOB_FAILED = 410,
        IMPORT_JOB_TIMEOUT = 499,
        IMPORT_SERVER_SITE_DOWN = 500,
        IMPORT_SERVER_API_DISABLED = 503,
    };
}

namespace MarketplaceStatusCodes
{
    enum sCode
    {
        MARKET_PLACE_NOT_INITIALIZED = 0,
        MARKET_PLACE_INITIALIZING = 1,
        MARKET_PLACE_CONNECTION_FAILURE = 2,
        MARKET_PLACE_NOT_MERCHANT = 3,
        MARKET_PLACE_MERCHANT = 4,
        MARKET_PLACE_NOT_MIGRATED_MERCHANT = 5,
        MARKET_PLACE_MIGRATED_MERCHANT = 6
    };
}

namespace MarketplaceFetchCodes
{
    enum sCode
    {
        MARKET_FETCH_NOT_DONE = 0,
        MARKET_FETCH_LOADING = 1,
        MARKET_FETCH_FAILED = 2,
        MARKET_FETCH_DONE = 3
    };
}

class LLMarketplaceData : public LLSingleton<LLMarketplaceData>
{
    LLSINGLETON_EMPTY_CTOR(LLMarketplaceData);
public:
    U32  getSLMStatus() const { return MarketplaceStatusCodes::MARKET_PLACE_NOT_INITIALIZED; }
    bool isSLMDataFetched() { return false; }

    bool createListing(const LLUUID& folder_id) { return false; }
    bool activateListing(const LLUUID& folder_id, bool activate, S32 depth = -1) { return false; }
    bool clearListing(const LLUUID& folder_id, S32 depth = -1) { return false; }
    bool setVersionFolder(const LLUUID& folder_id, const LLUUID& version_id, S32 depth = -1) { return false; }
    bool updateCountOnHand(const LLUUID& folder_id, S32 depth = -1) { return false; }
    bool getListing(const LLUUID& folder_id, S32 depth = -1) { return false; }
    bool getListing(S32 listing_id) { return false; }

    bool isListed(const LLUUID& folder_id) { return false; }
    bool isListedAndActive(const LLUUID& folder_id) { return false; }
    bool isVersionFolder(const LLUUID& folder_id) { return false; }
    bool isInActiveFolder(const LLUUID& obj_id, S32 depth = -1) { return false; }
    LLUUID getActiveFolder(const LLUUID& obj_id, S32 depth = -1) { return LLUUID::null; }
    bool isUpdating(const LLUUID& folder_id, S32 depth = -1) { return false; }

    bool getActivationState(const LLUUID& folder_id) { return false; }
    S32 getListingID(const LLUUID& folder_id) { return 0; }
    LLUUID getVersionFolder(const LLUUID& folder_id) { return LLUUID::null; }
    std::string getListingURL(const LLUUID& folder_id, S32 depth = -1) { return std::string(); }
    S32 getCountOnHand(const LLUUID& folder_id) { return -1; }

    void setUpdating(const LLUUID& folder_id, bool isUpdating) { }
    void setValidationWaiting(const LLUUID& folder_id, S32 count) { }
    void decrementValidationWaiting(const LLUUID& folder_id, S32 count = 1) { }
};

#endif // LL_LLMARKETPLACEFUNCTIONS_H
