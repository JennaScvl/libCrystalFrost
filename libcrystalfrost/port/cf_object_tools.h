/*
 * libcrystalfrost - generic object tools for renderer-built windows (channel "object_tools", port/cf_ui_model.h).
 * Nothing here knows what a renderer feature does with them.
 *
 * Library -> renderer:
 *   "selection"  {open, key, single, modify, description}  sent when it changed
 *     open         the build floater (LLFloaterTools) is visible
 *     key          the selected object's key (cf object key, 16 hex digits), "" when not exactly one prim is selected
 *     single       exactly one prim is selected (LLObjectSelection::getObjectCount() == 1: a one-prim object, or one
 *                  prim of a linkset with Edit Linked Parts)
 *     modify       the agent may modify it (LLViewerObject::permModify())
 *     description  its description as the selection holds it (LLSelectNode::mDescription, once mValid), else absent
 *   "script_added"  {key, name, ok, message}  the end of an "add_script"
 *
 * Renderer -> library ({"op":"model","channel":"object_tools","action":...}):
 *   "set_description"  {key, text}  the object's description (Firestorm's ObjectDescription message, as
 *                      LLSelectMgr::selectionSetObjectDescription packs it), for any object the agent may modify
 *   "add_script"       {key, name, source}  a new script in the object's contents (LLPanelContents's New Script:
 *                      CreateTaskInventoryItem, or RezScript without the capability), then its source saved as the
 *                      in-object script editor saves it (LLScriptAssetUpload to UpdateScriptTask, Mono, running).
 *                      The new script is found by its name when the object's contents come back.
 *
 * Everything here runs on the library's thread.
 *
 * Licensed under the GNU Lesser General Public License, version 2.1 (the library's licence).
 */
#pragma once

namespace cf::object_tools
{
    // client/cf_ui.cpp: registers the channel.
    void init();

    // Logout.
    void reset();
}
