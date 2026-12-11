/**
 * libcrystalfrost seam standing in for newview/lldrawpoolalpha.h.
 *
 * CF-CUT(GL): the alpha draw pool. The avatar code reads only its
 * "Highlight Transparent" debug toggle, which is off (Firestorm's default).
 *
 * This library is derived from the Firestorm viewer and is licensed under
 * the GNU Lesser General Public License, version 2.1.
 */
#ifndef LL_LLDRAWPOOLALPHA_H
#define LL_LLDRAWPOOLALPHA_H

#include "v4math.h"

class LLDrawPoolAlpha
{
public:
    static inline bool sShowDebugAlpha = false;
    static inline LLVector4 sWaterPlane;   // lldrawpoolalpha.cpp, verbatim (LLSettingsVOWater::applySpecial sets it; the haze reads it)   // lldrawpoolalpha.cpp: bool LLDrawPoolAlpha::sShowDebugAlpha = false;
};

#endif // LL_LLDRAWPOOLALPHA_H
