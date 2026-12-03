/**
 * libcrystalfrost seam standing in for newview/llpreviewsound.h.
 *
 * CF-PORT-NEXT(PREVIEWS): the texture, sound, animation and gesture preview
 * floaters are not registered, so LLFloaterReg finds no instance of them and
 * opening such an item opens nothing. (Notecards and scripts are ported:
 * port/llpreviewnotecard.cpp, port/llpreviewscript.cpp.)
 * The inventory only includes the header.
 *
 * This library is derived from the Firestorm viewer and is licensed under
 * the GNU Lesser General Public License, version 2.1.
 */
#ifndef LL_LLPREVIEWSOUND_H
#define LL_LLPREVIEWSOUND_H

#include "llpreview.h"

class LLPreviewSound : public LLFloater
{
};


#endif // LL_LLPREVIEWSOUND_H
