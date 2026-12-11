/**
 * libcrystalfrost seam standing in for newview/llviewerjoystick.h.

CF-CUT(JOYSTICK): joysticks and the flycam are not ported; the camera is
never the joystick's.
 *
 * This library is derived from the Firestorm viewer and is licensed under
 * the GNU Lesser General Public License, version 2.1.
 */
#ifndef LL_LLVIEWERJOYSTICK_H
#define LL_LLVIEWERJOYSTICK_H

#include "llsingleton.h"

class LLViewerJoystick : public LLSingleton<LLViewerJoystick>
{
    LLSINGLETON_EMPTY_CTOR(LLViewerJoystick);
public:
    bool getOverrideCamera() { return false; }
    // llviewerjoystick.h, verbatim: whether the camera moved (LLAgentCamera::updateCamera() sets it, the
    // camera skips updateCameraLocation() when not). No joystick moves anything here.
    void setCameraNeedsUpdate(bool b)   { mCameraUpdated = b; }
    bool getCameraNeedsUpdate() const   { return mCameraUpdated; }
    void moveAvatar(bool reset = false) { }
    void moveObjects(bool reset = false) { }   // llviewerjoystick.h: the joystick's build mode (no joystick here)
    // llviewerjoystick.h: "avoid spurious avatar movements" (LLToolMgr's build mode); no joystick here.
    void setNeedsReset(bool reset = true) { }
private:
    bool mCameraUpdated = true;
};

#endif // LL_LLVIEWERJOYSTICK_H
