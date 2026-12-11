/**
 * libcrystalfrost seam standing in for newview/llfloatermodelpreview.h.
 *
 * CF-CUT(UPLOAD): the mesh upload floater. Opening it does nothing.
 *
 * This library is derived from the Firestorm viewer and is licensed under
 * the GNU Lesser General Public License, version 2.1.
 */
#ifndef LL_LLFLOATERMODELPREVIEW_H
#define LL_LLFLOATERMODELPREVIEW_H

#include "lluuid.h"

class LLFloaterModelPreview
{
public:
    static void showModelPreview(const LLUUID& dest_folder = LLUUID::null) { }   // CF-CUT(UPLOAD)
};


#endif // LL_LLFLOATERMODELPREVIEW_H
