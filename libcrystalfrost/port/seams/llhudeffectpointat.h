/**
 * libcrystalfrost seam standing in for newview/llhudeffectpointat.h.

CF-PORT-NEXT(LOOKAT): the point-at effect (the agent's arm pointing at what it
grabs) is not ported, as the look-at effect. The target types, verbatim.
 *
 * This library is derived from the Firestorm viewer and is licensed under
 * the GNU Lesser General Public License, version 2.1.
 */
#ifndef LL_LLHUDEFFECTPOINTAT_H
#define LL_LLHUDEFFECTPOINTAT_H

// llhudeffectpointat.h, verbatim
typedef enum e_pointat_type
{
    POINTAT_TARGET_NONE,
    POINTAT_TARGET_SELECT,
    POINTAT_TARGET_GRAB,
    POINTAT_TARGET_CLEAR,
    POINTAT_NUM_TARGETS
} EPointAtType;

#include "llrefcount.h"
#include "v3math.h"

class LLViewerObject;

// CF-PORT-NEXT(LOOKAT): see seams/llhudeffectlookat.h
class LLHUDEffectPointAt : public LLRefCount
{
public:
    void markDead() { }
    bool isDead() const { return true; }
    void setSourceObject(LLViewerObject* objectp) { }
    bool setPointAt(EPointAtType target_type, LLViewerObject *object, LLVector3 position) { return false; }
    void clearPointAtTarget() { }
    EPointAtType getPointAtType() { return POINTAT_TARGET_NONE; }
};

#endif // LL_LLHUDEFFECTPOINTAT_H
