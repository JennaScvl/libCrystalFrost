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
        bool load(const std::string& data_dir, const std::string& overrides = std::string());
        void save();
    }
}
