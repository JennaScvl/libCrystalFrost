/*
 * libcrystalfrost - Firestorm's drag and drop (LLToolDragAndDrop) driven by the renderer.
 *
 * A drag starts as in Firestorm: a row of a folder view the renderer draws takes the press and its hover past the
 * threshold (port/cf_folder_rows.h MOUSE) begins the drag tool's drag, which then holds the mouse. From then on the
 * renderer sends the drag's pointer here with what it is over, and the tool decides, as Firestorm's pointer would,
 * whether and how the cargo drops there: into an inventory folder (move, copy, link), into an object's contents (the
 * build floater's Content tab), onto an object, an avatar or the ground (rez, attach, wear, give, apply a texture
 * or material, drop into the object's contents...), onto llui's own floaters. Unity's main thread never waits: it
 * sends the pointer and reads the published state.
 *
 * CHANNEL "dnd", library -> renderer:
 *   "state"  (only when something changed)
 *     active    a drag is in progress (the tool holds the mouse)
 *     accept    the tool's acceptance where the pointer is (EAcceptance: 0 no, 1 locked, 2 copy single, 3 move
 *               single, 4 copy multi, 5 move multi; see lltooldraganddrop.h)
 *     cursor    the cursor the tool set (ECursorType, the renderer's KillerFrostCursors)
 *     tooltip   the tool's message where the pointer is ("" for none; LLToolDragAndDrop::handleToolTip shows it)
 *     cargo     {count, icon (the first item's inventory icon name), label (the first item's name), ids (every
 *               cargo item's inventory id)}
 *
 * Renderer -> library ({"op":"model","channel":"dnd","action":...}):
 *   "hover"  {target, mask}  the pointer moved (or stayed: send it every frame, the folders' spring-open timers run
 *            on it): LLToolDragAndDrop::handleHover
 *   "drop"   {target, mask}  the button was released: LLToolDragAndDrop::handleMouseUp (drops, then ends the drag)
 *   "cancel" {}              Escape, or the drag left the window: LLToolDragAndDrop::endDrag
 *   target (what the pointer is over):
 *     {kind: "window", x, y}   a point of the window in pixels (origin bottom left): llui's own views under it, else
 *                              the world (a pick at the point)
 *     {kind: "view", channel, ..., x, y}  a view of a floater the renderer draws, x and y in the view's llui
 *                              coordinates; the channel's model names the view from the other fields (resolver below)
 *     {kind: "none"}           a renderer window that takes no drops
 *     {kind: "local", accept, tooltip}  a drop target of a window whose logic is the renderer's own (C# over the
 *                              inventory mirror: the colour / texture pickers): the renderer decided the acceptance
 *                              (EAcceptance) from the cargo's ids and applies the drop itself; the tool shows it
 *                              and ends the drag on release
 *     {kind: "view", channel: "im", session, x, y} / {kind: "view", channel: "avatar", agent, x, y}  an IM
 *                              conversation or a profile in the renderer's own windows (port/cf_dnd_give.cpp)
 *
 * Everything here runs on the library's thread.
 *
 * This library is derived from the Firestorm viewer and is licensed under
 * the GNU Lesser General Public License, version 2.1.
 */
#ifndef CF_DND_MODEL_H
#define CF_DND_MODEL_H

#include "llsd.h"

#include <functional>
#include <string>

class LLView;

namespace cf
{
    namespace dnd
    {
        // client/cf_ui.cpp: registers the channel.
        void init();

        // A model whose floater the renderer draws names its drop targets: the view the target means (null: none),
        // from the target's own fields.
        typedef std::function<LLView*(const LLSD& target)> resolver_t;
        void registerResolver(const std::string& channel, resolver_t resolver);

        // The same, for a model that also places the point in the view: x, y come in as the target's ("x", "y": the
        // view's llui coordinates) and the resolver may move them (port/cf_preview_model.h: a drop at a character
        // position of a text editor the renderer lays out itself). Tried before registerResolver's.
        typedef std::function<LLView*(const LLSD& target, S32& x, S32& y)> point_resolver_t;
        void registerPointResolver(const std::string& channel, point_resolver_t resolver);

        // port/cf_dnd_give.cpp: the "im" and "avatar" targets (giving to a conversation's resident or a profile's)
        void initGiveTargets();
    }
}

#endif // CF_DND_MODEL_H
