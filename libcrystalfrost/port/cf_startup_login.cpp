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
#include "cf_viewer_stats.h"

#include "fscommon.h"
#include "fscorehttputil.h"
#include "fspanellogin.h"
#include "llagent.h"
#include "llappcorehttp.h"      // libcrystalfrost: cf::http::newHeaders()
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
#include "llurldispatcher.h"
#include "llsys.h"
#include "lltrans.h"
#include "llviewercontrol.h"
#include "llviewernetwork.h"

// llstartup.cpp (file statics there; the session reads them here)
LLPointer<LLCredential> gUserCredential;
bool gRememberPassword = true;
bool gRememberUser = true;

namespace
{
    // llstartup.cpp
    LLSLURL sStartSLURL;                    // LLStartUp::sStartSLURL
    bool sGridListRequestReady = false;     // <AW: opensim>
    bool sShowConnectBox = true;            // show_connect_box
    LLFrameTimer sGridTimer;                // STATE_FETCH_GRID_INFO's static grid_timer

    // llstartup.cpp downloadGridlistComplete(), verbatim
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

    // llstartup.cpp downloadGridlistError(), verbatim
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

    // fscorehttputil.cpp trivialGetCoro() / callbackHttpGet(), verbatim except CF-DEVIATION(UA): the library's headers
    // (cf::http::newHeaders()) carry its User-Agent; FSCoreHttpUtil::callbackHttpGet() sends none, so llcorehttp
    // would send APP_NAME ("Firestorm").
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

    // llstartup.cpp login_callback(), verbatim (option 0 = connect; quit is the renderer's)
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

    // llstartup.cpp login_alert_done(): the login failure notification was closed
    bool login_alert_done(const LLSD& notification, const LLSD& response)
    {
        cf::startup::backToLoginPanel();
        return false;
    }

    // llstartup.cpp general_cert_done() / trust_cert_done(): CF-PORT-NEXT(CERTS): trusting a server certificate from
    // the TrustCertificateError notification (gSecAPIHandler->getCertificateStore(...)->add()); here both go back to
    // the login panel
    bool cert_done(const LLSD& notification, const LLSD& response)
    {
        cf::startup::backToLoginPanel();
        return false;
    }
}

// llstartup.cpp, verbatim
std::string LLStartUp::getUserId()
{
    if (gUserCredential.isNull())
    {
        return "";
    }
    return gUserCredential->userID();
}

// llstartup.cpp setStartSLURL(), verbatim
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
    // <FS:Ansariel> Support adding grids via SLURL
#if OPENSIM && !SINGLEGRID
    case LLSLURL::APP:
        if (slurl.getAppCmd() == "gridmanager")
        {
            LLURLDispatcher::dispatch(getStartSLURL().getSLURLString(), "clicked", NULL, false);
            break;
        }
#endif
    // </FS:Ansariel>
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
            // llappviewer.cpp LLAppViewer::LLAppViewer(): the platform the login reports
            LLLoginInstance::instance().setPlatformInfo("win", LLOSInfo::instance().getOSVersionString(), LLOSInfo::instance().getOSStringSimple());

            // llappviewer.cpp LLAppViewer::init(), after LLCore::Http: the machine id (WMI's product UUID / serial) that
            // keys the secure store (bin_conf.dat) and gives the login's mac/id0. Without it getUniqueID() fails and
            // the store is encrypted with whatever the caller's buffer held.
            LLMachineID::init();

            // llappviewer.cpp LLAppViewer::init()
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

            // llstartup.cpp STATE_FIRST, after the message system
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
                // FSCoreHttpUtil::callbackHttpGet(url, last_modified, ...): see gridListGetCoro()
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
                // llstartup.cpp, verbatim except CF-CUT(MISC): FSData::instance().getFSDataDone() (FSData is a seam)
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
// <AW: opensim> llstartup.cpp STATE_AUDIO_INIT, verbatim: the grids are known now, so the start SLURL text
// (a launched secondlife:// / hop:// link, CmdLineLoginLocation) can become the start SLURL
                    if(!LLStartUp::getStartSLURLString().empty())
                    {
                        LLStartUp::setStartSLURL(LLStartUp::getStartSLURLString());
                    }
// </AW: opensim>
                    // libcrystalfrost: STATE_AUDIO_INIT .. STATE_BROWSER_INIT are the session's init
                    LLStartUp::setStartupState( STATE_LOGIN_SHOW );
                }
                else
                {
                    return;
                }
            }

            if (STATE_LOGIN_SHOW == LLStartUp::getStartupState())
            {
                // llstartup.cpp STATE_LOGIN_SHOW: the part that is not drawing
                if (sShowConnectBox)
                {
                    // Load all the name information out of the login view
                    if (gUserCredential.isNull())
                    {
                        LL_DEBUGS("AppInit") << "loading credentials from gLoginHandler" << LL_ENDL;
                        // llloginhandler.cpp LLLoginHandler::initializeLoginInfo() / loadSavedUserLoginInfo():
                        // CF-CUT(MISC): UserLoginInfoCmdLine (the command line's --login)
                        gUserCredential = gSecAPIHandler->loadCredential(gSavedSettings.getLLSD("UserLoginInfo"));
                    }

                    // Show the login dialog
                    // login_show(): FSPanelLogin::show( gViewerWindow->getWindowRectScaled(), login_callback, NULL );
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
            // llstartup.cpp STATE_LOGIN_CLEANUP
            if (sShowConnectBox)
            {
                // TODO if not use viewer auth
                // Load all the name information out of the login view
                FSPanelLogin::getFields(gUserCredential, gRememberPassword);
                // CF-CUT(UI): gKeyboard->resetKeys(); (the renderer's keyboard)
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
            // llstartup.cpp STATE_LOGIN_AUTH_INIT. CF-CUT(STATS): gDebugInfo, the progress text, the last exec event
            LLTrans::setDefaultArg("CURRENT_GRID", LLGridManager::getInstance()->getGridLabel());

            // Setting initial values...
            LLLoginInstance* login = LLLoginInstance::getInstance();
            login->setNotificationsInterface(LLNotifications::getInstance());

            // libcrystalfrost: id0, LLAppViewer::getSerialNumber() (LL's Third-Party Viewer Policy 2.c.i: no masking).
            login->setSerialNumber(cf::viewer_stats::serialNumber());
            // CF-CUT(MISC): setLastExecDuration / setLastExecEvent / setLastAgentSessionId (the crash and exec telemetry
            // the login reports; their defaults are sent)
            login->connect(gUserCredential);

#if defined(OPENSIM) && !defined(SINGLEGRID) // <FS:AW optional opensim support>
            LLGridManager::getInstance()->saveGridList();
#endif // OPENSIM // <FS:AW optional opensim support>
        }

        std::string processFailure(bool& notified)
        {
            // llstartup.cpp STATE_LOGIN_PROCESS_RESPONSE, authFailure(), verbatim except CF-CUT(UI) the progress view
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
                // CF-DEVIATION(MISC): Firestorm quits (LLAppViewer::forceQuit()) to run its updater; the library
                // reports the failure instead and the renderer decides
                LL_INFOS("LLStartUp") << "Login requires an update." << LL_ENDL;
                LLLoginInstance::getInstance()->disconnect();
                LLSD args;
                args["ERROR_MESSAGE"] = emsg.str();
                LLNotificationsUtil::add("ErrorMessage", args, LLSD(), login_alert_done);
                notified = true;
                cf::progress::setViewVisible(false);    // as STATE_LOGIN_CONFIRM_NOTIFICATON below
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
                        // CF-PORT-NEXT(CERTS): TrustCertificateError / GeneralCertificateError with the certificate's
                        // details (transform_cert_args()); here the error message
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
                // STATE_LOGIN_CONFIRM_NOTIFICATON: gViewerWindow->getProgressView()->setVisible(false); (the
                // notification shows; login_alert_done() goes back to the panel)
                cf::progress::setViewVisible(false);
                sShowConnectBox = true;
            }
            return message.empty() ? message_response : message;
        }

        void processSuccess()
        {
            // llstartup.cpp STATE_LOGIN_PROCESS_RESPONSE, authSuccess(), after process_login_success_response()
            // (process_login_success_response(): LLLoginInstance::getInstance()->saveMFAHash(response))
            LLLoginInstance::getInstance()->saveMFAHash(LLLoginInstance::getInstance()->getResponse());

            const std::string current_grid = LLGridManager::getInstance()->getGrid();
            gSavedSettings.setString("LastConnectedGrid", current_grid);

            // Pass the user information to the voice chat server interface: the session does it (userAuthorized)

            // <FS:CR> Save the credential here, after we've had a successful login
            // <FS:Ansariel> FIRE-35208: Don't save credentials if user doesn't want them saved
            if (gSavedSettings.getBOOL("FSRememberUsername"))
            {
                gSecAPIHandler->saveCredential(gUserCredential, gRememberPassword);
            }
            // </FS:Ansariel>
            FSPanelLogin::clearPassword();
            // </FS:CR>
            // libcrystalfrost: the panel goes away (Firestorm's closes with the login progress screen)
            FSPanelLogin::closePanel();
        }

        void backToLoginPanel()
        {
            // transition_back_to_login_panel() -> reset_login(): "calls LLStartUp::setStartupState( STATE_LOGIN_SHOW )"
            // (the session has already torn down what a failed login set up)
            LLStartUp::setStartupState(STATE_LOGIN_SHOW);
            gSavedSettings.setBOOL("AutoLogin", false);
        }
    }
}
