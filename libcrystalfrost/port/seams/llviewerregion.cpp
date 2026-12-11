/**
 * libcrystalfrost seam standing in for newview/llviewerregion.cpp
 * (see seams/llviewerregion.h).
 *
 * Function bodies under "verbatim" are copied from Firestorm's
 * llviewerregion.cpp unchanged except for marked FS-CUTs; the object cache
 * side (llviewerregion.cpp 832-893, 1163-1355, 1410-2035, 2755-3253,
 * 3957-3964) is copied whole.
 *
 * $LicenseInfo:firstyear=2000&license=viewerlgpl$
 * Second Life Viewer Source Code
 * Copyright (C) 2010, Linden Research, Inc.
 *
 * This library is free software; you can redistribute it and/or
 * modify it under the terms of the GNU Lesser General Public
 * License as published by the Free Software Foundation;
 * version 2.1 of the License only.
 *
 * This library is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the GNU
 * Lesser General Public License for more details.
 *
 * You should have received a copy of the GNU Lesser General Public
 * License along with this library; if not, write to the Free Software
 * Foundation, Inc., 51 Franklin Street, Fifth Floor, Boston, MA  02110-1301  USA
 *
 * Linden Research, Inc., 945 Battery Street, San Francisco, CA  94111  USA
 * $/LicenseInfo$
 */
#include "llviewerprecompiledheaders.h"

#include "llviewerregion.h"
#include "llreflectionmap.h"
#include "llreflectionmapmanager.h"
#include "pipeline.h"
#include "llregioninfomodel.h"
#include "lltrans.h"

#include "llregionflags.h"
#include "llregionhandle.h"
#include "message.h"

#include "llagent.h"
#include "llagentcamera.h"
#include "llappcorehttp.h"      // libcrystalfrost: cf::http (client/cf_http.h)
#include "llappviewer.h"
#include "lldrawable.h"
#include "llviewercamera.h"
#include "llviewercontrol.h"
#include "llviewerdisplay.h"
#include "llviewerobjectlist.h"
#include "llvoavatarself.h"
#include "llvocache.h"
#include "llworld.h"
#include "llviewerpartsim.h"
#include "llvieweroctree.h"
#include "llspatialpartition.h"
#include "llsurface.h"
#include "llviewerparcelmgr.h"
#include "llviewerparceloverlay.h"
#include "llviewertexture.h"
#include "lfsimfeaturehandler.h"
#include "llviewernetwork.h"
#include "llcommandhandler.h"    // LLRegionHandler
#include "llurldispatcher.h"
#include <boost/regex.hpp>
// CF-CUT(STATS): #include "llviewerstatsrecorder.h"

bool LLViewerRegion::sVOCacheCullingEnabled = false;
S32  LLViewerRegion::sLastCameraUpdated = 0;
S32  LLViewerRegion::sNewObjectCreationThrottle = -1;
LLViewerRegion::vocache_entry_map_t LLViewerRegion::sRegionCacheCleanup;

// llviewerregion.cpp, verbatim
// support for secondlife:///app/region/{REGION} SLapps
// N.B. this is defined to work exactly like the classic secondlife://{REGION}
// However, the later syntax cannot support spaces in the region name because
// spaces (and %20 chars) are illegal in the hostname of an http URL. Some
// browsers let you get away with this, but some do not (such as Qt's Webkit).
// Hence we introduced the newer secondlife:///app/region alternative.
class LLRegionHandler : public LLCommandHandler
{
public:
    // requests will be throttled from a non-trusted browser
    LLRegionHandler() : LLCommandHandler("region", UNTRUSTED_THROTTLE) {}

    bool handle(const LLSD& params, const LLSD& query_map, const std::string& grid, LLMediaCtrl* web)
    {
        // make sure that we at least have a region name
        auto num_params = params.size();
        if (num_params < 1)
        {
            return false;
        }

        // build a secondlife://{PLACE} SLurl from this SLapp
        std::string url = "secondlife://";
        if (!grid.empty())
        {
            url += grid + "/secondlife/";
        }
        boost::regex name_rx("[A-Za-z0-9()_%]+");
        boost::regex coord_rx("[0-9]+");
        for (size_t i = 0; i < num_params; i++)
        {
            if (i > 0)
            {
                url += "/";
            }
            if (!boost::regex_match(params[i].asString(), i > 0 ? coord_rx : name_rx))
            {
                return false;
            }

            url += params[i].asString();
        }

        // Process the SLapp as if it was a secondlife://{PLACE} SLurl
        LLURLDispatcher::dispatch(url, LLCommandHandler::NAV_TYPE_CLICKED, web, true);
        return true;
    }

};
LLRegionHandler gRegionHandler;

// llviewerregion.cpp LLViewerRegionImpl: the object cache members only.
// CF-CUT(MISC): mLandp, mCenterGlobal, mOwnerID, mLastNetUpdate, mCompositionp (terrain/parcels/stats are the
//               session's); mCapabilities, mSecondCapabilitiesTracker, mEventPoll, mSeedCap*, mHttpResponderID
//               (capabilities and the event queue are the session's; the seam keeps them on LLViewerRegion);
//               mHost, mOriginGlobal, mRegionID stay on LLViewerRegion as the step-1 seam has them.
class LLViewerRegionImpl
{
public:
    LLViewerRegionImpl(LLViewerRegion * region, LLHost const & host):
        mLastCameraUpdate(0),
        mLastCameraOrigin(),
        mVOCachePartition(NULL)
    {}

    LLVOCacheEntry::vocache_entry_map_t   mCacheMap; //all cached entries
    LLVOCacheEntry::vocache_entry_set_t   mActiveSet; //all active entries;
    LLVOCacheEntry::vocache_entry_set_t   mWaitingSet; //entries waiting for LLDrawable to be generated.
    std::set< LLPointer<LLViewerOctreeGroup> >      mVisibleGroups; //visible groupa
    LLVOCachePartition*                   mVOCachePartition;
    LLVOCacheEntry::vocache_entry_set_t   mVisibleEntries; //must-be-created visible entries wait for objects creation.
    LLVOCacheEntry::vocache_entry_priority_list_t mWaitingList; //transient list storing sorted visible entries waiting for object creation.
    std::set<U32>                          mNonCacheableCreatedList; //list of local ids of all non-cacheable objects
    LLVOCacheEntry::vocache_gltf_overrides_map_t mGLTFOverridesLLSD; // for materials

    // time?
    // LRU info?

    // Cache ID is unique per-region, across renames, moving locations,
    // etc.
    LLUUID mCacheID;

    //spatial partitions for objects in this region
    std::vector<LLViewerOctreePartition*> mObjectPartition;

    LLVector3   mLastCameraOrigin;
    U32         mLastCameraUpdate;

    LLSurface*  mLandp = NULL;      // libcrystalfrost: the stand-in (seams/llsurface.h)
};

LLViewerRegion::LLViewerRegion(const U64 &handle,
                   const LLHost &host,
                   const U32 grids_per_region_edge,
                   const U32 grids_per_patch_edge,
                   const F32 region_width_meters)
:   mImpl(new LLViewerRegionImpl(this, host)),
    mHandle(handle),
    mHost(host),
    mRegionID(),
    mName(),
    mWidth(region_width_meters),
    mOriginGlobal(from_region_handle(handle)),
    mTimeDilation(1.0f),
    mLastUpdate(0),     // libcrystalfrost: Firestorm leaves it uninitialized until the first idleUpdate()
    mAlive(false),
    mLastVisitedEntry(NULL),
    mInvisibilityCheckHistory(-1),
    mCacheLoaded(false),
    mCacheDirty(false),
    mDead(false),
    mPaused(false),
    mRegionCacheHitCount(0),
    mRegionCacheMissCount(0)
{
    updateRenderMatrix();   // verbatim (after mOriginGlobal is set)

    mImpl->mLandp = new LLSurface('l', NULL);

    // CF-CUT(MISC): the composition layer (LLVLComposition; terrain is the session's)

    // Create the surfaces
    mImpl->mLandp->setRegion(this);
    mImpl->mLandp->create(grids_per_region_edge,
                    grids_per_patch_edge,
                    mOriginGlobal,
                    mWidth);

// <FS:CR> Aurora Sim
    //mParcelOverlay = new LLViewerParcelOverlay(this, region_width_meters);
    mParcelOverlay = new LLViewerParcelOverlay(this, mWidth);
    LLViewerParcelMgr::getInstance()->init(mWidth);
// </FS:CR> Aurora Sim

    // CF-CUT(MISC): the event poll (the event queue is the session's); initStats() (network stats).
// <FS:CR> FIRE-11593: Opensim "4096 Bug" Fix by Latif Khalifa
    initPartitions();
}

void LLViewerRegion::initPartitions()
{
// </FS:CR>

    //create object partitions
    //MUST MATCH declaration of eObjectPartitions
    // libcrystalfrost: the partitions that hold volumes (HUD, volume, bridge, avatar, animesh) batch geometry as in
    // Firestorm. CF-CUT(GL): terrain, water, trees, particles and grass are the renderer's own; their slots stay
    // NULL so PARTITION_VO_CACHE keeps its index.
    mImpl->mObjectPartition.push_back(new LLHUDPartition(this));  //PARTITION_HUD (batched geometry)
    mImpl->mObjectPartition.push_back(NULL);        //PARTITION_TERRAIN       CF-CUT(GL): new LLTerrainPartition(this)
    mImpl->mObjectPartition.push_back(NULL);        //PARTITION_VOIDWATER     CF-CUT(GL): new LLVoidWaterPartition(this)
    mImpl->mObjectPartition.push_back(NULL);        //PARTITION_WATER         CF-CUT(GL): new LLWaterPartition(this)
    mImpl->mObjectPartition.push_back(NULL);        //PARTITION_TREE          CF-CUT(GL): new LLTreePartition(this)
    mImpl->mObjectPartition.push_back(NULL);        //PARTITION_PARTICLE      CF-CUT(GL): new LLParticlePartition(this)
    mImpl->mObjectPartition.push_back(NULL);        //PARTITION_GRASS         CF-CUT(GL): new LLGrassPartition(this)
    mImpl->mObjectPartition.push_back(new LLVolumePartition(this));  //PARTITION_VOLUME (batched geometry)
    mImpl->mObjectPartition.push_back(new LLBridgePartition(this));  //PARTITION_BRIDGE (batched geometry)
    mImpl->mObjectPartition.push_back(new LLAvatarPartition(this));  //PARTITION_AVATAR (batched geometry)
    mImpl->mObjectPartition.push_back(new LLControlAVPartition(this));  //PARTITION_CONTROL_AV (batched geometry)
    mImpl->mObjectPartition.push_back(NULL);        //PARTITION_HUD_PARTICLE  CF-CUT(GL): new LLHUDParticlePartition(this)
    mImpl->mObjectPartition.push_back(new LLVOCachePartition(this)); //PARTITION_VO_CACHE
    mImpl->mObjectPartition.push_back(NULL);                    //PARTITION_NONE
    mImpl->mVOCachePartition = getVOCachePartition();

    // CF-CUT(STATS): setCapabilitiesReceivedCallback(boost::bind(&LLAvatarRenderInfoAccountant::scanNewRegion, _1));
}

// verbatim
// <FS:CR> FIRE-11593: Opensim "4096 Bug" Fix by Latif Khalifa
void LLViewerRegion::reInitPartitions()
{
    std::for_each(mImpl->mObjectPartition.begin(), mImpl->mObjectPartition.end(), DeletePointer());
    mImpl->mObjectPartition.clear();
    initPartitions();
}
// </FS:CR>

LLViewerRegion::~LLViewerRegion()
{
    LL_PROFILE_ZONE_SCOPED;
    mDead = true;
    mImpl->mActiveSet.clear();
    mImpl->mVisibleEntries.clear();
    mImpl->mVisibleGroups.clear();
    mImpl->mWaitingSet.clear();

    // CF-CUT(MISC): gVLManager.cleanupData(this); disconnectAllNeighbors(); (terrain is the session's)
    LLViewerPartSim::getInstance()->cleanupRegion(this);

    {
        // CF-CUT(STATS): LL_RECORD_BLOCK_TIME(FTM_CLEANUP_REGION_OBJECTS);
        gObjectList.killObjects(this);
    }

    // CF-CUT(MISC): delete mImpl->mCompositionp, mImpl->mEventPoll
    delete mParcelOverlay;
    delete mImpl->mLandp;
    std::for_each(mImpl->mObjectPartition.begin(), mImpl->mObjectPartition.end(), DeletePointer());

    {
        // CF-CUT(STATS): LL_RECORD_BLOCK_TIME(FTM_SAVE_REGION_CACHE);
        saveObjectCache();
    }

    delete mImpl;
    mImpl = NULL;

// [SL:KB] - Patch: World-MinimapOverlay | Checked: 2012-07-26 (Catznip-3.3)
    for (tex_matrix_t::iterator i = mWorldMapTiles.begin(), iend = mWorldMapTiles.end(); i != iend; ++i)
        (*i)->setBoostLevel(LLViewerTexture::BOOST_NONE);
// [/SL:KB]

    // CF-CUT(UI): mWorldMapTiles boost reset (World-MinimapOverlay)
}

void LLViewerRegion::loadObjectCache()
{
    LL_PROFILE_ZONE_SCOPED_CATEGORY_NETWORK;
    if (mCacheLoaded)
    {
        return;
    }

    // Presume success.  If it fails, we don't want to try again.
    mCacheLoaded = true;

    if(LLVOCache::instanceExists())
    {
        LLVOCache & vocache = LLVOCache::instance();
        // Without this a "corrupted" vocache persists until a cache clear or other rewrite. Mark as dirty hereif read fails to force a rewrite.
        mCacheDirty = !vocache.readFromCache(mHandle, mImpl->mCacheID, mImpl->mCacheMap);
        vocache.readGenericExtrasFromCache(mHandle, mImpl->mCacheID, mImpl->mGLTFOverridesLLSD, mImpl->mCacheMap);

        if (mImpl->mCacheMap.empty())
        {
            mCacheDirty = true;
        }
    }
}


void LLViewerRegion::saveObjectCache()
{
    if (!mCacheLoaded)
    {
        return;
    }

    if (mImpl->mCacheMap.empty())
    {
        return;
    }

    if(LLVOCache::instanceExists())
    {
        const F32 start_time_threshold = 600.0f; //seconds
        bool removal_enabled = sVOCacheCullingEnabled && (mRegionTimer.getElapsedTimeF32() > start_time_threshold); //allow to remove invalid objects from object cache file.

        LLVOCache & instance = LLVOCache::instance();

        instance.writeToCache(mHandle, mImpl->mCacheID, mImpl->mCacheMap, mCacheDirty, removal_enabled);
        instance.writeGenericExtrasToCache(mHandle, mImpl->mCacheID, mImpl->mGLTFOverridesLLSD, mCacheDirty, removal_enabled);
        mCacheDirty = false;
    }

    if (LLAppViewer::instance()->isQuitting())
    {
        mImpl->mCacheMap.clear();
    }
    else
    {
        // Map of LLVOCacheEntry takes time to release, store map for cleanup on idle
        sRegionCacheCleanup.insert(mImpl->mCacheMap.begin(), mImpl->mCacheMap.end());
        mImpl->mCacheMap.clear();
        // TODO - probably need to do the same for overrides cache
    }
}

// verbatim
void LLViewerRegion::sendReliableMessage()
{
    gMessageSystem->sendReliable(mHost);
}

void LLViewerRegion::setOriginGlobal(const LLVector3d &origin_global)
{
    // CF-CUT(MISC): mImpl->mLandp / mCenterGlobal (terrain is the session's)
    mOriginGlobal = origin_global;
    updateRenderMatrix();
}

// verbatim
void LLViewerRegion::updateRenderMatrix()
{
    mRenderMatrix.setTranslation(getOriginAgent());
}

// verbatim
LLSpatialPartition *LLViewerRegion::getSpatialPartition(U32 type)
{
    if (type < mImpl->mObjectPartition.size() && type < PARTITION_VO_CACHE)
    {
        return (LLSpatialPartition*)mImpl->mObjectPartition[type];
    }
    return NULL;
}

// verbatim
void LLViewerRegion::setTimeDilation(F32 time_dilation)
{
    mTimeDilation = time_dilation;
}

// verbatim
const LLVector3d & LLViewerRegion::getOriginGlobal() const
{
    return mOriginGlobal;
}

// verbatim
LLVector3 LLViewerRegion::getOriginAgent() const
{
    return gAgent.getPosAgentFromGlobal(mOriginGlobal);
}

void LLViewerRegion::setCapability(const std::string& name, const std::string& url)
{
    mCapabilities[name] = url;
}

std::string LLViewerRegion::getCapability(std::string_view name) const
{
    // CF-CUT(MISC): "getCapability called before caps received" warning (capabilitiesReceived() is the session's)
    auto iter = mCapabilities.find(name);
    if(iter == mCapabilities.end())
    {
        return {};
    }

    return iter->second;
}

bool LLViewerRegion::isCapabilityAvailable(std::string_view name) const
{
    if (!capabilitiesReceived() && (name != "Seed") && (name != "ObjectMedia"))
    {
        LL_WARNS() << "isCapabilityAvailable called before caps received for " << name << LL_ENDL;
    }

    // libcrystalfrost: mCapabilities is the region's own map (Firestorm: mImpl->mCapabilities)
    if (!mCapabilities.contains(name))
    {
        return false;
    }

    return true;
}

// verbatim except the HTTP helper
bool LLViewerRegion::requestPostCapability(const std::string &capName, LLSD &postData, httpCallback_t cbSuccess, httpCallback_t cbFailure)
{
    std::string url = getCapability(capName);

    if (url.empty())
    {
        LL_WARNS("Region") << "Could not retrieve region " << getRegionID()
            << " POST capability \"" << capName << "\"" << LL_ENDL;
        return false;
    }

    // libcrystalfrost: was LLCoreHttpUtil::HttpCoroutineAdapter::callbackHttpPost(...). Every library request carries the
    // configured User-Agent header (client/cf_http.h).
    cf::http::callbackHttpPost(url, gAgent.getAgentPolicy(), postData, cbSuccess, cbFailure);
    return true;
}

// verbatim
const LLHost& LLViewerRegion::getHost() const
{
    return mHost;
}

// verbatim
const LLUUID& LLViewerRegion::getRegionID() const
{
    return mRegionID;
}

// verbatim
void LLViewerRegion::setCacheID(const LLUUID& id)
{
    mImpl->mCacheID = id;
}

//physically delete the cache entry
void LLViewerRegion::killCacheEntry(LLVOCacheEntry* entry, bool for_rendering)
{
    if(!entry || !entry->isValid())
    {
        return;
    }

    if(for_rendering && !entry->isState(LLVOCacheEntry::ACTIVE))
    {
        addNewObject(entry); //force to add to rendering pipeline
    }

    //remove from active list and waiting list
    if(entry->isState(LLVOCacheEntry::ACTIVE))
    {
        mImpl->mActiveSet.erase(entry);
    }
    else
    {
        if(entry->isState(LLVOCacheEntry::WAITING))
        {
            mImpl->mWaitingSet.erase(entry);
        }

        //remove from mVOCachePartition
        removeFromVOCacheTree(entry);
    }

    //remove from the forced visible list
    mImpl->mVisibleEntries.erase(entry);

    //disconnect from parent if it is a child
    if(entry->getParentID() > 0)
    {
        LLVOCacheEntry* parent = getCacheEntry(entry->getParentID());
        if(parent)
        {
            parent->removeChild(entry);
        }
    }
    else if(entry->getNumOfChildren() > 0)//remove children from cache if has any
    {
        LLVOCacheEntry* child = entry->getChild();
        while(child != NULL)
        {
            killCacheEntry(child, for_rendering);
            child = entry->getChild();
        }
    }
    // Kill the assocaited overrides
    mImpl->mGLTFOverridesLLSD.erase(entry->getLocalID());
    //will remove it from the object cache, real deletion
    entry->setState(LLVOCacheEntry::INACTIVE);
    entry->removeOctreeEntry();
    entry->setValid(false);

}

//physically delete the cache entry
void LLViewerRegion::killCacheEntry(U32 local_id)
{
    killCacheEntry(getCacheEntry(local_id));
}

U32 LLViewerRegion::getNumOfActiveCachedObjects() const
{
    return static_cast<U32>(mImpl->mActiveSet.size());
}

void LLViewerRegion::addActiveCacheEntry(LLVOCacheEntry* entry)
{
    if(!entry || mDead)
    {
        return;
    }
    if(entry->isState(LLVOCacheEntry::ACTIVE))
    {
        return; //already inserted.
    }

    if(entry->isState(LLVOCacheEntry::WAITING))
    {
        mImpl->mWaitingSet.erase(entry);
    }

    entry->setState(LLVOCacheEntry::ACTIVE);
    entry->setVisible();

    llassert(entry->getEntry()->hasDrawable());
    mImpl->mActiveSet.insert(entry);
}

void LLViewerRegion::removeActiveCacheEntry(LLVOCacheEntry* entry, LLDrawable* drawablep)
{
    if(mDead || !entry || !entry->isValid())
    {
        return;
    }
    if(!entry->isState(LLVOCacheEntry::ACTIVE))
    {
        return; //not an active entry.
    }

    //shift to the local regional space from agent space
    if(drawablep != NULL && drawablep->getVObj().notNull())
    {
        const LLVector3& pos = drawablep->getVObj()->getPositionRegion();
        LLVector4a shift;
        shift.load3(pos.mV);
        shift.sub(entry->getPositionGroup());
        entry->shift(shift);
    }

    if(entry->getParentID() > 0) //is a child
    {
        LLVOCacheEntry* parent = getCacheEntry(entry->getParentID());
        if(parent)
        {
            parent->addChild(entry);
        }
        else //parent not in cache.
        {
            //this happens only when parent is not cacheable.
            mOrphanMap[entry->getParentID()].push_back(entry->getLocalID());
        }
    }
    else //insert to vo cache tree.
    {
        entry->updateParentBoundingInfo();
        entry->saveBoundingSphere();
        addToVOCacheTree(entry);
    }

    mImpl->mVisibleEntries.erase(entry);
    mImpl->mActiveSet.erase(entry);
    mImpl->mWaitingSet.erase(entry);
    entry->setState(LLVOCacheEntry::INACTIVE);
}

bool LLViewerRegion::addVisibleGroup(LLViewerOctreeGroup* group)
{
    if(mDead || group->isEmpty())
    {
        return false;
    }

    mImpl->mVisibleGroups.insert(group);

    return true;
}

U32 LLViewerRegion::getNumOfVisibleGroups() const
{
    return mImpl ? static_cast<U32>(mImpl->mVisibleGroups.size()) : 0;
}

void LLViewerRegion::addToVOCacheTree(LLVOCacheEntry* entry)
{
    if(!sVOCacheCullingEnabled)
    {
        return;
    }

    if(mDead || !entry || !entry->getEntry() || !entry->isValid())
    {
        return;
    }
    if(entry->getParentID() > 0)
    {
        return; //no child prim in cache octree.
    }

    if(entry->hasState(LLVOCacheEntry::IN_VO_TREE))
    {
        return; //already in the tree.
    }

    llassert_always(!entry->getGroup()); //not in octree.
    llassert(!entry->getEntry()->hasDrawable()); //not have drawables

    if(mImpl->mVOCachePartition->addEntry(entry->getEntry()))
    {
        entry->setState(LLVOCacheEntry::IN_VO_TREE);
    }
}

void LLViewerRegion::removeFromVOCacheTree(LLVOCacheEntry* entry)
{
    if(mDead || !entry || !entry->getEntry())
    {
        return;
    }

    if(!entry->hasState(LLVOCacheEntry::IN_VO_TREE))
    {
        return; //not in the tree.
    }
    entry->clearState(LLVOCacheEntry::IN_VO_TREE);

    mImpl->mVOCachePartition->removeEntry(entry->getEntry());
}

//add child objects as visible entries
void LLViewerRegion::addVisibleChildCacheEntry(LLVOCacheEntry* parent, LLVOCacheEntry* child)
{
    if(mDead)
    {
        return;
    }

    if(parent && (!parent->isValid() || !parent->isState(LLVOCacheEntry::ACTIVE)))
    {
        return; //parent must be valid and in rendering pipeline
    }

    if(child && (!child->getEntry() || !child->isValid() || !child->isState(LLVOCacheEntry::INACTIVE)))
    {
        return; //child must be valid and not in the rendering pipeline
    }

    if(child)
    {
        child->setState(LLVOCacheEntry::IN_QUEUE);
        mImpl->mVisibleEntries.insert(child);
    }
    else if(parent && parent->getNumOfChildren() > 0) //add all children
    {
        child = parent->getChild();
        while(child != NULL)
        {
            addVisibleChildCacheEntry(NULL, child);
            child = parent->getChild();
        }
    }
}

void LLViewerRegion::updateVisibleEntries(F32 max_time)
{
    if(mDead)
    {
        return;
    }

    if(mImpl->mVisibleGroups.empty() && mImpl->mVisibleEntries.empty())
    {
        return;
    }

    if(!sNewObjectCreationThrottle)
    {
        return;
    }

    const F32 LARGE_SCENE_CONTRIBUTION = 1000.f; //a large number to force to load the object.
    const LLVector3 camera_origin = LLViewerCamera::getInstance()->getOrigin();
    const U32 cur_frame = LLViewerOctreeEntryData::getCurrentFrame();
    bool needs_update = ((cur_frame - mImpl->mLastCameraUpdate) > 5) && ((camera_origin - mImpl->mLastCameraOrigin).lengthSquared() > 10.f);
    U32 last_update = mImpl->mLastCameraUpdate;
    LLVector4a local_origin;
    local_origin.load3((camera_origin - getOriginAgent()).mV);

    //process visible entries
    for(LLVOCacheEntry::vocache_entry_set_t::iterator iter = mImpl->mVisibleEntries.begin(); iter != mImpl->mVisibleEntries.end();)
    {
        LLVOCacheEntry* vo_entry = *iter;

        if(vo_entry->isValid() && vo_entry->getState() < LLVOCacheEntry::WAITING)
        {
            //set a large number to force to load this object.
            vo_entry->setSceneContribution(LARGE_SCENE_CONTRIBUTION);

            mImpl->mWaitingList.insert(vo_entry);
            ++iter;
        }
        else
        {
            LLVOCacheEntry::vocache_entry_set_t::iterator next_iter = iter;
            ++next_iter;
            mImpl->mVisibleEntries.erase(iter);
            iter = next_iter;
        }
    }

    //
    //process visible groups
    //
    //object projected area threshold
    F32 projection_threshold = LLVOCacheEntry::getSquaredPixelThreshold(mImpl->mVOCachePartition->isFrontCull());
    F32 dist_threshold = mImpl->mVOCachePartition->isFrontCull() ? gAgentCamera.mDrawDistance : LLVOCacheEntry::sRearFarRadius;

    std::set< LLPointer<LLViewerOctreeGroup> >::iterator group_iter = mImpl->mVisibleGroups.begin();
    for(; group_iter != mImpl->mVisibleGroups.end(); ++group_iter)
    {
        LLPointer<LLViewerOctreeGroup> group = *group_iter;
        if(group->getNumRefs() < 3 || //group to be deleted
            !group->getOctreeNode() || group->isEmpty()) //group empty
        {
            continue;
        }

        for (LLViewerOctreeGroup::element_iter i = group->getDataBegin(); i != group->getDataEnd(); ++i)
        {
            if((*i)->hasVOCacheEntry())
            {
                LLVOCacheEntry* vo_entry = (LLVOCacheEntry*)(*i)->getVOCacheEntry();

                if(vo_entry->getParentID() > 0) //is a child
                {
                    //child visibility depends on its parent.
                    continue;
                }
                if(!vo_entry->isValid())
                {
                    continue; //skip invalid entry.
                }

                vo_entry->calcSceneContribution(local_origin, needs_update, last_update, dist_threshold);
                if(vo_entry->getSceneContribution() > projection_threshold)
                {
                    mImpl->mWaitingList.insert(vo_entry);
                }
            }
        }
    }

    if(needs_update)
    {
        mImpl->mLastCameraOrigin = camera_origin;
        mImpl->mLastCameraUpdate = cur_frame;
    }

    return;
}

void LLViewerRegion::createVisibleObjects(F32 max_time)
{
    if(mDead)
    {
        return;
    }
    if(mImpl->mWaitingList.empty())
    {
        mImpl->mVOCachePartition->setCullHistory(false);
        return;
    }

    S32 throttle = sNewObjectCreationThrottle;
    bool has_new_obj = false;
    LLTimer update_timer;
    for(LLVOCacheEntry::vocache_entry_priority_list_t::iterator iter = mImpl->mWaitingList.begin();
        iter != mImpl->mWaitingList.end(); ++iter)
    {
        LLVOCacheEntry* vo_entry = *iter;

        if(vo_entry->getState() < LLVOCacheEntry::WAITING)
        {
            addNewObject(vo_entry);
            has_new_obj = true;
            if(throttle > 0 && !(--throttle) && update_timer.getElapsedTimeF32() > max_time)
            {
                break;
            }
        }
    }

    mImpl->mVOCachePartition->setCullHistory(has_new_obj);

    return;
}

void LLViewerRegion::clearCachedVisibleObjects()
{
    mImpl->mWaitingList.clear();
    mImpl->mVisibleGroups.clear();

    //reset all occluders
    mImpl->mVOCachePartition->resetOccluders();
    mPaused = true;

    //clean visible entries
    for(LLVOCacheEntry::vocache_entry_set_t::iterator iter = mImpl->mVisibleEntries.begin(); iter != mImpl->mVisibleEntries.end();)
    {
        LLVOCacheEntry* entry = *iter;
        LLVOCacheEntry* parent = getCacheEntry(entry->getParentID());

        if(!entry->getParentID() || parent) //no child or parent is cache-able
        {
            if(parent) //has a cache-able parent
            {
                parent->addChild(entry);
            }

            LLVOCacheEntry::vocache_entry_set_t::iterator next_iter = iter;
            ++next_iter;
            mImpl->mVisibleEntries.erase(iter);
            iter = next_iter;
        }
        else //parent is not cache-able, leave it.
        {
            ++iter;
        }
    }

    //remove all visible entries.
    mLastVisitedEntry = NULL;
    std::vector<LLDrawable*> delete_list;
    for(LLVOCacheEntry::vocache_entry_set_t::iterator iter = mImpl->mActiveSet.begin();
        iter != mImpl->mActiveSet.end(); ++iter)
    {
        LLVOCacheEntry* vo_entry = *iter;
        if (!vo_entry || !vo_entry->getEntry())
        {
            continue;
        }
        LLDrawable* drawablep = (LLDrawable*)vo_entry->getEntry()->getDrawable();

        if(drawablep && !drawablep->getParent())
        {
            delete_list.push_back(drawablep);
        }
    }

    if(!delete_list.empty())
    {
        for(S32 i = 0; i < delete_list.size(); i++)
        {
            gObjectList.killObject(delete_list[i]->getVObj());
        }
        delete_list.clear();
    }

    return;
}

//perform some necessary but very light updates.
//to replace the function idleUpdate(...) in case there is no enough time.
void LLViewerRegion::lightIdleUpdate()
{
    if(!sVOCacheCullingEnabled)
    {
        return;
    }
    if(mImpl->mCacheMap.empty())
    {
        return;
    }

    //reset all occluders
    mImpl->mVOCachePartition->resetOccluders();
}

void LLViewerRegion::idleUpdate(F32 max_update_time)
{
    LL_PROFILE_ZONE_SCOPED;
    LLTimer update_timer;
    F32 max_time;

    mLastUpdate = LLViewerOctreeEntryData::getCurrentFrame();

    // CF-CUT(MISC): mImpl->mLandp->idleUpdate<PBR>(max_update_time) (RenderTerrainPBREnabled /
    //               RenderTerrainPBRNormalsEnabled; terrain is the session's)

    if (mParcelOverlay)
    {
        // Hopefully not a significant time sink...
        mParcelOverlay->idleUpdate();
    }

    if(!sVOCacheCullingEnabled)
    {
        return;
    }
    if(mImpl->mCacheMap.empty())
    {
        return;
    }
    if(mPaused)
    {
        mPaused = false; //unpause.
    }

    LLViewerCamera::eCameraID old_camera_id = LLViewerCamera::sCurCameraID;
    LLViewerCamera::sCurCameraID = LLViewerCamera::CAMERA_WORLD;

    //reset all occluders
    mImpl->mVOCachePartition->resetOccluders();

    max_time = max_update_time - update_timer.getElapsedTimeF32();

    //kill invisible objects
    killInvisibleObjects(max_time * 0.4f);
    max_time = max_update_time - update_timer.getElapsedTimeF32();

    updateVisibleEntries(max_time);
    max_time = max_update_time - update_timer.getElapsedTimeF32();

    createVisibleObjects(max_time);

    mImpl->mWaitingList.clear();
    mImpl->mVisibleGroups.clear();

    LLViewerCamera::sCurCameraID = old_camera_id;
    return;
}

// static
void LLViewerRegion::idleCleanup(F32 max_update_time)
{
    LLTimer update_timer;
    while (!sRegionCacheCleanup.empty() && (max_update_time - update_timer.getElapsedTimeF32() > 0))
    {
        sRegionCacheCleanup.erase(sRegionCacheCleanup.begin());
    }
}

//update the throttling number for new object creation
void LLViewerRegion::calcNewObjectCreationThrottle()
{
    static LLCachedControl<S32> new_object_creation_throttle(gSavedSettings,"NewObjectCreationThrottle");
    static LLCachedControl<F32> throttle_delay_time(gSavedSettings,"NewObjectCreationThrottleDelayTime");
    static LLFrameTimer timer;

    //
    //sNewObjectCreationThrottle =
    //-2: throttle is disabled because either the screen is showing progress view, or immediate after the screen is not black
    //-1: throttle is disabled by the debug setting
    //0:  no new object creation is allowed
    //>0: valid throttling number
    //

    // libcrystalfrost: gViewerWindow->getProgressView()->getVisible() is the session's login/teleport screen state
    // (gProgressViewVisible, seams/llviewerdisplay.h).
    if(gProgressViewVisible && throttle_delay_time > 0.f)
    {
        sNewObjectCreationThrottle = -2; //cancel the throttling
        timer.reset();
    }
    else if(sNewObjectCreationThrottle < -1) //just recoved from the login/teleport screen
    {
        if(timer.getElapsedTimeF32() > throttle_delay_time) //wait for throttle_delay_time to reset the throttle
        {
            sNewObjectCreationThrottle = new_object_creation_throttle; //reset
            if(sNewObjectCreationThrottle < -1)
            {
                sNewObjectCreationThrottle = -1;
            }
        }
    }

    //update some LLVOCacheEntry debug setting factors.
    LLVOCacheEntry::updateDebugSettings();
}

bool LLViewerRegion::isViewerCameraStatic()
{
    return sLastCameraUpdated < LLViewerOctreeEntryData::getCurrentFrame();
}

void LLViewerRegion::killInvisibleObjects(F32 max_time)
{
#if 1 // TODO: kill this.  This is ill-conceived, objects that aren't in the camera frustum should not be deleted from memory.
        // because of this, every time you turn around the simulator sends a swarm of full object update messages from cache
    // probe misses and objects have to be reloaded from scratch.  From some reason, disabling this causes holes to
    // appear in the scene when flying back and forth between regions
    if(gAgent.getFSAreaSearchActive()){ return; } // <FS:Beq/> FIRE-32668 Area Search improvements (again)
    if(!sVOCacheCullingEnabled)
    {
        return;
    }
    if(mImpl->mActiveSet.empty())
    {
        return;
    }
    if(sNewObjectCreationThrottle < 0)
    {
        return;
    }

    LLTimer update_timer;
    LLVector4a camera_origin;
    camera_origin.load3(LLViewerCamera::getInstance()->getOrigin().mV);
    LLVector4a local_origin;
    local_origin.load3((LLViewerCamera::getInstance()->getOrigin() - getOriginAgent()).mV);
    F32 back_threshold = LLVOCacheEntry::sRearFarRadius;

    size_t max_update = 64;
    if(!mInvisibilityCheckHistory && isViewerCameraStatic())
    {
        //history is clean, reduce number of checking
        max_update /= 2;
    }

    std::vector<LLDrawable*> delete_list;
    auto update_counter = llmin(max_update, mImpl->mActiveSet.size());
    LLVOCacheEntry::vocache_entry_set_t::iterator iter = mImpl->mActiveSet.upper_bound(mLastVisitedEntry);

    for(; update_counter > 0; --update_counter, ++iter)
    {
        if(iter == mImpl->mActiveSet.end())
        {
            iter = mImpl->mActiveSet.begin();
            if (iter == mImpl->mActiveSet.end())
            {
                // Set became empty
                break;
            }
        }
        if((*iter)->getParentID() > 0)
        {
            continue; //skip child objects, they are removed with their parent.
        }

        LLVOCacheEntry* vo_entry = *iter;
        if(!vo_entry->isAnyVisible(camera_origin, local_origin, back_threshold) && vo_entry->mLastCameraUpdated < sLastCameraUpdated)
        {
            killObject(vo_entry, delete_list);
        }

        if(max_time < update_timer.getElapsedTimeF32()) //time out
        {
            break;
        }
    }

    if(iter == mImpl->mActiveSet.end())
    {
        mLastVisitedEntry = NULL;
    }
    else
    {
        mLastVisitedEntry = *iter;
    }

    mInvisibilityCheckHistory <<= 1;
    if(!delete_list.empty())
    {
        mInvisibilityCheckHistory |= 1;
        for (auto drawable : delete_list)
        {
            gObjectList.killObject(drawable->getVObj());
        }
        delete_list.clear();
    }

    return;
#endif
}

void LLViewerRegion::killObject(LLVOCacheEntry* entry, std::vector<LLDrawable*>& delete_list)
{
    //kill the object.
    LLDrawable* drawablep = (LLDrawable*)entry->getEntry()->getDrawable();
    llassert(drawablep);
    llassert(drawablep->getRegion() == this);

    if(drawablep && !drawablep->getParent())
    {
        LLViewerObject* v_obj = drawablep->getVObj();
        if (v_obj->isSelected()
            || (v_obj->flagAnimSource() && isAgentAvatarValid() && gAgentAvatarp->hasMotionFromSource(v_obj->getID())))
        {
            // do not remove objects user is interacting with
            ((LLViewerOctreeEntryData*)drawablep)->setVisible();
            return;
        }
        LLViewerObject::const_child_list_t& child_list = v_obj->getChildren();
        for (LLViewerObject::child_list_t::const_iterator iter = child_list.begin();
            iter != child_list.end(); iter++)
        {
            LLViewerObject* child = *iter;
            if(child->mDrawable)
            {
                if( !child->mDrawable->getEntry()
                    || !child->mDrawable->getEntry()->hasVOCacheEntry()
                    || child->isSelected()
                    || (child->flagAnimSource() && isAgentAvatarValid() && gAgentAvatarp->hasMotionFromSource(child->getID())))
                {
                    //do not remove parent if any of its children non-cacheable, animating or selected
                    //especially for the case that an avatar sits on a cache-able object
                    ((LLViewerOctreeEntryData*)drawablep)->setVisible();
                    return;
                }

                LLOcclusionCullingGroup* group = (LLOcclusionCullingGroup*)child->mDrawable->getGroup();
                if(group && group->isAnyRecentlyVisible())
                {
                    //set the parent visible if any of its children visible.
                    ((LLViewerOctreeEntryData*)drawablep)->setVisible();
                    return;
                }
            }
        }
        delete_list.push_back(drawablep);
    }
}

LLViewerObject* LLViewerRegion::addNewObject(LLVOCacheEntry* entry)
{
    if(!entry || !entry->getEntry())
    {
        if(entry)
        {
            mImpl->mVisibleEntries.erase(entry);
            entry->setState(LLVOCacheEntry::INACTIVE);
        }
        return NULL;
    }

    LLViewerObject* obj = NULL;
    if(!entry->getEntry()->hasDrawable()) //not added to the rendering pipeline yet
    {
        //add the object
        obj = gObjectList.processObjectUpdateFromCache(entry, this);
        if(obj)
        {
            if(!entry->isState(LLVOCacheEntry::ACTIVE))
            {
                mImpl->mWaitingSet.insert(entry);
                entry->setState(LLVOCacheEntry::WAITING);
            }
        }
    }
    else
    {
        LLDrawable* drawablep = (LLDrawable*)entry->getEntry()->getDrawable();
        if (!drawablep || drawablep->isDead() || drawablep->getVObj().isNull())
        {
            LL_WARNS() << "Entry: " << entry->getLocalID() << " has a dead or invalid drawable; resetting to inactive." << LL_ENDL;
            mImpl->mVisibleEntries.erase(entry);
            entry->setState(LLVOCacheEntry::INACTIVE);
            return NULL;
        }

        LLViewerRegion* old_regionp = drawablep->getRegion();
        if (old_regionp != this)
        {
            //this object exists in two regions at the same time;
            //this case can be safely ignored here because
            //server should soon send update message to remove one region for this object.

            LL_WARNS() << "Entry: " << entry->getLocalID() << " exists in two regions at the same time." << LL_ENDL;
            return NULL;
        }

        LL_WARNS() << "Entry: " << entry->getLocalID() << " in rendering pipeline but not set to be active." << LL_ENDL;

        //should not hit here any more, but does not hurt either, just put it back to active list
        addActiveCacheEntry(entry);
    }

    return obj;
}

//update object cache if the object receives a full-update or terse update
//update_type == EObjectUpdateType::OUT_TERSE_IMPROVED or EObjectUpdateType::OUT_FULL
LLViewerObject* LLViewerRegion::updateCacheEntry(U32 local_id, LLViewerObject* objectp)
{
    LLVOCacheEntry* entry = getCacheEntry(local_id);
    if (!entry)
    {
        return objectp; //not in the cache, do nothing.
    }
    if(!objectp) //object not created
    {
        //create a new object from cache.
        objectp = addNewObject(entry);
    }

    //remove from cache.
    killCacheEntry(entry, true);

    return objectp;
}

// verbatim
bool LLViewerRegion::pointInRegionGlobal(const LLVector3d &point_global) const
{
    LLVector3 pos_region = getPosRegionFromGlobal(point_global);

    if (pos_region.mV[VX] < 0)
    {
        return false;
    }
    if (pos_region.mV[VX] >= mWidth)
    {
        return false;
    }
    if (pos_region.mV[VY] < 0)
    {
        return false;
    }
    if (pos_region.mV[VY] >= mWidth)
    {
        return false;
    }
    return true;
}

// verbatim
LLVector3 LLViewerRegion::getPosRegionFromGlobal(const LLVector3d &point_global) const
{
    LLVector3 pos_region;
    pos_region.setVec(point_global - mOriginGlobal);
    return pos_region;
}

// verbatim
LLVector3d LLViewerRegion::getPosGlobalFromRegion(const LLVector3 &pos_region) const
{
    LLVector3d pos_region_d;
    pos_region_d.setVec(pos_region);
    return pos_region_d + mOriginGlobal;
}

// verbatim
LLVector3 LLViewerRegion::getPosAgentFromRegion(const LLVector3 &pos_region) const
{
    LLVector3d pos_global = getPosGlobalFromRegion(pos_region);

    return gAgent.getPosAgentFromGlobal(pos_global);
}

// verbatim
LLVector3 LLViewerRegion::getPosRegionFromAgent(const LLVector3 &pos_agent) const
{
    return pos_agent - getOriginAgent();
}

// llviewerregion.cpp, verbatim apart from mCapabilitiesState (here a bool).
void LLViewerRegion::setCapabilitiesReceived(bool received)
{
    mCapabilitiesReceived = received;   // libcrystalfrost: was mCapabilitiesState = received ? ..._RECEIVED : ..._INIT

    // Tell interested parties that we've received capabilities,
    // so that they can safely use getCapability().
    if (received)
    {
        mCapabilitiesReceivedSignal(getRegionID(), this);

        // CF-CUT(UI): LLFloaterPermsDefault::sendInitialPerms();

        // This is a single-shot signal. Forget callbacks to save resources.
        mCapabilitiesReceivedSignal.disconnect_all_slots();

        // <FS:Beq> 360/AreaSearch fix - Move this to agent callback to avoid premature triggere with null region
        // // Set the region to the desired interest list mode
        // setInterestListMode(gAgent.getInterestListMode());
        // </FS:Beq>
    }
}

// verbatim
boost::signals2::connection LLViewerRegion::setCapabilitiesReceivedCallback(const caps_received_signal_t::slot_type& cb)
{
    return mCapabilitiesReceivedSignal.connect(cb);
}

// verbatim
boost::signals2::connection LLViewerRegion::setSimulatorFeaturesReceivedCallback(const caps_received_signal_t::slot_type& cb)
{
    return mSimulatorFeaturesReceivedSignal.connect(cb);
}

// verbatim
void LLViewerRegion::setSimulatorFeaturesReceived(bool received)
{
    mSimulatorFeaturesReceived = received;
    if (received)
    {
        mSimulatorFeaturesReceivedSignal(getRegionID(), this);
        mSimulatorFeaturesReceivedSignal.disconnect_all_slots();
    }
}

// verbatim
bool LLViewerRegion::simulatorFeaturesReceived() const
{
    return mSimulatorFeaturesReceived;
}

// verbatim
bool LLViewerRegion::bakesOnMeshEnabled() const
{
    return (mSimulatorFeaturesReceived && mSimulatorFeatures.has("BakesOnMeshEnabled") && // FIRE-35111 (bugsplat) checking bakes on mesh feature before features received.
        mSimulatorFeatures["BakesOnMeshEnabled"].asBoolean());
}

// verbatim
bool LLViewerRegion::avatarHoverHeightEnabled() const
{
    return ( mSimulatorFeatures.has("AvatarHoverHeightEnabled") &&
             mSimulatorFeatures["AvatarHoverHeightEnabled"].asBoolean());
}

// llviewerregion.cpp setSimulatorFeatures(): the features; CF-CUT(MISC): the pretty-printed log line, the
// setSimulatorFeaturesReceived(true) call (the session's SimulatorFeatures coroutine makes it, after this). The
// settings flips posted to the main coroutine are verbatim except CF-CUT(GL): LLViewerShaderMgr::setShaders() when
// GLTFEnabled first turns on (Unity owns the shaders). The OpenSim tail is verbatim.
void LLViewerRegion::setSimulatorFeatures(const LLSD& sim_features)
{
    mSimulatorFeatures = sim_features;

    // WARNING: this is called from a coroutine, and flipping saved settings has a LOT of side effects, shuttle
    // the work below back to the main loop
    //

    // copy features to lambda in case the region is deleted before the lambda is executed
    LLSD features = mSimulatorFeatures;

    auto work = [=]()
        {
            // if region has MaxTextureResolution, set max_texture_dimension settings, otherwise use default
            if (features.has("MaxTextureResolution"))
            {
                S32 max_texture_resolution = features["MaxTextureResolution"].asInteger();
                gSavedSettings.setS32("max_texture_dimension_X", max_texture_resolution);
                gSavedSettings.setS32("max_texture_dimension_Y", max_texture_resolution);
            }
            else
            {
                gSavedSettings.setS32("max_texture_dimension_X", 1024);
                gSavedSettings.setS32("max_texture_dimension_Y", 1024);
            }

            if (features.has("PBRTerrainEnabled"))
            {
                bool enabled = features["PBRTerrainEnabled"];
                gSavedSettings.setBOOL("RenderTerrainPBREnabled", enabled);
            }
            else
            {
                gSavedSettings.setBOOL("RenderTerrainPBREnabled", false);
            }

            if (features.has("PBRMaterialSwatchEnabled"))
            {
                bool enabled = features["PBRMaterialSwatchEnabled"];
                gSavedSettings.setBOOL("UIPreviewMaterial", enabled);
            }
            else
            {
                gSavedSettings.setBOOL("UIPreviewMaterial", false);
            }

            if (features.has("GLTFEnabled"))
            {
                bool enabled = features["GLTFEnabled"];

                if (enabled != gSavedSettings.getBOOL("GLTFEnabled"))
                {
                    gSavedSettings.setBOOL("GLTFEnabled", enabled);
                    // CF-CUT(GL): if (enabled) LLViewerShaderMgr::instance()->setShaders();
                }
            }
            else
            {
                gSavedSettings.setBOOL("GLTFEnabled", false);
            }

            if (features.has("PBRTerrainTransformsEnabled"))
            {
                bool enabled = features["PBRTerrainTransformsEnabled"];
                gSavedSettings.setBOOL("RenderTerrainPBRTransformsEnabled", enabled);
            }
            else
            {
                gSavedSettings.setBOOL("RenderTerrainPBRTransformsEnabled", false);
            }
        };

    LLAppViewer::instance()->postToMainCoro(work);

// <FS> Opensim
#ifdef OPENSIM
    if (LLGridManager::getInstance()->isInOpenSim())
    {
        mGodNames.clear();
        if (mSimulatorFeatures.has("god_names"))
        {
            if (mSimulatorFeatures["god_names"].has("full_names"))
            {
                for (const auto& item : llsd::inArray(mSimulatorFeatures["god_names"]["full_names"]))
                {
                    mGodNames.emplace(item.asString());
                }
            }
            if (mSimulatorFeatures["god_names"].has("last_names"))
            {
                for (const auto& item : llsd::inArray(mSimulatorFeatures["god_names"]["last_names"]))
                {
                    mGodNames.emplace(item.asString());
                }
            }
        }

        mStunServers.clear();
        if (mSimulatorFeatures.has("stun-servers"))
        {
            LLStringUtil::getTokens(mSimulatorFeatures["stun-servers"].asString(), mStunServers, ",");
        }
    }
#endif

    if (LLGridManager::getInstance()->isInSecondLife() || (mSimulatorFeatures.has("BakesOnMeshEnabled") && mSimulatorFeatures["BakesOnMeshEnabled"].asBoolean()))
    {
        mMaxBakes = LLAvatarAppearanceDefines::EBakedTextureIndex::BAKED_NUM_INDICES;
        mMaxTEs   = LLAvatarAppearanceDefines::ETextureIndex::TEX_NUM_INDICES;
    }
    else
    {
        mMaxBakes = LLAvatarAppearanceDefines::EBakedTextureIndex::BAKED_LEFT_ARM;
        mMaxTEs   = LLAvatarAppearanceDefines::ETextureIndex::TEX_HEAD_UNIVERSAL_TATTOO;
    }
    mMinSimHeight = mSimulatorFeatures.has("OpenSimExtras") && mSimulatorFeatures["OpenSimExtras"].has("MinSimHeight") ? (F32)mSimulatorFeatures["OpenSimExtras"]["MinSimHeight"].asReal() : 0.0f;
// </FS>
}

// <FS:Beq> FIRE-35602 etc - Mesh not appearing after TP/login (opensim only)
#ifdef OPENSIM
bool LLViewerRegion::meshRezEnabled() const
{
    return (mSimulatorFeatures.has("MeshRezEnabled") && mSimulatorFeatures["MeshRezEnabled"].asBoolean());
}
#endif
// </FS:Beq>

void LLViewerRegion::getSimulatorFeatures(LLSD& sim_features) const
{
    sim_features = mSimulatorFeatures;

}

//this is called when the parent is not cacheable.
//move all orphan children out of cache and insert to rendering octree.
void LLViewerRegion::findOrphans(U32 parent_id)
{
    orphan_list_t::iterator iter = mOrphanMap.find(parent_id);
    if(iter != mOrphanMap.end())
    {
        std::vector<U32>* children = &mOrphanMap[parent_id];
        for(S32 i = 0; i < children->size(); i++)
        {
            //parent is visible, so is the child.
            addVisibleChildCacheEntry(NULL, getCacheEntry((*children)[i]));
        }
        children->clear();
        mOrphanMap.erase(parent_id);
    }
}

void LLViewerRegion::decodeBoundingInfo(LLVOCacheEntry* entry)
{
    if(!sVOCacheCullingEnabled)
    {
        gObjectList.processObjectUpdateFromCache(entry, this);
        return;
    }
    if(!entry || !entry->isValid())
    {
        return;
    }

    if(!entry->getEntry())
    {
        entry->setOctreeEntry(NULL);
    }

    if(entry->getEntry()->hasDrawable()) //already in the rendering pipeline
    {
        LLViewerRegion* old_regionp = ((LLDrawable*)entry->getEntry()->getDrawable())->getRegion();
        if(old_regionp != this && old_regionp)
        {
            LLViewerObject* obj = ((LLDrawable*)entry->getEntry()->getDrawable())->getVObj();
            if(obj)
            {
                //remove from old region
                old_regionp->killCacheEntry(obj->getLocalID());

                //change region
                obj->setRegion(this);
            }
        }

        addActiveCacheEntry(entry);

        //set parent id
        U32 parent_id = 0;
        if (entry->getDP()) // NULL if nothing cached
        {
            LLViewerObject::unpackParentID(entry->getDP(), parent_id);
        }
        if(parent_id != entry->getParentID())
        {
            entry->setParentID(parent_id);
        }

        //update the object
        gObjectList.processObjectUpdateFromCache(entry, this);
        return; //done
    }

    //must not be active.
    llassert_always(!entry->isState(LLVOCacheEntry::ACTIVE));
    removeFromVOCacheTree(entry); //remove from cache octree if it is in.

    LLVector3 pos;
    LLVector3 scale;
    LLQuaternion rot;

    //decode spatial info and parent info
    U32 parent_id = entry->getDP() ? LLViewerObject::extractSpatialExtents(entry->getDP(), pos, scale, rot) : entry->getParentID();

    U32 old_parent_id = entry->getParentID();
    bool same_old_parent = false;
    if(parent_id != old_parent_id) //parent changed.
    {
        if(old_parent_id > 0) //has an old parent, disconnect it
        {
            LLVOCacheEntry* old_parent = getCacheEntry(old_parent_id);
            if(old_parent)
            {
                old_parent->removeChild(entry);
                if(!old_parent->isState(LLVOCacheEntry::INACTIVE))
                {
                    mImpl->mVisibleEntries.erase(entry);
                    entry->setState(LLVOCacheEntry::INACTIVE);
                }
            }
        }
        entry->setParentID(parent_id);
    }
    else
    {
        same_old_parent = true;
    }

    if(parent_id > 0) //has a new parent
    {
        //1, find the parent in cache
        LLVOCacheEntry* parent = getCacheEntry(parent_id);

        //2, parent is not in the cache, put into the orphan list.
        if(!parent)
        {
            if(!same_old_parent)
            {
                //check if parent is non-cacheable and already created
                if(isNonCacheableObjectCreated(parent_id))
                {
                    //parent is visible, so is the child.
                    addVisibleChildCacheEntry(NULL, entry);
                }
                else
                {
                    entry->setBoundingInfo(pos, scale);
                    mOrphanMap[parent_id].push_back(entry->getLocalID());
                }
            }
            else
            {
                entry->setBoundingInfo(pos, scale);
            }
        }
        else //parent in cache.
        {
            if(!parent->isState(LLVOCacheEntry::INACTIVE))
            {
                //parent is visible, so is the child.
                addVisibleChildCacheEntry(parent, entry);
            }
            else
            {
                entry->setBoundingInfo(pos, scale);
                parent->addChild(entry);

                if(parent->getGroup()) //re-insert parent to vo-cache tree because its bounding info changed.
                {
                    removeFromVOCacheTree(parent);
                    addToVOCacheTree(parent);
                }
            }
        }

        return;
    }

    //
    //no parent
    //
    entry->setBoundingInfo(pos, scale);

    if(!parent_id) //a potential parent
    {
        //find all children and update their bounding info
        orphan_list_t::iterator iter = mOrphanMap.find(entry->getLocalID());
        if(iter != mOrphanMap.end())
        {
            std::vector<U32>* orphans = &mOrphanMap[entry->getLocalID()];
            for (U32 orphan : *orphans)
            {
                LLVOCacheEntry* child = getCacheEntry(orphan);
                if(child)
                {
                    entry->addChild(child);
                }
            }
            orphans->clear();
            mOrphanMap.erase(entry->getLocalID());
        }
    }

    if(!entry->getGroup() && entry->isState(LLVOCacheEntry::INACTIVE))
    {
        addToVOCacheTree(entry);
    }
    return ;
}

LLViewerRegion::eCacheUpdateResult LLViewerRegion::cacheFullUpdate(LLDataPackerBinaryBuffer &dp, U32 flags)
{
    eCacheUpdateResult result;
    U32 crc;
    U32 local_id;

    LLViewerObject::unpackU32(&dp, local_id, "LocalID");
    LLViewerObject::unpackU32(&dp, crc, "CRC");

    LLVOCacheEntry* entry = getCacheEntry(local_id, false);

    if (entry)
    {
        entry->setValid();

        // we've seen this object before
        if (entry->getCRC() == crc)
        {
            LL_DEBUGS("AnimatedObjects") << " got dupe for local_id " << local_id << LL_ENDL;

            // Record a hit
            entry->recordDupe();
            result = CACHE_UPDATE_DUPE;
        }
        else //CRC changed
        {
            LL_DEBUGS("AnimatedObjects") << " got update for local_id " << local_id << LL_ENDL;

            // Update the cache entry
            entry->updateEntry(crc, dp);

            decodeBoundingInfo(entry);

            result = CACHE_UPDATE_CHANGED;
        }
    }
    else
    {
        LL_DEBUGS("AnimatedObjects") << " got first notification for local_id " << local_id << LL_ENDL;

        // we haven't seen this object before
        // Create new entry and add to map
        result = CACHE_UPDATE_ADDED;
        entry = new LLVOCacheEntry(local_id, crc, dp);
        // CF-CUT(STATS): record(LLStatViewer::OBJECT_CACHE_HIT_RATE, LLUnits::Ratio::fromValue(0));

        mImpl->mCacheMap[local_id] = entry;

        decodeBoundingInfo(entry);
    }
    entry->setUpdateFlags(flags);

    return result;
    }

LLViewerRegion::eCacheUpdateResult LLViewerRegion::cacheFullUpdate(LLViewerObject* objectp, LLDataPackerBinaryBuffer &dp, U32 flags)
{
    eCacheUpdateResult result = cacheFullUpdate(dp, flags);

    return result;
}

void LLViewerRegion::cacheFullUpdateGLTFOverride(const LLGLTFOverrideCacheEntry &override_data)
{
    U32 local_id = override_data.mLocalId;
    if (override_data.mSides.size() > 0)
    { // empty override means overrides were removed from this object
        mImpl->mGLTFOverridesLLSD[local_id] = override_data;
    }
    else
    {
        mImpl->mGLTFOverridesLLSD.erase(local_id);
    }
}

LLVOCacheEntry* LLViewerRegion::getCacheEntryForOctree(U32 local_id)
{
    if(!sVOCacheCullingEnabled)
    {
        return NULL;
    }

    LLVOCacheEntry* entry = getCacheEntry(local_id);
    removeFromVOCacheTree(entry);

    return entry;
}

LLVOCacheEntry* LLViewerRegion::getCacheEntry(U32 local_id, bool valid)
{
    LLVOCacheEntry::vocache_entry_map_t::iterator iter = mImpl->mCacheMap.find(local_id);
    if(iter != mImpl->mCacheMap.end())
    {
        if(!valid || iter->second->isValid())
        {
            return iter->second;
        }
    }
    return NULL;
}

void LLViewerRegion::addCacheMiss(U32 id, LLViewerRegion::eCacheMissType cache_miss_type)
{
    mRegionCacheMissCount++;
    mCacheMissList.push_back(CacheMissItem(id, cache_miss_type));
}

//check if a non-cacheable object is already created.
bool LLViewerRegion::isNonCacheableObjectCreated(U32 local_id)
{
    if(mImpl && local_id > 0 && mImpl->mNonCacheableCreatedList.find(local_id) != mImpl->mNonCacheableCreatedList.end())
    {
        return true;
    }
    return false;
}

void LLViewerRegion::removeFromCreatedList(U32 local_id)
{
    if(mImpl && local_id > 0)
    {
        std::set<U32>::iterator iter = mImpl->mNonCacheableCreatedList.find(local_id);
        if(iter != mImpl->mNonCacheableCreatedList.end())
        {
            mImpl->mNonCacheableCreatedList.erase(iter);
        }
    }
    }

void LLViewerRegion::addToCreatedList(U32 local_id)
{
    if(mImpl && local_id > 0)
    {
        mImpl->mNonCacheableCreatedList.insert(local_id);
    }
}

// Get data packer for this object, if we have cached data
// AND the CRC matches. JC
bool LLViewerRegion::probeCache(U32 local_id, U32 crc, U32 flags, U8 &cache_miss_type)
{
    //llassert(mCacheLoaded);  This assert failes often, changing to early-out -- davep, 2010/10/18

    LLVOCacheEntry* entry = getCacheEntry(local_id, false);

    if (entry)
    {
        // we've seen this object before
        if (entry->getCRC() == crc)
        {
            // Record a hit
            mRegionCacheHitCount++;
            entry->recordHit();
            cache_miss_type = CACHE_MISS_TYPE_NONE;
            entry->setUpdateFlags(flags);

            if(entry->isState(LLVOCacheEntry::ACTIVE))
            {
                // <FS:Beq> Bugsplat-fix
                //LLDrawable* drawable = (LLDrawable*)entry->getEntry()->getDrawable();
                //if (drawable && drawable->getVObj())
                //{
                //    drawable->getVObj()->loadFlags(flags);
                //}
                // split each get...() to include a !null check
                const auto *octeeEntry = entry->getEntry();
                if(octeeEntry)
                {
                    LLDrawable * drawable = (LLDrawable *)octeeEntry->getDrawable();
                    if(drawable)
                    {
                        auto vobj = drawable->getVObj();
                        if(vobj)
                        {
                            vobj->loadFlags(flags);
                        }
                    }
                }
                // </FS:Beq>
                return true;
            }

            if(entry->isValid())
            {
                return true; //already probed
            }

            entry->setValid();
            decodeBoundingInfo(entry);

            //loadCacheMiscExtras(local_id, entry, crc);

            return true;
        }
        else
        {
            // LL_INFOS() << "CRC miss for " << local_id << LL_ENDL;

            addCacheMiss(local_id, CACHE_MISS_TYPE_CRC);
            cache_miss_type = CACHE_MISS_TYPE_CRC;
        }
    }
    else
    {   // Total miss, don't have the object in cache
        // LL_INFOS() << "Cache miss for " << local_id << LL_ENDL;
        addCacheMiss(local_id, CACHE_MISS_TYPE_TOTAL);
        cache_miss_type = CACHE_MISS_TYPE_TOTAL;
    }

    return false;
}

void LLViewerRegion::addCacheMissFull(const U32 local_id)
{
    addCacheMiss(local_id, CACHE_MISS_TYPE_TOTAL);
}

void LLViewerRegion::requestCacheMisses()
{
    if (!mCacheMissList.size())
    {
        return;
    }

    LLMessageSystem* msg = gMessageSystem;
    bool start_new_message = true;
    S32 blocks = 0;

    //send requests for all cache-missed objects
    for (CacheMissItem::cache_miss_list_t::iterator iter = mCacheMissList.begin(); iter != mCacheMissList.end(); ++iter)
    {
        if (start_new_message)
        {
            msg->newMessageFast(_PREHASH_RequestMultipleObjects);
            msg->nextBlockFast(_PREHASH_AgentData);
            msg->addUUIDFast(_PREHASH_AgentID, gAgent.getID());
            msg->addUUIDFast(_PREHASH_SessionID, gAgent.getSessionID());
            start_new_message = false;
        }

        msg->nextBlockFast(_PREHASH_ObjectData);
        msg->addU8Fast(_PREHASH_CacheMissType, (*iter).mType);
        msg->addU32Fast(_PREHASH_ID, (*iter).mID);

        LL_DEBUGS("AnimatedObjects") << "Requesting cache missed object " << (*iter).mID << LL_ENDL;

        blocks++;

        if (blocks >= 255)
        {
            sendReliableMessage();
            start_new_message = true;
            blocks = 0;
        }
    }

    // finish any pending message
    if (!start_new_message)
    {
        sendReliableMessage();
    }

    mCacheDirty = true ;
    // LL_INFOS() << "KILLDEBUG Sent cache miss full " << full_count << " crc " << crc_count << LL_ENDL;
    // CF-CUT(STATS): LLViewerStatsRecorder::instance().requestCacheMissesEvent(static_cast<S32>(mCacheMissList.size()));

    mCacheMissList.clear();
}

void LLViewerRegion::dumpCache()
{
    const S32 BINS = 4;
    S32 hit_bin[BINS];
    S32 change_bin[BINS];

    S32 i;
    for (i = 0; i < BINS; ++i)
    {
        hit_bin[i] = 0;
        change_bin[i] = 0;
    }

    LLVOCacheEntry *entry;
    for(LLVOCacheEntry::vocache_entry_map_t::iterator iter = mImpl->mCacheMap.begin(); iter != mImpl->mCacheMap.end(); ++iter)
    {
        entry = iter->second ;

        S32 hits = entry->getHitCount();
        S32 changes = entry->getCRCChangeCount();

        hits = llclamp(hits, 0, BINS-1);
        changes = llclamp(changes, 0, BINS-1);

        hit_bin[hits]++;
        change_bin[changes]++;
    }

    LL_INFOS() << "Count " << mImpl->mCacheMap.size() << LL_ENDL;
    for (i = 0; i < BINS; i++)
    {
        LL_INFOS() << "Hits " << i << " " << hit_bin[i] << LL_ENDL;
    }
    for (i = 0; i < BINS; i++)
    {
        LL_INFOS() << "Changes " << i << " " << change_bin[i] << LL_ENDL;
    }
    // TODO - add overrides cache too
}

void LLViewerRegion::clearVOCacheFromMemory()
{
    mImpl->mCacheMap.clear();
}

// llviewerregion.cpp unpackRegionHandshake(), the object cache part.
void LLViewerRegion::unpackRegionHandshake()
{
    LL_PROFILE_ZONE_SCOPED_CATEGORY_NETWORK;
    LLMessageSystem *msg = gMessageSystem;

    LLUUID cache_id;
    LLUUID sim_owner;
    bool is_estate_manager;

    // CF-CUT(MISC): SimName, BillableFactor and their setters (setSimName ... setBillableFactor): the session's
    //               cf::Region keeps the region info (Session::onRegionHandshake).
    U8 sim_access;
    msg->getU8      ("RegionInfo", "SimAccess", sim_access);
    F32 water_height;
    U64 region_flags = 0;
    U64 region_protocols = 0;
    msg->getUUID    ("RegionInfo", "SimOwner", sim_owner);
    msg->getBOOL    ("RegionInfo", "IsEstateManager", is_estate_manager);
    msg->getF32     ("RegionInfo", "WaterHeight", water_height);
    msg->getUUID    ("RegionInfo", "CacheID", cache_id );

    if (msg->has(_PREHASH_RegionInfo4))
    {
        msg->getU64Fast(_PREHASH_RegionInfo4, _PREHASH_RegionFlagsExtended, region_flags);
        msg->getU64Fast(_PREHASH_RegionInfo4, _PREHASH_RegionProtocols, region_protocols);
    }
    else
    {
        U32 flags = 0;
        msg->getU32Fast(_PREHASH_RegionInfo, _PREHASH_RegionFlags, flags);
        region_flags = flags;
    }

    setRegionFlags(region_flags);
    setSimAccess(sim_access);
    setOwner(sim_owner);
    setWaterHeight(water_height);
    setIsEstateManager(is_estate_manager);
    setCacheID(cache_id);

    LLUUID region_id;
    msg->getUUID("RegionInfo2", "RegionID", region_id);
    setRegionID(region_id);

    mCentralBakeVersion = region_protocols & 1; // was (S32)gSavedSettings.getBOOL("UseServerTextureBaking");
    // CF-CUT(MISC): CR-53 product info, BOM max bakes/TEs (OpenSim), the terrain composition
    //               (TerrainDetail*, TerrainStartHeight*, TerrainHeightRange*) and the PBR terrain query
    //               (terrain is the session's).

    // Now that we have the name, we can load the cache file
    // off disk.
    loadObjectCache();

    // After loading cache, signal that simulator can start
    // sending data.
    // TODO: Send all upstream viewer->sim handshake info here.
    // libcrystalfrost: the session sends RegionHandshakeReply (Session::Impl::sendRegionHandshakeReply) to
    // msg->getSender(), reliably with UseCircuitCodeMaxRetries / UseCircuitCodeTimeout, carrying
    // getRegionHandshakeReplyFlags() as RegionInfo.Flags.

    mRegionTimer.reset(); //reset region timer.
}

// libcrystalfrost: the "Flags" computation of unpackRegionHandshake(), verbatim.
U32 LLViewerRegion::getRegionHandshakeReplyFlags() const
{
    U32 flags = 0;
    flags |= REGION_HANDSHAKE_SUPPORTS_SELF_APPEARANCE;

    if(sVOCacheCullingEnabled)
    {
        flags |= 0x00000001; //set the bit 0 to be 1 to ask sim to send all cacheable objects.
    }
    if(mImpl->mCacheMap.empty())
    {
        flags |= 0x00000002; //set the bit 1 to be 1 to tell sim the cache file is empty, no need to send cache probes.
    }
    return flags;
}

// verbatim
LLVOCachePartition* LLViewerRegion::getVOCachePartition()
{
    if(PARTITION_VO_CACHE < mImpl->mObjectPartition.size())
    {
        return (LLVOCachePartition*)mImpl->mObjectPartition[PARTITION_VO_CACHE];
    }
    return NULL;
}

void LLViewerRegion::getNeighboringRegions( std::vector<LLViewerRegion*>& uniqueRegions )
{
    // CF-PORT-NEXT(session): mImpl->mLandp->getNeighboringRegions( uniqueRegions ); (LLSurface neighbors)
}

// llviewerregion.cpp, verbatim
void LLViewerRegion::resetMaterialsCapThrottle()
{
    F32 requests_per_sec =  1.0f; // original default;
    if (   mSimulatorFeatures.has("RenderMaterialsCapability")
        && mSimulatorFeatures["RenderMaterialsCapability"].isReal() )
    {
        requests_per_sec = (F32)mSimulatorFeatures["RenderMaterialsCapability"].asReal();
        if ( requests_per_sec == 0.0f )
        {
            requests_per_sec = 1.0f;
            LL_WARNS("Materials")
                << "region '" << getName()
                << "' returned zero for RenderMaterialsCapability; using default "
                << requests_per_sec << " per second"
                << LL_ENDL;
        }
        LL_DEBUGS("Materials") << "region '" << getName()
                               << "' RenderMaterialsCapability " << requests_per_sec
                               << LL_ENDL;
    }
    else
    {
        LL_DEBUGS("Materials")
            << "region '" << getName()
            << "' did not return RenderMaterialsCapability, using default "
            << requests_per_sec << " per second"
            << LL_ENDL;
    }

    mMaterialsCapThrottleTimer.resetWithExpiry( 1.0f / requests_per_sec );
}

U32 LLViewerRegion::getMaxMaterialsPerTransaction() const
{
    U32 max_entries = 50; // original hard coded default
    if (   mSimulatorFeatures.has( "MaxMaterialsPerTransaction" )
        && mSimulatorFeatures[ "MaxMaterialsPerTransaction" ].isInteger())
    {
        max_entries = mSimulatorFeatures[ "MaxMaterialsPerTransaction" ].asInteger();
    }
    return max_entries;
}

// llviewerregion.cpp, verbatim
void LLViewerRegion::applyCacheMiscExtras(LLViewerObject* obj)
{
    LL_PROFILE_ZONE_SCOPED_CATEGORY_DISPLAY;
    llassert(obj);

    U32 local_id = obj->getLocalID();
    auto iter = mImpl->mGLTFOverridesLLSD.find(local_id);
    if (iter != mImpl->mGLTFOverridesLLSD.end())
    {
        // UUID can be inserted null, so backfill the UUID if it was left empty
        if (iter->second.mObjectId.isNull())
        {
            iter->second.mObjectId = obj->getID();
        }
        llassert(iter->second.mGLTFMaterial.size() == iter->second.mSides.size());

        for (auto& side : iter->second.mGLTFMaterial)
        {
            obj->setTEGLTFMaterialOverride(side.first, side.second);
        }
    }
}

// llviewerregion.cpp, verbatim
void LLViewerRegion::setRegionFlags(U64 flags)
{
    mRegionFlags = flags;
}

// llviewerregion.cpp, verbatim
bool LLViewerRegion::canManageEstate() const
{
    return gAgent.isGodlike()
        || isEstateManager()
        || gAgent.getID() == getOwner();
}

//----------------------------------------------------------------------------------------------
// llviewerregion.cpp, verbatim: the land surface, the mini map's parcel lines and map tiles
//----------------------------------------------------------------------------------------------

LLSurface & LLViewerRegion::getLand() const
{
    return *mImpl->mLandp;
}

void LLViewerRegion::renderPropertyLinesOnMinimap(F32 scale_pixels_per_meter, const F32 *parcel_outline_color)
{
    if (mParcelOverlay)
    {
        mParcelOverlay->renderPropertyLinesOnMinimap(scale_pixels_per_meter, parcel_outline_color);
    }
}

// [SL:KB] - Patch: World-MinimapOverlay | Checked: 2012-06-20 (Catznip-3.3)
const LLViewerRegion::tex_matrix_t& LLViewerRegion::getWorldMapTiles() const
{
    if (mWorldMapTiles.empty())
    {
        U32 gridX, gridY;
        grid_from_region_handle(mHandle, &gridX, &gridY);
        U32 totalX = (U32)(getWidth() / REGION_WIDTH_U32);
        if (!totalX) ++totalX; // If this region is too small, still get an image.
        /* TODO: Nonsquare regions?
        U32 totalY(getLength()/REGION_WIDTH_U32);
        if (!totalY) ++totalY; // If this region is too small, still get an image.
        */
        const U32 totalY(totalX);
        mWorldMapTiles.reserve(totalX * totalY);
        for (U32 x = 0; x != totalX; ++x)
            for (U32 y = 0; y != totalY; ++y)
            {
                const std::string map_url = LFSimFeatureHandler::instance().mapServerURL() + llformat("map-1-%d-%d-objects.jpg", gridX + x, gridY + y);
                LLPointer<LLViewerTexture> tex(LLViewerTextureManager::getFetchedTextureFromUrl(map_url, FTT_MAP_TILE, true,
                                                                            LLViewerTexture::BOOST_NONE, LLViewerTexture::LOD_TEXTURE));
                mWorldMapTiles.push_back(tex);
                tex->setBoostLevel(LLViewerTexture::BOOST_MAP);
            }
    }
    return mWorldMapTiles;
}
// [/SL:KB]

// llviewerregion.cpp, verbatim (restored with the status bar)
const std::string LLViewerRegion::getSimAccessString() const
{
    return accessToString(mSimAccess);
}

// static
// llviewerregion.cpp, verbatim
// static
std::string LLViewerRegion::regionFlagsToString(U64 flags)
{
    // llviewerregion.cpp, verbatim
    std::string result;

    if (flags & REGION_FLAGS_SANDBOX)
    {
        result += "Sandbox";
    }

    if (flags & REGION_FLAGS_ALLOW_DAMAGE)
    {
        result += " Not Safe";
    }

    return result;
}

// static
std::string LLViewerRegion::accessToShortString(U8 sim_access)
{
    // llviewerregion.cpp, verbatim
    switch(sim_access)      /* Flawfinder: ignore */
    {
    case SIM_ACCESS_PG:
        return "PG";

    case SIM_ACCESS_MATURE:
        return "M";

    case SIM_ACCESS_ADULT:
        return "A";

    case SIM_ACCESS_MIN:
    default:
        return "U";
    }
}

// static
std::string LLViewerRegion::getAccessIcon(U8 sim_access)
{
    switch(sim_access)
    {
    case SIM_ACCESS_MATURE:
        return "Parcel_M_Dark";

    case SIM_ACCESS_ADULT:
        return "Parcel_R_Light";

    case SIM_ACCESS_PG:
        return "Parcel_PG_Light";

    case SIM_ACCESS_MIN:
    default:
        return "";
    }
}

std::string LLViewerRegion::accessToString(U8 sim_access)
{
    // <FS:ND> Prevent querying LLTrans each frame
    static std::vector<std::string> vcAccess;
    if (vcAccess.empty())
    {
        vcAccess.push_back(LLTrans::getString("SIM_ACCESS_PG"));
        vcAccess.push_back(LLTrans::getString("SIM_ACCESS_MATURE"));
        vcAccess.push_back(LLTrans::getString("SIM_ACCESS_ADULT"));
        vcAccess.push_back(LLTrans::getString("SIM_ACCESS_DOWN"));
        vcAccess.push_back(LLTrans::getString("SIM_ACCESS_MIN"));
    }
    // </FS:ND>

    switch(sim_access)
    {
    case SIM_ACCESS_PG:
        // <FS:ND> Prevent querying LLTrans each frame
        // return LLTrans::getString("SIM_ACCESS_PG");
        return vcAccess[0];
        // </FS:ND>

    case SIM_ACCESS_MATURE:
        // <FS:ND> Prevent querying LLTrans each frame
        // return LLTrans::getString("SIM_ACCESS_MATURE");
        return vcAccess[1];
        // </FS:ND>

    case SIM_ACCESS_ADULT:
        // <FS:ND> Prevent querying LLTrans each frame
        // return LLTrans::getString("SIM_ACCESS_ADULT");
        return vcAccess[2];
        // </FS:ND>

    case SIM_ACCESS_DOWN:
        // <FS:ND> Prevent querying LLTrans each frame
        // return LLTrans::getString("SIM_ACCESS_DOWN");
        return vcAccess[3];
        // </FS:ND>

    case SIM_ACCESS_MIN:
    default:
        // <FS:ND> Prevent querying LLTrans each frame
        // return LLTrans::getString("SIM_ACCESS_MIN");
        return vcAccess[4];
        // </FS:ND>
    }
}

// llviewerregion.cpp, verbatim
// static
void LLViewerRegion::processRegionInfo(LLMessageSystem* msg, void**)
{
    // send it to 'observers'
    // *TODO: switch the floaters to using LLRegionInfoModel
    LL_INFOS() << "Processing region info" << LL_ENDL;
    LLRegionInfoModel::instance().update(msg);
    // CF-PORT-NEXT(REGIONINFO): LLFloaterGodTools::processRegionInfo(msg);
    // CF-PORT-NEXT(REGIONINFO): LLFloaterRegionInfo::processRegionInfo(msg);
}

// llviewerregion.cpp, verbatim but the land height: LLSurface (mImpl->mLandp) is not ported, LLWorld resolves it
void LLViewerRegion::updateReflectionProbes(bool full_update)
{
    // [FIRE-35070] Don't update reflection probes if disabled
    if (LLPipeline::sReflectionProbeLevel == (S32)LLReflectionMap::ProbeLevel::NONE)
    {
        return; // no probes
    }
    // </FS:Beq>
    if (!full_update && mReflectionMaps.empty())
    {
        return;
    }
    LL_PROFILE_ZONE_SCOPED_CATEGORY_DISPLAY;
    const F32 probe_spacing = 32.f;
    const F32 probe_radius = sqrtf((probe_spacing * 0.5f) * (probe_spacing * 0.5f) * 3.f);
    const F32 hover_height = 2.f;

    F32 start = probe_spacing * 0.5f;

    U32 grid_width = (U32)(REGION_WIDTH_METERS / probe_spacing);

    mReflectionMaps.resize(grid_width * grid_width);

    F32 water_height = getWaterHeight();
    LLVector3 origin = getOriginAgent();

    for (U32 i = 0; i < grid_width; ++i)
    {
        F32 x = i * probe_spacing + start;
        for (U32 j = 0; j < grid_width; ++j)
        {
            F32 y = j * probe_spacing + start;

            U32 idx = i * grid_width + j;

            if (mReflectionMaps[idx].isNull())
            {
                mReflectionMaps[idx] = gPipeline.mReflectionMapManager.addProbe();
            }

            if (mReflectionMaps[idx])
            {
                // libcrystalfrost: mImpl->mLandp->resolveHeightRegion(x, y)
                F32 land_height = LLWorld::getInstance()->resolveLandHeightGlobal(getPosGlobalFromRegion(LLVector3(x, y, 0.f)));
                LLVector3 probe_origin = LLVector3(x, y, llmax(water_height, land_height));
                probe_origin.mV[2] += hover_height;
                probe_origin += origin;

                mReflectionMaps[idx]->mOrigin.load3(probe_origin.mV);
                mReflectionMaps[idx]->mRadius = probe_radius;
            }
        }
    }
}

// llviewerregion.cpp, verbatim (the build floater's LLCrossParcelFunctor)
bool LLViewerRegion::objectsCrossParcel(const std::vector<LLBBox>& boxes) const
{
    return mParcelOverlay && mParcelOverlay->encroachesOnNearbyParcel(boxes);
}
