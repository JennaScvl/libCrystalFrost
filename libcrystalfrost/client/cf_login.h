/*
 * libcrystalfrost - a login asked for through the C API (cf_login(): the test harness). The login itself is
 * Firestorm's (port/lllogininstance.cpp, port/fspanellogin.cpp, port/cf_startup_login.cpp); this request fills the
 * login panel's fields and clicks Log In.
 *
 * This library is derived from the Firestorm viewer and is licensed under
 * the GNU Lesser General Public License, version 2.1.
 */
#pragma once

#include <string>

namespace cf
{
    struct LoginRequest
    {
        std::string uri;            // login URI or grid name; "" = the panel's grid
        std::string username;       // "First Last", "first.last" or "name"
        std::string password;       // plaintext (hashed by FSPanelLogin::getFields(), never stored)
        std::string start;          // "last", "home" or a region / SLURL; "" = the panel's
        bool        remember = false;
    };
}
