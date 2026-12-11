/*
 * libcrystalfrost - llSetText hover text for the renderer (Firestorm's LLHUDText, split): the library keeps each
 * object's text, runs LLHUDText::setString()'s RLVa filters on it and LLViewerObject::updateText()'s placement; the
 * renderer (the LGPL compartment's LLHUDText, Runtime/Hud/LLHUDText.cs) does the fade, wrap, visibility and drawing.
 * Invisible text (alpha 0) skips the RLVa filters: nothing shows it, and the renderer reads it as the object holds it
 * (Crystal Frost water prims, the renderer's own feature).
 *
 * Licensed under the GNU Lesser General Public License, version 2.1 (the library's licence).
 */
#pragma once

#include <string>
#include <vector>

#include "v4color.h"
#include "llpointer.h"
#include "v3math.h"

class LLViewerObject;

namespace cf::hover_text
{
    // ---- hooks in the ported object layer ----------------------------------------------------------------------------

    // LLViewerObject's hover text changed (processUpdateMessage / unpackUpdate, after mHudText and mHudTextColor):
    // initHudText() / setColor() / setString() / setObjectText(), or markDead() when the text is gone.
    void onHoverText(LLViewerObject* object);
    // LLViewerObject::markDead().
    void onObjectDead(LLViewerObject* object);
    // LLHUDText::refreshAllObjectText(eObjFilter): the RLVa filters run again (hud_only: OTF_HUD_ATTACHMENTS).
    void refreshAll(bool hud_only = false);

    // ---- per frame (network thread) ----------------------------------------------------------------------------------

    struct Text
    {
        U32                       id = 0;
        LLPointer<LLViewerObject> object;
        std::string               shown;      // LLHUDText's segments' source: setString() after RLVa
        LLColor4                  color;      // setColor()
    };

    // Every object with hover text, in no particular order.
    void collect(std::vector<const Text*>& out);

    // LLViewerObject::updateText(): where the text is anchored (agent space; HUD space on a HUD attachment), and
    // whether it is hidden (an attachment of a muted avatar).
    void placement(const Text& text, LLVector3& position, bool& hidden);

    // Logout: everything forgotten.
    void reset();
}
