/**
 * libcrystalfrost seam standing in for newview/fsfloateravataralign.h.
 *
 * CF-PORT-NEXT(UI): Firestorm's avatar align (compass) floater is not
 * ported. The mini map's "face towards" asks for the active floater, which
 * does not exist here (getActive() is NULL); MAX_FACE_DISTANCE is verbatim.
 *
 * This library is derived from the Firestorm viewer and is licensed under
 * the GNU Lesser General Public License, version 2.1.
 */
#ifndef CF_FLOATERAVATARALIGN_H
#define CF_FLOATERAVATARALIGN_H

#include "llvoavatar.h"     // libcrystalfrost: llnetmap.cpp gets LLVOAvatar through Firestorm's header chain from here

class FSAvatarAlignBase
{
public:
    // Face a specific avatar. Safe to call with nullptr (no-op).
    void faceAvatar(LLVOAvatar* avatar) { }

    // Returns whichever mode's floater instance exists (based on AvatarAlignMini setting).
    static FSAvatarAlignBase* getActive() { return nullptr; }
    void onClickFaceNearestAvatar() { }

    static constexpr F32 MAX_FACE_DISTANCE = 20.f;
};

#endif // CF_FLOATERAVATARALIGN_H
