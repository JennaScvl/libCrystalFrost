/**
 * libcrystalfrost seam standing in for newview/llappcorehttp.cpp
 * (see seams/llappcorehttp.h).
 *
 * This library is derived from the Firestorm viewer and is licensed under
 * the GNU Lesser General Public License, version 2.1.
 */
#include "llviewerprecompiledheaders.h"
#include "llappcorehttp.h"

// llappcorehttp.cpp
const long LLAppCoreHttp::PIPELINING_DEPTH(5L);

LLAppCoreHttp::policy_t LLAppCoreHttp::getPolicy(EAppPolicy policy) const
{
    switch (policy)
    {
    case AP_MESH1:
    case AP_MESH2:
    case AP_LARGE_MESH:
        return cf::http::policy(cf::http::POLICY_MESH);
    case AP_TEXTURE:
        return cf::http::policy(cf::http::POLICY_TEXTURE);
    case AP_LONG_POLL:
        return cf::http::policy(cf::http::POLICY_LONG_POLL);
    default:
        return cf::http::policy(cf::http::POLICY_DEFAULT);
    }
}

bool LLAppCoreHttp::isPipelined(EAppPolicy policy) const
{
    return false;
}
