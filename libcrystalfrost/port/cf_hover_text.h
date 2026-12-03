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

    void onHoverText(LLViewerObject* object);
    void onObjectDead(LLViewerObject* object);
    void refreshAll(bool hud_only = false);


    struct Text
    {
        U32                       id = 0;
        LLPointer<LLViewerObject> object;
        std::string               shown;
        LLColor4                  color;
    };

    void collect(std::vector<const Text*>& out);

    void placement(const Text& text, LLVector3& position, bool& hidden);

    void reset();
}
