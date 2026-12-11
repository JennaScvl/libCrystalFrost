/**
 * libcrystalfrost seam standing in for newview/llpreviewgesture.h.
 *
 * CF-PORT-NEXT(PREVIEWS): the texture, sound, animation and gesture preview
 * floaters are not registered, so LLFloaterReg finds no instance of them and
 * opening such an item opens nothing. (Notecards and scripts are ported:
 * port/llpreviewnotecard.cpp, port/llpreviewscript.cpp.)
 * show() opens no preview (NULL); the callers that use the result are
 * marked in llinventorybridge.cpp.
 *
 * This library is derived from the Firestorm viewer and is licensed under
 * the GNU Lesser General Public License, version 2.1.
 */
#ifndef LL_LLPREVIEWGESTURE_H
#define LL_LLPREVIEWGESTURE_H

#include "llpreview.h"
#include "lluuid.h"

class LLPreviewGesture : public LLFloater
{
public:
    static LLPreviewGesture* show(const LLUUID& item_id, const LLUUID& object_id) { return nullptr; }
};

#endif // LL_LLPREVIEWGESTURE_H
