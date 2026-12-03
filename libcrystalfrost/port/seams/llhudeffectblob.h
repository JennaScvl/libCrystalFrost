/**
 * libcrystalfrost seam standing in for newview/llhudeffectblob.h.
 *
 * CF-PORT-NEXT(HUDEFFECTS): the HUD effects (the autopilot destination and
 * mouse-steer grab blobs among them) are not ported. LLToolPie only holds
 * LLPointers to them, which stay NULL.
 *
 * This library is derived from the Firestorm viewer and is licensed under
 * the GNU Lesser General Public License, version 2.1.
 */
#ifndef LL_LLHUDEFFECTBLOB_H
#define LL_LLHUDEFFECTBLOB_H

#include "llrefcount.h"

class LLHUDEffectBlob : public LLRefCount
{
};

#endif // LL_LLHUDEFFECTBLOB_H
