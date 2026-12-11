/**
 * libcrystalfrost seam standing in for newview/llworld.cpp (see seams/llworld.h).
 *
 * $LicenseInfo:firstyear=2001&license=viewerlgpl$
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

#include "llworld.h"
#include "llselectmgr.h"   // MAX_CHILDREN_PER_TASK, MAX_CHILDREN_PER_PHYSICAL_TASK

#include "llvoavatar.h"

#include "llhost.h"
#include "llregionhandle.h"

#include "llagent.h"
#include "llappviewer.h"
#include "llviewercamera.h"
#include "llviewercontrol.h"
#include "llvieweroctree.h"
#include "llvocache.h"
#include "llviewerobject.h"
#include "llviewerobjectlist.h"
#include "llviewerregion.h"
#include "llviewernetwork.h"   // refreshLimits(): LLGridManager
#include "llinstantmessage.h"  // refreshLimits(): SYSTEM_FROM
#include "llviewerpartsim.h"

// llworld.cpp, verbatim
const S32 WORLD_PATCH_SIZE = 16;

LLWorld::LLWorld() :
    mWidth(256),                          // Firestorm: static U32 LLWorld::mWidth = 256;
    mScale(1.f),                          // Firestorm: const F32 LLWorld::mScale = 1.f;
    mWidthInMeters(REGION_WIDTH_METERS),  // Firestorm: static mWidth * mScale (256 m)
    // <AW: opensim-limits>
    mRegionMaxHeight(SL_MAX_OBJECT_Z),
    mRegionMinPrimScale(SL_MIN_PRIM_SCALE),
    mRegionMaxPrimScale(SL_DEFAULT_MAX_PRIM_SCALE),
    mRegionMaxPrimScaleNoMesh(SL_DEFAULT_MAX_PRIM_SCALE_NO_MESH),
    mRegionMaxHollowSize(SL_OBJECT_MAX_HOLLOW_SIZE),
    mRegionMinHoleSize(SL_OBJECT_MIN_HOLE_SIZE),
    mMaxLinkedPrims(MAX_CHILDREN_PER_TASK),
    mMaxPhysLinkedPrims(MAX_CHILDREN_PER_PHYSICAL_TASK),
    mMaxInventoryItemsTransfer(42),
    mAllowRenderName(2),
    mAllowMinimap(true),
    mAllowPhysicalPrims(true),
    mAllowRenderWater(true),
    mMaxPrimXPos(256.f),
    mMaxPrimYPos(256.f),
    mMaxPrimZPos(SL_MAX_OBJECT_Z),
    mMinPrimXPos(0.f),
    mMinPrimYPos(0.f),
    mMinPrimZPos(SL_MIN_OBJECT_Z),
    mMaxDragDistance(10000.f),
    mMaxPhysPrimScale(SL_DEFAULT_MAX_PRIM_SCALE),
    mAllowParcelWindLight(false),
    mEnableTeenMode(false),
    mEnforceMaxBuild(false),
    mLockedDrawDistance(false),
    mDrawDistance(-1.f),
    mTerrainDetailScale(-1.f),
    mLimitsNeedRefresh(true),
    // </AW: opensim-limits>
    mNumOfActiveCachedObjects(0)
{
    // CF-CUT(GL): edge water objects and the default water texture (water is Unity's)
    LLViewerRegion::sVOCacheCullingEnabled = gSavedSettings.getBOOL("RequestFullRegionCache") && gSavedSettings.getBOOL("ObjectCacheEnabled");
}

// llworld.cpp, verbatim: the build and region limits
void LLWorld::refreshLimits()
{
    if(!LLGridManager::getInstance())
    {
        return;
    }

    mLimitsNeedRefresh = false;
#ifdef OPENSIM // <FS:AW optional opensim support>
    if(LLGridManager::getInstance()->isInOpenSim())
    {
        //llmath/xform.h
        mRegionMaxHeight = OS_MAX_OBJECT_Z; //llmath/xform.h
        mRegionMinPrimScale = OS_MIN_PRIM_SCALE;
        mRegionMaxPrimScale = OS_DEFAULT_MAX_PRIM_SCALE;
        mRegionMaxPrimScaleNoMesh = OS_DEFAULT_MAX_PRIM_SCALE;// no restrictions here
        mRegionMaxHollowSize = OS_OBJECT_MAX_HOLLOW_SIZE;
        mRegionMinHoleSize = OS_OBJECT_MIN_HOLE_SIZE;
// <FS:CR> Aurora Sim
        mMaxPhysPrimScale = OS_DEFAULT_MAX_PRIM_SCALE;
        mMaxLinkedPrims = 10000;
        mMaxPhysLinkedPrims = 10000;
        mMaxInventoryItemsTransfer = 42;
        mAllowRenderName = 2;
        mAllowMinimap = true;
        mAllowPhysicalPrims = true;
        mAllowRenderWater = true;

        mMaxPrimXPos = F32_MAX;
        mMaxPrimYPos = F32_MAX;
        mMaxPrimZPos = OS_MAX_OBJECT_Z;
        mMinPrimXPos = 0.f;
        mMinPrimYPos = 0.f;
        mMinPrimZPos = OS_MIN_OBJECT_Z;
        mMaxDragDistance = 10000.f;
        mAllowParcelWindLight = true;
        mEnableTeenMode = false; //get saved settings?
        mEnforceMaxBuild = false;
        mLockedDrawDistance = false;

        mDrawDistance = -1.f;
        mTerrainDetailScale = -1.f;

        SYSTEM_FROM = "Grid";
// </FS:CR> Aurora Sim
    }
    else
#endif // OPENSIM // <FS:AW optional opensim support>
    {
        //llmath/xform.h
        mRegionMaxHeight = SL_MAX_OBJECT_Z;
        mRegionMinPrimScale = SL_MIN_PRIM_SCALE;
        mRegionMaxPrimScale = SL_DEFAULT_MAX_PRIM_SCALE;
        mRegionMaxPrimScaleNoMesh = SL_DEFAULT_MAX_PRIM_SCALE_NO_MESH;
        //llprimitive/llprimitive.*
        mRegionMaxHollowSize = SL_OBJECT_MAX_HOLLOW_SIZE;
        mRegionMinHoleSize = SL_OBJECT_MIN_HOLE_SIZE;
// <FS:CR> Aurora Sim
        mMaxPhysPrimScale = SL_DEFAULT_MAX_PRIM_SCALE;
        mMaxLinkedPrims = MAX_CHILDREN_PER_TASK;
        mMaxPhysLinkedPrims = MAX_CHILDREN_PER_PHYSICAL_TASK;
        mMaxInventoryItemsTransfer = 42;
        mAllowRenderName = 2;
        mAllowMinimap = true;
        mAllowPhysicalPrims = true;
        mAllowRenderWater = true;

        mMaxPrimXPos = 256.f;
        mMaxPrimYPos = 256.f;
        mMaxPrimZPos = SL_MAX_OBJECT_Z;
        mMinPrimXPos = 0.f;
        mMinPrimYPos = 0.f;
        mMinPrimZPos = SL_MIN_OBJECT_Z;
        mMaxDragDistance = 10000.f;
        mAllowParcelWindLight = false;
        mEnableTeenMode = false; //get saved settings?
        mEnforceMaxBuild = false;
        mLockedDrawDistance = false;

        mDrawDistance = -1.f;
        mTerrainDetailScale = -1.f;

        SYSTEM_FROM = "Second Life";
// </FS:CR> Aurora Sim
    }
    LL_DEBUGS("OS_SETTINGS") << "RegionMaxHeight    " << mRegionMaxHeight << LL_ENDL;
    LL_DEBUGS("OS_SETTINGS") << "RegionMinPrimScale " << mRegionMinPrimScale << LL_ENDL;
    LL_DEBUGS("OS_SETTINGS") << "RegionMaxPrimScale " << mRegionMaxPrimScale << LL_ENDL;
    LL_DEBUGS("OS_SETTINGS") << "RegionMaxHollowSize    " << mRegionMaxHollowSize << LL_ENDL;
    LL_DEBUGS("OS_SETTINGS") << "RegionMinHoleSize  " << mRegionMinHoleSize << LL_ENDL;
}
// <FS:CR> Aurora Sim
void LLWorld::setRegionMaxHeight(F32 val)
{
    if(val <= 0.0f)
        mRegionMaxHeight = OS_MAX_OBJECT_Z;
    else
        mRegionMaxHeight = val;

    setMaxPrimZPos(mRegionMaxHeight);
}

void LLWorld::setRegionMinPrimScale(F32 val)
{
    if(val <= 0.0f)
        mRegionMinPrimScale = OS_MIN_PRIM_SCALE;
    else
        mRegionMinPrimScale = val;
}

void LLWorld::setRegionMaxPrimScale(F32 val)
{
    if(val <= 0.0f)
        mRegionMaxPrimScale = OS_DEFAULT_MAX_PRIM_SCALE;
    else
        mRegionMaxPrimScale = val;
}

void LLWorld::setRegionMaxPrimScaleNoMesh(F32 val)
{
    if(val <= 0.0f)
        mRegionMaxPrimScaleNoMesh = OS_DEFAULT_MAX_PRIM_SCALE;
    else
        mRegionMaxPrimScaleNoMesh = val;
}

void LLWorld::setRegionMaxHollowSize(F32 val)
{
    if(val <= 0.0f)
        mRegionMaxHollowSize = OS_OBJECT_MAX_HOLLOW_SIZE;
    else
        mRegionMaxHollowSize = val;
}

void LLWorld::setRegionMinHoleSize(F32 val)
{
    if(val <= 0.0f)
        mRegionMinHoleSize = OS_OBJECT_MIN_HOLE_SIZE;
    else
        mRegionMinHoleSize = val;
}

void LLWorld::setMaxPhysPrimScale(F32 val)
{
    if(val <= 0.0f)
        mMaxPhysPrimScale = mRegionMaxPrimScale;
    else
        mMaxPhysPrimScale = val;
}

void LLWorld::setMaxDragDistance(F32 val)
{
    if(val <= 0.0f)
        mMaxDragDistance = gSavedSettings.getF32("MaxDragDistance");
    else
        mMaxDragDistance = val;
}

void LLWorld::setMaxLinkedPrims(S32 val)
{
    if(val < 0)
        mMaxLinkedPrims = 10000;
    else
        mMaxLinkedPrims = val;
}

void LLWorld::setMaxPhysLinkedPrims(S32 val)
{
    if(val < 0)
        mMaxPhysLinkedPrims = 10000;
    else
        mMaxPhysLinkedPrims = val;
}

void LLWorld::setMaxInventoryItemsTransfer(S32 val)
{
    if(val < 0)
        mMaxInventoryItemsTransfer = 42;
    else
        mMaxInventoryItemsTransfer = val;
}

void LLWorld::setMaxPrimXPos(F32 val)
{
    if(val <= 0.0f)
        mMaxPrimXPos = F32_MAX;
    else
        mMaxPrimXPos = val;
}

void LLWorld::setMaxPrimYPos(F32 val)
{
    if(val <= 0.0f)
        mMaxPrimYPos = F32_MAX;
    else
        mMaxPrimYPos = val;
}

void LLWorld::setMaxPrimZPos(F32 val)
{
    if(val <= 0.0f)
        mMaxPrimZPos = F32_MAX;
    else
        mMaxPrimZPos = val;
}

void LLWorld::setMinPrimXPos(F32 val)
{
    if(val < 0.0f)
        mMinPrimXPos = 0.0f;
    else
        mMinPrimXPos = val;
}

void LLWorld::setMinPrimYPos(F32 val)
{
    if(val < 0.0f)
        mMinPrimYPos = 0.0f;
    else
        mMinPrimYPos = val;
}

void LLWorld::setMinPrimZPos(F32 val)
{
    // <FS:Ansariel> OpenSim limits
    //if(val < 0.0f)
    //  mMinPrimZPos = 0.0f;
    F32 min_limit = SL_MIN_OBJECT_Z;
#if OPENSIM
    if (LLGridManager::instance().isInOpenSim())
    {
        min_limit = OS_MIN_OBJECT_Z;
    }
#endif
    if(val < min_limit)
        mMinPrimZPos = min_limit;
    // <FS:Ansariel>
    else
        mMinPrimZPos = val;
}

void LLWorld::setDrawDistance(F32 val)
{
    if(val < 0.0f)
        mDrawDistance = -1.f;
    else
        mDrawDistance = val;
}

void LLWorld::setTerrainDetailScale(F32 val)
{
    if(val < 0.0f)
        mTerrainDetailScale = -1.f;
    else
        mTerrainDetailScale = val;
}

void LLWorld::setAllowMinimap(bool val)         { mAllowMinimap = val; }
void LLWorld::setAllowPhysicalPrims(bool val)   { mAllowPhysicalPrims = val; }
void LLWorld::setAllowRenderWater(bool val)     { mAllowRenderWater = val; }
void LLWorld::setAllowParcelWindLight(bool val) { mAllowParcelWindLight = val; }
void LLWorld::setEnableTeenMode(bool val)       { mEnableTeenMode = val; }
void LLWorld::setEnforceMaxBuild(bool val)      { mEnforceMaxBuild = val; }
void LLWorld::setLockedDrawDistance(bool val)   { mLockedDrawDistance = val; }
void LLWorld::setAllowRenderName(S32 val)       { mAllowRenderName = val; }

void LLWorld::updateLimits()
{
    // CF-CUT(UI): the body refreshes UI from the limits (gFloaterTools->updateToolsSizeLimits(), the mini map floater,
    // the region's water rebuild); only LLPanelOpenRegionSettings (not ported) calls it.
}
// </FS:CR> Aurora Sim
// </opensim-limits>

// verbatim except the marked cuts
LLViewerRegion* LLWorld::addRegion(const U64 &region_handle, const LLHost &host, const U32 &region_size_x, const U32 &region_size_y)
{
    // <AW: opensim-limits>
    if(mLimitsNeedRefresh)
    {
        refreshLimits();
    }
// </AW: opensim-limits>

    LL_INFOS() << "Add region with handle: " << region_handle << " on host " << host << LL_ENDL;
    LLViewerRegion *regionp = getRegionFromHandle(region_handle);
    std::string seedUrl;
    if (regionp)
    {
        LLHost old_host = regionp->getHost();
        // region already exists!
        if (host == old_host && regionp->isAlive())
        {
            // This is a duplicate for the same host and it's alive, don't bother.
            LL_INFOS() << "Region already exists and is alive, using existing region" << LL_ENDL;
            return regionp;
        }

        if (host != old_host)
        {
            LL_WARNS() << "LLWorld::addRegion exists, but old host " << old_host
                    << " does not match new host " << host
                    << ", removing old region and creating new" << LL_ENDL;
        }
        if (!regionp->isAlive())
        {
            LL_WARNS() << "LLWorld::addRegion exists, but isn't alive. Removing old region and creating new" << LL_ENDL;
        }

        // Save capabilities seed URL
        seedUrl = regionp->getCapability("Seed");

        // Kill the old host, and then we can continue on and add the new host.  We have to kill even if the host
        // matches, because all the agent state for the new camera is completely different.
        removeRegion(old_host);
    }
    else
    {
        LL_INFOS() << "Region does not exist, creating new one" << LL_ENDL;
    }

    U32 iindex = 0;
    U32 jindex = 0;
// <FS:CR> Aurora Sim
    mWidth = region_size_x;  //MegaRegion
    mWidthInMeters = mWidth * mScale; //MegaRegion
// </FS:CR> Aurora Sim
    from_region_handle(region_handle, &iindex, &jindex);
// <FS:CR> Aurora Sim
    //S32 x = (S32)(iindex/mWidth);
    //S32 y = (S32)(jindex/mWidth);
    S32 x = (S32)(iindex/256); //MegaRegion
    S32 y = (S32)(jindex/256); //MegaRegion
// </FS:CR> Aurora Sim
    LL_INFOS() << "Adding new region (" << x << ":" << y << ")"
        << " on host: " << host << LL_ENDL;


    LLVector3d origin_global;

    origin_global = from_region_handle(region_handle);

    regionp = new LLViewerRegion(region_handle,
                                    host,
                                    mWidth,
                                    WORLD_PATCH_SIZE,
                                    getRegionWidthInMeters() );
    if (!regionp)
    {
        LL_ERRS() << "Unable to create new region!" << LL_ENDL;
    }

    if ( !seedUrl.empty() )
    {
        regionp->setCapability("Seed", seedUrl);
    }

    mRegionList.push_back(regionp);
    mActiveRegionList.push_back(regionp);
    mCulledRegionList.push_back(regionp);


    // CF-CUT(MISC): connect the 8 neighbours (regionp->connectNeighbor(neighborp, dir) over gDirAxes, Aurora/var-region
    //               edge walk): neighbour links are LLSurface terrain stitching, which is the session's.

    // CF-CUT(GL): updateWaterObjects(); (edge/hole water objects)

    // CF-PORT-NEXT(session): <AW: opensim-limits> if(mLimitsNeedRefresh) refreshLimits();

    return regionp;
}


void LLWorld::addRegion(LLViewerRegion* regionp)
{
    // llworld.cpp LLWorld::addRegion(handle, host, size_x, size_y), list insertion
    mRegionList.push_back(regionp);
    mActiveRegionList.push_back(regionp);
    mCulledRegionList.push_back(regionp);
}

void LLWorld::removeRegion(const LLHost &host)
{
    U32 x, y;

    LLViewerRegion *regionp = getRegion(host);
    if (!regionp)
    {
        LL_WARNS() << "Trying to remove region that doesn't exist!" << LL_ENDL;
        return;
    }

    if (regionp == gAgent.getRegion())
    {
        // CF-CUT(MISC): RegionDump / agent position / regions visited / gFrameTimeSeconds diagnostics

        LL_WARNS() << "Disabling region " << regionp->getName() << " that agent is in!" << LL_ENDL;
        // CF-PORT-NEXT(session): LLAppViewer::instance()->forceDisconnect(LLTrans::getString("YouHaveBeenDisconnected"));
        //                        (the session ends with a disconnect error here)

        regionp->saveObjectCache() ; //force to save objects here in case that the object cache is about to be destroyed.
        return;
    }

    from_region_handle(regionp->getHandle(), &x, &y);
    LL_INFOS() << "Removing region " << x << ":" << y << LL_ENDL;

    mRegionList.remove(regionp);
    mActiveRegionList.remove(regionp);
    mCulledRegionList.remove(regionp);
    mVisibleRegionList.remove(regionp);

    mRegionRemovedSignal(regionp);
    // CF-CUT(MISC): updateWaterObjects();

    //double check all objects of this region are removed.
    gObjectList.clearAllMapObjectsInRegion(regionp) ;
    //llassert_always(!gObjectList.hasMapObjectInRegion(regionp)) ;

    delete regionp; // Delete last to prevent use after free
}

// llworld.cpp, verbatim
boost::signals2::connection LLWorld::setRegionRemovedCallback(const region_remove_signal_t::slot_type& cb)
{
    return mRegionRemovedSignal.connect(cb);
}

// verbatim
LLViewerRegion* LLWorld::getRegion(const LLHost &host)
{
    for (region_list_t::iterator iter = mRegionList.begin();
         iter != mRegionList.end(); ++iter)
    {
        LLViewerRegion* regionp = *iter;
        if (regionp->getHost() == host)
        {
            return regionp;
        }
    }
    return NULL;
}

// verbatim
// llworld.cpp, verbatim but for the cut marked
void LLWorld::getAvatars(uuid_vec_t* avatar_ids, std::vector<LLVector3d>* positions, const LLVector3d& relative_to, F32 radius) const
{
    F32 radius_squared = radius * radius;

    if(avatar_ids != NULL)
    {
        avatar_ids->clear();
    }
    if(positions != NULL)
    {
        positions->clear();
    }
    // get the list of avatars from the character list first, so distances are correct
    // when agent is above 1020m and other avatars are nearby
    for (LLCharacter* character : LLCharacter::sInstances)
    {
        LLVOAvatar* avatar = (LLVOAvatar*)character;
        if (!avatar->isDead() && !avatar->mIsDummy && !avatar->isOrphaned())
        {
            LLVector3d pos_global = avatar->getPositionGlobal();
            LLUUID uuid = avatar->getID();

            if (!uuid.isNull()
                && dist_vec_squared(pos_global, relative_to) <= radius_squared)
            {
                if (positions != NULL)
                {
                    positions->push_back(pos_global);
                }
                if (avatar_ids != NULL)
                {
                    avatar_ids->push_back(uuid);
                }
            }
        }
    }

    // region avatars added for situations where radius is greater than RenderFarClip
    // CF-PORT-NEXT(COARSE): each region's mMapAvatars / mMapAvatarIDs (CoarseLocationUpdate, the avatars beyond draw
    //             distance) are not kept by the region seam yet.
}

// llworld.cpp, verbatim
LLViewerRegion* LLWorld::getRegionFromPosAgent(const LLVector3 &pos)
{
    return getRegionFromPosGlobal(gAgent.getPosGlobalFromAgent(pos));
}

LLViewerRegion* LLWorld::getRegionFromPosGlobal(const LLVector3d &pos)
{
    for (region_list_t::iterator iter = mRegionList.begin();
         iter != mRegionList.end(); ++iter)
    {
        LLViewerRegion* regionp = *iter;
        if (regionp->pointInRegionGlobal(pos))
        {
            return regionp;
        }
    }
    return NULL;
}

// verbatim
LLVector3d  LLWorld::clipToVisibleRegions(const LLVector3d &start_pos, const LLVector3d &end_pos)
{
    if (positionRegionValidGlobal(end_pos))
    {
        return end_pos;
    }

    LLViewerRegion* regionp = getRegionFromPosGlobal(start_pos);
    if (!regionp)
    {
        return start_pos;
    }

    LLVector3d delta_pos = end_pos - start_pos;
    LLVector3d delta_pos_abs;
    delta_pos_abs.setVec(delta_pos);
    delta_pos_abs.abs();

    LLVector3 region_coord = regionp->getPosRegionFromGlobal(end_pos);
    F64 clip_factor = 1.0;
    F32 region_width = regionp->getWidth();
    if (region_coord.mV[VX] < 0.f)
    {
        if (region_coord.mV[VY] < region_coord.mV[VX])
        {
            // clip along y -
            clip_factor = -(region_coord.mV[VY] / delta_pos_abs.mdV[VY]);
        }
        else
        {
            // clip along x -
            clip_factor = -(region_coord.mV[VX] / delta_pos_abs.mdV[VX]);
        }
    }
    else if (region_coord.mV[VX] > region_width)
    {
        if (region_coord.mV[VY] > region_coord.mV[VX])
        {
            // clip along y +
            clip_factor = (region_coord.mV[VY] - region_width) / delta_pos_abs.mdV[VY];
        }
        else
        {
            //clip along x +
            clip_factor = (region_coord.mV[VX] - region_width) / delta_pos_abs.mdV[VX];
        }
    }
    else if (region_coord.mV[VY] < 0.f)
    {
        // clip along y -
        clip_factor = -(region_coord.mV[VY] / delta_pos_abs.mdV[VY]);
    }
    else if (region_coord.mV[VY] > region_width)
    {
        // clip along y +
        clip_factor = (region_coord.mV[VY] - region_width) / delta_pos_abs.mdV[VY];
    }

    // clamp to within region dimensions
    LLVector3d final_region_pos = LLVector3d(region_coord) - (delta_pos * clip_factor);
    final_region_pos.mdV[VX] = llclamp(final_region_pos.mdV[VX], 0.0,
                                       (F64)(region_width - F_ALMOST_ZERO));
    final_region_pos.mdV[VY] = llclamp(final_region_pos.mdV[VY], 0.0,
                                       (F64)(region_width - F_ALMOST_ZERO));
    final_region_pos.mdV[VZ] = llclamp(final_region_pos.mdV[VZ], 0.0,
                                       (F64)(LLWorld::getInstance()->getRegionMaxHeight() - F_ALMOST_ZERO));
    return regionp->getPosGlobalFromRegion(LLVector3(final_region_pos));
}

// verbatim
LLViewerRegion* LLWorld::getRegionFromID(const LLUUID& region_id)
{
    for (region_list_t::iterator iter = mRegionList.begin();
         iter != mRegionList.end(); ++iter)
    {
        LLViewerRegion* regionp = *iter;
        if (regionp->getRegionID() == region_id)
        {
            return regionp;
        }
    }
    return NULL;
}

// verbatim
LLViewerRegion* LLWorld::getRegionFromHandle(const U64 &handle)
{
// <FS:CR> Aurora Sim
    U32 x, y;
    from_region_handle(handle, &x, &y);
// </FS:CR> Aurora Sim

    for (region_list_t::iterator iter = mRegionList.begin();
         iter != mRegionList.end(); ++iter)
    {
        LLViewerRegion* regionp = *iter;
// <FS:CR> Aurora Sim
        //if (regionp->getHandle() == handle)
        U32 checkRegionX, checkRegionY;
        F32 checkRegionWidth = regionp->getWidth();
        from_region_handle(regionp->getHandle(), &checkRegionX, &checkRegionY);

        if (x >= checkRegionX && x < (checkRegionX + checkRegionWidth) &&
            y >= checkRegionY && y < (checkRegionY + checkRegionWidth))
// <FS:CR> Aurora Sim
        {
            return regionp;
        }
    }
    return NULL;
}

// verbatim
bool LLWorld::positionRegionValidGlobal(const LLVector3d &pos_global)
{
    for (region_list_t::iterator iter = mRegionList.begin();
         iter != mRegionList.end(); ++iter)
    {
        LLViewerRegion* regionp = *iter;
        if (regionp->pointInRegionGlobal(pos_global))
        {
            return true;
        }
    }
    return false;
}

// verbatim
// Allow objects to go up to their radius underground.
F32 LLWorld::getMinAllowedZ(LLViewerObject* object, const LLVector3d &global_pos)
{
    F32 land_height = resolveLandHeightGlobal(global_pos);
    F32 radius = 0.5f * object->getScale().length();
    return land_height - radius;
}

// llworld.cpp; the region's land (LLSurface) is not ported: resolveLandHeightGlobal() answers for it
F32 LLWorld::resolveLandHeightAgent(const LLVector3 &pos)
{
    LLViewerRegion *regionp = getRegionFromPosAgent(pos);
    if (regionp)
    {
        // return regionp->getLand().resolveHeightRegion(regionp->getPosRegionFromAgent(pos));
        return resolveLandHeightGlobal(regionp->getPosGlobalFromRegion(regionp->getPosRegionFromAgent(pos)));
    }
    return 0.f;
}

F32 LLWorld::resolveLandHeightGlobal(const LLVector3d &pos_global)
{
    LLViewerRegion *regionp = getRegionFromPosGlobal(pos_global);
    if (regionp)
    {
        // return regionp->getLand().resolveHeightGlobal(pos_global);
        // libcrystalfrost: terrain heights live in the session's cf::Region (see setLandHeightFunction()).
        F32 height = 0.f;
        const LLVector3 pos_region = regionp->getPosRegionFromGlobal(pos_global);
        if (mLandHeight && mLandHeight(regionp->getHandle(), pos_region.mV[VX], pos_region.mV[VY], height))
        {
            return height;
        }
        return 0.0f;
    }
    return 0.0f;
}

LLVector3 LLWorld::resolveLandNormalGlobal(const LLVector3d &pos_global)
{
    LLViewerRegion *regionp = getRegionFromPosGlobal(pos_global);
    if (!regionp)
    {
        return LLVector3::z_axis;
    }

    // CF-PORT-NEXT(session): return regionp->getLand().resolveNormalGlobal(pos_global);
    return LLVector3::z_axis;
}

F32 LLWorld::resolveStepHeightGlobal(const LLVOAvatar* avatarp, const LLVector3d &point_a, const LLVector3d &point_b,
                               LLVector3d &intersection, LLVector3 &intersection_normal,
                               LLViewerObject **viewerObjectPtr)
{
    // initialize return value to null
    if (viewerObjectPtr)
    {
        *viewerObjectPtr = NULL;
    }

    LLViewerRegion *regionp = getRegionFromPosGlobal(point_a);
    if (!regionp)
    {
        // We're outside the world
        intersection = 0.5f * (point_a + point_b);
        intersection_normal.setVec(0.0f, 0.0f, 1.0f);
        return 0.5f;
    }

    // calculate the length of the segment
    F32 segment_length = (F32)((point_a - point_b).length());
    if (0.0f == segment_length)
    {
        intersection = point_a;
        intersection_normal.setVec(0.0f, 0.0f, 1.0f);
        return segment_length;
    }

    // get land height
    // Note: we assume that the line is parallel to z-axis here
    LLVector3d land_intersection = point_a;
    F32 normalized_land_distance;

    land_intersection.mdV[VZ] = resolveLandHeightGlobal(point_a);   // regionp->getLand().resolveHeightGlobal(point_a)
    normalized_land_distance = (F32)(point_a.mdV[VZ] - land_intersection.mdV[VZ]) / segment_length;
    intersection = land_intersection;
    intersection_normal = resolveLandNormalGlobal(land_intersection);

    if (avatarp && !avatarp->mFootPlane.isExactlyClear())
    {
        LLVector3 foot_plane_normal(avatarp->mFootPlane.mV);
        LLVector3 start_pt = avatarp->getRegion()->getPosRegionFromGlobal(point_a);
        // added 0.05 meters to compensate for error in foot plane reported by Havok
        F32 norm_dist_from_plane = ((start_pt * foot_plane_normal) - avatarp->mFootPlane.mV[VW]) + 0.05f;
        norm_dist_from_plane = llclamp(norm_dist_from_plane / segment_length, 0.f, 1.f);
        if (norm_dist_from_plane < normalized_land_distance)
        {
            // collided with object before land
            normalized_land_distance = norm_dist_from_plane;
            intersection = point_a;
            intersection.mdV[VZ] -= norm_dist_from_plane * segment_length;
            intersection_normal = foot_plane_normal;
        }
        else
        {
            intersection = land_intersection;
            intersection_normal = resolveLandNormalGlobal(land_intersection);
        }
    }

    return normalized_land_distance;
}

// verbatim
void LLWorld::updateParticles()
{
    LLViewerPartSim::getInstance()->updateSimulation();
}

// llworld.cpp, verbatim
void LLWorld::updateAgentOffset(const LLVector3d &offset_global)
{
#if 0
    for (region_list_t::iterator iter = mRegionList.begin();
         iter != mRegionList.end(); ++iter)
    {
        LLViewerRegion* regionp = *iter;
        regionp->setAgentOffset(offset_global);
    }
#endif
}

// llworld.cpp, verbatim
void LLWorld::shiftRegions(const LLVector3& offset)
{
    LL_PROFILE_ZONE_SCOPED_CATEGORY_PIPELINE;
    for (region_list_t::const_iterator i = getRegionList().begin(); i != getRegionList().end(); ++i)
    {
        LLViewerRegion* region = *i;
        region->updateRenderMatrix();
    }
    LLViewerPartSim::getInstance()->shift(offset);
}

// verbatim
static LLTrace::SampleStatHandle<> sNumActiveCachedObjects("numactivecachedobjects", "Number of objects loaded from cache");

void LLWorld::updateRegions(F32 max_update_time)
{
    LL_PROFILE_ZONE_SCOPED;
    LLTimer update_timer;
    mNumOfActiveCachedObjects = 0;

    if(LLViewerCamera::getInstance()->isChanged())
    {
        LLViewerRegion::sLastCameraUpdated = LLViewerOctreeEntryData::getCurrentFrame() + 1;
    }
    LLViewerRegion::calcNewObjectCreationThrottle();
    if(LLViewerRegion::isNewObjectCreationThrottleDisabled())
    {
        max_update_time = llmax(max_update_time, 1.0f); //seconds, loosen the time throttle.
    }

    F32 max_time = llmin((F32)(max_update_time - update_timer.getElapsedTimeF32()), max_update_time * 0.25f);
    //update the self avatar region
    LLViewerRegion* self_regionp = gAgent.getRegion();
    if(self_regionp)
    {
        self_regionp->idleUpdate(max_time);
    }

    //sort regions by its mLastUpdate
    //smaller mLastUpdate first to make sure every region has chance to get updated.
    LLViewerRegion::region_priority_list_t region_list;
    for (region_list_t::iterator iter = mRegionList.begin();
         iter != mRegionList.end(); ++iter)
    {
        LLViewerRegion* regionp = *iter;
        if(regionp != self_regionp)
        {
            region_list.insert(regionp);
        }
        mNumOfActiveCachedObjects += regionp->getNumOfActiveCachedObjects();
    }

    // Perform idle time updates for the regions (and associated surfaces)
    for (LLViewerRegion::region_priority_list_t::iterator iter = region_list.begin();
         iter != region_list.end(); ++iter)
    {
        if(max_time > 0.f)
        {
            max_time = llmin((F32)(max_update_time - update_timer.getElapsedTimeF32()), max_update_time * 0.25f);
        }

        if(max_time > 0.f)
        {
            (*iter)->idleUpdate(max_time);
        }
        else
        {
            //perform some necessary but very light updates.
            (*iter)->lightIdleUpdate();
        }
    }

    if(max_time > 0.f)
    {
        max_time = llmin((F32)(max_update_time - update_timer.getElapsedTimeF32()), max_update_time * 0.25f);
    }
    if(max_time > 0.f)
    {
        LLViewerRegion::idleCleanup(max_time);
    }

    sample(sNumActiveCachedObjects, mNumOfActiveCachedObjects);
}

// verbatim
void LLWorld::requestCacheMisses()
{
    for (region_list_t::iterator iter = mRegionList.begin();
         iter != mRegionList.end(); ++iter)
    {
        LLViewerRegion* regionp = *iter;
        regionp->requestCacheMisses();
    }
}

// verbatim
bool LLWorld::isRegionListed(const LLViewerRegion* region) const
{
    region_list_t::const_iterator it = find(mRegionList.begin(), mRegionList.end(), region);
    return it != mRegionList.end();
}

// verbatim except the marked cut
void LLWorld::clearAllVisibleObjects()
{
    for (region_list_t::iterator iter = mRegionList.begin();
         iter != mRegionList.end(); ++iter)
    {
        //clear all cached visible objects.
        (*iter)->clearCachedVisibleObjects();
    }
    // CF-CUT(GL): clearHoleWaterObjects(); clearEdgeWaterObjects(); (water objects are Unity's)
}

// [RLVa:KB] - Checked: RLVa-2.0.1
// llworld.cpp, verbatim but for the coarse locations
bool LLWorld::getAvatar(const LLUUID& idAvatar, LLVector3d& posAvatar) const
{
    for (const LLCharacter* pCharacter : LLCharacter::sInstances)
    {
        const LLVOAvatar* pAvatar = static_cast<const LLVOAvatar*>(pCharacter);
        if ( (!pAvatar->isDead()) && (!pAvatar->mIsDummy) && (!pAvatar->isOrphaned()) && (idAvatar == pAvatar->getID()) )
        {
            posAvatar = pAvatar->getPositionGlobal();
            return true;
        }
    }

    // CF-PORT-NEXT(COARSE): each region's mMapAvatarIDs / mMapAvatars (CoarseLocationUpdate)

    return false;
}
// [/RLVa:KB]

// llworld.cpp, verbatim
LLViewerRegion* LLWorld::resolveRegionGlobal(LLVector3 &pos_region, const LLVector3d &pos_global)
{
    LLViewerRegion *regionp = getRegionFromPosGlobal(pos_global);

    if (regionp)
    {
        pos_region = regionp->getPosRegionFromGlobal(pos_global);
        return regionp;
    }

    return NULL;
}

// llworld.cpp, verbatim
LLViewerRegion* LLWorld::resolveRegionAgent(LLVector3 &pos_region, const LLVector3 &pos_agent)
{
    LLVector3d pos_global = gAgent.getPosGlobalFromAgent(pos_agent);
    LLViewerRegion *regionp = getRegionFromPosGlobal(pos_global);

    if (regionp)
    {
        pos_region = regionp->getPosRegionFromGlobal(pos_global);
        return regionp;
    }

    return NULL;
}

// llworld.h/.cpp <FS:CR> Aurora Sim: the SL values of mMaxLinkedPrims / mMaxPhysLinkedPrims (LLWorld's constructor).
// CF-PORT-NEXT(OPENSIM): refreshLimits() changes them on OpenSim grids.
