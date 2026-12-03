/**
 * libcrystalfrost seam standing in for newview/llhudicon.h.

CF-PORT-NEXT(HUDICON): the in-world icons (script error icons over objects)
are not ported, so none exist and LLViewerWindow::cursorIntersectIcon() finds
none. The accessors the pick code reads.
 *
 * This library is derived from the Firestorm viewer and is licensed under
 * the GNU Lesser General Public License, version 2.1.
 */
#ifndef LL_LLHUDICON_H
#define LL_LLHUDICON_H

#include "llrefcount.h"
#include "v3dmath.h"

class LLViewerObject;

class LLHUDIcon : public LLRefCount
{
public:
    LLVector3d getPositionGlobal() const { return LLVector3d(); }
    LLViewerObject* getSourceObject() { return nullptr; }
    bool getScriptError() const { return false; }
};

#endif // LL_LLHUDICON_H
