/**
 * libcrystalfrost seam standing in for newview/llmanipscale.h.
 *
 * CF-PORT-NEXT(MANIP): the stretch gizmo (see seams/llmanip.h): Firestorm's interface; the handles are never
 * highlighted or grabbed, so LLToolCompScale falls through to selection. The settings accessors (setUniform(),
 * getUniform(), setStretchTextures(), getStretchTextures(), setShowAxes(), getShowAxes()) and
 * get_default_max_prim_scale() are Firestorm's, verbatim (seams/llmanip.cpp); the build floater and panels use them.
 *
 * This library is derived from the Firestorm viewer and is licensed under
 * the GNU Lesser General Public License, version 2.1.
 */
#ifndef LL_MANIPSCALE_H
#define LL_MANIPSCALE_H

#include "lltool.h"
#include "v3math.h"
#include "v4math.h"
#include "llmanip.h"
#include "llviewerobject.h"
#include "llbbox.h"


F32 get_default_max_prim_scale(bool is_flora = false);

class LLToolComposite;
class LLColor4;

typedef enum e_scale_manipulator_type
{
    SCALE_MANIP_CORNER,
    SCALE_MANIP_FACE
} EScaleManipulatorType;

typedef enum e_snap_regimes
{
    SNAP_REGIME_NONE = 0, //!< The cursor is not in either of the snap regimes.
    SNAP_REGIME_UPPER = 0x1, //!< The cursor is, non-exclusively, in the first of the snap regimes. Prefer to treat as bitmask.
    SNAP_REGIME_LOWER = 0x2 //!< The cursor is, non-exclusively, in the second of the snap regimes. Prefer to treat as bitmask.
} ESnapRegimes;


// llmanipscale.h, verbatim but for the drawing / dragging members (CF-PORT-NEXT(MANIP))
class LLManipScale : public LLManip
{
public:
    static const S32 NUM_MANIPULATORS = 14;

    LLManipScale( LLToolComposite* composite );
    ~LLManipScale();

    virtual bool    handleMouseDown( S32 x, S32 y, MASK mask );
    virtual bool    handleMouseUp( S32 x, S32 y, MASK mask );
    virtual bool    handleHover( S32 x, S32 y, MASK mask );
    virtual void    render();
    virtual void    handleSelect();

    virtual bool    handleMouseDownOnPart(S32 x, S32 y, MASK mask);
    virtual void    highlightManipulators(S32 x, S32 y);    // decided which manipulator, if any, should be highlighted by mouse hover
    virtual bool    canAffectSelection();

    static void     setUniform( bool b );
    static bool     getUniform();
    static void     setStretchTextures( bool b );
    static bool     getStretchTextures();
    static void     setShowAxes( bool b );
    static bool     getShowAxes();

// <FS:Zi> Add middle mouse control for switching uniform scaling on the fly
public:
    virtual bool    handleMiddleMouseDown( S32 x, S32 y, MASK mask );
    virtual bool    handleMiddleMouseUp( S32 x, S32 y, MASK mask );

private:
    static bool mInvertUniform;
// </FS:Zi>
};

#endif  // LL_MANIPSCALE_H
