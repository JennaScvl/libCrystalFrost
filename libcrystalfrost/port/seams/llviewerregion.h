/**
 * libcrystalfrost seam standing in for newview/llviewerregion.h.
 *
 * Firestorm's LLViewerRegion owns a simulator's circuit, capabilities,
 * terrain (LLSurface), parcels, spatial partitions and the object cache.
 * In libcrystalfrost the session (client/cf_session.cpp, cf_region.h) owns the
 * circuit, capabilities and terrain; this seam is the region object the
 * ported object layer talks to: handle, host, region ID, name, origin,
 * width, time dilation, capabilities, simulator features, and Firestorm's
 * whole object cache side (port/llvocache.*): the cache map, the VO-cache
 * partition (octree) culled by the camera, the visible-entry / waiting /
 * active sets, the orphan map, the "created non-cacheable objects" list,
 * cache misses, and the per-frame visibility loop (idleUpdate ->
 * killInvisibleObjects / updateVisibleEntries / createVisibleObjects).
 *
 * Bodies copied from llviewerregion.cpp are marked "verbatim" in
 * seams/llviewerregion.cpp (Firestorm keeps the cache state in
 * LLViewerRegionImpl, so the seam has one too); removed parts are CF-CUT.
 *
 * Session entry points (Firestorm's call sites; client/cf_session.cpp makes them, the teleport and
 * crossing handlers through port/cf_teleport.h):
 *   - creation:  LLWorld::addRegion(handle, host, size_x, size_y) (seams/llworld.h)
 *                creates the region (Firestorm: process_enable_simulator /
 *                LLStartUp / process_teleport_finish / crossed_region); then
 *                setCapability() for each seed-capability result (Firestorm:
 *                LLViewerRegion::setCapability from the seed cap coroutine),
 *                setCapabilitiesReceived(true), setAlive() with the circuit.
 *   - handshake: unpackRegionHandshake() from the RegionHandshake handler
 *                (process_region_handshake), while the message is current;
 *                it stores the CacheID and loads the cache from disk. The
 *                RegionHandshakeReply the session sends must carry
 *                getRegionHandshakeReplyFlags().
 *   - per frame: LLWorld::updateRegions() (drives idleUpdate()),
 *                LLWorld::requestCacheMisses(), and the VO-cache cull in
 *                LLPipeline::updateCull() (seams/pipeline.h).
 *   - teleport:  process_teleport_finish / process_crossed_region add the region (cf::teleport::addRegion)
 *                and hand it its seed (cf::teleport::setSeedCapability).
 *   - removal:   LLWorld::removeRegion(host); deleting the region saves its
 *                object cache (~LLViewerRegion -> saveObjectCache()).
 *
 * This library is derived from the Firestorm viewer and is licensed under
 * the GNU Lesser General Public License, version 2.1.
 */
#ifndef LL_LLVIEWERREGION_H
#define LL_LLVIEWERREGION_H

#include "llregionflags.h"
#include "llavatarappearancedefines.h"   // mMaxBakes / mMaxTEs defaults
#include <list>
#include <map>
#include <set>
#include <string>
#include <string_view>
#include <vector>

#include "llframetimer.h"
#include "llhost.h"
#include "llpointer.h"
#include "llsd.h"
#include "lluuid.h"
#include "v3dmath.h"
#include "v3math.h"

#include <boost/signals2.hpp>

#include "llcorehttputil.h"

class LLDataPackerBinaryBuffer;
class LLDrawable;
class LLViewerObject;
class LLVOCacheEntry;
class LLGLTFOverrideCacheEntry;
class LLVOCachePartition;
class LLSpatialPartition;
class LLViewerRegionImpl;
class LLReflectionMap;
class LLSurface;
class LLViewerParcelOverlay;
class LLBBox;
class LLViewerTexture;
class LLViewerOctreeGroup;

// llviewerregion.h, verbatim
const U32   MAX_OBJECT_CACHE_ENTRIES = 50000;

// Region handshake flags
const U32 REGION_HANDSHAKE_SUPPORTS_SELF_APPEARANCE = 1U << 2;

class LLViewerRegion
{
public:
    //MUST MATCH THE ORDER OF DECLARATION IN CONSTRUCTOR
    typedef enum
    {
        PARTITION_HUD=0,
        PARTITION_TERRAIN,
        PARTITION_VOIDWATER,
        PARTITION_WATER,
        PARTITION_TREE,
        PARTITION_PARTICLE,
        PARTITION_GRASS,
        PARTITION_VOLUME,
        PARTITION_BRIDGE,
        PARTITION_AVATAR,
        PARTITION_CONTROL_AV, // Animesh
        PARTITION_HUD_PARTICLE,
        PARTITION_VO_CACHE,
        PARTITION_NONE,
        NUM_PARTITIONS
    } eObjectPartitions;

    LLViewerRegion(const U64 &handle,
                   const LLHost &host,
                   const U32 surface_grid_width,
                   const U32 patch_grid_width,
                   const F32 region_width_meters);
    ~LLViewerRegion();

    // Call this after you have the region name and handle.
    void loadObjectCache();
    void saveObjectCache();

    void sendReliableMessage(); // Send the current message to this region's simulator

    void setOriginGlobal(const LLVector3d &origin);
    void setTimeDilation(F32 time_dilation);
    F32  getTimeDilation() const                { return mTimeDilation; }

    const LLVector3d &getOriginGlobal() const;
    LLVector3 getOriginAgent() const;

    void setName(const std::string& name)       { mName = name; }
    const std::string& getName() const          { return mName; }

    //check if the viewer camera is static
    static bool isViewerCameraStatic();
    static void calcNewObjectCreationThrottle();

    void setCacheID(const LLUUID& id);

    F32 getWidth() const                        { return mWidth; }

    // llviewerregion.h, verbatim. libcrystalfrost: the land surface is a stand-in holding the mini map's region image
    // (seams/llsurface.h); the parcel overlay is the ownership grid from ParcelOverlay (llviewerparceloverlay).
    LLSurface &getLand() const;
// [SL:KB] - Patch: World-MinimapOverlay | Checked: 2012-06-20 (Catznip-3.3)
    typedef std::vector<LLPointer<LLViewerTexture> > tex_matrix_t;
    const tex_matrix_t& getWorldMapTiles() const;
// [/SL:KB]
    LLViewerParcelOverlay *getParcelOverlay() const
            { return mParcelOverlay; }
    void renderPropertyLinesOnMinimap(F32 scale_pixels_per_meter, const F32* parcel_outline_color);
    LLViewerParcelOverlay   *mParcelOverlay = nullptr;     // llviewerregion.h: public
    bool objectsCrossParcel(const std::vector<LLBBox>& boxes) const;  // llviewerregion.h, verbatim (the build floater)

    // regions are expensive to release, this function gradually releases cache from memory
    static void idleCleanup(F32 max_update_time);
    static void processRegionInfo(LLMessageSystem* msg, void**);   // llviewerregion.cpp, verbatim but the floaters

    void idleUpdate(F32 max_update_time);
    void lightIdleUpdate();
    bool addVisibleGroup(LLViewerOctreeGroup* group);
    void addVisibleChildCacheEntry(LLVOCacheEntry* parent, LLVOCacheEntry* child);
    void addActiveCacheEntry(LLVOCacheEntry* entry);
    void removeActiveCacheEntry(LLVOCacheEntry* entry, LLDrawable* drawablep);
    void killCacheEntry(U32 local_id); //physically delete the cache entry

    bool isAlive() const                        { return mAlive; }
    void setAlive(bool alive)                   { mAlive = alive; }  // libcrystalfrost: circuit state from the session

    // Capabilities (the session sets them from the seed capability response).
    void setCapability(const std::string& name, const std::string& url);
    std::string getCapability(std::string_view name) const;
    bool isCapabilityAvailable(std::string_view name) const;   // verbatim (the inventory step: AISAPI::isAvailable)

    // llviewerregion.h / .cpp, verbatim (the inventory step: LLAgent::requestPostCapability)
    typedef LLCoreHttpUtil::HttpCoroutineAdapter::completionCallback_t httpCallback_t;
    bool requestPostCapability(const std::string &capName,
                               LLSD               &postData,
                               httpCallback_t     cbSuccess = nullptr,
                               httpCallback_t     cbFailure = nullptr);
    // Firestorm keeps the ViewerAsset cap in mViewerAssetUrl (setCapability); here it is looked up.
    std::string getViewerAssetUrl() const { return getCapability("ViewerAsset"); }
    // Firestorm sets CAPABILITIES_STATE_RECEIVED when the seed capability response is processed
    // (LLViewerRegionImpl::buildCapabilityNames); the session calls setCapabilitiesReceived() there.
    // setCapabilitiesReceived() fires the single-shot signal LLViewerAssetStorage waits on (verbatim).
    typedef boost::signals2::signal<void(const LLUUID& region_id, LLViewerRegion* regionp)> caps_received_signal_t;
    bool capabilitiesReceived() const           { return mCapabilitiesReceived; }
    void setCapabilitiesReceived(bool received);
    boost::signals2::connection setCapabilitiesReceivedCallback(const caps_received_signal_t::slot_type& cb);   // verbatim

    const LLHost&   getHost() const;
    const U64       &getHandle() const          { return mHandle; }

    void setRegionID(const LLUUID& region_id)   { mRegionID = region_id; }
    const LLUUID& getRegionID() const;

    bool pointInRegionGlobal(const LLVector3d &point_global) const;
    LLVector3   getPosRegionFromGlobal(const LLVector3d &point_global) const;
    LLVector3   getPosRegionFromAgent(const LLVector3 &agent_pos) const;
    LLVector3   getPosAgentFromRegion(const LLVector3 &region_pos) const;
    LLVector3d  getPosGlobalFromRegion(const LLVector3 &offset) const;

    // llviewerregion.cpp setSimulatorFeatures(): stores the features; the OpenSim tail (god names, STUN servers, max
    // bakes/TEs, MinSimHeight) verbatim in seams/llviewerregion.cpp. CF-CUT(MISC): the settings flips posted to the
    // main coroutine (the session applies the features itself).
    void setSimulatorFeatures(const LLSD& info);
    void getSimulatorFeatures(LLSD& info) const;

    // llviewerregion.h, verbatim: the avatar step reads simulator features (hover height, bakes on mesh)
    // and the central bake version (RegionHandshake RegionProtocols bit 0).
    // The session's SimulatorFeatures coroutine calls setSimulatorFeaturesReceived(true) after
    // setSimulatorFeatures(), as Firestorm's does.
    void setSimulatorFeaturesReceived(bool);
    bool simulatorFeaturesReceived() const;
    // llviewerregion.cpp, verbatim: the simulator features say the region's voice server is WebRTC
    bool isRegionWebRTCEnabled()
    {
        if (simulatorFeaturesReceived() && mSimulatorFeatures.has("VoiceServerType"))
        {
            return mSimulatorFeatures["VoiceServerType"].asString() == "webrtc";
        }
        return false;
    }
    boost::signals2::connection setSimulatorFeaturesReceivedCallback(const caps_received_signal_t::slot_type& cb);
    bool bakesOnMeshEnabled() const;
    // llviewerregion.cpp, verbatim (the File menu's Upload > Model)
    bool meshUploadEnabled() const
    {
        return (mSimulatorFeatures.has("MeshUploadEnabled") &&
            mSimulatorFeatures["MeshUploadEnabled"].asBoolean());
    }
    bool avatarHoverHeightEnabled() const;
    U8 getCentralBakeVersion() { return mCentralBakeVersion; }

    // CF-PORT-NEXT(session): Firestorm gets these from LLSurface neighbor links
    // (LLSurface::connectNeighbor on EnableSimulator / region add).
    void getNeighboringRegions( std::vector<LLViewerRegion*>& uniqueRegions );

    typedef enum
    {
        CACHE_MISS_TYPE_TOTAL = 0,  // total cache miss - object not in cache
        CACHE_MISS_TYPE_CRC,        // object in cache, but CRC doesn't match
        CACHE_MISS_TYPE_NONE        // not a miss:  cache hit
    } eCacheMissType;

    typedef enum
    {
        CACHE_UPDATE_DUPE = 0,
        CACHE_UPDATE_CHANGED,
        CACHE_UPDATE_ADDED,
        CACHE_UPDATE_REPLACED
    } eCacheUpdateResult;

    // handle a full update message
    eCacheUpdateResult cacheFullUpdate(LLDataPackerBinaryBuffer &dp, U32 flags);
    eCacheUpdateResult cacheFullUpdate(LLViewerObject* objectp, LLDataPackerBinaryBuffer &dp, U32 flags);

    void cacheFullUpdateGLTFOverride(const LLGLTFOverrideCacheEntry &override_data);

    // llviewerregion.h, verbatim (LLMaterialMgr's throttle and batch size; LLGLTFMaterialList's cached overrides)
    bool materialsCapThrottled() const { return !mMaterialsCapThrottleTimer.hasExpired(); }
    void resetMaterialsCapThrottle();

    U32 getMaxMaterialsPerTransaction() const;

    void applyCacheMiscExtras(LLViewerObject* obj);

    LLVOCacheEntry* getCacheEntryForOctree(U32 local_id);
    LLVOCacheEntry* getCacheEntry(U32 local_id, bool valid = true);
    bool probeCache(U32 local_id, U32 crc, U32 flags, U8 &cache_miss_type);
    U64 getRegionCacheHitCount() { return mRegionCacheHitCount; }
    U64 getRegionCacheMissCount() { return mRegionCacheMissCount; }
    void requestCacheMisses();
    void addCacheMissFull(const U32 local_id);
    //update object cache if the object receives a full-update or terse update
    LLViewerObject* updateCacheEntry(U32 local_id, LLViewerObject* objectp);
    void findOrphans(U32 parent_id);
    void clearCachedVisibleObjects();
    void dumpCache();
    void clearVOCacheFromMemory();
    // Firestorm's handler body, cache part only (see seams/llviewerregion.cpp). The session calls it from the
    // RegionHandshake handler while the message is current.
    void unpackRegionHandshake();

    // llviewerregion.h, verbatim: the region's owner and whether the agent manages its estate (RegionHandshake)
    void setOwner(const LLUUID& owner_id) { mOwnerID = owner_id; }
    const LLUUID& getOwner() const { return mOwnerID; }
    void setIsEstateManager(bool b) { mIsEstateManager = b; }
    bool isEstateManager() const { return mIsEstateManager; }
    // llviewerregion.h, verbatim
    void setRegionFlags(U64 flags);
    // llviewerregion.h, verbatim (inline; port/llvoicewebrtc.cpp sets REGION_FLAGS_ALLOW_VOICE from ParcelVoiceInfo)
    void setRegionFlag(U64 flag, bool on)
    {
        if (on)
        {
            mRegionFlags |= flag;
        }
        else
        {
            mRegionFlags &= ~flag;
        }
    }
    U64 getRegionFlags() const                  { return mRegionFlags; }
    bool getRegionFlag(U64 flag) const          { return (mRegionFlags & flag) != 0; }
    bool getBlockFly() const                    { return ((mRegionFlags & REGION_FLAGS_BLOCK_FLY) !=0); }
    bool isPrelude() const                      { return is_prelude( mRegionFlags ); }   // llviewerregion.h, verbatim
    // llviewerregion.h/.cpp, verbatim (restored with the status bar)
    bool getAllowDamage() const                 { return ((mRegionFlags & REGION_FLAGS_ALLOW_DAMAGE) !=0); }
    bool getRestrictPushObject() const          { return ((mRegionFlags & REGION_FLAGS_RESTRICT_PUSHOBJECT) != 0); }
    bool isVoiceEnabled() const                 { return getRegionFlag(REGION_FLAGS_ALLOW_VOICE); }
    bool dynamicPathfindingEnabled() const
    {
        return ( mSimulatorFeatures.has("DynamicPathfindingEnabled") &&
                 mSimulatorFeatures["DynamicPathfindingEnabled"].asBoolean());
    }
    void setSimAccess(U8 sim_access)            { mSimAccess = sim_access; }
    U8 getSimAccess() const                     { return mSimAccess; }
    // llviewerregion.h, verbatim (the build floater's remaining land capacity). CF-PORT-NEXT(STATS): Firestorm's
    // process_sim_stats() sets it from SimStats' ObjectCapacity; SimStats isn't handled here, so it stays at the
    // constructor's default (llviewerregion.cpp: mMaxTasks(DEFAULT_MAX_REGION_WIDE_PRIM_COUNT)).
    U32 getMaxTasks() const { return mMaxTasks; }
    void setMaxTasks(U32 max_tasks) { mMaxTasks = max_tasks; }
    U32 mMaxTasks = 15000;  // llviewerregion.h: private; llviewerregion.cpp: DEFAULT_MAX_REGION_WIDE_PRIM_COUNT = 15000
    const std::string getSimAccessString() const;
    static std::string regionFlagsToString(U64 flags);  // llviewerregion.h, verbatim (the world map's tooltips)
    static std::string accessToString(U8 sim_access);   // llviewerregion.h, verbatim
    static std::string accessToShortString(U8 sim_access);  // llviewerregion.h, verbatim
    static std::string getAccessIcon(U8 sim_access);    // llviewerregion.h, verbatim
    // <FS:humbletim/> FIRE-33613: OpenSimExtras' MinSimHeight (llviewerregion.h, verbatim)
    F32 getMinSimHeight() const                 { return mMinSimHeight; }
    // llviewerregion.h, verbatim (OpenSim)
    S32 getRegionMaxBakes() const                       { return mMaxBakes; } // <FS:Beq/> FS BOM for OS max bakes restriction
    S32 getRegionMaxTEs() const                         { return mMaxTEs; } // <FS:Beq/> FS BOM for OS max TEs restriction
#ifdef OPENSIM
    bool meshRezEnabled() const;
    const std::set<std::string, std::less<>>& getGods() const { return mGodNames; }
    const std::vector<std::string> getStunServers() const { return mStunServers; }
#endif // OPENSIM
    bool canManageEstate() const;
    // llviewerregion.h, verbatim
    void setWaterHeight(F32 water_level)        { mWaterHeight = water_level; }
    F32 getWaterHeight() const                  { return mWaterHeight; }
    LLUUID  mOwnerID;
    bool    mIsEstateManager = false;
    U64     mRegionFlags = REGION_FLAGS_DEFAULT;
    U8      mSimAccess = SIM_ACCESS_MIN;     // llviewerregion.cpp: mSimAccess( SIM_ACCESS_MIN )
    F32     mWaterHeight = DEFAULT_WATER_HEIGHT;    // libcrystalfrost: LLSurface's default until the handshake     // llviewerregion.cpp: mRegionFlags( REGION_FLAGS_DEFAULT )
    // libcrystalfrost: the RegionHandshakeReply "Flags" Firestorm's unpackRegionHandshake() sends
    // (REGION_HANDSHAKE_SUPPORTS_SELF_APPEARANCE, bit 0 = send all cacheable objects when VO-cache
    // culling is on, bit 1 = cache file empty, skip cache probes). Valid after unpackRegionHandshake().
    // Session::Impl::sendRegionHandshakeReply() sends them.
    U32 getRegionHandshakeReplyFlags() const;

    U32 getNumOfVisibleGroups() const;
    U32 getNumOfActiveCachedObjects() const;
    LLSpatialPartition* getSpatialPartition(U32 type);     // verbatim: the render spatial partitions (batched geometry)
    LLVOCachePartition* getVOCachePartition();

    void removeFromCreatedList(U32 local_id);
    void addToCreatedList(U32 local_id);

    bool isPaused() const {return mPaused;}
    S32  getLastUpdate() const {return mLastUpdate;}

    static bool isNewObjectCreationThrottleDisabled() {return sNewObjectCreationThrottle < 0;}

private:
    void addToVOCacheTree(LLVOCacheEntry* entry);
    LLViewerObject* addNewObject(LLVOCacheEntry* entry);
    void killObject(LLVOCacheEntry* entry, std::vector<LLDrawable*>& delete_list); //adds entry into list if it is safe to move into cache
    void removeFromVOCacheTree(LLVOCacheEntry* entry);
    void killCacheEntry(LLVOCacheEntry* entry, bool for_rendering = false); //physically delete the cache entry
    void killInvisibleObjects(F32 max_time);
    void createVisibleObjects(F32 max_time);
    void updateVisibleEntries(F32 max_time); //update visible entries

    void addCacheMiss(U32 id, LLViewerRegion::eCacheMissType miss_type);
    void decodeBoundingInfo(LLVOCacheEntry* entry);
    bool isNonCacheableObjectCreated(U32 local_id);

public:
    void reInitPartitions();    // <FS:CR> FIRE-11593: Opensim "4096 Bug" Fix by Latif Khalifa

protected:
    void initPartitions();  // <FS:CR> FIRE-11593: Opensim "4096 Bug" Fix by Latif Khalifa

public:
    // llviewerregion.h, verbatim: static geometry's model matrix (a translation to the region's agent-space origin;
    // spatial groups' vertices are region-local).
    void updateRenderMatrix();
    LLMatrix4 mRenderMatrix;

    // llviewerregion.h, verbatim: the region's terrain / water reflection probes (one per 32m), placed by
    // updateReflectionProbes() (LLSurface::idleUpdate() calls it; the session here, see cf_session.cpp)
    void updateReflectionProbes(bool full_update);
    std::vector<LLPointer<LLReflectionMap> > mReflectionMaps;

    static bool sVOCacheCullingEnabled; //vo cache culling enabled or not.
    static S32  sLastCameraUpdated;

    struct CompareRegionByLastUpdate
    {
        bool operator()(const LLViewerRegion* const& lhs, const LLViewerRegion* const& rhs) const
        {
            S32 lpa = lhs->getLastUpdate();
            S32 rpa = rhs->getLastUpdate();

            //small mLastUpdate first
            if(lpa < rpa)
            {
                return true;
            }
            else if(lpa > rpa)
            {
                return false;
            }
            else
            {
                return lhs < rhs;
            }
        }
    };
    typedef std::set<LLViewerRegion*, CompareRegionByLastUpdate> region_priority_list_t;

private:
    static S32  sNewObjectCreationThrottle;
    LLViewerRegionImpl * mImpl;
// [SL:KB] - Patch: World-MinimapOverlay | Checked: 2012-06-20 (Catznip-3.3)
    mutable tex_matrix_t mWorldMapTiles;
// [/SL:KB]
    LLFrameTimer         mRegionTimer;

    U64         mHandle;
    LLHost      mHost;
    LLUUID      mRegionID;
    std::string mName;
    F32         mWidth;
    LLVector3d  mOriginGlobal;
    F32         mTimeDilation;  // time dilation of physics simulation on simulator
    S32         mLastUpdate; //last time called idleUpdate()
    bool        mAlive;
    bool        mCapabilitiesReceived = false;

    LLVOCacheEntry* mLastVisitedEntry;
    U32             mInvisibilityCheckHistory;

    // Maps local ids to cache entries.
    // Regions can have order 10,000 objects, so assume
    // a structure of size 2^14 = 16,000
    bool                                    mCacheLoaded;
    bool                                    mCacheDirty;
    bool    mDead;  //if true, this region is in the process of deleting.
    bool    mPaused; //pause processing the objects in the region

    typedef std::map<U32, std::vector<U32> > orphan_list_t;
    orphan_list_t mOrphanMap;

    std::map<std::string, std::string, std::less<>> mCapabilities;
    LLSD        mSimulatorFeatures;
    // llviewerregion.h, verbatim (OpenSim)
    F32         mMinSimHeight = 0.f;
    S32         mMaxBakes = LLAvatarAppearanceDefines::EBakedTextureIndex::BAKED_NUM_INDICES;
    S32         mMaxTEs = LLAvatarAppearanceDefines::ETextureIndex::TEX_NUM_INDICES;
#ifdef OPENSIM
    std::set<std::string, std::less<>> mGodNames;
    std::vector<std::string> mStunServers;
#endif // OPENSIM
    bool        mSimulatorFeaturesReceived = false;
    LLFrameTimer mMaterialsCapThrottleTimer;    // llviewerregion.h, verbatim
    caps_received_signal_t mSimulatorFeaturesReceivedSignal;
    caps_received_signal_t mCapabilitiesReceivedSignal;
    U8          mCentralBakeVersion = 0;    // llviewerregion.cpp: mCentralBakeVersion(0)

    class CacheMissItem
    {
    public:
        CacheMissItem(U32 id, LLViewerRegion::eCacheMissType miss_type) : mID(id), mType(miss_type) {}

        U32                            mID;     //local object id
        LLViewerRegion::eCacheMissType mType;   // cache miss type

        typedef std::list<CacheMissItem> cache_miss_list_t;
    };
    CacheMissItem::cache_miss_list_t   mCacheMissList;
    U64 mRegionCacheHitCount;
    U64 mRegionCacheMissCount;

    typedef std::map<U32, LLPointer<LLVOCacheEntry> >      vocache_entry_map_t;
    static vocache_entry_map_t sRegionCacheCleanup;
};

#endif // LL_LLVIEWERREGION_H
