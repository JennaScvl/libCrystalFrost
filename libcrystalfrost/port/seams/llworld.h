/**
 * libcrystalfrost seam standing in for newview/llworld.h.
 *
 * Firestorm's LLWorld owns all LLViewerRegions, water/edge objects, region
 * culling and the land-height queries. In libcrystalfrost the session owns
 * the regions; this seam is the region registry the ported object code
 * looks regions up in (by handle, by host, "is it still listed"), the world
 * queries object interpolation uses, and the per-frame object cache drive
 * (updateRegions -> LLViewerRegion::idleUpdate, requestCacheMisses). Bodies
 * copied from llworld.cpp are marked "verbatim" in seams/llworld.cpp.
 *
 * The session calls LLWorld::createInstance() at startup, after
 * cf::settings::load() (the constructor reads RequestFullRegionCache and
 * ObjectCacheEnabled into LLViewerRegion::sVOCacheCullingEnabled, as
 * Firestorm's LLWorld::LLWorld does), adds regions with
 * addRegion(handle, host, size_x, size_y) where Firestorm does (login,
 * EnableSimulator) and removes them with removeRegion(). Per frame it calls
 * updateRegions() and requestCacheMisses() (see seams/llappviewer.h for the order).
 * TeleportFinish and CrossedRegion add their region through the session
 * (port/cf_teleport.h cf::teleport::addRegion, which calls addRegion() here).
 *
 * This library is derived from the Firestorm viewer and is licensed under
 * the GNU Lesser General Public License, version 2.1.
 */
#ifndef LL_LLWORLD_H
#define LL_LLWORLD_H

#include <functional>
#include <list>

#include <boost/signals2.hpp>

#include "llsingleton.h"
#include "v3dmath.h"
#include "v3math.h"
#include "xform.h"      // SL_MAX_OBJECT_Z
#include "llprimitive.h"    // SL_OBJECT_MAX_HOLLOW_SIZE, SL_OBJECT_MIN_HOLE_SIZE (the build limits below)

class LLHost;
class LLViewerObject;
class LLViewerRegion;
class LLVOAvatar;

class LLWorld : public LLSimpleton<LLWorld>
{
public:
    LLWorld();

    // Firestorm's region creation (llworld.cpp addRegion): replaces a dead/re-hosted region with the same handle,
    // creates the LLViewerRegion and lists it. Owned until removeRegion().
    LLViewerRegion* addRegion(const U64 &region_handle, const LLHost &host, const U32 &region_size_x, const U32 &region_size_y);
    // libcrystalfrost: lists a region the caller created (the list insertion of addRegion above). Owned until removeRegion().
    void addRegion(LLViewerRegion* regionp);
    // Firestorm's removeRegion(host) tail: unlist, clear map objects, delete
    // (~LLViewerRegion kills the region's objects).
    void removeRegion(const LLHost &host);

    LLViewerRegion*         getRegion(const LLHost &host);
    LLViewerRegion*         getRegionFromPosAgent(const LLVector3 &pos);  // verbatim

    // Returns lists of avatar IDs and their world-space positions within a given distance of a point.
    // All arguments are optional. Given containers will be emptied and then filled.
    // Not supplying origin or radius input returns data on all avatars in the known regions.
    // (llworld.h, verbatim; llworld.cpp verbatim minus the coarse-location avatars, see seams/llworld.cpp)
    void getAvatars(
        uuid_vec_t* avatar_ids = NULL,
        std::vector<LLVector3d>* positions = NULL,
        const LLVector3d& relative_to = LLVector3d(), F32 radius = FLT_MAX) const;
// [RLVa:KB] - Checked: RLVa-2.0.1
    bool getAvatar(const LLUUID& idAvatar, LLVector3d& posAvatar) const;
// [/RLVa:KB]
    LLViewerRegion*         getRegionFromPosGlobal(const LLVector3d &pos);
    // llworld.h, verbatim
    LLViewerRegion*         resolveRegionGlobal(LLVector3 &localpos, const LLVector3d &position);
    LLViewerRegion*         resolveRegionAgent(LLVector3 &localpos, const LLVector3 &position);
    LLViewerRegion*         getRegionFromHandle(const U64 &handle);
    LLViewerRegion*         getRegionFromID(const LLUUID& region_id);     // verbatim
    bool                    positionRegionValidGlobal(const LLVector3d& pos);

    LLVector3d              clipToVisibleRegions(const LLVector3d &start_pos, const LLVector3d &end_pos);

    // Firestorm asks the region's LLSurface; the session owns terrain heights and answers through the
    // function it installs (setLandHeightFunction()). 0 until then.
    F32                     resolveLandHeightGlobal(const LLVector3d &position);
    F32                     resolveLandHeightAgent(const LLVector3 &position);   // llworld.cpp, verbatim but the land (see resolveLandHeightGlobal)
    // libcrystalfrost: (region handle, region-local x, y) -> height in metres; false when unknown.
    typedef std::function<bool(U64 region_handle, F32 x, F32 y, F32& height)> land_height_fn_t;
    void                    setLandHeightFunction(land_height_fn_t fn) { mLandHeight = std::move(fn); }
    // CF-PORT-NEXT(session): Firestorm asks the region's LLSurface for the land normal; here it is +Z.
    LLVector3               resolveLandNormalGlobal(const LLVector3d &position);

    // Firestorm: avatar ground/step height (LLVOAvatar::resolveHeightGlobal, getGround). Verbatim except that the
    // land height comes from resolveLandHeightGlobal() (the region's LLSurface is not ported).
    F32 resolveStepHeightGlobal(const LLVOAvatar* avatarp, const LLVector3d &point_a, const LLVector3d &point_b,
                               LLVector3d &intersection, LLVector3 &intersection_normal,
                               LLViewerObject **viewerObjectPtr=NULL);

    // Allow objects to go up to their radius underground.
    F32 getMinAllowedZ(LLViewerObject* object, const LLVector3d &global_pos);

    U32                     getRegionWidthInPoints() const  { return mWidth; }
    F32                     getRegionScale() const          { return mScale; }
    F32                     getRegionWidthInMeters() const  { return mWidthInMeters; }
    F32                     getRegionMinHeight() const      { return -mWidthInMeters; }

    // llworld.h, verbatim: the build and region limits (Second Life defaults; OpenSim grids via refreshLimits()
    // and LFSimFeatureHandler)
    void refreshLimits();// <AW: opensim-limits>
// <FS:CR> Aurora Sim
    void updateLimits(); // <FS:CR> Aurora Sim
// <AW: opensim-limits>
//  F32                     getRegionMaxHeight() const      { return MAX_OBJECT_Z; }
    F32 getRegionMaxHeight() const      { return mRegionMaxHeight; }
    F32 getRegionMinPrimScale() const   { return mRegionMinPrimScale; }
    F32 getRegionMaxPrimScale() const   { return mRegionMaxPrimScale; }
    F32 getRegionMaxPrimScaleNoMesh() const { return mRegionMaxPrimScaleNoMesh; }
    F32 getRegionMaxHollowSize() const  { return mRegionMaxHollowSize; }
    F32 getRegionMinHoleSize() const    { return mRegionMinHoleSize; }
// <FS:CR> Aurora Sim
    int getMaxLinkedPrims() const         { return mMaxLinkedPrims; }
    int getMaxPhysLinkedPrims() const     { return mMaxPhysLinkedPrims; }
    int getMaxInventoryItemsTransfer() const { return mMaxInventoryItemsTransfer; }
    int getAllowRenderName() const           { return mAllowRenderName; }
    bool getAllowMinimap() const             { return mAllowMinimap; }
    bool getAllowPhysicalPrims() const       { return mAllowPhysicalPrims; }
    bool getAllowRenderWater() const         { return mAllowRenderWater; }

    F32 getMaxPrimXPos() const          { return mMaxPrimXPos; }
    F32 getMaxPrimYPos() const          { return mMaxPrimYPos; }
    F32 getMaxPrimZPos() const          { return mMaxPrimZPos; }
    F32 getMinPrimXPos() const          { return mMinPrimXPos; }
    F32 getMinPrimYPos() const          { return mMinPrimYPos; }
    F32 getMinPrimZPos() const          { return mMinPrimZPos; }
    F32 getMaxDragDistance() const      { return mMaxDragDistance; }
    F32 getMaxPhysPrimScale() const     { return mMaxPhysPrimScale; }
    bool getAllowParcelWindLight() const{ return mAllowParcelWindLight; }
    bool getEnableTeenMode() const      { return mEnableTeenMode; }
    bool getEnforceMaxBuild() const     { return mEnforceMaxBuild; }
    bool getLockedDrawDistance() const  { return mLockedDrawDistance; }

    F32 getDrawDistance() const         { return mDrawDistance; }
    F32 getTerrainDetailScale() const   { return mTerrainDetailScale; }

    //setters
    void setRegionMaxHeight(F32 val);
    void setRegionMinPrimScale(F32 val);
    void setRegionMaxPrimScale(F32 val);
    void setRegionMaxPrimScaleNoMesh(F32 val);
    void setRegionMaxHollowSize(F32 val);
    void setRegionMinHoleSize(F32 val);

    void setMaxLinkedPrims(S32 val);
    void setMaxPhysLinkedPrims(S32 val);
    void setMaxInventoryItemsTransfer(S32 val);
    void setAllowRenderName(S32 val);
    void setAllowMinimap(bool val);
    void setAllowPhysicalPrims(bool val);
    void setAllowRenderWater(bool val);

    void setMaxPrimXPos(F32 val);
    void setMaxPrimYPos(F32 val);
    void setMaxPrimZPos(F32 val);
    void setMinPrimXPos(F32 val);
    void setMinPrimYPos(F32 val);
    void setMinPrimZPos(F32 val);
    void setMaxDragDistance(F32 val);
    void setMaxPhysPrimScale(F32 val);
    void setAllowParcelWindLight(bool val);
    void setEnableTeenMode(bool val);
    void setEnforceMaxBuild(bool val);
    void setLockedDrawDistance(bool val);

    void setDrawDistance(F32 val);
    void setTerrainDetailScale(F32 val);
// <FS:CR> Aurora Sim
// </AW: opensim-limits>
    void                    updateRegions(F32 max_update_time);

    void requestCacheMisses();

    U32  getNumOfActiveCachedObjects() const {return mNumOfActiveCachedObjects;}
    void clearAllVisibleObjects();

    void shiftRegions(const LLVector3& offset);
    void updateAgentOffset(const LLVector3d &offset_global);   // llworld.cpp, verbatim (LLAgent::setRegion())
    void updateParticles();     // verbatim (llworld.cpp)

    typedef std::list<LLViewerRegion*> region_list_t;
    const region_list_t& getRegionList() const { return mActiveRegionList; }

    bool isRegionListed(const LLViewerRegion* region) const;

    // llworld.h, verbatim
    typedef boost::signals2::signal<void(LLViewerRegion*)> region_remove_signal_t;
    boost::signals2::connection setRegionRemovedCallback(const region_remove_signal_t::slot_type& cb);


private:
// <AW: opensim-limits>
    F32 mRegionMaxHeight;
    F32 mRegionMinPrimScale;
    F32 mRegionMaxPrimScale;
    F32 mRegionMaxPrimScaleNoMesh;
    F32 mRegionMaxHollowSize;
    F32 mRegionMinHoleSize;
// <FS:CR> Aurora Sim
    S32 mMaxLinkedPrims;
    S32 mMaxPhysLinkedPrims;
    S32 mMaxInventoryItemsTransfer;
    S32 mAllowRenderName;
    bool mAllowMinimap;
    bool mAllowPhysicalPrims;
    bool mAllowRenderWater;

    F32     mMaxPrimXPos;
    F32     mMaxPrimYPos;
    F32     mMaxPrimZPos;
    F32     mMinPrimXPos;
    F32     mMinPrimYPos;
    F32     mMinPrimZPos;
    F32     mMaxDragDistance;
    F32     mMaxPhysPrimScale;
    bool    mAllowParcelWindLight;
    bool    mEnableTeenMode;
    bool    mEnforceMaxBuild;
    bool    mLockedDrawDistance;

    F32 mDrawDistance;
    F32 mTerrainDetailScale;
// <FS:CR> Aurora Sim
    bool mLimitsNeedRefresh;
// </AW: opensim-limits>
    region_remove_signal_t mRegionRemovedSignal;    // llworld.h, verbatim
    region_list_t   mActiveRegionList;
    region_list_t   mRegionList;
    region_list_t   mVisibleRegionList;
    region_list_t   mCulledRegionList;

    // Firestorm: static U32 mWidth = 256; static const F32 mScale = 1.f; static F32 mWidthInMeters = mWidth * mScale.
    U32 mWidth;
    F32 mScale;
    F32 mWidthInMeters;


    U32 mNumOfActiveCachedObjects;

    land_height_fn_t mLandHeight;
};

#endif // LL_LLWORLD_H
