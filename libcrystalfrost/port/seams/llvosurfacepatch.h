/**
 * libcrystalfrost seam standing in for newview/llvosurfacepatch.h.
 *
 * Firestorm's terrain is made of surface patch objects (pcode
 * LL_VO_SURFACE_PATCH) in each region's terrain partition; a pick that hits
 * the ground returns one, and LLPickInfo takes its land path from the pcode.
 * The terrain is the renderer's here (no patch geometry): picks hit the
 * region's heightfield (port/cf_world_pick.h) and return the region's one
 * stand-in patch object, never in gObjectList.
 *
 * This library is derived from the Firestorm viewer and is licensed under
 * the GNU Lesser General Public License, version 2.1.
 */
#ifndef LL_VOSURFACEPATCH_H
#define LL_VOSURFACEPATCH_H

#include "llviewerobject.h"

class LLVOSurfacePatch : public LLStaticViewerObject
{
public:
    LLVOSurfacePatch(const LLUUID &id, const LLPCode pcode, LLViewerRegion *regionp)
        : LLStaticViewerObject(id, pcode, regionp)
    { }
};

#endif // LL_VOSURFACEPATCH_H
