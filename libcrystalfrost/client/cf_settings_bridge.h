/*
 * libcrystalfrost - the settings the renderer applies.
 *
 * Firestorm's graphics settings (RenderShadowDetail, RenderFSAAType, ...) drive its GL pipeline, which is not
 * ported. The renderer claims the settings it maps onto its own (cf_settings_claim); the library then sends each
 * claimed setting's value with CF_EVENT_SETTING_CHANGED, once at the claim and whenever it changes, and the
 * preferences floater does not draw a claimed setting's controls red.
 *
 * This library is derived from the Firestorm viewer and is licensed under
 * the GNU Lesser General Public License, version 2.1.
 */
#pragma once

#include <string>

namespace cf::settings_bridge
{
    // Any thread: the renderer applies these settings (names of gSavedSettings / gSavedPerAccountSettings controls).
    void claim(const char* const* names, int count);

    // Main loop: connects the claims made since the last call and sends their current values.
    void tick();

    // Main loop: whether the renderer claimed this setting.
    bool isClaimed(const std::string& name);

    // Main loop, at shutdown: drop the setting connections.
    void cleanup();
}
