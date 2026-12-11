/*
 * libcrystalfrost - the status bar (LLStatusBar, panel_status_bar.xml) as renderer-built Frost Glass UI.
 *
 * Firestorm's LLStatusBar (gStatusBar, port/llstatusbar.cpp) stays the logic: it keeps running (its draw-time
 * refresh, the balance, the clock, the parcel icons, the menu search, the omnifilter controls...) and once the renderer
 * owns the status bar it draws muted and takes no mouse (cf::mirror::makeMutedParent). Its widgets are published by
 * XUI name (port/cf_view_mirror.h); the renderer builds panel_status_bar.xml with the compartment's llui layout and
 * runs LLStatusBar's own layout code ported to C# (Runtime/UI/Layout/LLStatusBarLayout.cs: layoutParcelIcons,
 * setParcelInfoText, updateParcelPanel, updateBalancePanelPosition, updateMenuSearchPosition,
 * updateOmnifilterPanelPosition), with its own text widths.
 *
 * CHANNEL "statusbar", library -> renderer:
 *   "state"  {widgets: {<xui name>: {...}}}  (port/cf_view_mirror.h; only what changed), plus when they change:
 *            menu_search (MenuSearch), omnifilter (OmnifilterControls), show_fps (FSStatusBarShowFPS)
 *
 * Renderer -> library ({"op":"model","channel":"statusbar","action":...}):
 *   "own"    {statusbar: bool}  the renderer draws the status bar from now on; the library answers with the full state
 *   "fps"    {fps, refresh_rate, focused, visible}  the renderer's frame rate once a second (FIRE-14482: the status
 *            bar's FPS text shows the renderer's frame rate; LLStatusBar::refresh formats and colours it as Firestorm
 *            does, with the renderer's refresh rate and focus for the colour rules)
 *   "button" / "mouse" / "commit" / "edit"  the widgets' input (port/cf_view_mirror.h); hovering the presets, volume
 *            and media buttons sends "mouse" enter / leave (their pulldowns open on hover)
 *
 * This library is derived from the Firestorm viewer and is licensed under
 * the GNU Lesser General Public License, version 2.1.
 */
#ifndef CF_STATUSBAR_MODEL_H
#define CF_STATUSBAR_MODEL_H

#include <string>

class LLView;

namespace cf
{
    namespace statusbar
    {
        // client/cf_ui.cpp: registers the channel.
        void init();

        // Whether the renderer draws the status bar.
        bool rendererOwnsStatusBar();

        // client/cf_ui.cpp: the view gStatusBar goes into (in the status bar container, behind the menu bar).
        ::LLView* makeParent(::LLView* status_bar_container);

        // The renderer's frame rate ("fps"), for LLStatusBar::refresh: false until the renderer has sent one.
        bool rendererFrameRate(float& fps, int& refresh_rate, bool& focused, bool& visible);

        // Logout / session end.
        void reset();
    }
}

#endif // CF_STATUSBAR_MODEL_H
