/**
 * @file cf_tool_model.h
 * @brief libcrystalfrost: the renderer's tool manager, mirrored (channel "tools").
 *
 * The renderer owns LLToolMgr on its main thread (unity/Runtime/Tools/LLToolMgr.cs): the toolsets, the base tool, the
 * keyboard override with its own keys, the transient tool, build mode. The library never picks a tool: LLToolMgr here
 * is that state's mirror, so the library's readers of getCurrentTool() / inEdit() / inBuildMode() answer the same.
 *
 * Renderer -> library (actions):
 *   {"action":"state", "toolset", "base", "transient", "current", "build"}   the renderer's state, sent when it changes
 *                                     (tool names: null pie camera grab translate rotate scale create brush_land
 *                                     select_land inspect gun face align pipette drag_and_drop; toolsets: basic camera
 *                                     mouselook face_edit poser)
 *   {"action":"build_mode", "on", "verify"}   the renderer entered / left build mode: the library does the rest of
 *                                     enterBuildMode / leaveBuildMode (the build floater, the camera)
 *
 * Library -> renderer (published):
 *   {"kind":"library", "can_edit", "transient", "captor", "enable_grab"}   LLToolMgr::canEdit() (parcel build rights
 *                                     and RLVa's @edit/@rez), the transient tool a library tool set for itself and the
 *                                     library tool holding the mouse (until those tools are the renderer's), and the
 *                                     EnableGrab setting; sent when they change
 *   {"kind":"request", "what", "value"}   a library rule asking for a tool change the renderer then decides
 *                                     ("leave_build_mode": RLVa's @edit, a far touch; "enter_build_mode",
 *                                     "toggle_build_mode", "set_toolset", "select_tool_index": the LLToolMgr event API)
 *
 * This library is derived from the Firestorm viewer and is licensed under the GNU Lesser General Public License,
 * version 2.1.
 */

#ifndef CF_TOOL_MODEL_H
#define CF_TOOL_MODEL_H

#include "llsd.h"

#include <string>

class LLTool;
class LLToolset;

namespace cf
{
    namespace tools
    {
        // Registers the channel's handler and its flush (client/cf_ui.cpp, with the other models).
        void init();
        // A library rule asks the renderer for a tool change (see above).
        void request(const std::string& what, const LLSD& value);
        // A library tool set or cleared its own transient tool.
        void noteLibraryTransient(LLTool* transient);
        // The transient tool is the renderer's (it set it), not a library tool's.
        bool isRendererTransient(LLTool* tool);

        std::string toolName(LLTool* tool);
        LLTool* toolNamed(const std::string& name);
        std::string toolsetName(LLToolset* toolset);
        LLToolset* toolsetNamed(const std::string& name);
    }
}

#endif // CF_TOOL_MODEL_H
