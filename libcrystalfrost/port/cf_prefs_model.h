/*
 * libcrystalfrost - the preferences (LLFloaterPreference) and the floaters it opens as renderer-built Frost Glass windows.
 *
 * Firestorm's floaters stay the logic: they are real llui floaters built from their XUI by their own (ported)
 * classes and opened, refreshed and closed by Firestorm's own code:
 *   "preferences"     LLFloaterPreference (port/llfloaterpreference.cpp, floater_preferences.xml and its tabs'
 *                     panel_preferences_*.xml): every tab, its OK / Cancel (apply / cancel the settings), search,
 *                     presets, the panels' own classes (graphics, sounds, controls, privacy, skins, crash reports,
 *                     Firestorm, OpenSim, backup). Opened by the menus, the toolbar and the SLURL
 *                     secondlife:///app/openfloater/preferences?tab=...
 *   "prefs_proxy"     LLFloaterPreferenceProxy (floater_preferences_proxy.xml): Network & Files' proxy settings.
 *   "keybind_dialog"  LLSetKeyBindDialog (port/llsetkeybinddialog.cpp, floater_select_key.xml): Controls' "press a
 *                     key or mouse button" dialog. The keys reach it as they do in Firestorm (LLViewerWindow::handleKey
 *                     -> LLSetKeyBindDialog::recordKey); a mouse button pressed on the window is sent ("click").
 * The controls whose settings nothing applies here are red (port/seams/cf_prefs_unwired.h); the renderer draws the
 * same ones red ("unported").
 * Once the renderer owns them ("own"), they draw muted, take no mouse and keep no keyboard focus in llui (the key-bind
 * dialog keeps its focus: Firestorm's own recording needs it); their draw-time logic still runs.
 *
 * Widgets are published by XUI name with UNIQUE NAMES (port/cf_view_mirror.h: a repeated name is "<name>#2",
 * "<name>#3"... in llui's creation order; the preferences' panels repeat "tabs" and many labels).
 *
 * CHANNELS "preferences", "prefs_proxy", "keybind_dialog", library -> renderer:
 *   "open"   {}  the floater became visible
 *   "close"  {}  the floater was hidden or closed
 *   "state"  (only what changed since the last one)
 *     title      the floater's title
 *     widgets    {<xui name>: {...}}  port/cf_view_mirror.h; tab containers publish "tabs_visible" and
 *                "tabs_enabled" (never the current tab: the renderer owns which tab shows, and remembers the last
 *                one in LastPrefTab)
 *     lists      {<list name>: header}  port/cf_view_mirror.h SCROLL LISTS
 *     unported   {<xui name>: setting}  with the first state: the widgets drawn red (cf_prefs_unwired.h's
 *                controls, their labels, tabs whose controls all are; setting "" when it is the control's action)
 *     voice_bars preferences only: {visible, outer "#RRGGBBAA", colors ["#RRGGBBAA" x 5]}  the voice input level
 *                LLPanelVoiceDeviceSettings::draw paints while the voice tunes: each of "bar0".."bar4" filled with
 *                outer, and inset by one pixel with its colour
 *   "list"   {list, rows, selected}  a scroll list's rows (port/cf_view_mirror.h SCROLL LISTS)
 *
 * Renderer -> library ({"op":"model","channel":...,"action":...}):
 *   "own"    {owns: bool}  the renderer draws these floaters from now on (all three channels)
 *   "close"  {}  the window's close button: LLFloater::onClickClose, as llui's header button (the proxy floater's
 *            onClickCloseBtn cancels its changes)
 *   "button" / "mouse" / "commit" / "edit" / "select" / "double_click" / "check" / "sort"
 *            port/cf_view_mirror.h, by XUI name (a tab click is not sent)
 *   preferences:
 *   "voice_devices" {shown: bool}  the voice device settings ("device_settings_panel") entered or left the renderer's
 *            visible tabs: LLPanelVoiceDeviceSettings::onVisibilityChange (starts / stops the voice tuning)
 *   keybind_dialog:
 *   "click"  {button: "left" | "right" | "middle" | "button4" | "button5", down, mask}  a mouse button on the window
 *            where no button is: LLSetKeyBindDialog::handleAnyMouseClick
 *
 * Drop targets (port/cf_dnd_model.h): {kind: "view", channel, name, x, y}: the widget of that published name (the
 * Firestorm tab's embedded item and custom script targets, the autoresponse item target).
 *
 * Everything here runs on the library's thread.
 *
 * This library is derived from the Firestorm viewer and is licensed under
 * the GNU Lesser General Public License, version 2.1.
 */
#ifndef CF_PREFS_MODEL_H
#define CF_PREFS_MODEL_H

namespace cf
{
    namespace prefs_ui
    {
        // client/cf_ui.cpp: registers the channels.
        void init();

        // Whether the renderer draws these floaters (they then draw muted and take no mouse).
        bool rendererOwns();
    }
}

#endif // CF_PREFS_MODEL_H
