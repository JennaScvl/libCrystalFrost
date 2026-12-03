/**
 * libcrystalfrost - the login part of newview/llstartup.cpp (and of llappviewer.cpp's init that it relies on).
 *
 * Firestorm runs these as idle_startup() states; the session (client/cf_session.cpp) runs them in the same order:
 *   init()                LLAppViewer::init(): initializeSecHandler(), LLLoginInstance::setPlatformInfo(),
 *                         FSOpenSimAlwaysForceShowGrid; STATE_FIRST: the grid list download and initGrids()
 *   tick()                STATE_FETCH_GRID_INFO (wait for the grid list and grid infos, at most 15 s),
 *                         STATE_LOGIN_SHOW (the panel with the remembered user), STATE_LOGIN_WAIT
 *   (login_callback)      the panel's Log In: STATE_LOGIN_CLEANUP, which the session picks up
 *   cleanupCredential()   STATE_LOGIN_CLEANUP: the panel's credential, RememberPassword
 *   authInit()            STATE_LOGIN_AUTH_INIT: LLLoginInstance::connect(gUserCredential)
 *   processFailure()      STATE_LOGIN_PROCESS_RESPONSE, authFailure(): the failure notifications
 *   processSuccess()      STATE_LOGIN_PROCESS_RESPONSE, authSuccess(): LastConnectedGrid, saving the credential
 *   backToLoginPanel()    transition_back_to_login_panel() / reset_login() (the session tears the world down)
 *
 * Everything here runs on the library's thread.
 *
 * This library is derived from the Firestorm viewer and is licensed under
 * the GNU Lesser General Public License, version 2.1.
 */
#include "llviewerprecompiledheaders.h"

#include "cf_startup_login.h"

#include "fscommon.h"
#include "fscorehttputil.h"
#include "fspanellogin.h"
#include "llagent.h"
#include "llappcorehttp.h"
#include "llcorehttputil.h"
#include "llfile.h"
#include "llmachineid.h"
#include "cf_progress_model.h"
#include "lllogininstance.h"
#include "llnotifications.h"
#include "llnotificationsutil.h"
#include "llsdserialize.h"
#include "llsecapi.h"
#include "llslurl.h"
#include "llstartup.h"
#include "llsys.h"
#include "lltrans.h"
#include "llviewercontrol.h"
#include "llviewernetwork.h"

LLPointer<LLCredential> gUserCredential;
bool gRememberPassword = true;
bool gRememberUser = true;

namespace
{
    LLSLURL sStartSLURL;
    bool sGridListRequestReady = false;     // <AW: opensim>
    bool sShowConnectBox = true;
    LLFrameTimer sGridTimer;

    void downloadGridlistComplete( LLSD const &aData )
    {
        LL_DEBUGS() << aData << LL_ENDL;

        LLSD header = aData[ LLCoreHttpUtil::HttpCoroutineAdapter::HTTP_RESULTS ][ LLCoreHttpUtil::HttpCoroutineAdapter::HTTP_RESULTS_HEADERS];

        LLDate lastModified;
        if (header.has("last-modified"))
        {
            lastModified.secondsSinceEpoch( FSCommon::secondsSinceEpochFromString( "%a, %d %b %Y %H:%M:%S %ZP", header["last-modified"].asString() ) );
        }

        LLSD data = aData;
        data.erase( LLCoreHttpUtil::HttpCoroutineAdapter::HTTP_RESULTS );

        std::string filename = gDirUtilp->getExpandedFilename(LL_PATH_USER_SETTINGS, "grids.remote.xml");

        llofstream out_file;
        out_file.open(filename.c_str());
        LLSDSerialize::toPrettyXML( data, out_file);
        out_file.close();
        LL_INFOS() << "GridListRequest: got new list." << LL_ENDL;
        sGridListRequestReady = true;
    }

    void downloadGridlistError( LLSD const &aData, std::string const &aURL )
    {
        LLCore::HttpStatus status = LLCoreHttpUtil::HttpCoroutineAdapter::getStatusFromLLSD(aData);

        if (status.getType() == HTTP_NOT_MODIFIED)
        {
            LL_INFOS("fsdata") << "Didn't download grid list from " << aURL << " - no newer version available" << LL_ENDL;
        }
        else
        {
            LL_WARNS() << "Failed to download grid list from " << aURL << LL_ENDL;
        }

        sGridListRequestReady = true;
    }

    void gridListGetCoro(std::string url, time_t last_modified)
    {
        LLCoreHttpUtil::HttpCoroutineAdapter::ptr_t httpAdapter =
            std::make_shared<LLCoreHttpUtil::HttpCoroutineAdapter>("trivialGetCoro", LLCore::HttpRequest::DEFAULT_POLICY_ID);
        LLCore::HttpRequest::ptr_t httpRequest = std::make_shared<LLCore::HttpRequest>();
        LLCore::HttpOptions::ptr_t httpOpts    = std::make_shared<LLCore::HttpOptions>();

        httpOpts->setWantHeaders(true);
        httpOpts->setLastModified((long)last_modified);

        LLSD result = httpAdapter->getAndSuspend(httpRequest, url, httpOpts, cf::http::newHeaders());

        LLSD               httpResults = result[LLCoreHttpUtil::HttpCoroutineAdapter::HTTP_RESULTS];
        LLCore::HttpStatus status      = LLCoreHttpUtil::HttpCoroutineAdapter::getStatusFromLLSD(httpResults);

        if (!status)
        {
            downloadGridlistError(httpResults, url);
        }
        else
        {
            downloadGridlistComplete(result);
        }
    }

    void login_callback(S32 option, void *userdata)
    {
        const S32 CONNECT_OPTION = 0;

        if (CONNECT_OPTION == option)
        {
            LLStartUp::setStartupState( STATE_LOGIN_CLEANUP );
            return;
        }
        else
        {
            LL_WARNS("AppInit") << "Unknown login button clicked" << LL_ENDL;
        }
    }

    bool login_alert_done(const LLSD& notification, const LLSD& response)
    {
        cf::startup::backToLoginPanel();
        return false;
    }

    bool cert_done(const LLSD& notification, const LLSD& response)
    {
        cf::startup::backToLoginPanel();
        return false;
    }
}

std::string LLStartUp::getUserId()
{
    if (gUserCredential.isNull())
    {
        return "";
    }
    return gUserCredential->userID();
}

void LLStartUp::setStartSLURL(const LLSLURL& slurl)
{
  sStartSLURL = slurl;
  switch(slurl.getType())
    {
    case LLSLURL::HOME_LOCATION:
      {
          gSavedSettings.setString("LoginLocation", LLSLURL::SIM_LOCATION_HOME);
    break;
      }
    case LLSLURL::LAST_LOCATION:
      {
    gSavedSettings.setString("LoginLocation", LLSLURL::SIM_LOCATION_LAST);
    break;
      }
    default:
            LLGridManager::getInstance()->setGridChoice(slurl.getGrid());
            break;
    }

  // <FS:Ansariel> FIRE-29994: Start location doesn't get updated when selection a destination from the login splash screen
  FSPanelLogin::onUpdateStartSLURL(slurl);
}

LLSLURL& LLStartUp::getStartSLURL()
{
    return sStartSLURL;
}

namespace cf
{
    namespace startup
    {
        void init()
        {
            LLLoginInstance::instance().setPlatformInfo("win", LLOSInfo::instance().getOSVersionString(), LLOSInfo::instance().getOSStringSimple());

            LLMachineID::init();

            try
            {
                initializeSecHandler();
            }
            catch (LLProtectedDataException& ex)
            {
                // <FS:Ansariel> Write exception message to log
                LL_WARNS() << "Error initializing SecHandlers: " << ex.what() << LL_ENDL;
                LLNotificationsUtil::add("CorruptedProtectedDataStore");
            }

// <FS:Beq> FIRE-29819 Set ForceShowGrid to true always, unless expressly disabled
#if OPENSIM && !SINGLEGRID
            if (!gSavedSettings.getBOOL("ForceShowGrid") && gSavedSettings.getBOOL("FSOpenSimAlwaysForceShowGrid"))
            {
                gSavedSettings.setBOOL("ForceShowGrid", true);
            }
#endif
// </FS:Beq>

// <AW: opensim>
#ifndef SINGLEGRID
            if(!gSavedSettings.getBOOL("GridListDownload"))
            {
                sGridListRequestReady = true;
            }
            else
            {
                std::string filename = gDirUtilp->getExpandedFilename(LL_PATH_USER_SETTINGS, "grids.remote.xml");

                llstat file_stat; //platform independent wrapper for stat
                time_t last_modified = 0;

                if(!LLFile::stat(filename, &file_stat))//exists
                {
                    last_modified = file_stat.st_mtime;
                }

                std::string url = gSavedSettings.getString("GridListDownloadURL");
                LLCoros::instance().launch("HttpCoroutineAdapter::genericGetCoro", boost::bind(&gridListGetCoro, url, last_modified));
            }
#else
            sGridListRequestReady = true;
#endif

#ifdef OPENSIM // <FS:AW optional opensim support>
            // Fetch grid infos as needed
            LLGridManager::getInstance()->initGrids();
            LLStartUp::setStartupState( STATE_FETCH_GRID_INFO );
#endif
            sGridTimer.reset();
        }

        void tick()
        {
            if (STATE_FETCH_GRID_INFO == LLStartUp::getStartupState())
            {
                const F32 grid_time = sGridTimer.getElapsedTimeF32();
                const F32 MAX_WAIT_TIME = 15.f;//don't wait forever

                if(grid_time > MAX_WAIT_TIME ||
#ifdef OPENSIM
                    ( sGridListRequestReady && LLGridManager::getInstance()->isReadyToLogin() )
#else
                    true
#endif
                    )
                {
                    LLStartUp::setStartupState( STATE_LOGIN_SHOW );
                }
                else
                {
                    return;
                }
            }

            if (STATE_LOGIN_SHOW == LLStartUp::getStartupState())
            {
                if (sShowConnectBox)
                {
                    // Load all the name information out of the login view
                    if (gUserCredential.isNull())
                    {
                        LL_DEBUGS("AppInit") << "loading credentials from gLoginHandler" << LL_ENDL;
                        gUserCredential = gSecAPIHandler->loadCredential(gSavedSettings.getLLSD("UserLoginInfo"));
                    }

                    // Show the login dialog
                    FSPanelLogin::show(login_callback, NULL);
                    // connect dialog is already shown, so fill in the names
                    // <FS:CR>
                    if (gUserCredential.notNull() && !FSPanelLogin::isCredentialSet())
                    {
                        FSPanelLogin::setFields(gUserCredential, true);
                    }
                    // </FS:CR>
                    LLStartUp::setStartupState( STATE_LOGIN_WAIT );     // Wait for user input
                }
                else
                {
                    LLStartUp::setStartupState( STATE_LOGIN_CLEANUP );
                }
            }
        }

        bool loginRequested()
        {
            return LLStartUp::getStartupState() == STATE_LOGIN_CLEANUP;
        }

        void cleanupCredential()
        {
            if (sShowConnectBox)
            {
                // TODO if not use viewer auth
                // Load all the name information out of the login view
                FSPanelLogin::getFields(gUserCredential, gRememberPassword);
            }

            // <FS:Ansariel> Option to not save password if using login cmdline switch
            //gSavedSettings.setBOOL("RememberPassword", gRememberPassword);
            if (!gSavedSettings.getBOOL("FSLoginDontSavePassword"))
            {
                gSavedSettings.setBOOL("RememberPassword", gRememberPassword);
            }
            // </FS:Ansariel>
        }

        void authInit()
        {
            LLTrans::setDefaultArg("CURRENT_GRID", LLGridManager::getInstance()->getGridLabel());

            // Setting initial values...
            LLLoginInstance* login = LLLoginInstance::getInstance();
            login->setNotificationsInterface(LLNotifications::getInstance());

            login->connect(gUserCredential);

#if defined(OPENSIM) && !defined(SINGLEGRID) // <FS:AW optional opensim support>
            LLGridManager::getInstance()->saveGridList();
#endif // OPENSIM // <FS:AW optional opensim support>
        }

        std::string processFailure(bool& notified)
        {
            notified = false;
            std::ostringstream emsg;
            emsg << LLTrans::getString("LoginFailedHeader") << "\n";

            LL_INFOS("LLStartUp") << "Login failed, LLLoginInstance::getResponse(): "
                                  << LLLoginInstance::getInstance()->getResponse() << LL_ENDL;
            LLSD response = LLLoginInstance::getInstance()->getResponse();
            // Still have error conditions that may need some
            // sort of handling - dig up specific message
            std::string reason_response = response["reason"];
            std::string message_response = response["message"];
            std::string message_id = response["message_id"];
            std::string message; // actual string to show the user

            bool localized_by_id = false;
            if(!message_id.empty())
            {
                LLSD message_args = response["message_args"];
                if (message_args.has("TIME")
                    && (message_id == "LoginFailedAcountSuspended"
                        || message_id == "LoginFailedAccountMaintenance"))
                {
                    LLDate date;
                    std::string time_string;
                    if (date.fromString(message_args["TIME"].asString()))
                    {
                        LLSD args;
                        args["datetime"] = (S32)date.secondsSinceEpoch();
                        LLTrans::findString(time_string, "LocalTime", args);
                    }
                    else
                    {
                        time_string = message_args["TIME"].asString() + " " + LLTrans::getString("PacificTime");
                    }

                    message_args["TIME"] = time_string;
                }
                // message will be filled in with the template and arguments
                if (LLTrans::findString(message, message_id, message_args))
                {
                    localized_by_id = true;
                }
            }

            if(!localized_by_id && !message_response.empty())
            {
                // *HACK: "no_inventory_host" sent as the message itself.
                // Remove this clause when server is sending message_id as well.
                message = LLAgent::sTeleportErrorMessages[ message_response ];
            }

            if (message.empty())
            {
                // Fallback to server-supplied string; necessary since server
                // may add strings that this viewer is not yet aware of
                message = message_response;
            }

            emsg << message;

            if(reason_response == "key")
            {
                // Couldn't login because user/password is wrong
                // Clear the credential
                gUserCredential->clearAuthenticator();
            }

            if(reason_response == "update"
                || reason_response == "optional")
            {
                // In the case of a needed update, quit.
                // Its either downloading or declined.
                // If optional was skipped this case shouldn't
                // be reached.
                LL_INFOS("LLStartUp") << "Login requires an update." << LL_ENDL;
                LLLoginInstance::getInstance()->disconnect();
                LLSD args;
                args["ERROR_MESSAGE"] = emsg.str();
                LLNotificationsUtil::add("ErrorMessage", args, LLSD(), login_alert_done);
                notified = true;
                cf::progress::setViewVisible(false);
            }
            else
            {
                if (reason_response != "tos"  && reason_response != "mfa_challenge")
                {
                    std::string error_code;
                    if(response.has("errorcode"))
                    {
                        error_code = response["errorcode"].asString();
                    }
                    if ((reason_response == "CURLError") &&
                        (error_code == "SSL_CACERT" || error_code == "SSL_PEER_CERTIFICATE") &&
                        response.has("certificate"))
                    {
                        // This was a certificate error, so grab the certificate
                        // and throw up the appropriate dialog.
                        LLSD args;
                        args["ERROR_MESSAGE"] = emsg.str();
                        LLNotificationsUtil::add("ErrorMessage", args, LLSD(), cert_done);
                        notified = true;
                    }
                    else if (reason_response == "BadType")
                    {
                        LLNotificationsUtil::add("LoginFailedToParse", LLSD(), LLSD(), login_alert_done);
                        notified = true;
                    }
                    else if (!message.empty())
                    {
                        // This wasn't a certificate error, so throw up the normal
                        // notificatioin message.
                        LLSD args;
                        args["ERROR_MESSAGE"] = emsg.str();
                        LL_INFOS("LLStartUp") << "Notification: " << args << LL_ENDL;
                        LLNotificationsUtil::add("ErrorMessage", args, LLSD(), login_alert_done);
                        notified = true;
                    }
                }
                LLStartUp::setStartupState(STATE_LOGIN_CONFIRM_NOTIFICATON);
                cf::progress::setViewVisible(false);
                sShowConnectBox = true;
            }
            return message.empty() ? message_response : message;
        }

        void processSuccess()
        {
            LLLoginInstance::getInstance()->saveMFAHash(LLLoginInstance::getInstance()->getResponse());

            const std::string current_grid = LLGridManager::getInstance()->getGrid();
            gSavedSettings.setString("LastConnectedGrid", current_grid);


            if (gSavedSettings.getBOOL("FSRememberUsername"))
            {
                gSecAPIHandler->saveCredential(gUserCredential, gRememberPassword);
            }
            // </FS:Ansariel>
            FSPanelLogin::clearPassword();
            // </FS:CR>
            FSPanelLogin::closePanel();
        }

        void backToLoginPanel()
        {
            LLStartUp::setStartupState(STATE_LOGIN_SHOW);
            gSavedSettings.setBOOL("AutoLogin", false);
        }
    }
}
