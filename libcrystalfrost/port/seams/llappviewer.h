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
extern std::string gLastVersionChannel;
extern std::string gWindowTitle;
extern bool gDoDisconnect;
extern bool gShowObjectUpdates;
extern U64MicrosecondsImplicit  gStartTime;
extern U64MicrosecondsImplicit  gFrameTime;               // The timestamp of the most-recently-processed frame
extern F32SecondsImplicit       gFrameTimeSeconds;        // Loses msec precision after ~4.5 hours...
extern F32SecondsImplicit       gFrameIntervalSeconds;    // Elapsed time between current and previous gFrameTimeSeconds
extern F32                      gFrameDTClamped;
extern bool                     gDisconnected;
extern F32                      gFPSClamped;

class LLAppViewer
{
public:
    static LLAppViewer* instance();

    static bool isExiting() { return LLApp::isExiting(); }
    static bool isQuitting() { return LLApp::isQuitting(); }

    LLAppCoreHttp & getAppCoreHttp() { return mAppCoreHttp; }

    bool isSecondInstance() { return mSecondInstance; }

    void postToMainCoro(const LL::WorkQueue::Work& work);
    void addOnIdleCallback(const std::function<void()>& cb) { postToMainCoro(cb); }
    std::string getSecondLifeTitle() const;
    std::string getWindowTitle() const;

    void outOfMemorySoftQuit();

    typedef boost::signals2::signal<void (void)> login_completed_signal_t;
    login_completed_signal_t mOnLoginCompleted;
    boost::signals2::connection setOnLoginCompletedCallback( const login_completed_signal_t::slot_type& cb )
    {
        return mOnLoginCompleted.connect(cb);
    }

    bool logoutRequestSent() { return mLogoutRequestSent; }
    bool quitRequested() { return mQuitRequested || LLApp::isQuitting() || LLApp::isExiting(); }
    void setLogoutRequestSent(bool sent) { mLogoutRequestSent = sent; }

    void requestQuit();
    void setMasterSystemAudioMute(bool mute);
    bool getMasterSystemAudioMute();
    void userQuit();
    void setRequestQuitHandler(std::function<void()> handler) { mRequestQuit = std::move(handler); }
    void abortQuit()
    {
        LL_INFOS() << "abortQuit()" << LL_ENDL;
        mQuitRequested = false;
        mClosingFloaters = false;
    }
    void idleShutdown();
    void clearQuitRequested() { mQuitRequested = false; }

    void forceDisconnect(const std::string& msg);
    void setForceDisconnectHandler(std::function<void(const std::string&)> handler) { mForceDisconnect = std::move(handler); }

private:
    std::function<void(const std::string&)> mForceDisconnect;
    std::function<void()> mRequestQuit;
    bool mQuitRequested = false;
    bool mClosingFloaters = false;
    bool mShutdownIdle = false;
    bool mLogoutRequestSent = false;
    LLAppCoreHttp mAppCoreHttp;
    bool mSecondInstance = false;
};

#endif // LL_LLAPPVIEWER_H
