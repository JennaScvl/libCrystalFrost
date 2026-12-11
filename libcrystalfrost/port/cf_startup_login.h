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
        // LLAppViewer::init() and STATE_FIRST's login parts: the secure store, the grid list, initGrids()
        void init();
        // each frame before a login: STATE_FETCH_GRID_INFO, STATE_LOGIN_SHOW (the panel), STATE_LOGIN_WAIT
        void tick();
        // the panel's Log In was clicked (STATE_LOGIN_CLEANUP)
        bool loginRequested();
        // STATE_LOGIN_CLEANUP: gUserCredential from the panel
        void cleanupCredential();
        // STATE_LOGIN_AUTH_INIT: LLLoginInstance::connect(gUserCredential)
        void authInit();
        // STATE_LOGIN_PROCESS_RESPONSE, authFailure(): returns the message; notified = a notification will call
        // backToLoginPanel() when closed
        std::string processFailure(bool& notified);
        // STATE_LOGIN_PROCESS_RESPONSE, authSuccess(): LastConnectedGrid, the MFA hash, the saved credential
        void processSuccess();
        // transition_back_to_login_panel(): STATE_LOGIN_SHOW (tick() shows the panel again)
        void backToLoginPanel();
    }
}

#endif // CF_STARTUP_LOGIN_H
