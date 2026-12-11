/**
 * libcrystalfrost seam standing in for newview/llmaniptranslate.h.
 *
 * CF-PORT-NEXT(MANIP): the move gizmo (see seams/llmanip.h): Firestorm's interface; the arrows and planes are never
 * highlighted or grabbed, so LLToolCompTranslate falls through to selection.
 *
 * This library is derived from the Firestorm viewer and is licensed under
 * the GNU Lesser General Public License, version 2.1.
 */
#ifndef LL_LLMANIPTRANSLATE_H
#define LL_LLMANIPTRANSLATE_H

#include "llmanip.h"
#include "lltimer.h"
#include "v4math.h"
#include "llquaternion.h"

// llmaniptranslate.h, verbatim but for the drawing / dragging members (CF-PORT-NEXT(MANIP))
class LLManipTranslate : public LLManip
{
public:
    LLManipTranslate( LLToolComposite* composite );
    virtual ~LLManipTranslate();

    static  U32     getGridTexName() ;
    static  void    destroyGL();
    static  void    restoreGL();
    virtual bool    handleMouseDown(S32 x, S32 y, MASK mask);
    virtual bool    handleMouseUp(S32 x, S32 y, MASK mask);
    virtual bool    handleHover(S32 x, S32 y, MASK mask);
    virtual void    render();
    virtual void    handleSelect();

    virtual void    highlightManipulators(S32 x, S32 y);
    virtual bool    handleMouseDownOnPart(S32 x, S32 y, MASK mask);
    virtual bool    canAffectSelection();
};

#endif
