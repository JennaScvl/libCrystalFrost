/*
 * libcrystalfrost - the build tools' manipulators (LLManipTranslate, LLManipRotate, LLManipScale) as the renderer's.
 *
 * Firestorm's manipulators project their handles with the GL camera, pick them under the mouse and draw them with
 * gGL. Here the camera, the mouse and the drawing are the renderer's, so those parts of the manipulators are ported
 * to C# (libcrystalfrost/unity/Runtime/Manip: LLManip, LLManipTranslate, LLManipRotate, LLManipScale). What acts on the
 * selection stays here, verbatim: saving the selection's transforms when a drag starts, the per-object loops that
 * move, rotate and scale the selected objects during it (with their region, attachment and permission rules), and
 * the updates sent to the simulator when it ends. port/seams/llmanip.cpp keeps the library's own manipulators
 * inert (no handle is ever highlighted there), so a click on a handle never reaches the library: the renderer takes
 * the mouse while one is highlighted or dragged.
 *
 * CHANNEL "manip", library -> renderer:
 *   "state"  (whenever anything in it changed; always the whole state)
 *     tool            "translate" | "rotate" | "scale", or "" when no manipulator is drawn (llviewerwindow.cpp
 *                     renderSelections: the current tool is one of the three, the selection isn't empty and the
 *                     linkset permissions allow drawing its handles)
 *     guidelines_only the composite tool is selecting (mCur != mManip): only renderGuidelines() is drawn
 *     select_type     0 world, 1 attachment, 2 HUD (ESelectType)
 *     hud_zoom        gAgentCamera.mHUDCurZoom
 *     count, root_count, is_attachment, no_individual (LLSelectMgr::selectGetNoIndividual)
 *     can_move        LLManipTranslate::canAffectSelection()
 *     can_rotate      LLManipRotate::canAffectSelection()
 *     can_scale       LLManipScale::canAffectSelection()
 *     pivot           LLManip::getPivotPoint() (agent)
 *     saved_pivot     LLManip::getSavedPivotPoint() (agent)
 *     bbox            {center, extent, rotation}: LLSelectMgr::getBBoxOfSelection() (agent center, local extent)
 *     saved_bbox      the same, getSavedBBoxOfSelection()
 *     first_moveable  {position (agent), saved_position (agent, mSavedPositionGlobal)}: the first moveable node
 *                     (getFirstMoveableNode(true)), absent when there is none
 *     root_position_edit  the first root object's getPositionEdit()
 *     grid            {origin, rotation, scale, scale_snap, mode}: LLSelectMgr::getGrid() (scale_snap: for_snap_guides)
 *     region_width    the first root object's region width
 *     agent_position  gAgent.getPositionAgent()
 *     max_drag        LimitDragDistance: MaxDragDistance capped by LLWorld::getMaxDragDistance(); else -1
 *     max_select      LimitSelectDistance: MaxSelectDistance; else -1
 *     settings        {SnapEnabled, GridOpacity, GridSubUnit, GridSubdivision, GridDrawSize, SnapToMouseCursor,
 *                      FSBuildPrefs_EditHandleScaling, FSBuildPrefs_EditTextShadowing, ...: see settingsOf()}
 *     colors          {BuildToolsXAxisColor, ...: [r, g, b, a]}
 *     strings         {manip_hint1, ...}: LLTrans
 *     decimal_point   LLResMgr::getDecimalPoint()
 *     rotate, scale   the extras cf_manip_rotate.cpp / cf_manip_scale.cpp add (rotateState() / scaleState())
 * Vectors are [x, y, z] and rotations [x, y, z, w] in Firestorm's agent frame (SL axes).
 *
 * Renderer -> library ({"op":"model","channel":"manip","action":...}):
 *   "begin"     {tool, part}  a drag starts on a handle (LLManipX::handleMouseDownOnPart: what it does to the
 *               selection)
 *   "translate" {move: [x, y, z]}  LLManipTranslate::handleHover's object loop: every moveable root (or individual)
 *               object goes to its saved position + move (agent frame metres)
 *   "duplicate" {}  shift-drag left the slop region: LLSelectMgr::selectDuplicate(zero, false) (handleHover)
 *   "invalid"   {}  shift-drag while editing linked parts: Firestorm's UISndInvalidOp (<FS:Zi>)
 *   "rotate", "scale"  cf_manip_rotate.cpp / cf_manip_scale.cpp (rotate: "begin", "rotate", "end"; its fields and
 *               its "rotate" state are documented at the top of cf_manip_rotate.cpp)
 *               (scale: "begin", "corner", "face", "end": see the comment at the top of cf_manip_scale.cpp)
 *   "end"       {tool}  the drag ends (LLManipX::handleMouseUp: the updates go to the simulator)
 *   tool "select_rect": the rectangle selection's actions; it also publishes "rect_begin" / "rect_cancel"
 *               (port/cf_select_rect.h)
 *
 * Everything here runs on the library's thread.
 *
 * This library is derived from the Firestorm viewer and is licensed under
 * the GNU Lesser General Public License, version 2.1.
 */
#ifndef CF_MANIP_MODEL_H
#define CF_MANIP_MODEL_H

#include "llsd.h"

class LLObjectSelection;
class LLVector3;

namespace cf
{
    namespace manip
    {
        // Registers the channel's handler and its flush (client/cf_ui.cpp, with the other models).
        void init();

        // LLManip::getPivotPoint() for the edit selection (<FS:KC> pivot point controls), verbatim.
        LLVector3 pivotPoint(LLObjectSelection* selection);

        // cf_manip_rotate.cpp: the rotate manipulator's extras in "state" and its actions ("begin", "rotate", "end"
        // with tool "rotate").
        LLSD rotateState();
        void rotateAction(const LLSD& in);

        // cf_manip_scale.cpp: the same for the scale manipulator.
        LLSD scaleState();
        void scaleAction(const LLSD& in);
    }
}

#endif // CF_MANIP_MODEL_H
