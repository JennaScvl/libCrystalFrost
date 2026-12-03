/*
 * libcrystalfrost - the UI bridge: the UI's draw list and input state to the renderer, its input back.
 *
 * Firestorm's llui runs in the library (client/cf_ui.cpp). The bridge publishes the draw list (CF_EVENT_UI_DRAW)
 * when it changes, and runs the renderer's input (cf_ui_input()) through the real widgets (their commit callbacks,
 * keystroke handlers, enable rules). For test harnesses only ({"op":"snapshots"}), it also publishes each top-level
 * view (every floater in the floater view, the toolbar view, the chat console) as an CF_EVENT_UI_VIEW JSON snapshot
 * whenever it changes, and CF_EVENT_UI_VIEW_CLOSED when it goes away.
 *
 * Everything here runs on the library's thread.
 *
 * This library is derived from the Firestorm viewer and is licensed under
 * the GNU Lesser General Public License, version 2.1.
 */
#ifndef CF_UI_BRIDGE_H
#define CF_UI_BRIDGE_H

#include <string>

namespace cf
{
    namespace ui
    {
        namespace bridge
        {
            void input(const std::string& json);

            void tick();

            void reset();
        }
    }
}

#endif
