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

#include "llcommandhandler.h"
#include "llevents.h"
#include "llmd5.h"
#include "llnotificationsutil.h"
#include "llsecapi.h"
#include "llslurl.h"
#include "lluri.h"
#include "llstartup.h"
#include "llviewercontrol.h"
#include "llviewernetwork.h"

namespace
{
    // What FSPanelLogin's widgets and members hold.
    struct Panel
    {
        bool shown = false;
        void (*callback)(S32 option, void* user_data) = nullptr;   // mCallback
        void* callback_data = nullptr;                              // mCallbackData
        bool initialized = false;                                   // mInitialized

        std::string username;           // widget: username_combo's text
        std::string username_value;     // widget: username_combo's selected value (a saved credential name), or ""
        std::string previous_username;  // mPreviousUsername
        std::string password;           // widget: password_edit
        bool password_filler = false;   // password_edit holds setFields()'s filler
        bool password_modified = false; // mPasswordModified
        bool username_dirty = false;    // widget: username_combo->isDirty()
        bool password_dirty = false;    // widget: password_edit->isDirty()
        bool remember = false;          // widget: remember_check
        bool can_remove = false;        // widget: remove_user_btn enabled
        std::string location = "last";  // widget: start_location_combo ("last", "home" or a location)

        LLSD tos;                       // LLFloaterTOS: {kind, message, reply_pump}, undefined when closed
        S32 serial = 0;
        bool dirty = true;
    };

    Panel& panel()
    {
        static Panel p;
        return p;
    }

    std::string sPendingNewGridURI;     // FSPanelLogin::sPendingNewGridURI
    boost::signals2::connection sGridListChangedConnection;   // mGridListChangedCallbackConnection

    // what the renderer reads (CF_EVENT_LOGIN_PANEL); published from the library's thread, taken by the UI tick
    std::mutex sOutMutex;
    LLSD sOut;
    bool sOutReady = false;

    // fspanellogin.cpp credentialName(), verbatim except widget: username_combo's value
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

    // fspanellogin.cpp addUsersToCombo(), verbatim except widget: the combo's items are returned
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
        // CF-CUT(UI): sortByName() and the selection of current_creds (the renderer sorts and selects)
        return items;
    }

    // fspanellogin.cpp updateServerCombo(), verbatim except widget: the combo's items are returned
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
        // server_choice_combo->sortByName(); then the current grid at the top (ADD_TOP)
        std::sort(others.begin(), others.end());
        items.append(LLSD().with("label", LLGridManager::getInstance()->getGridLabel(current_grid)).with("value", current_grid));
        for (const auto& grid : others)
        {
            items.append(LLSD().with("label", grid.first).with("value", grid.second));
        }
        // CF-CUT(UI): update_grid_help() (the help menu's grid links)
        return items;
    }

    void gridListChanged(bool success);

    // fspanellogin.cpp onSelectServer(), verbatim except widget: the server combo's selected value (undefined for a
    // typed login URI) and the start location combo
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

        /*
         * Determine whether or not the value in the start_location_combo makes sense
         * with the new grid value.
         */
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

    // fspanellogin.cpp gridListChanged(), verbatim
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

    // fspanellogin.cpp onSelectUser(), verbatim except widget: the username combo's selected value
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
        // CF-CUT(UI): addFavoritesToStartLocation() (the renderer's start location list)
    }

    // fspanellogin.cpp onRemoveCallback(), verbatim except widget: the username combo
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
                // widget: addUsersToCombo(); if (!selectFirstItem()) { clear username, clear password }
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

    // fspanellogin.cpp onClickConnect(), verbatim except widget reads and CF-CUT(MISC): the Velopack update check
    void onClickConnect()
    {
        Panel& p = panel();
        if (p.shown && p.callback)
        {
            // CF-CUT(UI): sInstance->setFocus(false) (commits the widgets; the renderer sent its fields with the click)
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

// fspanellogin.cpp, verbatim
class LLLoginLocationAutoHandler : public LLCommandHandler
{
public:
    // don't allow from external browsers
    LLLoginLocationAutoHandler() : LLCommandHandler("location_login", UNTRUSTED_BLOCK) { }
    bool handle(const LLSD& tokens, const LLSD& query_map, const std::string& grid, LLMediaCtrl* web)
    {
        if (LLStartUp::getStartupState() < STATE_LOGIN_CLEANUP)
        {
            if ( tokens.size() == 0 || tokens.size() > 4 )
                return false;

            // unescape is important - uris with spaces are escaped in this code path
            // (e.g. space -> %20) and the code to log into a region doesn't support that.
            const std::string region = LLURI::unescape( tokens[0].asString() );

            // just region name as payload
            if ( tokens.size() == 1 )
            {
                // region name only - slurl will end up as center of region
                LLSLURL slurl(region);
                FSPanelLogin::autologinToLocation(slurl);
            }
            else
            // region name and x coord as payload
            if ( tokens.size() == 2 )
            {
                // invalid to only specify region and x coordinate
                // slurl code will revert to same as region only, so do this anyway
                LLSLURL slurl(region);
                FSPanelLogin::autologinToLocation(slurl);
            }
            else
            // region name and x/y coord as payload
            if ( tokens.size() == 3 )
            {
                // region and x/y specified - default z to 0
                F32 xpos;
                std::istringstream codec(tokens[1].asString());
                codec >> xpos;

                F32 ypos;
                codec.clear();
                codec.str(tokens[2].asString());
                codec >> ypos;

                const LLVector3 location(xpos, ypos, 0.0f);
                LLSLURL slurl(region, location);

                FSPanelLogin::autologinToLocation(slurl);
            }
            else
            // region name and x/y/z coord as payload
            if ( tokens.size() == 4 )
            {
                // region and x/y/z specified - ok
                F32 xpos;
                std::istringstream codec(tokens[1].asString());
                codec >> xpos;

                F32 ypos;
                codec.clear();
                codec.str(tokens[2].asString());
                codec >> ypos;

                F32 zpos;
                codec.clear();
                codec.str(tokens[3].asString());
                codec >> zpos;

                const LLVector3 location(xpos, ypos, zpos);
                LLSLURL slurl(region, location);

                FSPanelLogin::autologinToLocation(slurl);
            };
        }
        return true;
    }
};
LLLoginLocationAutoHandler gLoginLocationAutoHandler;

// libcrystalfrost: onClickConnect's "sCredentialSet = false;" (sCredentialSet is private)
void FSPanelLogin::sCredentialSetForConnect()
{
    sCredentialSet = false;
}

// fspanellogin.cpp show() / the constructor's part that matters: the callback, the remember check from
// RememberPassword, the server combo (updateServer). CF-CUT(UI): the panel's layout, the login page, the favorites.
void FSPanelLogin::show(void (*callback)(S32 option, void* user_data), void* callback_data)
{
    Panel& p = panel();
    p.callback = callback;
    p.callback_data = callback_data;
    p.shown = true;
    // FSPanelLogin::FSPanelLogin(): remember_check from RememberPassword
    p.remember = gSavedSettings.getBOOL("RememberPassword");
    // FSPanelLogin::FSPanelLogin(): the start location combo from LoginLocation
    updateServer();
    // fspanellogin.cpp FSPanelLogin::FSPanelLogin(), verbatim but for the widget writes: the start location from the
    // command line SLURL (CmdLineLoginLocation, a launched secondlife:// / hop:// link) or LoginLocation
    std::string current_grid = LLGridManager::getInstance()->getGrid();
    LLSLURL start_slurl(LLStartUp::getStartSLURL());
    // The StartSLURL might have been set either by an explicit command-line
    // argument (CmdLineLoginLocation) or by default.
    // current_grid might have been set either by an explicit command-line
    // argument (CmdLineGridChoice) or by default.
    // If the grid specified by StartSLURL is the same as current_grid, the
    // distinction is moot.
    // If we have an explicit command-line SLURL, use that.
    // If we DON'T have an explicit command-line SLURL but we DO have an
    // explicit command-line grid, which is different from the default SLURL's
    // -- do NOT override the explicit command-line grid with the grid from
    // the default SLURL!
    bool force_grid{ start_slurl.getGrid() != current_grid &&
                     gSavedSettings.getString("CmdLineLoginLocation").empty() &&
                   ! gSavedSettings.getString("CmdLineGridChoice").empty() };
    if ( !start_slurl.isSpatial() ) // has a start been established by the command line or NextLoginLocation ?
    {
        // no, so get the preference setting
        std::string defaultStartLocation = gSavedSettings.getString("LoginLocation");
        LL_INFOS("AppInit")<<"default LoginLocation '"<<defaultStartLocation<<"'"<<LL_ENDL;
        LLSLURL defaultStart(defaultStartLocation);
        if ( defaultStart.isSpatial() && ! force_grid )
        {
            LLStartUp::setStartSLURL(defaultStart);
        }
        else
        {
            LL_INFOS("AppInit") << (force_grid? "--grid specified" : "no valid LoginLocation")
                                << ", using home" << LL_ENDL;
            LLSLURL homeStart(LLSLURL::SIM_LOCATION_HOME);
            LLStartUp::setStartSLURL(homeStart);
        }
    }
    else if (! force_grid)
    {
        onUpdateStartSLURL(start_slurl); // updates grid if needed
    }
    p.initialized = true;   // mInitialized (end of the constructor)
    publish();
}

// fspanellogin.cpp setFields(), verbatim except widget writes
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
        login_id = identifier["account_name"].asString();   // libcrystalfrost: the combo shows account names too
    }

    const std::string cred_name = credential->getCredentialName();
    // widget: username_combo->selectByValue(cred_name), else setTextEntry(login_id)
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
        // widget: the filler (the renderer shows its own masked filler)
        p.password.clear();
        p.password_filler = true;
        // CF-DEVIATION(UI): the field now holds the saved secret's filler, so the stored hash is what getFields()
        // sends (Firestorm's mPasswordModified stays from an earlier setFields(); here show()'s first, empty
        // credential set it and the saved user's password was then sent as a new, empty one)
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

// fspanellogin.cpp getFields(), verbatim except widget reads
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

// fspanellogin.cpp areCredentialFieldsDirty(), verbatim except widget: isDirty()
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

// fspanellogin.cpp closePanel(): the panel goes away (the renderer hides its login screen)
void FSPanelLogin::closePanel()
{
    panel().shown = false;
    panel().tos = LLSD();
    publish();
}

// fspanellogin.cpp updateServer(), verbatim except widgets. CF-CUT(UI): loadLoginPage() (the splash page) and the
// password field's length limit (the renderer's)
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
            // (updateServerCombo(): the server combo is rebuilt by publish())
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

// fspanellogin.cpp onUpdateStartSLURL(): the start location combo follows LLStartUp::setStartSLURL(); a location
// SLURL on another grid changes the grid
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

// fspanellogin.cpp, verbatim
void FSPanelLogin::setLocation(const LLSLURL& slurl)
{
    LL_DEBUGS("AppInit")<<"setting Location "<<slurl.asString()<<LL_ENDL;
    LLStartUp::setStartSLURL(slurl); // calls onUpdateStartSLURL, above
}

// fspanellogin.cpp, verbatim but for the connect: onClickConnect is the renderer's button (the "connect" action)
void FSPanelLogin::autologinToLocation(const LLSLURL& slurl)
{
    LL_DEBUGS("AppInit")<<"automatically logging into Location "<<slurl.asString()<<LL_ENDL;
    LLStartUp::setStartSLURL(slurl); // calls onUpdateStartSLURL, above

    if ( panel().shown )
    {
        handleRendererOp(LLSD().with("action", "connect"));
    }
}

bool FSPanelLogin::isShown()
{
    return panel().shown;
}

// libcrystalfrost: LLFloaterTOS (llfloatertos.cpp) for message_tos / message_critical, which the renderer shows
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
        // LLFloaterTOS::onContinue / onCancel: post the answer to the reply pump (LLLoginInstance::handleTOSResponse)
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
            // the renderer's username text; a typed name is not a saved user (onSelectUser with no selection)
            p.username = op["username"].asString();
            p.username_dirty = true;
            if (!p.username_value.empty())
            {
                onSelectUser(LLSD());   // the saved user's text was changed: a typed username now
            }
        }
        if (op.has("password"))
        {
            // LLLineEditor keystroke: onPassKey() sets mPasswordModified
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
            // onLocationSLURL(): LLStartUp::setStartSLURL(location)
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
        // a listed grid's value, or a typed login URI (not in the list: onSelectServer adds it)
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
        // onClickRemove()
        const std::string credName = p.username_value;
        if (!credName.empty())
        {
            LLNotificationsUtil::add("ConfirmRemoveCredential", LLSD().with("NAME", p.username), LLSD().with("CredName", credName), &onRemoveCallback);
        }
    }
}
