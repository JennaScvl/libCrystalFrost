/**
 * libcrystalfrost seam standing in for the frame globals of newview/llappviewer.cpp
 * (see seams/llappviewer.h).
 *
 * This library is derived from the Firestorm viewer and is licensed under
 * the GNU Lesser General Public License, version 2.1.
 */
#include "llviewerprecompiledheaders.h"
#include "llappviewer.h"
#include "cf_viewer_stats.h"
#include "llagent.h"
#include "llcallbacklist.h"
#include "llfloater.h"
#include "llmodaldialog.h"
#include "llnotifications.h"
#include "llnotificationsutil.h"
#include "llstartup.h"
#include "lltrans.h"
#include "llviewercontrol.h"
#include "llviewerwindow.h"

// llappviewer.cpp
U32 gFrameCount = 0;
std::string gLastRunVersion;
bool gDoDisconnect = false;
bool gShowObjectUpdates = false;
U64MicrosecondsImplicit gStartTime = 0;
U64MicrosecondsImplicit gFrameTime = 0;
F32SecondsImplicit gFrameTimeSeconds = 0.f;
F32SecondsImplicit gFrameIntervalSeconds = 0.f;
F32 gFrameDTClamped = 0.f;
// gDisconnected: defined by llcommon's llapp.cpp (declared in llapp.h), as in Firestorm.
F32 gFPSClamped = 10.f;                     // Pretend we start at target rate.

LLAppViewer* LLAppViewer::instance()
{
    static LLAppViewer sInstance;
    return &sInstance;
}

void LLAppViewer::postToMainCoro(const LL::WorkQueue::Work& work)
{
    // Firestorm: gMainloopWork.post(work); gMainloopWork is the LL::WorkQueue named "mainloop".
    LL::WorkQueue::ptr_t main_queue = LL::WorkQueue::getInstance("mainloop");
    if (main_queue)
    {
        main_queue->post(work);
    }
    else
    {
        LL_WARNS("libcrystalfrost") << "postToMainCoro: no \"mainloop\" work queue" << LL_ENDL;
    }
}

void LLAppViewer::forceDisconnect(const std::string& mesg)
{
    // llappviewer.cpp: if (gDoDisconnect) { return; } (already disconnecting: the message was shown once)
    if (gDoDisconnect)
    {
        return;
    }
    LL_WARNS("libcrystalfrost") << "forceDisconnect: " << mesg << LL_ENDL;
    if (mForceDisconnect)
    {
        mForceDisconnect(mesg);
    }
}

// llappviewer.cpp, verbatim
std::string LLAppViewer::getSecondLifeTitle() const
{
#if ADDRESS_SIZE == 64
    return LLTrans::getString( "APP_NAME" ) + "_x64";
#else
    return LLTrans::getString("APP_NAME");
#endif
}

// llappviewer.cpp, verbatim
std::string LLAppViewer::getWindowTitle() const
{
    return gWindowTitle;
}

// llappviewer.cpp LLAppViewer::requestQuit(). Firestorm sends a logout request when it can (or quits at once before
// STATE_STARTED), sends metrics and viewer stats, closes the floaters and sets mQuitRequested; its main loop then
// waits for the logout and quits. libcrystalfrost: the session does the logout and the host does the quit.
// CF-CUT(STATS): metricsSend(), updateAvatarRezMetrics(). send_viewer_stats() is cf::viewer_stats::send() (LL's
// Third-Party Viewer Policy 2.h; Firestorm's own GDPR change already sends no preferences). CF-CUT(MISC): the
// point-at HUD effect, pingMainloopTimeout().
// libcrystalfrost: LLAppViewer::idleShutdown() from gIdleCallbacks while quitting (Firestorm's main loop calls it)
static void idle_shutdown_callback(void* data)
{
    ((LLAppViewer*)data)->idleShutdown();
}

void LLAppViewer::requestQuit()
{
    LL_INFOS() << "requestQuit" << LL_ENDL;

    // Send the session's last stats (Firestorm: send_viewer_stats(false), before closing the floaters; once only,
    // requestQuit() runs again after idleShutdown())
    if (!mQuitRequested && LLStartUp::getStartupState() >= STATE_STARTED)
    {
        cf::viewer_stats::send();
    }

    // Attempt to close all floaters that might be
    // editing things.
    if (gFloaterView)
    {
        // application is quitting
        gFloaterView->closeAllChildren(true);
        mClosingFloaters = true;
    }

    mQuitRequested = true;
    // libcrystalfrost: Firestorm's main loop then runs idleShutdown(), which waits until every floater closed (a
    // notecard or script with unsaved changes asks first: LLPreviewNotecard::canClose, LLScriptEdCore::canClose;
    // "Cancel" calls abortQuit()) before it logs out. Before STATE_STARTED Firestorm quits at once (forceQuit()).
    if (mClosingFloaters && LLStartUp::getStartupState() >= STATE_STARTED && !gFloaterView->allChildrenClosed())
    {
        if (!mShutdownIdle)
        {
            mShutdownIdle = true;
            gIdleCallbacks.addFunction(&idle_shutdown_callback, this);
        }
        return;
    }
    mClosingFloaters = false;
    if (mRequestQuit)
    {
        mRequestQuit();
    }
}

// llappviewer.cpp LLAppViewer::idleShutdown(), its first steps: the modal alerts, then the floaters requestQuit()
// closed. libcrystalfrost: once they are all closed the session's quit goes on (log out, then quit: the rest of
// idleShutdown() is the session's logout). An abortQuit() ends the wait.
void LLAppViewer::idleShutdown()
{
    if (!mQuitRequested || !mClosingFloaters)
    {
        // abortQuit(): the user cancelled a save-changes question
        mShutdownIdle = false;
        gIdleCallbacks.deleteFunction(&idle_shutdown_callback, this);
        return;
    }

    // Wait for all modal alerts to get resolved
    if (LLModalDialog::activeCount() > 0)
    {
        return;
    }

    // CF-CUT(IM): gIMMgr->disconnectAllSessions() (the session's logout ends the IM sessions)

    // Wait for all floaters to get resolved
    if (gFloaterView)
    {
        if (!gFloaterView->allChildrenClosed())
        {
            return;
        }
    }

    mClosingFloaters = false;
    mShutdownIdle = false;
    gIdleCallbacks.deleteFunction(&idle_shutdown_callback, this);
    if (mRequestQuit)
    {
        mRequestQuit();
    }
}

// llappviewer.cpp, verbatim
static bool finish_quit(const LLSD& notification, const LLSD& response)
{
    S32 option = LLNotificationsUtil::getSelectedOption(notification, response);

    if (option == 0)
    {
        LLAppViewer::instance()->requestQuit();
    }
    return false;
}
static LLNotificationFunctorRegistration finish_quit_reg("ConfirmQuit", finish_quit);

// llappviewer.cpp LLAppViewer::userQuit(). libcrystalfrost: the progress view is the host's; it shows while logging in
// (before STATE_STARTED) and while teleporting, which is when Firestorm's is visible.
void LLAppViewer::userQuit()
{
    LL_INFOS() << "User requested quit" << LL_ENDL;
    if (gDisconnected
        || !gViewerWindow
        // libcrystalfrost: || !gViewerWindow->getProgressView() || gViewerWindow->getProgressView()->getVisible()
        || LLStartUp::getStartupState() < STATE_STARTED
        || gAgent.getTeleportState() != LLAgent::TELEPORT_NONE)
    {
        requestQuit();
    }
    else
    {
        LLNotificationsUtil::add("ConfirmQuit");
    }
}

void LLAppViewer::outOfMemorySoftQuit()
{
    LL_WARNS("libcrystalfrost") << "Out of memory (LLAppViewer::outOfMemorySoftQuit)" << LL_ENDL;
}

// llappviewer.cpp, verbatim
std::string gLastVersionChannel;
// llappviewer.cpp: the window title (LLAppViewer::initWindow() builds it from the app name and grid). The session sets
// it to the host's channel name (client/cf_session.cpp); llchiclet.cpp prefixes the unread IM count.
std::string gWindowTitle;

// llappviewer.cpp, verbatim (restored with audio)
void LLAppViewer::setMasterSystemAudioMute(bool mute)
{
    gSavedSettings.setBOOL("MuteAudio", mute);
}

//virtual
bool LLAppViewer::getMasterSystemAudioMute()
{
    // <FS:Ansariel> Replace frequently called gSavedSettings
    //return gSavedSettings.getBOOL("MuteAudio");
    static LLCachedControl<bool> sMuteAudio(gSavedSettings, "MuteAudio");
    return sMuteAudio;
    // </FS:Ansariel>
}
