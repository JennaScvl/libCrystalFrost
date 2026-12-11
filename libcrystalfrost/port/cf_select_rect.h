/*
 * libcrystalfrost - the build tools' rectangle selection (LLToolSelectRect) as the renderer's.
 *
 * Firestorm's LLToolSelectRect drags a rubber band with the mouse, narrows the GL camera to it each hover
 * (LLViewerCamera::setPerspective(FOR_SELECTION)) and highlights every candidate volume inside it
 * (llglsandbox.cpp handleRectangleSelection: the distance, fartouch, attachment and RLVa filters, sphereInFrustum,
 * areVertsVisible, LLSelectMgr::highlightObjectOnly's own filters). The camera, the pointer and the drawing are the
 * renderer's, so all of that is ported to C# (libcrystalfrost/unity/Runtime/Manip/LLToolSelectRect.cs). What stays
 * here is where the drag starts (the composite tools' click handling hands the drag to LLToolSelectRect::handlePick,
 * verbatim), what the drag does to LLSelectMgr, and the end of the drag.
 *
 * The flow (all on the "manip" channel, tool "select_rect"):
 *   1. LLToolSelectRect::handlePick() publishes {"kind":"rect_begin","serial","x","y"} (the drag's start, scaled UI
 *      coordinates as LLPickInfo::mMousePt).
 *   2. The renderer answers with the action "snapshot" {serial}: the library sends CF_EVENT_RECT_SELECT once, with
 *      every object the drag may test (include/libcrystalfrost.h cf_rect_select_*), the settings and the RLVa state.
 *   3. While dragging, the renderer sends "deselect_all" {serial} (handleHover: the drag left the slop region without
 *      shift or ctrl) and "highlight" {serial, add: [keys], remove: [keys]} (highlightObjectOnly /
 *      unhighlightObjectOnly; keys are fs object keys as 16 hex digits).
 *   4. On the button's release the renderer sends "end" {serial, outside_slop, mask} before the library sees the
 *      release itself (both go through the same ordered input queue, the renderer's first): LLToolSelectRect::
 *      handleMouseUp's work. The library's own handleMouseUp then only releases the mouse capture. When the release
 *      reaches the library without an "end" (the renderer never saw "rect_begin": a very quick click), the library
 *      does Firestorm's handleMouseUp itself, as a click.
 *   5. {"kind":"rect_cancel","serial"} when the drag ends in the library without the renderer (capture lost, quick
 *      click): the renderer drops it.
 *
 * Everything here runs on the library's thread.
 *
 * This library is derived from the Firestorm viewer and is licensed under
 * the GNU Lesser General Public License, version 2.1.
 */
#ifndef CF_SELECT_RECT_H
#define CF_SELECT_RECT_H

#include "llsd.h"
#include "stdtypes.h"

class LLToolSelectRect;

namespace cf
{
    namespace select_rect
    {
        // LLToolSelectRect::handlePick(): the drag starts; returns its serial.
        U32 begin(LLToolSelectRect* tool, S32 x, S32 y);

        // The tool's drag is over in the library (mouse up, capture lost): tells the renderer unless it ended it.
        void finish(LLToolSelectRect* tool);

        // The renderer ended this tool's current drag ("end" arrived before the library's mouse up).
        bool endedByRenderer(LLToolSelectRect* tool);

        // The "manip" channel's actions with tool "select_rect".
        void action(const LLSD& in);
    }
}

#endif // CF_SELECT_RECT_H
