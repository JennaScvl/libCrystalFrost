/**
 * libcrystalfrost seam standing in for newview/llhudeffectlookat.h.

CF-PORT-NEXT(LOOKAT): the look-at effect (the agent's head turning to what it
clicks, sent to the region as a ViewerEffect) is not ported; the agent camera
takes the targets and does nothing with them. The target types, verbatim.
 *
 * This library is derived from the Firestorm viewer and is licensed under
 * the GNU Lesser General Public License, version 2.1.
 */
#ifndef LL_LLHUDEFFECTLOOKAT_H
#define LL_LLHUDEFFECTLOOKAT_H

// llhudeffectlookat.h, verbatim
typedef enum e_lookat_type
{
    LOOKAT_TARGET_NONE,
    LOOKAT_TARGET_IDLE,
    LOOKAT_TARGET_AUTO_LISTEN,
    LOOKAT_TARGET_FREELOOK,
    LOOKAT_TARGET_RESPOND,
    LOOKAT_TARGET_HOVER,
    LOOKAT_TARGET_CONVERSATION,
    LOOKAT_TARGET_SELECT,
    LOOKAT_TARGET_FOCUS,
    LOOKAT_TARGET_MOUSELOOK,
    LOOKAT_TARGET_CLEAR,
    LOOKAT_NUM_TARGETS
} ELookAtType;

#include "llrefcount.h"
#include "v3math.h"

class LLViewerObject;

// CF-PORT-NEXT(LOOKAT): Firestorm's effect (an LLHUDEffect the HUD manager creates and sends as a ViewerEffect).
// None is ever created here (the agent camera's creation sites are cut), so its users see no effect.
class LLHUDEffectLookAt : public LLRefCount
{
public:
    void markDead() { }
    bool isDead() const { return true; }
    void setSourceObject(LLViewerObject* objectp) { }
    bool setLookAt(ELookAtType target_type, LLViewerObject *object, LLVector3 position) { return false; }
    ELookAtType getLookAtType() { return LOOKAT_TARGET_NONE; }
};

#endif // LL_LLHUDEFFECTLOOKAT_H
