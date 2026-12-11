/**
 * libcrystalfrost: preference controls that do nothing here are drawn red.
 *
 * The user's choice (2026-11-21): every preference that is wired (its setting is applied by ported code, by a
 * Firestorm settings listener, or by the renderer through cf_settings_claim) works; every other control, and the
 * label in front of it, is drawn red, the same convention as the menus (cf_menu_unported.h). A tab whose controls
 * are all red is red too.
 *
 * Which settings and callbacks are wired is generated (tools/menu_port/prefs_wired.py -> cf_prefs_wired.inc) from
 * the ported sources; re-run it after porting anything that applies a preference.
 *
 * This library is derived from the Firestorm viewer and is licensed under
 * the GNU Lesser General Public License, version 2.1.
 */
#ifndef CF_PREFS_UNWIRED_H
#define CF_PREFS_UNWIRED_H

#include <string>

class LLFloater;
class LLView;

namespace cf { namespace prefs {

// At the end of LLFloaterPreference::postBuild(): colours the controls that nothing applies.
void markUnwired(LLFloater* preferences);

// Whether markUnwired drew this view red (a control, its label, a tab's button); reason: its setting's name, or ""
// when it is the control's action that does nothing here.
bool redReason(const LLView* view, std::string& reason);

// The renderer applies this setting (cf_settings_claim, client/cf_settings_bridge.cpp): its controls work.
void setRendererClaimed(const std::string& setting);
void clearRendererClaimed();

// Whether something applies this setting here (the rule the preferences' red marking uses; the status bar's
// pulldowns use it too: port/cf_pulldown_model.h).
bool isSettingWired(const std::string& setting);

}} // namespace cf::prefs

#endif // CF_PREFS_UNWIRED_H
