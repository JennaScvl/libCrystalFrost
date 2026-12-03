/**
 * libcrystalfrost - the login part of llstartup.cpp, run by the session (see port/cf_startup_login.cpp).
 *
 * This library is derived from the Firestorm viewer and is licensed under
 * the GNU Lesser General Public License, version 2.1.
 */
#ifndef CF_STARTUP_LOGIN_H
#define CF_STARTUP_LOGIN_H

#include <string>

namespace cf
{
    namespace startup
    {
        void init();
        void tick();
        bool loginRequested();
        void cleanupCredential();
        void authInit();
        std::string processFailure(bool& notified);
        void processSuccess();
        void backToLoginPanel();
    }
}

#endif
