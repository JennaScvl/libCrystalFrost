/**
 * libcrystalfrost seam standing in for newview/llinspecttexture.h.
 *
 * CF-PORT-NEXT(THUMBNAILS): the texture tool tip (an inventory item's
 * thumbnail) is not ported. createInventoryToolTip() makes the plain tool
 * tip, as Firestorm does for an item without a thumbnail.
 *
 * This library is derived from the Firestorm viewer and is licensed under
 * the GNU Lesser General Public License, version 2.1.
 */
#ifndef LL_LLINSPECTTEXTURE_H
#define LL_LLINSPECTTEXTURE_H

#include "lltooltip.h"
#include "lluictrlfactory.h"

namespace LLInspectTextureUtil
{
    inline LLToolTip* createInventoryToolTip(LLToolTip::Params p)
    {
        return LLUICtrlFactory::create<LLToolTip>(p);
    }
}

#endif // LL_LLINSPECTTEXTURE_H
