/**
 * libcrystalfrost seam standing in for newview/llagentdata.h.
 *
 * gAgentID / gAgentSessionID, as in Firestorm. Defined in seams/llagent.cpp.
 * The session sets them from the login response (Firestorm: LLLoginInstance /
 * idle_startup STATE_LOGIN_PROCESS_RESPONSE) and clears them at logout.
 *
 * This library is derived from the Firestorm viewer and is licensed under
 * the GNU Lesser General Public License, version 2.1.
 */
#ifndef LL_LLAGENTDATA_H
#define LL_LLAGENTDATA_H

class LLUUID;
#include <string>

extern LLUUID gAgentID;
extern LLUUID gAgentSessionID;
extern std::string gAgentUsername;   // llagentdata.h, verbatim (set from the login response)

#endif // LL_LLAGENTDATA_H
