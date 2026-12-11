/**
 * libcrystalfrost seam standing in for newview/llmanip.h.
 *
 * CF-PORT-NEXT(MANIP): the build manipulators (the move / stretch / rotate gizmos: LLManip, LLManipTranslate,
 * LLManipScale, LLManipRotate, llmanip*.cpp) are a later "gizmo" session's, which replaces these seams with
 * Firestorm's files. Until then each manip class exists with Firestorm's interface, but never highlights or grabs a
 * handle: getHighlightedPart() is always LL_NO_PART and handleMouseDownOnPart() never takes the mouse, so the
 * composite build tools (lltoolcomp.cpp) fall through to selection (LLToolSelectRect) exactly as Firestorm does when
 * the mouse is over no handle. What isn't drawing or dragging is Firestorm's, verbatim (LLManip::rebuild(),
 * handleSelect(), handleDeselect(), getSelection(), handleHover(), handleMouseUp(), LLManipScale's settings
 * accessors, get_default_max_prim_scale()), in seams/llmanip.cpp.
 *
 * This library is derived from the Firestorm viewer and is licensed under
 * the GNU Lesser General Public License, version 2.1.
 */
#ifndef LL_MANIP_H
#define LL_MANIP_H

#include "lltool.h"
//#include "v3math.h"

class LLView;
class LLTextBox;
class LLViewerObject;
class LLToolComposite;
class LLVector3;
class LLObjectSelection;

const S32 MIN_DIVISION_PIXEL_WIDTH = 3;

// llmanip.h, verbatim but for the drawing / dragging helpers (CF-PORT-NEXT(MANIP))
class LLManip : public LLTool
{
public:
    typedef enum e_manip_part
    {
        LL_NO_PART = 0,

        // Translation
        LL_X_ARROW,
        LL_Y_ARROW,
        LL_Z_ARROW,

        LL_YZ_PLANE,
        LL_XZ_PLANE,
        LL_XY_PLANE,

        // Scale
        LL_CORNER_NNN,
        LL_CORNER_NNP,
        LL_CORNER_NPN,
        LL_CORNER_NPP,
        LL_CORNER_PNN,
        LL_CORNER_PNP,
        LL_CORNER_PPN,
        LL_CORNER_PPP,

        // Faces
        LL_FACE_POSZ,
        LL_FACE_POSX,
        LL_FACE_POSY,
        LL_FACE_NEGX,
        LL_FACE_NEGY,
        LL_FACE_NEGZ,

        // Edges
        LL_EDGE_NEGX_NEGY,
        LL_EDGE_NEGX_POSY,
        LL_EDGE_POSX_NEGY,
        LL_EDGE_POSX_POSY,

        LL_EDGE_NEGY_NEGZ,
        LL_EDGE_NEGY_POSZ,
        LL_EDGE_POSY_NEGZ,
        LL_EDGE_POSY_POSZ,

        LL_EDGE_NEGZ_NEGX,
        LL_EDGE_NEGZ_POSX,
        LL_EDGE_POSZ_NEGX,
        LL_EDGE_POSZ_POSX,

        // Rotation Manip
        LL_ROT_GENERAL,
        LL_ROT_X,
        LL_ROT_Y,
        LL_ROT_Z,
        LL_ROT_ROLL
    } EManipPart;

    // For use in loops and range checking.
    typedef enum e_select_part_ranges
    {
        LL_ARROW_MIN = LL_X_ARROW,
        LL_ARROW_MAX = LL_Z_ARROW,

        LL_CORNER_MIN = LL_CORNER_NNN,
        LL_CORNER_MAX = LL_CORNER_PPP,

        LL_FACE_MIN   = LL_FACE_POSZ,
        LL_FACE_MAX   = LL_FACE_NEGZ,

        LL_EDGE_MIN   = LL_EDGE_NEGX_NEGY,
        LL_EDGE_MAX   = LL_EDGE_POSZ_POSX
    } EManipPartRanges;
public:
    static void rebuild(LLViewerObject* vobj);

    LLManip( const std::string& name, LLToolComposite* composite );

    virtual bool        handleMouseDownOnPart(S32 x, S32 y, MASK mask) = 0;
    void                renderGuidelines(bool draw_x = true, bool draw_y = true, bool draw_z = true);  // CF-PORT-NEXT(MANIP): draws nothing
    // CF-PORT-NEXT(MANIP): static void renderXYZ(const LLVector3 &vec);

    /*virtual*/ bool    handleMouseUp(S32 x, S32 y, MASK mask);
    /*virtual*/ bool    handleHover(S32 x, S32 y, MASK mask);
    virtual void        highlightManipulators(S32 x, S32 y) = 0;
    virtual void        handleSelect();
    virtual void        handleDeselect();
    virtual bool        canAffectSelection() = 0;

    EManipPart          getHighlightedPart() { return mHighlightedPart; }

    LLSafeHandle<LLObjectSelection> getSelection();

protected:
    // CF-PORT-NEXT(MANIP): getSavedPivotPoint(), getPivotPoint(), getManipNormal(), getManipAxis(),
    // getSubdivisionLevel(), renderTickValue(), renderTickText(), updateGridSettings(), getMousePointOnPlaneGlobal(),
    // getMousePointOnPlaneAgent(), nearestPointOnLineFromMouse(), setupSnapGuideRenderPass(), getUserEditColor(),
    // getUserEditHandleScaling(), getUserEditHintTextShadow() (the gizmos' drawing and dragging)
protected:
    LLFrameTimer        mHelpTextTimer;
    bool                mInSnapRegime;
    LLSafeHandle<LLObjectSelection> mObjectSelection;
    EManipPart          mHighlightedPart;
    EManipPart          mManipPart;

    static F32          sHelpTextVisibleTime;
    static F32          sHelpTextFadeTime;
    static S32          sNumTimesHelpTextShown;
    static S32          sMaxTimesShowHelpText;
    static F32          sGridMaxSubdivisionLevel;
    static F32          sGridMinSubdivisionLevel;
    static LLVector2    sTickLabelSpacing;
};


#endif
