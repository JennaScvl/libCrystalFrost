/**
 * libcrystalfrost seam standing in for the frame globals of newview/llappviewer.cpp
 * (see seams/llappviewer.h).
 *
 * This library is derived from the Firestorm viewer and is licensed under
 * the GNU Lesser General Public License, version 2.1.
 */
#include "llviewerprecompiledheaders.h"
#include "llappviewer.h"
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
F32 gFPSClamped = 10.f;                     // Pretend we start at target rate.

LLAppViewer* LLAppViewer::instance()
{
    static LLAppViewer sInstance;
    return &sInstance;
}

void LLAppViewer::postToMainCoro(const LL::WorkQueue::Work& work)
{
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

std::string LLAppViewer::getSecondLifeTitle() const
{
#if ADDRESS_SIZE == 64
    return LLTrans::getString( "APP_NAME" ) + "_x64";
#else
    return LLTrans::getString("APP_NAME");
#endif
}

std::string LLAppViewer::getWindowTitle() const
{
    return gWindowTitle;
}

static void idle_shutdown_callback(void* data)
{
    ((LLAppViewer*)data)->idleShutdown();
}

void LLAppViewer::requestQuit()
{
    LL_INFOS() << "requestQuit" << LL_ENDL;

    // Attempt to close all floaters that might be
    // editing things.
    if (gFloaterView)
    {
        // application is quitting
        gFloaterView->closeAllChildren(true);
        mClosingFloaters = true;
    }

    mQuitRequested = true;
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

void LLAppViewer::idleShutdown()
{
    if (!mQuitRequested || !mClosingFloaters)
    {
        mShutdownIdle = false;
        gIdleCallbacks.deleteFunction(&idle_shutdown_callback, this);
        return;
    }

    // Wait for all modal alerts to get resolved
    if (LLModalDialog::activeCount() > 0)
    {
        return;
    }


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

void LLAppViewer::userQuit()
{
    LL_INFOS() << "User requested quit" << LL_ENDL;
    if (gDisconnected
        || !gViewerWindow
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

std::string gLastVersionChannel;
std::string gWindowTitle;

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
