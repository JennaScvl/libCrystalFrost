/*
 * libcrystalfrost - Firestorm's settings (gSavedSettings, gSavedPerAccountSettings) for the ported code.
 *
 * This library is derived from the Firestorm viewer and is licensed under
 * the GNU Lesser General Public License, version 2.1.
 */
#pragma once

#include <string>

namespace cf
{
    namespace settings
    {
        // LLAppViewer::loadSettingsFromDirectory("Default"): Firestorm's
        // app_settings/settings.xml becomes gSavedSettings' defaults and
        // app_settings/settings_per_account.xml gSavedPerAccountSettings'
        // defaults, so the ported code reads exactly the values Firestorm
        // ships with. The account's own file is loaded at each login
        // (client/cf_session.cpp, as llstartup.cpp STATE_LOGIN_CLEANUP does).
        //
        // Then, as LLAppViewer::initConfiguration() continues: on the first
        // run the "Firestorm" settings mode (SessionSettingsFile =
        // settings_firestorm.xml) whose file becomes the new defaults
        // ("Session"), the per-account session file ("UserSession"), and
        // finally the command line's "--set NAME VALUE" pairs (overrides: a
        // JSON object, cf_config.settings_overrides), each set with
        // tempSetControl(). CF-PORT-NEXT(SETTINGS-PERSIST): user settings are
        // not saved, so every run is a first run ("User" loads nothing).
        bool load(const std::string& data_dir, const std::string& overrides = std::string());
        // LLAppViewer::cleanup(): writes the user's settings (user_settings/settings.xml), colours and ignored dialogs.
        void save();
    }
}
