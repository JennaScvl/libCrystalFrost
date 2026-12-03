/**
 * libcrystalfrost seam standing in for newview/llmaniprotate.h.
 *
 * CF-PORT-NEXT(MANIP): the rotate gizmo (see seams/llmanip.h): Firestorm's interface; the rings are never
 * highlighted or grabbed, so LLToolCompRotate falls through to selection.
 *
 * This library is derived from the Firestorm viewer and is licensed under
 * the GNU Lesser General Public License, version 2.1.
 */
#ifndef LL_LLMANIPROTATE_H
#define LL_LLMANIPROTATE_H

#include "lltool.h"
#include "v3math.h"
#include "v4math.h"
#include "llquaternion.h"
#include "llmanip.h"
#include "llviewerobject.h"

class LLToolComposite;
class LLColor4;

class LLManipRotate : public LLManip
{
public:
    LLManipRotate( LLToolComposite* composite );

    virtual bool    handleMouseDown( S32 x, S32 y, MASK mask );
    virtual bool    handleMouseUp( S32 x, S32 y, MASK mask );
    virtual bool    handleHover( S32 x, S32 y, MASK mask );
    virtual void    render();

    virtual void    handleSelect();

    virtual bool    handleMouseDownOnPart(S32 x, S32 y, MASK mask);
    virtual void    highlightManipulators(S32 x, S32 y);
    virtual bool    canAffectSelection();
};

#endif  // LL_LLMANIPROTATE_H
