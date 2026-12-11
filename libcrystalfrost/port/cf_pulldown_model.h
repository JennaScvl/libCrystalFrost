/*
 * libcrystalfrost - the status bar's pulldowns as renderer-built Frost Glass UI.
 *
 * Firestorm's pulldown panels stay the logic: LLStatusBar (port/llstatusbar.cpp) creates them in postBuild and shows
 * them from onMouseEnterPresetsCamera / onMouseEnterPresets / onMouseEnterVolume / onMouseEnterNearbyMedia (a hover
 * on the status bar's buttons, or their click when FSStatusBarMenuButtonPopupOnRollover is off), as llui popups
 * (LLUI::addPopup); LLPanelPulldown (port/llpanelpulldown.cpp) fades them out 2-3 s after the mouse leaves and hides
 * them; llui's popup holder hides them on a mouse down outside them. The panels:
 *   "volume"          LLPanelVolumePulldown        panel_volume_pulldown.xml       (root "volumepulldown_floater")
 *   "presets_camera"  LLPanelPresetsCameraPulldown panel_presets_camera_pulldown.xml (root "presets_camera_pulldown")
 *   "presets"         LLPanelPresetsPulldown       panel_presets_pulldown.xml      (root "presets_pulldown")
 *   "nearby_media"    LLPanelNearByMedia           panel_nearby_media.xml          (root "nearby_media")
 * Once the renderer owns them ("own"), they draw muted (cf::ui::drawlist::Mute: their draw-time logic still runs,
 * the fade and auto-close among it) and take no mouse in llui (LLPanelPulldown's handlers). The renderer builds each
 * XUI with the compartment's llui layout, places it with LLStatusBar's onMouseEnter* math against its own status bar
 * layout (Runtime/UI/Layout/LLStatusBarPulldowns.cs), draws it and sends the input back.
 *
 * Widgets are published by XUI name (port/cf_view_mirror.h, with UNIQUE NAMES: the volume pulldown's seven
 * "mute_audio" buttons are "mute_audio", "mute_audio#2" ... "mute_audio#7" in XUI order).
 *
 * CHANNEL "pulldown", library -> renderer (every message has "panel": one of the keys above):
 *   "state"  {panel, visible, alpha, width, height, widgets: {<name>: {...}}, lists: {<name>: {visible, enabled}},
 *            unported: {<name>: what}}  only what changed since the last "state" of that panel:
 *              visible   the panel is shown (LLStatusBar's onMouseEnter* showed it; hidden by the fade, the popup
 *                        holder, a row click, another pulldown opening...)
 *              alpha     LLPanelPulldown::draw's fade (1 until the mouse has left; 1 -> 0 between 2 and 3 s after)
 *              width, height  the panel's size (the nearby media panel's More / Less changes it: onMoreLess)
 *              widgets   port/cf_view_mirror.h (sliders: value)
 *              unported  what a widget needs that is not ported ("media", "the camera controls window"...), and
 *                        settings-bound controls whose setting nothing applies here (cf_prefs_unwired.h: the
 *                        preferences' red rule): draw them red. Sent once per panel (with the first state).
 *   "list"   {panel, list, rows: [{id, cols: {<column>: value}, icon?, check? {value, enabled}}], selected: [ids]}
 *            a list's rows or selection changed (the presets lists: the presets in the presets folder, the active one
 *            with the "Check_Mark" icon in column "icon"; the nearby media list is empty: media is not ported). A row's
 *            id is its UUID when it has one, else its index.
 *
 * Renderer -> library ({"op":"model","channel":"pulldown","action":...}):
 *   "own"    {pulldown: bool}  the renderer draws the pulldowns from now on; the library answers with every panel's
 *            whole state and lists
 *   "hover"  {panel, inside: bool}  the pointer entered / left the renderer's panel: LLPanelPulldown::onMouseEnter
 *            (stops the auto-close timer) / onMouseLeave (starts it)
 *   "close"  {panel}  a mouse down outside the panel that llui does not see (on the renderer's own UI): what llui's
 *            popup holder does for one it sees (LLPopupView::handleMouseEvent: removePopup, onTopLost hides it)
 *   "button" / "mouse" / "commit" / "edit" {panel, name, ...}  the widgets' input (port/cf_view_mirror.h); a
 *            slider's drag sends "commit" {name, value} for each new value, as llui commits while dragging
 *   "select" {panel, list, ids: [row ids]}  the user picked rows (LLScrollListCtrl selection, then its commit
 *            callback: PresetsCamera.RowClick / Presets.RowClick load the preset and hide the panel)
 *
 * Everything here runs on the library's thread.
 *
 * This library is derived from the Firestorm viewer and is licensed under
 * the GNU Lesser General Public License, version 2.1.
 */
#ifndef CF_PULLDOWN_MODEL_H
#define CF_PULLDOWN_MODEL_H

namespace cf
{
    namespace pulldown
    {
        // client/cf_ui.cpp: registers the channel.
        void init();

        // Whether the renderer draws the pulldowns (LLPanelPulldown mutes its draw and takes no mouse).
        bool rendererOwnsPulldowns();
    }
}

#endif // CF_PULLDOWN_MODEL_H
