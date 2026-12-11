/**
 * libcrystalfrost seam standing in for newview/llfloatercamera.h.

CF-CUT(UI): the camera controls floater is not ported (never open, never in
free camera mode).
 *
 * This library is derived from the Firestorm viewer and is licensed under
 * the GNU Lesser General Public License, version 2.1.
 */
#ifndef LL_LLFLOATERCAMERA_H
#define LL_LLFLOATERCAMERA_H

#include <string>

class LLFloaterCamera
{
public:
    static bool inFreeCameraMode() { return false; }
    static void onLeavingMouseLook() { }
    static void onAvatarEditingAppearance(bool editing) { }
    // libcrystalfrost: Firestorm's, in port/llfloatercamera.cpp (the camera presets pulldown and RLVa's @setcam use it)
    static void switchToPreset(const std::string& name);
};

#endif // LL_LLFLOATERCAMERA_H
