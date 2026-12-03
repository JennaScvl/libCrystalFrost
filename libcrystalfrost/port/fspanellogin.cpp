/**
 * libcrystalfrost - Firestorm's login panel (newview/fspanellogin.cpp) without its widgets.
 *
 * The renderer draws the login screen. This keeps what FSPanelLogin's widgets would hold and runs the panel's logic on
 * it: the function bodies are Firestorm's, with each widget read or write replaced by the matching field of `panel()`
 * (marked "widget:"). The renderer sees the state through CF_EVENT_LOGIN_PANEL and edits it through cf_ui_input
 * {"op":"login_panel", ...} (see seams/fspanellogin.h and the JSON format below).
 *
 * State (CF_EVENT_LOGIN_PANEL json):
 *   shown        bool    the panel is up (STATE_LOGIN_WAIT); false while logging in / in world
 *   users        [{label, value}]  the username combo's saved users (addUsersToCombo)
 *   username     string  the username combo's text; user = its selected saved user's value, "" if typed
 *   user
 *   password_filler bool the password field holds the saved-password filler (setFields)
 *   remember     bool    the "remember password" check box (remember_check)
 *   can_remove   bool    remove_user_btn enabled
 *   grids        [{label, value}]  the server combo (updateServerCombo: the current grid first)
 *   grid         string  the selected grid (LLGridManager::getGrid())
 *   location     string  start_location_combo: "last", "home" or a region / SLURL
 *   pending_grid string  a typed login URI being added (onSelectServer), "" if none
 *   tos          {kind: "tos"|"critical", message}  LLFloaterTOS is open (message_tos / message_critical)
 *   serial       int     +1 per publish
 * Ops ({"op":"login_panel","action": ...}):
 *   edit         username?, password?, remember?, location?  the renderer's fields changed (keystrokes)
 *   select_user  value    a saved user was picked (onSelectUser)
 *   select_grid  value    a grid was picked, or a login URI typed (onSelectServer)
 *   connect                the Log In button (onClickConnect)
 *   remove_user            remove_user_btn (onClickRemove: ConfirmRemoveCredential)
 *   tos          accepted  LLFloaterTOS's answer (posted to its reply pump)
 *
 * Everything here runs on the library's thread.
 *
 * This library is derived from the Firestorm viewer and is licensed under
 * the GNU Lesser General Public License, version 2.1.
 */
#include "llviewerprecompiledheaders.h"

#include "fspanellogin.h"

#include <mutex>

#include "llevents.h"
#include "llmd5.h"
#include "llnotificationsutil.h"
#include "llsecapi.h"
#include "llslurl.h"
#include "llstartup.h"
#include "llviewercontrol.h"
#include "llviewernetwork.h"

namespace
{
    struct Panel
    {
        bool shown = false;
        void (*callback)(S32 option, void* user_data) = nullptr;
        void* callback_data = nullptr;
        bool initialized = false;

        std::string username;
        std::string username_value;
        std::string previous_username;
        std::string password;
        bool password_filler = false;
        bool password_modified = false;
        bool username_dirty = false;
        bool password_dirty = false;
        bool remember = false;
        bool can_remove = false;
        std::string location = "last";

        LLSD tos;
        S32 serial = 0;
        bool dirty = true;
    };

    Panel& panel()
    {
        static Panel p;
        return p;
    }

    std::string sPendingNewGridURI;
    boost::signals2::connection sGridListChangedConnection;

    std::mutex sOutMutex;
    LLSD sOut;
    bool sOutReady = false;

    std::string credentialName()
    {
        std::string username = panel().username_value.empty() ? panel().username : panel().username_value;
        LLStringUtil::trim(username);

        size_t arobase = username.find("@");
        if (arobase != std::string::npos && arobase + 1 < username.length())
        {
            username = username.substr(0, arobase);
        }
        LLStringUtil::trim(username);

        return username + "@" + LLGridManager::getInstance()->getGrid();
    }

    LLSD addUsersToCombo(bool show_server)
    {
        LLSD items = LLSD::emptyArray();
        std::string current_creds=credentialName();
        if(current_creds.find("@") < 1)
        {
            current_creds = gSavedSettings.getString("UserLoginInfo");
        }

        std::vector<std::string> logins = gSecAPIHandler->listCredentials();
        LLStringUtil::trim(current_creds);
        for (std::vector<std::string>::iterator login_choice = logins.begin();
             login_choice != logins.end();
             login_choice++)
        {
            std::string name = *login_choice;
            LLStringUtil::trim(name);

            std::string credname = name;
            std::string gridname = name;
            size_t arobase = gridname.find("@");
            if (arobase != std::string::npos && arobase + 1 < gridname.length() && arobase > 1)
            {
                gridname = gridname.substr(arobase + 1, gridname.length() - arobase - 1);
                name = name.substr(0,arobase);

                const std::string grid_label = LLGridManager::getInstance()->getGridLabel(gridname);

                bool add_grid = false;
                /// We only want to append a grid label when the user has enabled logging into other grids, or
                /// they are using the OpenSim build. That way users who only want Second Life Agni can remain
                /// blissfully ignorant. We will also not show them any saved credential that isn't Agni because
                /// they don't want them.
                if (SECOND_LIFE_MAIN_LABEL == grid_label)
                {
                    if (show_server)
                        name.append( " @ " + grid_label);
                    add_grid = true;
                }
#ifdef OPENSIM
                else if (!grid_label.empty() && show_server)
                {
                    name.append(" @ " + grid_label);
                    add_grid = true;
                }
#else  // OPENSIM
                else if (SECOND_LIFE_BETA_LABEL == grid_label && show_server)
                {
                    name.append(" @ " + grid_label);
                    add_grid = true;
                }
#endif // OPENSIM
                if (add_grid)
                {
                    items.append(LLSD().with("label", name).with("value", credname));
                }
            }
        }
        return items;
    }

    LLSD updateServerCombo()
    {
        LLSD items = LLSD::emptyArray();
#if OPENSIM && !SINGLEGRID
        if (!sPendingNewGridURI.empty())
        {
            LLSD grid_name = LLGridManager::getInstance()->getGridByAttribute(GRID_LOGIN_URI_VALUE, sPendingNewGridURI, false);
            LL_INFOS("AppInit") << "new grid for ["<<sPendingNewGridURI<<"]=["<< ((grid_name.isUndefined() || grid_name.asString().length()==0)?"FAILED TO ADD":grid_name.asString()) << "]"<< LL_ENDL;
            if(!grid_name.isUndefined() && grid_name.asString().length()!=0)
            {
                LLGridManager::getInstance()->setGridChoice(grid_name.asString());
            }
        }
#endif

        std::string current_grid = LLGridManager::getInstance()->getGrid();
        std::map<std::string, std::string> known_grids = LLGridManager::getInstance()->getKnownGrids();
        std::vector<std::pair<std::string, std::string>> others;
        for (std::map<std::string, std::string>::iterator grid_choice = known_grids.begin();
             grid_choice != known_grids.end();
             grid_choice++)
        {
            if (!grid_choice->first.empty() && current_grid != grid_choice->first)
            {
                LL_DEBUGS("AppInit") << "adding " << grid_choice->first << LL_ENDL;
                others.emplace_back(grid_choice->second, grid_choice->first);
            }
        }
        std::sort(others.begin(), others.end());
        items.append(LLSD().with("label", LLGridManager::getInstance()->getGridLabel(current_grid)).with("value", current_grid));
        for (const auto& grid : others)
        {
            items.append(LLSD().with("label", grid.first).with("value", grid.second));
        }
        return items;
    }

    void gridListChanged(bool success);

    void onSelectServer(const LLSD& server_combo_val, const std::string& typed)
    {
#if OPENSIM && !SINGLEGRID
        LL_INFOS("AppInit") << "grid " << (!server_combo_val.isUndefined() ? server_combo_val.asString() : typed) << LL_ENDL;
        if (server_combo_val.isUndefined() && sPendingNewGridURI.empty())
        {
            sPendingNewGridURI = typed;
            LLStringUtil::trim(sPendingNewGridURI);
            LL_INFOS("AppInit") << "requesting unknown grid " << sPendingNewGridURI << LL_ENDL;
            // Previously unknown gridname was entered
            if (sGridListChangedConnection.connected())
            {
                sGridListChangedConnection.disconnect();
            }
            sGridListChangedConnection = LLGridManager::getInstance()->addGridListChangedCallback(boost::bind(&gridListChanged, _1));
            LLGridManager::getInstance()->addGrid(sPendingNewGridURI);
            FSPanelLogin::publish();
        }
        else
#endif
        {
            LLGridManager::getInstance()->setGridChoice(server_combo_val.asString());
        }

        Panel& p = panel();
        if (p.location != "last" && p.location != "home")
        {
            std::string location = p.location;
            LLSLURL slurl(location); // generata a slurl from the location combo contents
            if (location.empty()
                || (slurl.getType() == LLSLURL::LOCATION
                    && slurl.getGrid() != LLGridManager::getInstance()->getGrid())
                   )
            {
                // the grid specified by the location is not this one, so clear the combo
                p.location = "last"; // last location on the new grid
            }
        }

        FSPanelLogin::updateServer();
    }

    void gridListChanged(bool success)
    {
        if (sGridListChangedConnection.connected())
        {
            sGridListChangedConnection.disconnect();
        }

        FSPanelLogin::updateServer();
        sPendingNewGridURI.clear(); // success or fail we clear the pending URI as we will not get another callback.
        FSPanelLogin::publish();
    }

    void onSelectUser(const LLSD& combo_val)
    {
        LL_INFOS("AppInit") << "onSelectUser()" << LL_ENDL;
        Panel& p = panel();
        if (combo_val.isUndefined())
        {
            // Previously unknown username was entered
            if (!p.password_modified)
            {
                // Clear password unless manually entered
                p.password.clear();
                p.password_filler = false;
            }
            p.username_value.clear();
            p.previous_username = p.username;
            p.can_remove = false;
            return;
        }

        // Saved username was either selected or entered; continue...
        const std::string cred_name = combo_val.asString();
        p.username_value = cred_name;
        LLPointer<LLCredential> credential = gSecAPIHandler->loadCredential(cred_name);
        FSPanelLogin::setFields(credential);
        p.password_modified = false;
        p.can_remove = true;

        size_t arobase = cred_name.find("@");
        if (arobase != std::string::npos && arobase + 1 < cred_name.length())
        {
            const std::string grid_name = cred_name.substr(arobase + 1, cred_name.length() - arobase - 1);

            // Grid has changed - set new grid and update server combo
            if (LLGridManager::getInstance()->getGrid() != grid_name)
            {
                try
                {
                    LLGridManager::getInstance()->setGridChoice(grid_name);
                }
                catch (LLInvalidGridName ex)
                {
                    LL_WARNS("AppInit") << "Could not set grid '" << ex.name() << "'" << LL_ENDL;
                }
                FSPanelLogin::updateServer();
            }
        }
    }

    void onRemoveCallback(const LLSD& notification, const LLSD& response)
    {
        if (panel().shown)
        {
            S32 option = LLNotificationsUtil::getSelectedOption(notification, response);
            if (option == 0)
            {
                std::string credName = notification["payload"]["CredName"].asString();
                if (credName == gSavedSettings.getString("UserLoginInfo"))
                {
                    gSavedSettings.getControl("UserLoginInfo")->resetToDefault();
                }

                LLPointer<LLCredential> credential = gSecAPIHandler->loadCredential(credName);

                if (size_t arobase = credName.find("@"); arobase != std::string::npos && arobase + 1 < credName.length() && arobase > 1)
                {
                    auto gridname = credName.substr(arobase + 1, credName.length() - arobase - 1);
                    std::string grid_id = LLGridManager::getInstance()->getGridId(gridname);
                    if (grid_id.empty())
                    {
                        grid_id = gridname;
                    }
                    gSecAPIHandler->removeFromProtectedMap("mfa_hash", grid_id, credential->userID()); // doesn't write
                    gSecAPIHandler->syncProtectedMap();
                }

                gSecAPIHandler->deleteCredential(credential);
                Panel& p = panel();
                LLSD users = addUsersToCombo(gSavedSettings.getBOOL("ForceShowGrid"));
                if (users.size() > 0)
                {
                    onSelectUser(users[0]["value"]);
                    p.username = users[0]["label"].asString();
                }
                else
                {
                    p.username.clear();
                    p.username_value.clear();
                    p.password.clear();
                    p.password_filler = false;
                    p.can_remove = false;
                }
                FSPanelLogin::publish();
            }
        }
    }

    void onClickConnect()
    {
        Panel& p = panel();
        if (p.shown && p.callback)
        {
            const std::string combo_val = LLGridManager::getInstance()->getGrid();

            // the grid definitions may come from a user-supplied grids.xml, so they may not be good
            LL_DEBUGS("AppInit")<<"grid "<<combo_val<<LL_ENDL;
            try
            {
                LLGridManager::getInstance()->setGridChoice(combo_val);
            }
            catch (LLInvalidGridName ex)
            {
                LLSD args;
                args["GRID"] = ex.name();
                LLNotificationsUtil::add("InvalidGrid", args);
                return;
            }

            // The start location SLURL has already been sent to LLStartUp::setStartSLURL

            std::string username = p.username_value.empty() ? p.username : p.username_value;
            std::string password = p.password;

            gSavedSettings.setString("UserLoginInfo", credentialName());

            if(username.empty())
            {
                // user must type in something into the username field
                LLNotificationsUtil::add("MustHaveAccountToLogIn");
            }
            else if(password.empty() && !p.password_filler)
            {
                LLNotificationsUtil::add("MustEnterPasswordToLogIn");
            }
            else
            {
                FSPanelLogin::sCredentialSetForConnect();
                LLPointer<LLCredential> cred;
                bool remember;
                FSPanelLogin::getFields(cred, remember);
                std::string identifier_type;
                cred->identifierType(identifier_type);
                LLSD allowed_credential_types;
                LLGridManager::getInstance()->getLoginIdentifierTypes(allowed_credential_types);

                // check the typed in credential type against the credential types expected by the server.
                for(LLSD::array_iterator i = allowed_credential_types.beginArray();
                    i != allowed_credential_types.endArray();
                    i++)
                {
                    if(i->asString() == identifier_type)
                    {
                        // yay correct credential type
                        p.callback(0, p.callback_data);
                        return;
                    }
                }

                // Right now, maingrid is the only thing that is picky about
                // credential format, as it doesn't yet allow account (single username)
                // format creds.  - Rox.  James, we wanna fix the message when we change
                // this.
                LLNotificationsUtil::add("InvalidCredentialFormat");
            }
        }
    }
}

bool FSPanelLogin::sCredentialSet = false;
std::string FSPanelLogin::sPassword;

void FSPanelLogin::sCredentialSetForConnect()
{
    sCredentialSet = false;
}

void FSPanelLogin::show(void (*callback)(S32 option, void* user_data), void* callback_data)
{
    Panel& p = panel();
    p.callback = callback;
    p.callback_data = callback_data;
    p.shown = true;
    p.remember = gSavedSettings.getBOOL("RememberPassword");
    std::string location = gSavedSettings.getString("LoginLocation");
    p.location = (location == LLSLURL::SIM_LOCATION_HOME) ? std::string("home") : std::string("last");
    LLStartUp::setStartSLURL(LLSLURL(p.location == "home" ? LLSLURL::SIM_LOCATION_HOME : LLSLURL::SIM_LOCATION_LAST));
    updateServer();
    p.initialized = true;
    publish();
}

void FSPanelLogin::setFields(LLPointer<LLCredential> credential, bool from_startup /* = false*/)
{
    Panel& p = panel();
    if (!p.shown)
    {
        LL_WARNS() << "Attempted setFields with no login view shown" << LL_ENDL;
        return;
    }

    if (p.initialized)
    {
        sCredentialSet = true;
    }

    LL_INFOS("Credentials") << "Setting login fields to " << *credential << LL_ENDL;

    std::string login_id;
    LLSD identifier = credential->getIdentifier();
    if (identifier["type"].asString() == "agent")
    {
        std::string firstname = identifier["first_name"].asString();
        std::string lastname = identifier["last_name"].asString();
        login_id = firstname;
        if (!lastname.empty() && lastname != "Resident")
        {
            // support traditional First Last name SLURLs
            login_id += " ";
            login_id += lastname;
        }
    }
    else if (identifier["type"].asString() == "account")
    {
        login_id = identifier["account_name"].asString();
    }

    const std::string cred_name = credential->getCredentialName();
    bool saved = false;
    for (const LLSD& user : llsd::inArray(addUsersToCombo(gSavedSettings.getBOOL("ForceShowGrid"))))
    {
        if (user["value"].asString() == cred_name)
        {
            saved = true;
            p.username = user["label"].asString();
            p.username_value = cred_name;
            break;
        }
    }
    if (!saved)
    {
        p.username = login_id;
        p.username_value.clear();
        p.password_modified = true;
        p.can_remove = false;
    }
    else
    {
        p.can_remove = true;
    }
    p.previous_username = p.username_value.empty() ? p.username : p.username_value;

    // if the password exists in the credential, set the password field with
    // a filler to get some stars
    LLSD authenticator = credential->getAuthenticator();
    LL_INFOS("Credentials") << "Setting authenticator field " << authenticator["type"].asString() << LL_ENDL;
    bool remember;
    if(authenticator.isMap() &&
       authenticator.has("secret") &&
       (authenticator["secret"].asString().size() > 0))
    {
        // This is a MD5 hex digest of a password.
        // We don't actually use the password input field,
        // fill it with MAX_PASSWORD_SL characters so we get a
        // nice row of asterisks.
        p.password.clear();
        p.password_filler = true;
        p.password_modified = false;
        remember = true;

        // We run into this case, if a user tries to login with a newly entered password
        // and the login fails with some error (except wrong credentials). In that case,
        // LLStartUp will bring us back here and provide us with the credentials that were
        // used for the login. In case we don't have credentials already saved for this
        // username OR the password hash is different, we have to set the password back
        // to the one the user entered or we will end up trying to login with the filler
        // as password!
        if (from_startup)
        {
            LLPointer<LLCredential> stored_credential = gSecAPIHandler->loadCredential(cred_name);
            if (stored_credential->getAuthenticator().size() == 0 ||
                (stored_credential->getAuthenticator().has("secret") && stored_credential->getAuthenticator()["secret"].asString() != authenticator["secret"].asString()))
            {
                p.password = sPassword;
                p.password_filler = false;
                p.password_modified = true;
            }
        }
    }
    else
    {
        p.password.clear();
        p.password_filler = false;
        remember = false;
    }
    if (from_startup)
    {
        remember = gSavedSettings.getBOOL("RememberPassword");
    }
    p.remember = remember;
    p.username_dirty = p.password_dirty = false;
    publish();
}

void FSPanelLogin::getFields(LLPointer<LLCredential>& credential, bool& remember)
{
    Panel& p = panel();
    if (!p.shown)
    {
        LL_WARNS() << "Attempted getFields with no login view shown" << LL_ENDL;
        return;
    }

    // load the credential so we can pass back the stored password or hash if the user did
    // not modify the password field.

    credential = gSecAPIHandler->loadCredential(credentialName());

    LLSD identifier = LLSD::emptyMap();
    LLSD authenticator = LLSD::emptyMap();

    if(credential.notNull())
    {
        authenticator = credential->getAuthenticator();
    }

    std::string username = p.username_value.empty() ? p.username : p.username_value;
    LLStringUtil::trim(username);
    size_t arobase = username.find("@");
    if (arobase != std::string::npos)
    {
        username = username.substr(0, arobase);
    }
    std::string password = p.password;
    sPassword = password;

    LL_INFOS("Credentials", "Authentication") << "retrieving username:" << username << LL_ENDL;
    // determine if the username is a first/last form or not.
    size_t separator_index = username.find_first_of(' ');
    if (separator_index == username.npos
        && !LLGridManager::getInstance()->isSystemGrid())
    {
        LL_INFOS("Credentials", "Authentication") << "account: " << username << LL_ENDL;
        // single username, so this is a 'clear' identifier
        identifier["type"] = CRED_IDENTIFIER_TYPE_ACCOUNT;
        identifier["account_name"] = username;

        if (p.password_modified)
        {
            authenticator = LLSD::emptyMap();
            // password is plaintext
            authenticator["type"] = CRED_AUTHENTICATOR_TYPE_CLEAR;
            authenticator["secret"] = password;
        }
    }
    else
    {
        // Be lenient in terms of what separators we allow for two-word names
        // and allow legacy users to login with firstname.lastname
#ifdef OPENSIM
        if (LLGridManager::getInstance()->isInSecondLife())
        {
            separator_index = username.find_first_of(" ._");
        }
        else
        {
            separator_index = username.find_first_of(" .");
        }
#else
        separator_index = username.find_first_of(" ._");
#endif
        std::string first = username.substr(0, separator_index);
        std::string last;
        if (separator_index != username.npos)
        {
            last = username.substr(separator_index+1, username.npos);
        LLStringUtil::trim(last);
        }
        else
        {
            // ...on Linden grids, single username users as considered to have
            // last name "Resident"
            // *TODO: Make login.cgi support "account_name" like above
            last = "Resident";
        }

        if (last.find_first_of(' ') == last.npos)
        {
            LL_INFOS("Credentials", "Authentication") << "agent: " << username << LL_ENDL;
            // traditional firstname / lastname
            identifier["type"] = CRED_IDENTIFIER_TYPE_AGENT;
            identifier["first_name"] = first;
            identifier["last_name"] = last;

            if (p.password_modified)
            {
                authenticator = LLSD::emptyMap();
                authenticator["type"] = CRED_AUTHENTICATOR_TYPE_HASH;
                authenticator["algorithm"] = "md5";
                LLMD5 pass((const U8 *)password.c_str());
                char md5pass[33];               /* Flawfinder: ignore */
                pass.hex_digest(md5pass);
                authenticator["secret"] = md5pass;
            }
        }
    }
    credential = gSecAPIHandler->createCredential(credentialName(), identifier, authenticator);
    remember = p.remember;
}

bool FSPanelLogin::areCredentialFieldsDirty()
{
    if (!panel().shown)
    {
        LL_WARNS() << "Attempted getServer with no login view shown" << LL_ENDL;
    }
    else
    {
        if (panel().username_dirty)
        {
            return true;
        }
        if (panel().password_dirty)
        {
            return true;
        }
    }
    return false;
}

void FSPanelLogin::closePanel()
{
    panel().shown = false;
    panel().tos = LLSD();
    publish();
}

void FSPanelLogin::updateServer()
{
    if (panel().shown)
    {
        try
        {
            // if they've selected another grid, we should load the credentials
            // for that grid and set them to the UI.
            if(!areCredentialFieldsDirty())
            {
                LLPointer<LLCredential> credential = gSecAPIHandler->loadCredential(credentialName());
                setFields(credential);
            }

            // grid changed so show new splash screen (possibly)
        }
        catch (LLInvalidGridName ex)
        {
            LL_WARNS("AppInit")<<"server '"<<ex.name()<<"' selection failed"<<LL_ENDL;
            LLSD args;
            args["GRID"] = ex.name();
            LLNotificationsUtil::add("InvalidGrid", args);
            return;
        }
        publish();
    }
}

void FSPanelLogin::onUpdateStartSLURL(const LLSLURL& new_start_slurl)
{
    Panel& p = panel();
    if (!p.shown) return;

    LL_DEBUGS("AppInit")<<new_start_slurl.asString()<<LL_ENDL;

    switch (new_start_slurl.getType())
    {
    case LLSLURL::LOCATION:
      {
        std::string slurl_grid = LLGridManager::getInstance()->getGrid(new_start_slurl.getGrid());
        if ( ! slurl_grid.empty() ) // is that a valid grid?
        {
            if ( slurl_grid != LLGridManager::getInstance()->getGrid() ) // new grid?
            {
                // the slurl changes the grid, so update everything to match
                LLGridManager::getInstance()->setGridChoice(slurl_grid);
                // update the grid selector to match the slurl
                updateServer();
            }
            p.location = new_start_slurl.getLocationString();
        }
        break;
      }
    case LLSLURL::HOME_LOCATION:
        p.location = "home";
        break;
    case LLSLURL::LAST_LOCATION:
        p.location = "last";
        break;
    default:
        break;
    }
    publish();
}

bool FSPanelLogin::isShown()
{
    return panel().shown;
}

void FSPanelLogin::showTOS(const std::string& kind, const LLSD& data)
{
    panel().tos = LLSD().with("kind", kind).with("message", data["message"]).with("reply_pump", data["reply_pump"]);
    publish();
}

void FSPanelLogin::publish()
{
    Panel& p = panel();
    LLSD state;
    state["shown"] = p.shown;
    state["serial"] = ++p.serial;
    if (p.shown)
    {
        state["users"] = addUsersToCombo(gSavedSettings.getBOOL("ForceShowGrid"));
        state["username"] = p.username;
        state["user"] = p.username_value;
        state["password_filler"] = p.password_filler;
        state["remember"] = p.remember;
        state["can_remove"] = p.can_remove;
        state["grids"] = updateServerCombo();
        state["grid"] = LLGridManager::getInstance()->getGrid();
        state["location"] = p.location;
        state["pending_grid"] = sPendingNewGridURI;
    }
    if (p.tos.isMap())
    {
        state["tos"] = LLSD().with("kind", p.tos["kind"]).with("message", p.tos["message"]);
    }
    std::lock_guard<std::mutex> lock(sOutMutex);
    sOut = state;
    sOutReady = true;
}

bool FSPanelLogin::takeState(LLSD& state)
{
    std::lock_guard<std::mutex> lock(sOutMutex);
    if (!sOutReady)
    {
        return false;
    }
    state = sOut;
    sOutReady = false;
    return true;
}

void FSPanelLogin::handleRendererOp(const LLSD& op)
{
    Panel& p = panel();
    const std::string action = op["action"].asString();
    if (action == "tos")
    {
        if (p.tos.isMap())
        {
            const std::string reply_pump = p.tos["reply_pump"].asString();
            p.tos = LLSD();
            publish();
            LLEventPumps::instance().obtain(reply_pump).post(LLSD(op["accepted"].asBoolean()));
        }
        return;
    }
    if (!p.shown)
    {
        return;
    }
    if (action == "edit")
    {
        if (op.has("username") && op["username"].asString() != p.username)
        {
            p.username = op["username"].asString();
            p.username_dirty = true;
            if (!p.username_value.empty())
            {
                onSelectUser(LLSD());
            }
        }
        if (op.has("password"))
        {
            p.password = op["password"].asString();
            p.password_filler = false;
            p.password_modified = true;
            p.password_dirty = true;
        }
        if (op.has("remember"))
        {
            p.remember = op["remember"].asBoolean();
        }
        if (op.has("location"))
        {
            const std::string location = op["location"].asString();
            p.location = location;
            if (location == "home")
            {
                LLStartUp::setStartSLURL(LLSLURL(LLSLURL::SIM_LOCATION_HOME));
            }
            else if (location == "last" || location.empty())
            {
                LLStartUp::setStartSLURL(LLSLURL(LLSLURL::SIM_LOCATION_LAST));
            }
            else
            {
                LLStartUp::setStartSLURL(LLSLURL(location));
            }
        }
        publish();
    }
    else if (action == "select_user")
    {
        onSelectUser(op["value"]);
        publish();
    }
    else if (action == "select_grid")
    {
        const std::string value = op["value"].asString();
        if (LLGridManager::getInstance()->hasGrid(value))
        {
            onSelectServer(LLSD(value), std::string());
        }
        else
        {
            onSelectServer(LLSD(), value);
        }
        publish();
    }
    else if (action == "connect")
    {
        onClickConnect();
        publish();
    }
    else if (action == "remove_user")
    {
        const std::string credName = p.username_value;
        if (!credName.empty())
        {
            LLNotificationsUtil::add("ConfirmRemoveCredential", LLSD().with("NAME", p.username), LLSD().with("CredName", credName), &onRemoveCallback);
        }
    }
}
