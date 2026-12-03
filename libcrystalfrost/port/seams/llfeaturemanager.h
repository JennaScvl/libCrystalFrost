/**
 * libcrystalfrost seam standing in for newview/llfeaturemanager.h.
 *
 * CF-CUT(GL): Firestorm's feature table says what the GPU and drivers can
 * render. The renderer is Unity's, which renders every feature the viewer
 * asks about.
 *
 * This library is derived from the Firestorm viewer and is licensed under
 * the GNU Lesser General Public License, version 2.1.
 */
#ifndef LL_LLFEATUREMANAGER_H
#define LL_LLFEATUREMANAGER_H

#include "llsingleton.h"

#include <string>

class LLFeatureManager : public LLSingleton<LLFeatureManager>
{
    LLSINGLETON_EMPTY_CTOR(LLFeatureManager);
public:
    bool isFeatureAvailable(const std::string& name) const { return true; }
};

#endif // LL_LLFEATUREMANAGER_H
