/**
 * libcrystalfrost seam standing in for newview/llpreviewanim.h.
 *
 * CF-PORT-NEXT(PREVIEWS): the texture, sound, animation and gesture preview
 * floaters are not registered, so LLFloaterReg finds no instance of them and
 * opening such an item opens nothing. (Notecards and scripts are ported:
 * port/llpreviewnotecard.cpp, port/llpreviewscript.cpp.)
 *
 * This library is derived from the Firestorm viewer and is licensed under
 * the GNU Lesser General Public License, version 2.1.
 */
#ifndef LL_LLPREVIEWANIM_H
#define LL_LLPREVIEWANIM_H

#include "llpreview.h"

class LLPreviewAnim : public LLFloater
{
public:
    enum e_activation_type { STOP = 0, PLAY = 1, AUDITION = 2 };
    void play(const LLSD& param) { }
};

#endif // LL_LLPREVIEWANIM_H
