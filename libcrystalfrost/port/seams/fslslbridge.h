/**
 * libcrystalfrost seam standing in for newview/fslslbridge.h.
 *
 * CF-PORT-NEXT(BRIDGE): Firestorm's LSL bridge (the scripted attachment that
 * gives the viewer radar, movelock and OpenCollar integration) is not ported:
 * there is no bridge, so no attachment is the bridge and any item may detach.
 *
 * This library is derived from the Firestorm viewer and is licensed under
 * the GNU Lesser General Public License, version 2.1.
 */
#ifndef CF_FSLSLBRIDGE_H
#define CF_FSLSLBRIDGE_H

#include "llsingleton.h"
#include "lluuid.h"

#include <string>

// fslslbridge.h, verbatim
const std::string FS_BRIDGE_ATTACHMENT_POINT_NAME = "Center 2";

class FSLSLBridge : public LLSingleton<FSLSLBridge>
{
    LLSINGLETON_EMPTY_CTOR(FSLSLBridge);
public:
    bool isBridgeValid() const { return false; }
    LLUUID getAttachedID() const { return LLUUID::null; }
    bool canDetach(const LLUUID& item_id) { return true; }
    // CF-PORT-NEXT(LSL-BRIDGE): the bridge's inventory folder (set when the bridge is created); none here
    const LLUUID getBridgeFolder() { return LLUUID::null; }
    // fslslbridge.h canUseBridge(): a valid bridge and FSUseBridge... (no bridge here: false; LLAgent's bridge
    // teleports are never used)
    bool canUseBridge() const { return false; }
};

#endif // CF_FSLSLBRIDGE_H
