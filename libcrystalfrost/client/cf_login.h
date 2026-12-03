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
        std::string uri;
        std::string username;
        std::string password;
        std::string start;
        bool        remember = false;
    };
}
