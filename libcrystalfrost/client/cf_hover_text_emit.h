/*
 * libcrystalfrost - llSetText hover text for the renderer (CF_EVENT_HOVER_TEXT; see port/cf_hover_text.h).
 * Not Firestorm code. Network thread only.
 *
 * Licensed under the GNU Lesser General Public License, version 2.1 (the library's licence).
 */
#pragma once

namespace cf
{
    class RenderEmitter;

    namespace hover_text_emit
    {
        // After the render emitter's flush: the whole set when anything in it changed.
        void flush(const RenderEmitter& emitter);

        // Logout: an empty set is sent.
        void reset();
    }
}
