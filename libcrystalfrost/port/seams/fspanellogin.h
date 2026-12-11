/**
 * libcrystalfrost seam standing in for newview/fspanellogin.h (FSPanelLogin, Firestorm's login panel).
 *
 * The renderer draws the login screen; this keeps the panel's state (what its widgets would hold: the username combo,
 * the password field, the "remember" check box, the server combo, the start location) and runs Firestorm's panel
 * logic on it verbatim (port/fspanellogin.cpp): setFields/getFields build and read LLCredentials as the panel does,
 * credentialName() is "<username>@<grid>", the saved users come from gSecAPIHandler->listCredentials(), a typed login
 * URI adds an OpenSim grid through LLGridManager::addGrid(). Whenever the panel's state changes it is published to
 * the renderer (CF_EVENT_LOGIN_PANEL); the renderer's edits and clicks come back as cf_ui_input
 * {"op":"login_panel", ...} (handleRendererOp()).
 *
 * Everything here runs on the library's thread.
 *
 * This library is derived from the Firestorm viewer and is licensed under
 * the GNU Lesser General Public License, version 2.1.
 */
#ifndef FS_PANELLOGIN_H
#define FS_PANELLOGIN_H

#include <string>

#include "llpointer.h"
#include "llsd.h"

class LLCredential;
class LLSLURL;

class FSPanelLogin
{
public:
    // fspanellogin.h, verbatim signatures (show() takes the startup callback only: the panel has no rect or parent)
    static void show(void (*callback)(S32 option, void* user_data), void* callback_data);
    static void setFields(LLPointer<LLCredential> credential, bool from_startup = false);
    static void getFields(LLPointer<LLCredential>& credential, bool& remember);
    static bool isCredentialSet() { return sCredentialSet; }
    static bool areCredentialFieldsDirty();
    static void closePanel();
    static void giveFocus() {}      // CF-CUT(UI): keyboard focus is the renderer's
    static void updateServer();     // update the combo box, change the login page to the new server, clear the combo
    static void onUpdateStartSLURL(const LLSLURL& new_start_slurl);
    static void setLocation(const LLSLURL& slurl);
    static void autologinToLocation(const LLSLURL& slurl);
    static void clearPassword() { sPassword.clear(); }

    // libcrystalfrost: is the panel shown (between show() and closePanel())
    static bool isShown();
    // libcrystalfrost: cf_ui_input {"op":"login_panel", "action": ...} from the renderer
    static void handleRendererOp(const LLSD& op);
    // libcrystalfrost: publish the panel's state to the renderer (CF_EVENT_LOGIN_PANEL)
    static void publish();
    // libcrystalfrost: the UI tick takes the last published state (false if none since the last take)
    static bool takeState(LLSD& state);
    // libcrystalfrost: LLFloaterReg::showInstance("message_tos" / "message_critical", data): LLFloaterTOS is the
    // renderer's; kind is "tos" or "critical", data has "message" and "reply_pump"
    static void showTOS(const std::string& kind, const LLSD& data);
    // libcrystalfrost: onClickConnect's "sCredentialSet = false;"
    static void sCredentialSetForConnect();

private:
    static bool sCredentialSet;
    static std::string sPassword;
};

#endif // FS_PANELLOGIN_H
