/**
 * libcrystalfrost seam standing in for newview/llappcorehttp.h.
 *
 * Firestorm's LLAppCoreHttp creates one llcorehttp policy class per
 * EAppPolicy and configures it from settings. In libcrystalfrost the HTTP
 * service and its policy classes belong to client/cf_http.cpp; this seam
 * keeps Firestorm's enum and getPolicy()/isPipelined() so the mesh
 * repository's code stays verbatim, and maps the policies onto cf_http's:
 *   AP_MESH1, AP_MESH2, AP_LARGE_MESH -> cf::http::POLICY_MESH
 *   AP_TEXTURE                        -> cf::http::POLICY_TEXTURE
 *   AP_LONG_POLL                      -> cf::http::POLICY_LONG_POLL
 *   everything else                   -> cf::http::POLICY_DEFAULT
 * CF-PORT-NEXT(http): cf_http has a single mesh class (8 connections).
 * Firestorm gives AP_MESH1 32 (MeshMaxConcurrentRequests), AP_MESH2 8
 * (Mesh2MaxConcurrentRequests, pipelined when HttpPipelining) and
 * AP_LARGE_MESH 2, so large (>2MB) LODs share the small-mesh connections.
 *
 * The User-Agent is not a policy option: requests must carry the header
 * from cf::http::newHeaders() (see llmeshrepository.cpp).
 *
 * This library is derived from the Firestorm viewer and is licensed under
 * the GNU Lesser General Public License, version 2.1.
 */
#ifndef _LL_APP_COREHTTP_H_
#define _LL_APP_COREHTTP_H_

#include "httprequest.h"
#include "httpheaders.h"

#include "../../client/cf_http.h"   // cf::http::policy(), cf::http::newHeaders()

class LLAppCoreHttp
{
public:
    static const long           PIPELINING_DEPTH;

    typedef LLCore::HttpRequest::policy_t policy_t;

    // llappcorehttp.h, verbatim (names and order; the per-policy comments are in the real header)
    enum EAppPolicy
    {
        AP_DEFAULT,
        AP_ASSET,
        AP_TEXTURE,
        AP_MESH1,
        AP_MESH2,
        AP_LARGE_MESH,
        AP_UPLOADS,
        AP_LONG_POLL,
        AP_INVENTORY,
        AP_REPORTING = AP_INVENTORY,    // Piggy-back on inventory
        AP_MATERIALS,
        AP_AGENT,
        AP_COUNT                        // Must be last
    };

    // Policy class id for the given policy (cf_http's class, see above).
    policy_t getPolicy(EAppPolicy policy) const;

    // Whether the policy's class is pipelined. cf_http sets no pipelining depth on its classes, so this is
    // false for every policy (Firestorm: HttpPipelining && the policy allows it, i.e. AP_MESH2, AP_TEXTURE, AP_ASSET).
    // CF-PORT-NEXT(http): pipeline the mesh class (PO_PIPELINING_DEPTH = PIPELINING_DEPTH) to match Firestorm's
    // GetMesh2 request high-water mark (2 * PIPELINING_DEPTH * Mesh2MaxConcurrentRequests).
    bool isPipelined(EAppPolicy policy) const;
};

#endif  // _LL_APP_COREHTTP_H_
