/**
 * libcrystalfrost seam standing in for newview/llappviewer.h.
 *
 * Only the frame globals the ported object code reads. In Firestorm,
 * LLAppViewer owns the main loop; in libcrystalfrost the session's frame
 * loop (client/cf_session.cpp) is the main loop and must advance these the
 * way LLAppViewer does. gFrameTime/gFrameTimeSeconds/gFrameIntervalSeconds
 * are advanced by LLViewerObjectList::update() itself, exactly as in
 * Firestorm. LLAppViewer below only carries what the mesh repository calls
 * (instance(), isExiting(), isQuitting(), getAppCoreHttp(), outOfMemorySoftQuit()).
 *
 * What LLAppViewer::init()/idle_startup() and LLAppViewer::idle() do for the
 * object layer happens in the session (client/cf_session.cpp:
 * Impl::initObjectLayer(), Impl::idle(), Impl::display(), Impl::teardown(),
 * Impl::cleanup()), in this order:
 *   startup:   cf::settings::load() first (LLVOCache, LLWorld and gAgentCamera read settings),
 *              LLViewerCamera::createInstance(), gAgentCamera.init() (RenderFarClip -> mDrawDistance),
 *              LLWorld::createInstance() (sVOCacheCullingEnabled = RequestFullRegionCache && ObjectCacheEnabled),
 *              the object cache (LLAppViewer::initCache, llappviewer.cpp:5534 / 5612-5621 / 5721):
 *                  gDirUtilp->setCacheDir(config.cache_dir);                // LL_PATH_CACHE = <cache_dir>
 *                  LLVOCache::initParamSingleton(false);                   // read_only = mSecondInstance
 *                  LLVOCache::getInstance()->initCache(LL_PATH_CACHE, 128,  // CACHE_NUMBER_OF_REGIONS_FOR_OBJECTS
 *                                                      17);                 // getObjectCacheVersion()
 *              (files land in <cache_dir>/objectcache: object.cache, objects_<x>_<y>.slc,
 *              objects_<x>_<y>_extras.slec),
 *              LLGridManager::createInstance(), LLViewerObject::initVOClasses()
 *              (initObjectDataMap: compressed/cached updates decode through it),
 *              gPipeline.init(), LLViewerFetchedTexture::sDefaultImagep = IMG_DEFAULT
 *              (getTEImage() returns it for empty TEs), gStartTime = totalTime(),
 *              settings_to_globals()'s LLVOVolume::sLODFactor / sDistanceFactor,
 *              LLPrimitive::setVolumeManager(new LLVolumeMgr, useMutex()), gMeshRepo.init()
 *              (see port/llmeshrepository.cpp), LLViewerCamera::setDefaultFOV().
 *   per frame: LLAppViewer::idle() (llappviewer.cpp), in this order:
 *                  LLFrameTimer::updateFrameTime(); LLEventTimer::updateClass() (6157-6159; FIRE-12004 timer)
 *                  LLSmoothInterpolation::updateInterpolants() (6166), gFrameDTClamped (6206)
 *                  [before STATE_STARTED: idle_startup() (6246; the session's idleStartup()), return if it says so]
 *                  idleNetwork() (6345: message processing, object updates / cache probes)
 *                  update_statistics() (6353) -> LLWorld::requestCacheMisses() (llviewerstats.cpp:543)
 *                  gIdleCallbacks.callFunctions(); gInventory.idleNotifyObservers() (6371-6372)
 *                  [teleport arriving: LLWorld::updateRegions(0.001f) (6426), then return]
 *                  gObjectList.update(gAgent) (6459)
 *                  gObjectList.cleanDeadObjects(); LLDrawable::cleanupDeadDrawables() (6473-6477)
 *                  LLWorld::updateRegions(0.001f) (6520: LLViewerRegion::idleUpdate per region)
 *                  gPipeline.updateMove() (6557)
 *                  gObjectList.updateApparentAngles(gAgent) (6590)
 *              then display() (llviewerdisplay.cpp): ++gFrameCount (669), the order documented in
 *              seams/pipeline.h (update, LLDrawable::incrementVisible, updateCull, stateSort),
 *              gMeshRepo.update().
 *   shutdown:  gMeshRepo.shutdown(), gMeshRepo.shutdownDecomposition(),
 *              LLWorld removes its regions (each ~LLViewerRegion saves its object cache),
 *              LLVOCache::deleteSingleton() (llappviewer.cpp:7175; writes the cache header).
 *
 * This library is derived from the Firestorm viewer and is licensed under
 * the GNU Lesser General Public License, version 2.1.
 */
#ifndef LL_LLAPPVIEWER_H
#define LL_LLAPPVIEWER_H

#include <boost/signals2.hpp>
#include <functional>
#include <string>

#include "llapp.h"
#include "llframetimer.h"
#include "llunits.h"
#include "llappcorehttp.h"
#include "workqueue.h"

extern U32 gFrameCount;
extern std::string gLastRunVersion;
extern std::string gLastVersionChannel;   // llappviewer.h, verbatim
extern std::string gWindowTitle;          // llappviewer.cpp (seams/llappviewer.cpp)
extern bool gDoDisconnect;                                 // llappviewer.cpp: the viewer is disconnecting (forceDisconnect())                       // llappviewer.cpp: the "LastRunVersion" setting at startup                                   // ++ per frame (the session's display(), as llviewerdisplay.cpp)
extern bool gShowObjectUpdates;
extern U64MicrosecondsImplicit  gStartTime;               // set at startup (the session's initObjectLayer(), as LLAppViewer::init)
extern U64MicrosecondsImplicit  gFrameTime;               // The timestamp of the most-recently-processed frame
extern F32SecondsImplicit       gFrameTimeSeconds;        // Loses msec precision after ~4.5 hours...
extern F32SecondsImplicit       gFrameIntervalSeconds;    // Elapsed time between current and previous gFrameTimeSeconds
extern F32                      gFrameDTClamped;          // the session's idle() clamps the frame time into this, as LLAppViewer::idle()
// CF-PORT-NEXT(session): Firestorm sets it in forceDisconnect(); the session clears it at login and ends the
// session itself when the agent region's circuit is lost, so it is never set.
extern bool                     gDisconnected;            // llcommon (llapp.h)
extern F32                      gFPSClamped;              // the session's idle() keeps the clamped frame rate here

class LLAppViewer
{
public:
    static LLAppViewer* instance();

    // LLApp::isExiting() (LLAppViewer derives from LLApp in Firestorm)
    static bool isExiting() { return LLApp::isExiting(); }
    // LLApp::isQuitting() (LLVOCache::writeToCache, LLViewerRegion::saveObjectCache)
    static bool isQuitting() { return LLApp::isQuitting(); }

    LLAppCoreHttp & getAppCoreHttp() { return mAppCoreHttp; }

    // llappviewer.h, verbatim (Firestorm: mSecondInstance, set when another viewer instance holds the marker file;
    // it keeps the second instance from writing shared caches). libcrystalfrost runs one session per process and owns
    // its cache directory, so this is always false (LLInventoryModel::loadSkeleton reads it).
    bool isSecondInstance() { return mSecondInstance; }

    // llappviewer.cpp: posts to gMainloopWork. The session creates that queue (client/cf_session.cpp:
    // LL::WorkQueue("mainloop")) and runs it every tick, so this posts to the "mainloop" queue by name.
    void postToMainCoro(const LL::WorkQueue::Work& work);
    // llappviewer.cpp, verbatim: gMainloopWork.post(cb) (the "mainloop" queue, as postToMainCoro)
    void addOnIdleCallback(const std::function<void()>& cb) { postToMainCoro(cb); }
    // llappviewer.cpp, verbatim
    std::string getSecondLifeTitle() const;
    // llappviewer.h, verbatim: The window display name (gWindowTitle).
    std::string getWindowTitle() const;

    // CF-PORT-NEXT(session): Firestorm shows the out-of-memory alert and quits; here it only logs.
    void outOfMemorySoftQuit();

    // llappviewer.h, verbatim; the session fires it where LLAppViewer::handleLoginComplete() does
    typedef boost::signals2::signal<void (void)> login_completed_signal_t;
    login_completed_signal_t mOnLoginCompleted;
    boost::signals2::connection setOnLoginCompletedCallback( const login_completed_signal_t::slot_type& cb )
    {
        return mOnLoginCompleted.connect(cb);
    }

    // llappviewer.h, verbatim: Disconnect message sent to simulator, no longer safe to send messages to the sim.
    // The session's logout request sets it (LLAppViewer::sendLogoutRequest()) and a new login clears it.
    bool logoutRequestSent() { return mLogoutRequestSent; }
    // llappviewer.h: the viewer is quitting (Firestorm: mQuitRequested, set by requestQuit()). libcrystalfrost: also
    // while the library itself shuts down (LLApp's status).
    bool quitRequested() { return mQuitRequested || LLApp::isQuitting() || LLApp::isExiting(); }
    void setLogoutRequestSent(bool sent) { mLogoutRequestSent = sent; }   // libcrystalfrost

    // llappviewer.h: Request a quit. A kinder, gentler quit. libcrystalfrost: the session logs out (if logged in) and
    // then tells the host to exit (CF_EVENT_QUIT); the host owns the process. The session registers the handler.
    void requestQuit();
    // llappviewer.cpp, verbatim (restored with audio): the master mute is the MuteAudio setting
    void setMasterSystemAudioMute(bool mute);
    bool getMasterSystemAudioMute();
    // llappviewer.h, verbatim: The users asks to quit. Confirm, then requestQuit()
    void userQuit();
    void setRequestQuitHandler(std::function<void()> handler) { mRequestQuit = std::move(handler); }    // libcrystalfrost
    // llappviewer.cpp, verbatim: a "Cancel" in a floater's save-changes question (LLPreviewNotecard,
    // LLScriptEdCore::handleSaveChangesDialog) while quitting
    void abortQuit()
    {
        LL_INFOS() << "abortQuit()" << LL_ENDL;
        mQuitRequested = false;
        mClosingFloaters = false;
    }
    // llappviewer.cpp LLAppViewer::idleShutdown(), its first steps (port/seams/llappviewer.cpp): wait for the floaters
    // requestQuit() closed to close (their save-changes questions answered), then quit
    void idleShutdown();
    // libcrystalfrost: the host was told to exit; a new session (the editor keeps the library loaded) starts over
    void clearQuitRequested() { mQuitRequested = false; }

    // llappviewer.cpp: Firestorm sets gDoDisconnect, shows the "YouHaveBeenLoggedOut" alert with the message and quits
    // to the login screen. The session ends itself instead (CF_EVENT_DISCONNECTED with the message): it registers
    // the handler (client/cf_session.cpp). Called by port/lleventpoll.cpp when the agent region's poll gives up.
    void forceDisconnect(const std::string& msg);
    void setForceDisconnectHandler(std::function<void(const std::string&)> handler) { mForceDisconnect = std::move(handler); } // libcrystalfrost

private:
    std::function<void(const std::string&)> mForceDisconnect;   // libcrystalfrost
    std::function<void()> mRequestQuit;                         // libcrystalfrost
    bool mQuitRequested = false;
    bool mClosingFloaters = false;     // llappviewer.h, verbatim
    bool mShutdownIdle = false;        // libcrystalfrost: idleShutdown() is in gIdleCallbacks
    bool mLogoutRequestSent = false;
    LLAppCoreHttp mAppCoreHttp;
    bool mSecondInstance = false;
};

#endif // LL_LLAPPVIEWER_H
