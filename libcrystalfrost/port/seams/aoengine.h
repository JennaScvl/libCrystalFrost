/**
 * libcrystalfrost seam standing in for newview/aoengine.h.
 *
 * CF-CUT(MISC): Firestorm's Animation Overrider (<FS:Zi> AOEngine) is a
 * client-side feature configured from the AO floater and driven by
 * inventory. libcrystalfrost does not port it: override() never overrides, so
 * LLVOAvatar::startMotion()/stopMotion() take Firestorm's no-AO path
 * (remapMotionID()) verbatim, and the notifications are no-ops.
 *
 * This library is derived from the Firestorm viewer and is licensed under
 * the GNU Lesser General Public License, version 2.1.
 */
#ifndef AOENGINE_H
#define AOENGINE_H

#include "llsingleton.h"
#include "lluuid.h"

class AOEngine : public LLSingleton<AOEngine>
{
    LLSINGLETON_EMPTY_CTOR(AOEngine);

public:
    // Firestorm returns the override animation, or null when none applies.
    LLUUID override(const LLUUID& motion, bool start) { return LLUUID::null; }
    void checkBelowWater(bool check_underwater) {}
    void reassertAlwaysAnimations(bool onlyIfMissing) {}
    static void onLoginComplete() {}
    void inMouselook(bool in_mouselook) {}
    // Firestorm switches the AO on or off (the animation upload preview switches it off while it plays): there is
    // no AO to switch
    void enable(bool enable) {}
    // The AO's inventory folder (#Firestorm/#AO). There is no AO, so there is no folder: the inventory code's
    // <FS> Locked Folders checks (LockAOFolders) never match.
    const LLUUID& getAOFolder() const { return LLUUID::null; }
};

#endif // AOENGINE_H
