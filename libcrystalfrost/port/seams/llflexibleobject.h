/**
 * libcrystalfrost seam standing in for newview/llflexibleobject.h.
 *
 * Flexi prims are simulated and bent by the renderer, not here: the library
 * builds them straight, at rest (port/llvovolume.cpp, cf_flexi_rest_path) and
 * sends their LLFlexibleObjectData with their buffers (CF_BATCH_BUFFER_FLEXI,
 * client/cf_render_emit.cpp). So port/llvovolume.cpp creates no
 * LLVolumeImplFlexible (CF-CUT(MISC)), and LLVolumeImplFlexible::updateClass(),
 * which LLViewerObjectList::update() calls every frame to step them, is a
 * no-op in client/cf_port_services.cpp.
 *
 * This library is derived from the Firestorm viewer and is licensed under
 * the GNU Lesser General Public License, version 2.1.
 */
#ifndef LL_LLFLEXIBLEOBJECT_H
#define LL_LLFLEXIBLEOBJECT_H

#include "llprimitive.h"

class LLVolumeImplFlexible
{
public:
    static void updateClass();
};

#endif // LL_LLFLEXIBLEOBJECT_H
