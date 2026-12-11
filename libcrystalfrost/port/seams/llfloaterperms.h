/**
 * libcrystalfrost seam standing in for newview/llfloaterperms.h.
 *
 * Firestorm's LLFloaterPerms is the default-permissions preferences floater.
 * CF-CUT(UI): the floaters (LLFloaterPerms, LLFloaterPermsDefault and the
 * AgentPreferences "default_object_perm_masks" upload). The ported inventory
 * code only uses the static getters that read the permission preferences
 * from gSavedSettings ("<prefix>EveryoneCopy", "<prefix>ShareWithGroup",
 * "<prefix>NextOwnerCopy/Modify/Transfer"); their bodies are copied
 * verbatim from llfloaterperms.cpp (inline here, so no .cpp is needed).
 * CF-PORT-NEXT(perms): LLFloaterPermsDefault::sendInitialPerms() /
 * updateCap() (sends the defaults to the AgentPreferences capability at
 * login).
 *
 * This library is derived from the Firestorm viewer and is licensed under
 * the GNU Lesser General Public License, version 2.1.
 */
#ifndef LL_LLFLOATERPERMPREFS_H
#define LL_LLFLOATERPERMPREFS_H

#include <string>

#include "llpermissionsflags.h"
#include "llviewercontrol.h"

class LLFloaterPerms
{
public:
    // Convenience methods to get current permission preference bitfields from saved settings:
    static U32 getEveryonePerms(std::string prefix=""); // prefix + "EveryoneCopy"
    static U32 getGroupPerms(std::string prefix=""); // prefix + "ShareWithGroup"
    static U32 getNextOwnerPerms(std::string prefix=""); // bitfield for prefix + "NextOwner" + "Copy", "Modify", and "Transfer"
    static U32 getNextOwnerPermsInverted(std::string prefix="");
};

// llfloaterperms.cpp, verbatim
//static
inline U32 LLFloaterPerms::getGroupPerms(std::string prefix)
{
    return gSavedSettings.getBOOL(prefix+"ShareWithGroup") ? PERM_COPY | PERM_MOVE | PERM_MODIFY : PERM_NONE;
}

// llfloaterperms.cpp, verbatim
//static
inline U32 LLFloaterPerms::getEveryonePerms(std::string prefix)
{
    return gSavedSettings.getBOOL(prefix+"EveryoneCopy") ? PERM_COPY : PERM_NONE;
}

// llfloaterperms.cpp, verbatim
//static
inline U32 LLFloaterPerms::getNextOwnerPerms(std::string prefix)
{
    U32 flags = PERM_MOVE;
    if ( gSavedSettings.getBOOL(prefix+"NextOwnerCopy") )
    {
        flags |= PERM_COPY;
    }
    if ( gSavedSettings.getBOOL(prefix+"NextOwnerModify") )
    {
        flags |= PERM_MODIFY;
    }
    if ( gSavedSettings.getBOOL(prefix+"NextOwnerTransfer") )
    {
        flags |= PERM_TRANSFER;
    }
    return flags;
}

// llfloaterperms.cpp, verbatim
//static
inline U32 LLFloaterPerms::getNextOwnerPermsInverted(std::string prefix)
{
    // Sets bits for permissions that are off
    U32 flags = PERM_MOVE;
    if ( !gSavedSettings.getBOOL(prefix+"NextOwnerCopy") )
    {
        flags |= PERM_COPY;
    }
    if ( !gSavedSettings.getBOOL(prefix+"NextOwnerModify") )
    {
        flags |= PERM_MODIFY;
    }
    if ( !gSavedSettings.getBOOL(prefix+"NextOwnerTransfer") )
    {
        flags |= PERM_TRANSFER;
    }
    return flags;
}

// llfloaterperms.h: LLFloaterPermsDefault (the default permissions floater, CF-CUT(UI)) keeps only whether the
// defaults went to the AgentPreferences capability. CF-PORT-NEXT(perms): sendInitialPerms() / updateCap() aren't
// ported, so they never went: FSCommon::applyDefaultBuildPreferences() sends the next-owner permissions itself, as
// Firestorm does until the capability has them.
class LLFloaterPermsDefault
{
public:
    static bool getCapSent() { return false; }
};

#endif // LL_LLFLOATERPERMPREFS_H
