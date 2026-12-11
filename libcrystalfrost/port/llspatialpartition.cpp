/**
 * @file llspatialpartition.cpp
 * @brief LLSpatialGroup class implementation and supporting functions
 *
 * $LicenseInfo:firstyear=2003&license=viewerlgpl$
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

#include "llspatialpartition.h"
#include "cf_render_bridge.h"     // libcrystalfrost: renderer hooks (group destroyed)

#include "llappviewer.h"
#include "llimageworker.h"
#include "llviewerwindow.h"
#include "llviewerobjectlist.h"
#include "llvovolume.h"
#include "llvolume.h"
#include "llvolumeoctree.h"
#include "llviewercamera.h"
#include "llface.h"
// CF-CUT(UI): llfloatertools.h (picking, cut below)
#include "llviewercontrol.h"
#include "llviewerregion.h"
#include "llcamera.h"
#include "pipeline.h"
#include "llmeshrepository.h"
#include "llrender.h"
#include "lldrawpool.h"
#include "lloctree.h"
// CF-CUT(GL): llphysicsshapebuilderutil.h (physics shape rendering, cut below)
#include "llvoavatar.h"
#include "llvolumemgr.h"
#include "llcontrolavatar.h"

// CF-CUT(GL): llvotree.h (trees are not rendered by the batching path)
// <FS:Beq> improved normals debug
#include "llformat.h"
#include "llselectmgr.h"
#include "llfloatertools.h"     // LLOctreeIntersect: gFloaterTools
// </FS:Beq>

extern bool gShiftFrame;

static U32 sZombieGroups = 0;
U32 LLSpatialGroup::sNodeCount = 0;

bool LLSpatialGroup::sNoDelete = false;

static F32 sLastMaxTexPriority = 1.f;
static F32 sCurMaxTexPriority = 1.f;

// enable expensive sanity checks around redundant drawable and group insertion to LLCullResult
#define LL_DEBUG_CULL_RESULT 0

//static counter for frame to switch LOD on

void sg_assert(bool expr)
{
#if LL_OCTREE_PARANOIA_CHECK
    if (!expr)
    {
        LL_ERRS() << "Octree invalid!" << LL_ENDL;
    }
#endif
}

//returns:
//  0 if sphere and AABB are not intersecting
//  1 if they are
//  2 if AABB is entirely inside sphere

S32 LLSphereAABB(const LLVector3& center, const LLVector3& size, const LLVector3& pos, const F32 &rad)
{
    S32 ret = 2;

    LLVector3 min = center - size;
    LLVector3 max = center + size;
    for (U32 i = 0; i < 3; i++)
    {
        if (min.mV[i] > pos.mV[i] + rad ||
            max.mV[i] < pos.mV[i] - rad)
        {   //totally outside
            return 0;
        }

        if (min.mV[i] < pos.mV[i] - rad ||
            max.mV[i] > pos.mV[i] + rad)
        {   //intersecting
            ret = 1;
        }
    }

    return ret;
}

LLSpatialGroup::~LLSpatialGroup()
{
    /*if (sNoDelete)
    {
        LL_ERRS() << "Illegal deletion of LLSpatialGroup!" << LL_ENDL;
    }*/

    // CF-CUT(GL): if (gDebugGL) gPipeline.checkReferences(this);

    if (hasState(DEAD))
    {
        sZombieGroups--;
    }

    sNodeCount--;

    // libcrystalfrost: the renderer drops the group.
    cf::render::bridge().onSpatialGroupDestroyed(this);

    clearDrawMap();
}

void LLSpatialGroup::clearDrawMap()
{
    // libcrystalfrost: the renderer drops the group's draws (it may not be rebuilt).
    if (!mDrawMap.empty())
    {
        cf::render::bridge().onSpatialGroupDrawsCleared(this);
    }
    mDrawMap.clear();
}

bool LLSpatialGroup::isHUDGroup() const
{
    if (hasState(DEAD))
        return false;

    LLSpatialPartition* part = (LLSpatialPartition*)mSpatialPartition;
    return part && part->isHUDPartition();
}

void LLSpatialGroup::validate()
{
    ll_assert_aligned(this,64);
#if LL_OCTREE_PARANOIA_CHECK

    sg_assert(!isState(DIRTY));
    sg_assert(!isDead());

    LLVector4a myMin;
    myMin.setSub(mBounds[0], mBounds[1]);
    LLVector4a myMax;
    myMax.setAdd(mBounds[0], mBounds[1]);

    validateDrawMap();

    for (element_iter i = getDataBegin(); i != getDataEnd(); ++i)
    {
        LLDrawable* drawable = *i;
        sg_assert(drawable->getSpatialGroup() == this);
        if (drawable->getSpatialBridge())
        {
            sg_assert(drawable->getSpatialBridge() == getSpatialPartition()->asBridge());
        }

        /*if (drawable->isSpatialBridge())
        {
            LLSpatialPartition* part = drawable->asPartition();
            if (!part)
            {
                LL_ERRS() << "Drawable reports it is a spatial bridge but not a partition." << LL_ENDL;
            }
            LLSpatialGroup* group = (LLSpatialGroup*) part->mOctree->getListener(0);
            group->validate();
        }*/
    }

    for (U32 i = 0; i < mOctreeNode->getChildCount(); ++i)
    {
        LLSpatialGroup* group = (LLSpatialGroup*) mOctreeNode->getChild(i)->getListener(0);

        group->validate();

        //ensure all children are enclosed in this node
        LLVector4a center = group->mBounds[0];
        LLVector4a size = group->mBounds[1];

        LLVector4a min;
        min.setSub(center, size);
        LLVector4a max;
        max.setAdd(center, size);

        for (U32 j = 0; j < 3; j++)
        {
            sg_assert(min[j] >= myMin[j]-0.02f);
            sg_assert(max[j] <= myMax[j]+0.02f);
        }
    }

#endif
}

void LLSpatialGroup::validateDrawMap()
{
#if LL_OCTREE_PARANOIA_CHECK
    for (draw_map_t::iterator i = mDrawMap.begin(); i != mDrawMap.end(); ++i)
    {
        LLSpatialGroup::drawmap_elem_t& draw_vec = i->second;
        for (drawmap_elem_t::iterator j = draw_vec.begin(); j != draw_vec.end(); ++j)
        {
            LLDrawInfo& params = **j;

            params.validate();
        }
    }
#endif
}

bool LLSpatialGroup::updateInGroup(LLDrawable *drawablep, bool immediate)
{
    LL_PROFILE_ZONE_SCOPED;
    drawablep->updateSpatialExtents();

    OctreeNode* parent = mOctreeNode->getOctParent();

    if (mOctreeNode->isInside(drawablep->getPositionGroup()) &&
        (mOctreeNode->contains(drawablep->getEntry()) ||
         (drawablep->getBinRadius() > mOctreeNode->getSize()[0] &&
                parent && parent->getElementCount() >= gOctreeMaxCapacity)))
    {
        unbound();
        setState(OBJECT_DIRTY);
        //setState(GEOM_DIRTY);
        return true;
    }

    return false;
}

void LLSpatialGroup::expandExtents(const LLVector4a* addingExtents, const LLXformMatrix& currentTransform)
{
    // Get coordinates of the adding extents
    const LLVector4a& min = addingExtents[0];
    const LLVector4a& max = addingExtents[1];

    // Get coordinates of all corners of the bounding box
    LLVector3 corners[] =
    {
        LLVector3(min[0], min[1], min[2]),
        LLVector3(min[0], min[1], max[2]),
        LLVector3(min[0], max[1], min[2]),
        LLVector3(min[0], max[1], max[2]),
        LLVector3(max[0], min[1], min[2]),
        LLVector3(max[0], min[1], max[2]),
        LLVector3(max[0], max[1], min[2]),
        LLVector3(max[0], max[1], max[2])
    };

    // New extents (to be expanded)
    LLVector3 extents[] =
    {
        LLVector3(mExtents[0].getF32ptr()),
        LLVector3(mExtents[1].getF32ptr())
    };

    LLQuaternion backwardRotation = ~currentTransform.getWorldRotation();
    for (LLVector3& corner : corners)
    {
        // Make coordinates relative to the current position
        corner -= currentTransform.getWorldPosition();
        // Rotate coordinates backward to the current rotation
        corner.rotVec(backwardRotation);
        // Expand root extents on the current corner
        for (int j = 0; j < 3; ++j)
        {
            if (corner[j] < extents[0][j])
                extents[0][j] = corner[j];
            if (corner[j] > extents[1][j])
                extents[1][j] = corner[j];
        }
    }

    // Set new expanded extents
    mExtents[0].load3(extents[0].mV);
    mExtents[1].load3(extents[1].mV);

    // Calculate new center and size
    mBounds[0].setAdd(mExtents[0], mExtents[1]);
    mBounds[0].mul(0.5f);
    mBounds[1].setSub(mExtents[0], mExtents[1]);
    mBounds[1].mul(0.5f);
}

bool LLSpatialGroup::addObject(LLDrawable *drawablep)
{
    if(!drawablep)
    {
        return false;
    }
    {
        drawablep->setGroup(this);
        setState(static_cast<U32>(OBJECT_DIRTY) | static_cast<U32>(GEOM_DIRTY));
        setOcclusionState(LLSpatialGroup::DISCARD_QUERY, LLSpatialGroup::STATE_MODE_ALL_CAMERAS);
        gPipeline.markRebuild(this);
        if (drawablep->isSpatialBridge())
        {
            mBridgeList.push_back((LLSpatialBridge*) drawablep);
        }
        if (drawablep->getRadius() > 1.f)
        {
            setState(IMAGE_DIRTY);
        }
    }

    return true;
}

void LLSpatialGroup::rebuildGeom()
{
    if (!isDead())
    {
        getSpatialPartition()->rebuildGeom(this);

        if (hasState(LLSpatialGroup::MESH_DIRTY))
        {
            gPipeline.markMeshDirty(this);
        }
    }
}

void LLSpatialGroup::rebuildMesh()
{
    if (!isDead())
    {
        getSpatialPartition()->rebuildMesh(this);
    }
}

void LLSpatialPartition::rebuildGeom(LLSpatialGroup* group)
{
    if (group->isDead() || !group->hasState(LLSpatialGroup::GEOM_DIRTY))
    {
        return;
    }

    if (group->changeLOD())
    {
        group->mLastUpdateDistance = group->mDistance;
        group->mLastUpdateViewAngle = group->mViewAngle;
    }

    LL_PROFILE_ZONE_SCOPED_CATEGORY_SPATIAL;

    group->clearDrawMap();

    //get geometry count
    U32 index_count = 0;
    U32 vertex_count = 0;

    addGeometryCount(group, vertex_count, index_count);

    if (vertex_count > 0 && index_count > 0)
    { //create vertex buffer containing volume geometry for this node
        {
            group->mBuilt = 1.f;
            if (group->mVertexBuffer.isNull() ||
                group->mVertexBuffer->getNumVerts() != vertex_count ||
                group->mVertexBuffer->getNumVerts() != index_count)
            {
                group->mVertexBuffer = new LLVertexBuffer(mVertexDataMask);
                if (!group->mVertexBuffer->allocateBuffer(vertex_count, index_count))
                {
                    LL_WARNS() << "Failed to allocate Vertex Buffer on rebuild to "
                        << vertex_count << " vertices and "
                        << index_count << " indices" << LL_ENDL;
                    group->mVertexBuffer = NULL;
                    group->mBufferMap.clear();
                }
            }
        }

        if (group->mVertexBuffer)
        {
            getGeometry(group);
        }
    }
    else
    {
        group->mVertexBuffer = NULL;
        group->mBufferMap.clear();
    }

    group->mLastUpdateTime = gFrameTimeSeconds;
    group->clearState(LLSpatialGroup::GEOM_DIRTY);
}


void LLSpatialPartition::rebuildMesh(LLSpatialGroup* group)
{

}

LLSpatialGroup* LLSpatialGroup::getParent()
{
    return (LLSpatialGroup*)LLViewerOctreeGroup::getParent();
    }

bool LLSpatialGroup::removeObject(LLDrawable *drawablep, bool from_octree)
{
    LL_PROFILE_ZONE_SCOPED_CATEGORY_SPATIAL;

    if(!drawablep)
    {
        return false;
    }

    unbound();
    if (mOctreeNode && !from_octree)
    {
        drawablep->setGroup(NULL);
    }
    else
    {
        drawablep->setGroup(NULL);
        setState(GEOM_DIRTY);
        gPipeline.markRebuild(this);

        if (drawablep->isSpatialBridge())
        {
            for (bridge_list_t::iterator i = mBridgeList.begin(); i != mBridgeList.end(); ++i)
            {
                if (*i == drawablep)
                {
                    mBridgeList.erase(i);
                    break;
                }
            }
        }

        if (getElementCount() == 0)
        { //delete draw map on last element removal since a rebuild might never happen
            clearDrawMap();
        }
    }
    return true;
}

void LLSpatialGroup::shift(const LLVector4a &offset)
{
    LLVector4a t = mOctreeNode->getCenter();
    t.add(offset);
    mOctreeNode->setCenter(t);
    mOctreeNode->updateMinMax();
    mBounds[0].add(offset);
    mExtents[0].add(offset);
    mExtents[1].add(offset);
    mObjectBounds[0].add(offset);
    mObjectExtents[0].add(offset);
    mObjectExtents[1].add(offset);

    if (!getSpatialPartition()->mRenderByGroup &&
        getSpatialPartition()->mPartitionType != LLViewerRegion::PARTITION_TREE &&
        getSpatialPartition()->mPartitionType != LLViewerRegion::PARTITION_TERRAIN &&
        getSpatialPartition()->mPartitionType != LLViewerRegion::PARTITION_BRIDGE &&
        getSpatialPartition()->mPartitionType != LLViewerRegion::PARTITION_AVATAR &&
        getSpatialPartition()->mPartitionType != LLViewerRegion::PARTITION_CONTROL_AV)
    {
        setState(GEOM_DIRTY);
        gPipeline.markRebuild(this);
    }
}

class LLSpatialSetState : public OctreeTraveler
{
public:
    U32 mState;
    LLSpatialSetState(U32 state) : mState(state) { }
    virtual void visit(const OctreeNode* branch) { ((LLSpatialGroup*) branch->getListener(0))->setState(mState); }
};

class LLSpatialSetStateDiff : public LLSpatialSetState
{
public:
    LLSpatialSetStateDiff(U32 state) : LLSpatialSetState(state) { }

    virtual void traverse(const OctreeNode* n)
    {
        LLSpatialGroup* group = (LLSpatialGroup*) n->getListener(0);

        if (!group->hasState(mState))
        {
            OctreeTraveler::traverse(n);
        }
    }
};

void LLSpatialGroup::setState(U32 state, S32 mode)
{
    LL_PROFILE_ZONE_SCOPED_CATEGORY_SPATIAL;

    llassert(state <= LLSpatialGroup::STATE_MASK);

    if (mode > STATE_MODE_SINGLE)
    {
        if (mode == STATE_MODE_DIFF)
        {
            LLSpatialSetStateDiff setter(state);
            setter.traverse(mOctreeNode);
        }
        else
        {
            LLSpatialSetState setter(state);
            setter.traverse(mOctreeNode);
        }
    }
    else
    {
        mState |= state;
    }
}

class LLSpatialClearState : public OctreeTraveler
{
public:
    U32 mState;
    LLSpatialClearState(U32 state) : mState(state) { }
    virtual void visit(const OctreeNode* branch) { ((LLSpatialGroup*) branch->getListener(0))->clearState(mState); }
};

class LLSpatialClearStateDiff : public LLSpatialClearState
{
public:
    LLSpatialClearStateDiff(U32 state) : LLSpatialClearState(state) { }

    virtual void traverse(const OctreeNode* n)
    {
        LLSpatialGroup* group = (LLSpatialGroup*) n->getListener(0);

        if (group->hasState(mState))
        {
            OctreeTraveler::traverse(n);
        }
    }
};

void LLSpatialGroup::clearState(U32 state, S32 mode)
{
    LL_PROFILE_ZONE_SCOPED_CATEGORY_SPATIAL;

    llassert(state <= LLSpatialGroup::STATE_MASK);

    if (mode > STATE_MODE_SINGLE)
    {
        if (mode == STATE_MODE_DIFF)
        {
            LLSpatialClearStateDiff clearer(state);
            clearer.traverse(mOctreeNode);
        }
        else
        {
            LLSpatialClearState clearer(state);
            clearer.traverse(mOctreeNode);
        }
    }
    else
    {
        mState &= ~state;
    }
}

//======================================
//      Octree Listener Implementation
//======================================

LLSpatialGroup::LLSpatialGroup(OctreeNode* node, LLSpatialPartition* part) : LLOcclusionCullingGroup(node, part),
    mObjectBoxSize(1.f),
    mGeometryBytes(0),
    mSurfaceArea(0.f),
    mBuilt(0.f),
    mVertexBuffer(NULL),
    mDistance(0.f),
    mDepth(0.f),
    mLastUpdateDistance(-1.f),
    mLastUpdateTime(gFrameTimeSeconds)
{
    ll_assert_aligned(this,16);

    sNodeCount++;

    mViewAngle.splat(0.f);
    mLastUpdateViewAngle.splat(-1.f);

    sg_assert(mOctreeNode->getListenerCount() == 0);
    setState(SG_INITIAL_STATE_MASK);
    gPipeline.markRebuild(this);

    // let the reflection map manager know about this spatial group
    mReflectionProbe = gPipeline.mReflectionMapManager.registerSpatialGroup(this);

    mRadius = 1;
    mPixelArea = 1024.f;
}

void LLSpatialGroup::updateDistance(LLCamera &camera)
{
    if (LLViewerCamera::sCurCameraID != LLViewerCamera::CAMERA_WORLD)
    {
        LL_WARNS() << "Attempted to update distance for camera other than world camera!" << LL_ENDL;
        llassert(false);
        return;
    }

    if (gShiftFrame)
    {
        return;
    }

#if !LL_RELEASE_FOR_DOWNLOAD
    if (hasState(LLSpatialGroup::OBJECT_DIRTY))
    {
        LL_ERRS() << "Spatial group dirty on distance update." << LL_ENDL;
    }
#endif
    if (!isEmpty())
    {
        mRadius = getSpatialPartition()->mRenderByGroup ? mObjectBounds[1].getLength3().getF32() :
                        (F32) mOctreeNode->getSize().getLength3().getF32();
        mDistance = getSpatialPartition()->calcDistance(this, camera);
        mPixelArea = getSpatialPartition()->calcPixelArea(this, camera);
    }
}

F32 LLSpatialPartition::calcDistance(LLSpatialGroup* group, LLCamera& camera)
{
    LL_PROFILE_ZONE_SCOPED_CATEGORY_SPATIAL;

    LLVector4a eye;
    LLVector4a origin;
    origin.load3(camera.getOrigin().mV);

    eye.setSub(group->mObjectBounds[0], origin);

    F32 dist = 0.f;

    if (group->mDrawMap.find(LLRenderPass::PASS_ALPHA) != group->mDrawMap.end())
    {
        LLVector4a v = eye;

        dist = eye.getLength3().getF32();
        eye.normalize3fast();

        if (!group->hasState(LLSpatialGroup::ALPHA_DIRTY))
        {
            if (!group->getSpatialPartition()->isBridge())
            {
                LLVector4a view_angle = eye;

                LLVector4a diff;
                diff.setSub(view_angle, group->mLastUpdateViewAngle);

                if (diff.getLength3().getF32() > 0.64f)
                {
                    group->mViewAngle = view_angle;
                    group->mLastUpdateViewAngle = view_angle;
                    //for occasional alpha sorting within the group
                    //NOTE: If there is a trivial way to detect that alpha sorting here would not change the render order,
                    //not setting this node to dirty would be a very good thing
                    group->setState(LLSpatialGroup::ALPHA_DIRTY);
                    gPipeline.markRebuild(group);
                }
            }
        }

        //calculate depth of node for alpha sorting

        LLVector3 at = camera.getAtAxis();

        LLVector4a ata;
        ata.load3(at.mV);

        LLVector4a t = ata;
        //front of bounding box
        t.mul(0.25f);
        t.mul(group->mObjectBounds[1]);
        v.sub(t);

        group->mDepth = v.dot3(ata).getF32();
    }
    else
    {
        dist = eye.getLength3().getF32();
    }

    // <FS:Beq> This debug has measurable imapcty even when discarded
//#if !LL_RELEASE
    // LL_DEBUGS("RiggedBox") << "calcDistance, group " << group << " camera " << origin << " obj bounds "
    //                        << group->mObjectBounds[0] << ", " << group->mObjectBounds[1]
    //                        << " dist " << dist << " radius " << group->mRadius << LL_ENDL;
//#endif
    // </FS:Beq>

    if (dist < 16.f)
    {
        dist /= 16.f;
        dist *= dist;
        dist *= 16.f;
    }

    return dist;
}

F32 LLSpatialPartition::calcPixelArea(LLSpatialGroup* group, LLCamera& camera)
{
    return LLPipeline::calcPixelArea(group->mObjectBounds[0], group->mObjectBounds[1], camera);
}

F32 LLSpatialGroup::getUpdateUrgency() const
{
    if (!isVisible())
    {
        return 0.f;
    }
    else
    {
        F32 time = gFrameTimeSeconds-mLastUpdateTime+4.f;
        return time + (mObjectBounds[1].dot3(mObjectBounds[1]).getF32()+1.f)/mDistance;
    }
}

bool LLSpatialGroup::changeLOD()
{
    LL_PROFILE_ZONE_SCOPED_CATEGORY_SPATIAL;

    if (hasState(static_cast<U32>(ALPHA_DIRTY) | static_cast<U32>(OBJECT_DIRTY)))
    {
        //a rebuild is going to happen, update distance and LoD
        return true;
    }

    if (getSpatialPartition()->mSlopRatio > 0.f)
    {
        F32 ratio = (mDistance - mLastUpdateDistance)/(llmax(mLastUpdateDistance, mRadius));

        // MAINT-8264 - this check is not robust if it needs to work
        // for bounding boxes much larger than the actual enclosed
        // objects, and using distance to box center is also
        // problematic. Consider the case that you have a large box
        // where the enclosed object is in one corner. As you zoom in
        // on the corner, the object gets much closer to the camera,
        // but the distance to the box center changes very little, and
        // an LOD change will not trigger, so object LOD gets "stuck"
        // at a too-low value. In the case of the above JIRA, the box
        // was large only due to another error, so this logic did not
        // need to be changed.

        if (fabsf(ratio) >= getSpatialPartition()->mSlopRatio)
        {
            return true;
        }
    }

    if (needsUpdate())
    {
        return true;
    }

    return false;
}

void LLSpatialGroup::handleInsertion(const TreeNode* node, LLViewerOctreeEntry* entry)
{
    addObject((LLDrawable*)entry->getDrawable());
    unbound();
    setState(OBJECT_DIRTY);
}

void LLSpatialGroup::handleRemoval(const TreeNode* node, LLViewerOctreeEntry* entry)
{
    removeObject((LLDrawable*)entry->getDrawable(), true);
    LLViewerOctreeGroup::handleRemoval(node, entry);
}

void LLSpatialGroup::handleDestruction(const TreeNode* node)
{
    if(isDead())
    {
        return;
    }
    setState(DEAD);

    for (element_iter i = getDataBegin(); i != getDataEnd(); ++i)
    {
        LLViewerOctreeEntry* entry = *i;

        if (entry->getGroup() == this)
        {
            if(entry->hasDrawable())
            {
                ((LLDrawable*)entry->getDrawable())->setGroup(NULL);
            }
        }
    }

    clearDrawMap();
    mVertexBuffer = NULL;
    mBufferMap.clear();
    sZombieGroups++;
    mOctreeNode = NULL;
}

void LLSpatialGroup::handleChildAddition(const OctreeNode* parent, OctreeNode* child)
{
    LL_PROFILE_ZONE_SCOPED_CATEGORY_SPATIAL;

    if (child->getListenerCount() == 0)
    {
        new LLSpatialGroup(child, getSpatialPartition());
    }
    else
    {
        OCT_ERRS << "LLSpatialGroup redundancy detected." << LL_ENDL;
    }

    unbound();

    assert_states_valid(this);
}

//virtual
void LLSpatialGroup::rebound()
{
    if (!isDirty())
        return;

    super::rebound();

    if (mSpatialPartition->mDrawableType == LLPipeline::RENDER_TYPE_CONTROL_AV)
    {
        llassert(mSpatialPartition->mPartitionType == LLViewerRegion::PARTITION_CONTROL_AV);

        LLSpatialBridge* bridge = getSpatialPartition()->asBridge();
        if (bridge &&
            bridge->mDrawable &&
            bridge->mDrawable->getVObj() &&
            bridge->mDrawable->getVObj()->isRoot())
        {
            LLControlAvatar* controlAvatar = bridge->mDrawable->getVObj()->getControlAvatar();
            if (controlAvatar &&
                controlAvatar->mDrawable &&
                controlAvatar->mControlAVBridge &&
                controlAvatar->mControlAVBridge->mOctree)
            {
                LLSpatialGroup* root = (LLSpatialGroup*)controlAvatar->mControlAVBridge->mOctree->getListener(0);
                if (this == root)
                {
                    const LLVector4a* addingExtents = controlAvatar->mDrawable->getSpatialExtents();
                    const LLXformMatrix* currentTransform = bridge->mDrawable->getXform();
                    expandExtents(addingExtents, *currentTransform);
                }
            }
        }
    }
}

void LLSpatialGroup::destroyGLState(bool keep_occlusion)
{
    // <FS:Ansariel> Reset VB during TP
    bool is_tree_group = getSpatialPartition()->mPartitionType == LLViewerRegion::PARTITION_TREE;

    setState(LLSpatialGroup::GEOM_DIRTY | LLSpatialGroup::IMAGE_DIRTY);

    if (!keep_occlusion)
    { //going to need a rebuild
        gPipeline.markRebuild(this);
    }

    mLastUpdateTime = gFrameTimeSeconds;
    mVertexBuffer = NULL;
    mBufferMap.clear();

    clearDrawMap();

    if (!keep_occlusion)
    {
        releaseOcclusionQueryObjectNames();
    }


    for (LLSpatialGroup::element_iter i = getDataBegin(); i != getDataEnd(); ++i)
    {
        LLDrawable* drawable = (LLDrawable*)(*i)->getDrawable();
        if(!drawable)
        {
            continue;
        }
        for (S32 j = 0; j < drawable->getNumFaces(); j++)
        {
            LLFace* facep = drawable->getFace(j);
            if (facep)
            {
                facep->clearVertexBuffer();
            }
        }

        // CF-CUT(GL): <FS:Ansariel> Reset VB during TP: LLVOTree::destroyVB() (trees are not rendered)
    }
}

//==============================================

LLSpatialPartition::LLSpatialPartition(U32 data_mask, bool render_by_group, LLViewerRegion* regionp)
: mRenderByGroup(render_by_group), mBridge(NULL)
{
    mRegionp = regionp;
    mPartitionType = LLViewerRegion::PARTITION_NONE;
    mVertexDataMask = data_mask;
    mDepthMask = false;
    mSlopRatio = 0.25f;
    mInfiniteFarClip = false;

    new LLSpatialGroup(mOctree, this);
}


LLSpatialPartition::~LLSpatialPartition()
{
    cleanup();
}

LLSpatialGroup *LLSpatialPartition::put(LLDrawable *drawablep, bool was_visible)
{
    LL_PROFILE_ZONE_SCOPED;
    drawablep->updateSpatialExtents();

    //keep drawable from being garbage collected
    LLPointer<LLDrawable> ptr = drawablep;

    if(!drawablep->getGroup())
    {
    assert_octree_valid(mOctree);
        mOctree->insert(drawablep->getEntry());
    assert_octree_valid(mOctree);
    }

    LLSpatialGroup* group = drawablep->getSpatialGroup();
    //llassert(group != NULL);

    if (group && was_visible && group->isOcclusionState(LLSpatialGroup::QUERY_PENDING))
    {
        group->setOcclusionState(LLSpatialGroup::DISCARD_QUERY, LLSpatialGroup::STATE_MODE_ALL_CAMERAS);
    }

    return group;
}

bool LLSpatialPartition::remove(LLDrawable *drawablep, LLSpatialGroup *curp)
{
    LL_PROFILE_ZONE_SCOPED;
    if (!curp->removeObject(drawablep))
    {
        OCT_ERRS << "Failed to remove drawable from octree!" << LL_ENDL;
    }
    else
    {
        drawablep->setGroup(NULL);
    }

    assert_octree_valid(mOctree);

    return true;
}

void LLSpatialPartition::move(LLDrawable *drawablep, LLSpatialGroup *curp, bool immediate)
{
    LL_PROFILE_ZONE_SCOPED;
    // sanity check submitted by open source user bushing Spatula
    // who was seeing crashing here. (See VWR-424 reported by Bunny Mayne)
    if (!drawablep)
    {
        OCT_ERRS << "LLSpatialPartition::move was passed a bad drawable." << LL_ENDL;
        return;
    }

    bool was_visible = curp ? curp->isVisible() : false;

    if (curp && curp->getSpatialPartition() != this)
    {
        //keep drawable from being garbage collected
        LLPointer<LLDrawable> ptr = drawablep;
        if (curp->getSpatialPartition()->remove(drawablep, curp))
        {
            put(drawablep, was_visible);
            return;
        }
        else
        {
            OCT_ERRS << "Drawable lost between spatial partitions on outbound transition." << LL_ENDL;
        }
    }

    if (curp && curp->updateInGroup(drawablep, immediate))
    {
        // Already updated, don't need to do anything
        assert_octree_valid(mOctree);
        return;
    }

    //keep drawable from being garbage collected
    LLPointer<LLDrawable> ptr = drawablep;
    if (curp && !remove(drawablep, curp))
    {
        OCT_ERRS << "Move couldn't find existing spatial group!" << LL_ENDL;
    }

    put(drawablep, was_visible);
}

class LLSpatialShift : public OctreeTraveler
{
public:
    const LLVector4a& mOffset;

    LLSpatialShift(const LLVector4a& offset) : mOffset(offset) { }
    virtual void visit(const OctreeNode* branch)
    {
        ((LLSpatialGroup*) branch->getListener(0))->shift(mOffset);
    }
};

void LLSpatialPartition::shift(const LLVector4a &offset)
{ //shift octree node bounding boxes by offset
    LLSpatialShift shifter(offset);
    shifter.traverse(mOctree);
}

class LLOctreeCull : public LLViewerOctreeCull
{
public:
    LLOctreeCull(LLCamera* camera) : LLViewerOctreeCull(camera) {}

    virtual bool earlyFail(LLViewerOctreeGroup* base_group)
    {
        if (LLPipeline::sReflectionRender)
        {
            return false;
        }

        LLSpatialGroup* group = (LLSpatialGroup*)base_group;
        group->checkOcclusion();

        if (group->getOctreeNode() &&
            group->getOctreeNode()->getParent() &&  //never occlusion cull the root node
            LLPipeline::sUseOcclusion &&            //ignore occlusion if disabled
            group->isOcclusionState(LLSpatialGroup::OCCLUDED))
        {
            gPipeline.markOccluder(group);
            return true;
        }

        return false;
    }

    virtual S32 frustumCheck(const LLViewerOctreeGroup* group)
    {
        LL_PROFILE_ZONE_SCOPED;
        S32 res = AABBInFrustumNoFarClipGroupBounds(group);
        if (res != 0)
        {
            res = llmin(res, AABBSphereIntersectGroupExtents(group));
        }
        return res;
    }

    virtual S32 frustumCheckObjects(const LLViewerOctreeGroup* group)
    {
        LL_PROFILE_ZONE_SCOPED;
        S32 res = AABBInFrustumNoFarClipObjectBounds(group);
        if (res != 0)
        {
            res = llmin(res, AABBSphereIntersectObjectExtents(group));
        }
        return res;
    }

    virtual void processGroup(LLViewerOctreeGroup* base_group)
    {
        LL_PROFILE_ZONE_SCOPED;
        LLSpatialGroup* group = (LLSpatialGroup*)base_group;
        /*if (group->needsUpdate() ||
            group->getVisible(LLViewerCamera::sCurCameraID) < LLDrawable::getCurrentFrame() - 1)
        {
            group->doOcclusion(mCamera);
        }*/
        gPipeline.markNotCulled(group, *mCamera);
    }
};

class LLOctreeCullNoFarClip : public LLOctreeCull
{
public:
    LLOctreeCullNoFarClip(LLCamera* camera)
        : LLOctreeCull(camera) { }

    virtual S32 frustumCheck(const LLViewerOctreeGroup* group)
    {
        return AABBInFrustumNoFarClipGroupBounds(group);
    }

    virtual S32 frustumCheckObjects(const LLViewerOctreeGroup* group)
    {
        S32 res = AABBInFrustumNoFarClipObjectBounds(group);
        return res;
    }
};

class LLOctreeCullShadow : public LLOctreeCull
{
public:
    LLOctreeCullShadow(LLCamera* camera)
        : LLOctreeCull(camera) { }

    virtual S32 frustumCheck(const LLViewerOctreeGroup* group)
    {
        return AABBInFrustumGroupBounds(group);
    }

    virtual S32 frustumCheckObjects(const LLViewerOctreeGroup* group)
    {
        return AABBInFrustumObjectBounds(group);
    }
};

class LLOctreeCullVisExtents: public LLOctreeCullShadow
{
public:
    LLOctreeCullVisExtents(LLCamera* camera, LLVector4a& min, LLVector4a& max)
        : LLOctreeCullShadow(camera), mMin(min), mMax(max), mEmpty(true) { }

    virtual bool earlyFail(LLViewerOctreeGroup* base_group)
    {
        LLSpatialGroup* group = (LLSpatialGroup*)base_group;

        if (group->getOctreeNode()->getParent() &&  //never occlusion cull the root node
            LLPipeline::sUseOcclusion &&            //ignore occlusion if disabled
            group->isOcclusionState(LLSpatialGroup::OCCLUDED))
        {
            return true;
        }

        return false;
    }

    virtual void traverse(const OctreeNode* n)
    {
        LLSpatialGroup* group = (LLSpatialGroup*) n->getListener(0);

        if (earlyFail(group))
        {
            return;
        }

        if ((mRes && group->hasState(LLSpatialGroup::SKIP_FRUSTUM_CHECK)) ||
            mRes == 2)
        {   //don't need to do frustum check
            OctreeTraveler::traverse(n);
        }
        else
        {
            mRes = frustumCheck(group);

            if (mRes)
            { //at least partially in, run on down
                OctreeTraveler::traverse(n);
            }

            mRes = 0;
        }
    }

    virtual void processGroup(LLViewerOctreeGroup* base_group)
    {
        LLSpatialGroup* group = (LLSpatialGroup*)base_group;

        llassert(!group->hasState(LLSpatialGroup::DIRTY) && !group->isEmpty());

        if (mRes < 2)
        {
            if (AABBInFrustumObjectBounds(group) > 0)
            {
                mEmpty = false;
                const LLVector4a* exts = group->getObjectExtents();
                update_min_max(mMin, mMax, exts[0]);
                update_min_max(mMin, mMax, exts[1]);
            }
        }
        else
        {
            mEmpty = false;
            const LLVector4a* exts = group->getExtents();
            update_min_max(mMin, mMax, exts[0]);
            update_min_max(mMin, mMax, exts[1]);
        }
    }

    bool mEmpty;
    LLVector4a& mMin;
    LLVector4a& mMax;
};

class LLOctreeCullDetectVisible: public LLOctreeCullShadow
{
public:
    LLOctreeCullDetectVisible(LLCamera* camera)
        : LLOctreeCullShadow(camera), mResult(false) { }

    virtual bool earlyFail(LLViewerOctreeGroup* base_group)
    {
        LLSpatialGroup* group = (LLSpatialGroup*)base_group;

        if (mResult || //already found a node, don't check any more
            (group->getOctreeNode()->getParent() && //never occlusion cull the root node
             LLPipeline::sUseOcclusion &&           //ignore occlusion if disabled
             group->isOcclusionState(LLSpatialGroup::OCCLUDED)))
        {
            return true;
        }

        return false;
    }

    virtual void processGroup(LLViewerOctreeGroup* base_group)
    {
        if (base_group->isVisible())
        {
            mResult = true;
        }
    }

    bool mResult;
};

class LLOctreeSelect : public LLOctreeCull
{
public:
    LLOctreeSelect(LLCamera* camera, std::vector<LLDrawable*>* results)
        : LLOctreeCull(camera), mResults(results) { }

    virtual bool earlyFail(LLViewerOctreeGroup* group) { return false; }
    virtual void preprocess(LLViewerOctreeGroup* group) { }

    virtual void processGroup(LLViewerOctreeGroup* base_group)
    {
        LLSpatialGroup* group = (LLSpatialGroup*)base_group;
        OctreeNode* branch = group->getOctreeNode();

        for (OctreeNode::const_element_iter i = branch->getDataBegin(); i != branch->getDataEnd(); ++i)
        {
            LLDrawable* drawable = (LLDrawable*)(*i)->getDrawable();
            if(!drawable)
        {
                continue;
            }
            if (!drawable->isDead())
            {
                if (drawable->isSpatialBridge())
                {
                    drawable->setVisible(*mCamera, mResults, true);
                }
                else
                {
                    mResults->push_back(drawable);
                }
            }
        }
    }

    std::vector<LLDrawable*>* mResults;
};

// CF-CUT(GL): drawBox / drawBoxOutline (debug rendering)
void LLSpatialPartition::restoreGL()
{
}

bool LLSpatialPartition::getVisibleExtents(LLCamera& camera, LLVector3& visMin, LLVector3& visMax)
{
    LL_PROFILE_ZONE_SCOPED_CATEGORY_SPATIAL;
    LLVector4a visMina, visMaxa;
    visMina.load3(visMin.mV);
    visMaxa.load3(visMax.mV);

    {
        LLSpatialGroup* group = (LLSpatialGroup*) mOctree->getListener(0);
        group->rebound();
    }

    LLOctreeCullVisExtents vis(&camera, visMina, visMaxa);
    vis.traverse(mOctree);

    visMin.set(visMina.getF32ptr());
    visMax.set(visMaxa.getF32ptr());
    return vis.mEmpty;
}

bool LLSpatialPartition::visibleObjectsInFrustum(LLCamera& camera)
{
    LLOctreeCullDetectVisible vis(&camera);
    vis.traverse(mOctree);
    return vis.mResult;
}

S32 LLSpatialPartition::cull(LLCamera &camera, std::vector<LLDrawable *>* results, bool for_select)
{
    LL_PROFILE_ZONE_SCOPED_CATEGORY_SPATIAL;
#if LL_OCTREE_PARANOIA_CHECK
    ((LLSpatialGroup*)mOctree->getListener(0))->checkStates();
#endif
    {
        LLSpatialGroup* group = (LLSpatialGroup*) mOctree->getListener(0);
        group->rebound();
    }

#if LL_OCTREE_PARANOIA_CHECK
    ((LLSpatialGroup*)mOctree->getListener(0))->validate();
#endif

        LLOctreeSelect selecter(&camera, results);
        selecter.traverse(mOctree);

    return 0;
}

extern bool gCubeSnapshot;

S32 LLSpatialPartition::cull(LLCamera &camera, bool do_occlusion)
{
    LL_PROFILE_ZONE_SCOPED_CATEGORY_SPATIAL;
#if LL_OCTREE_PARANOIA_CHECK
    ((LLSpatialGroup*)mOctree->getListener(0))->checkStates();
#endif
    LLSpatialGroup* group = (LLSpatialGroup*) mOctree->getListener(0);
    group->rebound();

#if LL_OCTREE_PARANOIA_CHECK
    ((LLSpatialGroup*)mOctree->getListener(0))->validate();
#endif

    if (LLPipeline::sShadowRender)
    {
        LLOctreeCullShadow culler(&camera);
        culler.traverse(mOctree);
    }
    else if (mInfiniteFarClip || (!LLPipeline::sUseFarClip && !gCubeSnapshot))
    {
        LLOctreeCullNoFarClip culler(&camera);
        culler.traverse(mOctree);
    }
    else
    {
        LLOctreeCull culler(&camera);
        culler.traverse(mOctree);
    }

    return 0;
}

// CF-CUT(GL): pushVerts/pushBufferVerts, renderOctree/XRay/CrossHairs/UpdateType/BoundingBox/Normals,
//             the physics-shape renderers (get_physics_detail, renderMeshBaseHull*, render_hull*), texture
//             priority/points/anim/batch-size/texel-density/lights/raycast/avatar debug renderers, the
//             LLOctreeRender*/PushBBoxVerts/StateCheck travelers, renderIntersectingBBoxes, renderPhysicsShapes,
//             renderDebug and LLSpatialGroup::drawObjectBox (debug rendering).
bool LLSpatialPartition::isHUDPartition()
{
    return mPartitionType == LLViewerRegion::PARTITION_HUD ;
}

bool LLSpatialPartition::isVisible(const LLVector3& v)
{
    if (!LLViewerCamera::getInstance()->sphereInFrustum(v, 4.0f))
    {
        return false;
    }

    return true;
}

// <FS:ND> Class to watch for any octree changes while iterating. Will catch child insertion/removal as well as data insertion/removal.
// Template so it can be used for than LLOctreeNode< LLDrawable > if needed

template< typename T, typename T_PTR > class ndOctreeListener: public LLOctreeListener< T, T_PTR >
{
    typedef LLOctreeNode< T, T_PTR > tNode;
    typedef std::vector< LLPointer< LLTreeListener< T > > > tListener;

    tNode *mNode;
    bool mNodeIsDead;
    bool mNodeChildrenChanged;
    bool mNodeDataChanged;

    virtual void handleInsertion(const LLTreeNode<T>* node, T* data)
    { mNodeDataChanged = true; }

    virtual void handleRemoval(const LLTreeNode<T>* node, T* data)
    { mNodeDataChanged = true; }

    virtual void handleDestruction(const LLTreeNode<T>* node)
    { mNodeIsDead = true; }

    virtual void handleStateChange(const LLTreeNode<T>* node)
    { }

    virtual void handleChildAddition(const tNode* parent, tNode* child)
    { mNodeChildrenChanged = true; }

    virtual void handleChildRemoval(const tNode* parent, const tNode* child)
    { mNodeChildrenChanged = true; }

public:
    ndOctreeListener( OctreeNode *aNode )
        : mNode( aNode )
        , mNodeIsDead( false )
        , mNodeChildrenChanged( false )
        , mNodeDataChanged( false )
    {
        if( mNode )
            mNode->addListener( this );
        else
            mNodeIsDead = true;
    }

    ~ndOctreeListener()
    { removeObserver(); }

    bool getNodeIsDead() const
    { return mNodeIsDead; }

    bool getNodeChildrenChanged() const
    { return mNodeChildrenChanged; }

    bool getNodeDataChanged() const
    { return mNodeDataChanged; }

    // FS:ND This is kind of hackery, poking into the internals of mNode like that. But there's no removeListener function.
    // To keep change locality for merges I decided to put the implemention here.
    // This is what you get for making your member public/protected.
    void removeObserver()
    {
        if( mNode && !getNodeIsDead() )
        {
            for( typename tListener::iterator itr = mNode->mListeners.begin(); itr != mNode->mListeners.end(); ++itr )
            {
                if( (*itr).get() == this )
                {
                    mNode->mListeners.erase( itr );
                    break;
                }
            }
        }
        mNode = 0;
        mNodeIsDead = true;
    }
};

typedef ndOctreeListener< LLViewerOctreeEntry, LLPointer<LLViewerOctreeEntry> > ndDrawableOctreeListener;
typedef LLPointer< ndDrawableOctreeListener > ndDrawableOctreeListenerPtr;
// </FS:ND>

// llspatialpartition.cpp, verbatim: LLOctreeIntersect, LLSpatialPartition::lineSegmentIntersect and
// LLSpatialGroup::lineSegmentIntersect (LLReflectionMap::autoAdjustOrigin() casts rays through its group).
// CF-PORT-NEXT(WORLD-PICK): world picking still runs through port/cf_world_pick
// (pipeline.cpp lineSegmentIntersectInWorld); switch it to these.
class alignas(16) LLOctreeIntersect : public LLOctreeTraveler<LLViewerOctreeEntry, LLPointer<LLViewerOctreeEntry>>
{
public:
    LLVector4a mStart;
    LLVector4a mEnd;

    S32       *mFaceHit;
    LLVector4a *mIntersection;
    LLVector2 *mTexCoord;
    LLVector4a *mNormal;
    LLVector4a *mTangent;
    LLDrawable* mHit;
    bool mPickTransparent;
    bool mPickRigged;
    bool mPickUnselectable;
    bool mPickReflectionProbe;

    LLOctreeIntersect(const LLVector4a& start, const LLVector4a& end, bool pick_transparent, bool pick_rigged, bool pick_unselectable, bool pick_reflection_probe,
                      S32* face_hit, LLVector4a* intersection, LLVector2* tex_coord, LLVector4a* normal, LLVector4a* tangent)
        : mStart(start),
          mEnd(end),
          mFaceHit(face_hit),
          mIntersection(intersection),
          mTexCoord(tex_coord),
          mNormal(normal),
          mTangent(tangent),
          mHit(NULL),
          mPickTransparent(pick_transparent),
          mPickRigged(pick_rigged),
          mPickUnselectable(pick_unselectable),
          mPickReflectionProbe(pick_reflection_probe)
    {
    }

    virtual void visit(const OctreeNode* branch)
    {
        // <FS:ND> Make sure we catch any changes to this node while we iterate over it
        ndDrawableOctreeListenerPtr nodeObserver = new ndDrawableOctreeListener ( const_cast<OctreeNode*>(branch) );

        // for (OctreeNode::const_element_iter i = branch->getDataBegin(); i != branch->getDataEnd(); ++i)
        for (OctreeNode::const_element_iter i = branch->getDataBegin(); i != branch->getDataEnd(); )
        // </FS:ND>
        {
            check(*i);

            // <FS:ND> Check for any change that happened during check, it is possible the tree changes due to calling it.
            // If it does, we need to restart again as pointers might be invalidated.

            if( !nodeObserver->getNodeDataChanged() )
                ++i;
            else
            {
                i = branch->getDataBegin();
                LL_WARNS() << "Warning, resetting data iterator to branch->getDataBegin due to tree change." << LL_ENDL;
            }

            // FS:ND Can this really happen? I seriously hope not.
            if( nodeObserver->getNodeIsDead() )
            {
                LL_WARNS() << "Warning, node died. Exiting iteration" << LL_ENDL;
                break;
            }

            // </FS:ND>
        }

        nodeObserver->removeObserver();
    }

    virtual LLDrawable* check(const OctreeNode* node)
    {
        node->accept(this);

        // <FS:ND> Make sure we catch any changes to this node while we iterate over it
        ndDrawableOctreeListenerPtr nodeObserver = new ndDrawableOctreeListener ( const_cast<OctreeNode*>(node) );

        // for (U32 i = 0; i < node->getChildCount(); i++)
        for (U32 i = 0; i < node->getChildCount(); )
        // </FS:ND>
        {
            const OctreeNode* child = node->getChild(i);

            LLVector3 res;

            LLSpatialGroup* group = (LLSpatialGroup*) child->getListener(0);

            LLVector4a size;
            LLVector4a center;

            const LLVector4a* bounds = group->getBounds();
            size = bounds[1];
            center = bounds[0];

            LLVector4a local_start = mStart;
            LLVector4a local_end   = mEnd;

            if (group->getSpatialPartition()->isBridge())
            {
                LLMatrix4 local_matrix = group->getSpatialPartition()->asBridge()->mDrawable->getRenderMatrix();
                local_matrix.invert();

                LLMatrix4a local_matrix4a;
                local_matrix4a.loadu(local_matrix);

                local_matrix4a.affineTransform(mStart, local_start);
                local_matrix4a.affineTransform(mEnd, local_end);
            }

            if (LLLineSegmentBoxIntersect(local_start, local_end, center, size))
            {
                check(child);
            }

            // <FS:ND> Check for any change that happened during check, it is possible the tree changes due to calling it.
            // If it does, do we need to restart again as pointers might be invalidated? Child insertion/removal happens it seems, but restarting
            // iteration leads into endless recursion.

            if( !nodeObserver->getNodeChildrenChanged() )
                ++i;
            else
            {
                ++i;
                LL_WARNS() << "Warning, child nodes changed during tree iteration." << LL_ENDL;
            }

            // FS:ND Can this really happen? I seriously hope not.
            if( nodeObserver->getNodeIsDead() )
            {
                LL_WARNS() << "Warning, node died. Exiting iteration" << LL_ENDL;
                break;
            }

            // </FS:ND>
        }

        nodeObserver->removeObserver();
        return mHit;
    }

    virtual bool check(LLViewerOctreeEntry* entry)
    {
        LLDrawable* drawable = (LLDrawable*)entry->getDrawable();

        if (!drawable || !gPipeline.hasRenderType(drawable->getRenderType()) || !drawable->isVisible())
        {
            return false;
        }

        if (drawable->isSpatialBridge())
        {
            LLSpatialPartition *part = drawable->asPartition();
            LLSpatialBridge* bridge = part->asBridge();
            if (bridge && gPipeline.hasRenderType(bridge->mDrawableType))
            {
                check(part->mOctree);
            }
        }
        else
        {
            LLViewerObject* vobj = drawable->getVObj();

            if (vobj &&
                (!vobj->isReflectionProbe() || mPickReflectionProbe))
            {
                if (vobj->getClickAction() == CLICK_ACTION_IGNORE && !LLFloater::isVisible(gFloaterTools))
                {
                    return false;
                }

                LLVector4a intersection;
                bool skip_check = false;
                if (vobj->isAvatar())
                {
                    LLVOAvatar* avatar = (LLVOAvatar*) vobj;
                    if ((mPickRigged) || ((avatar->isSelf()) && (LLFloater::isVisible(gFloaterTools))))
                    {
                        LLViewerObject* hit = avatar->lineSegmentIntersectRiggedAttachments(mStart, mEnd, -1, mPickTransparent, mPickRigged, mPickUnselectable, mFaceHit, &intersection, mTexCoord, mNormal, mTangent);
                        if (hit)
                        {
                            mEnd = intersection;
                            if (mIntersection)
                            {
                                *mIntersection = intersection;
                            }

                            mHit = hit->mDrawable;
                            skip_check = true;
                        }

                    }
                }

                if (!skip_check && vobj->lineSegmentIntersect(mStart, mEnd, -1,
                    (mPickReflectionProbe && vobj->isReflectionProbe()) ? true : mPickTransparent, // always pick transparent when picking selection probe
                    mPickRigged, mPickUnselectable, mFaceHit, &intersection, mTexCoord, mNormal, mTangent))
                {
                    mEnd = intersection;  // shorten ray so we only find CLOSER hits
                    if (mIntersection)
                    {
                        *mIntersection = intersection;
                    }

                    mHit = vobj->mDrawable;
                }
            }
        }

        return false;
    }
};

LLDrawable* LLSpatialPartition::lineSegmentIntersect(const LLVector4a& start, const LLVector4a& end,
                                                     bool pick_transparent,
                                                     bool pick_rigged,
                                                     bool pick_unselectable,
                                                     bool pick_reflection_probe,
                                                     S32* face_hit,                   // return the face hit
                                                     LLVector4a* intersection,         // return the intersection point
                                                     LLVector2* tex_coord,            // return the texture coordinates of the intersection point
                                                     LLVector4a* normal,               // return the surface normal at the intersection point
                                                     LLVector4a* tangent            // return the surface tangent at the intersection point
    )

{
    LLOctreeIntersect intersect(start, end, pick_transparent, pick_rigged, pick_unselectable, pick_reflection_probe, face_hit, intersection, tex_coord, normal, tangent);
    LLDrawable* drawable = intersect.check(mOctree);

    return drawable;
}

LLDrawable* LLSpatialGroup::lineSegmentIntersect(const LLVector4a& start, const LLVector4a& end,
    bool pick_transparent,
    bool pick_rigged,
    bool pick_unselectable,
    bool pick_reflection_probe,
    S32* face_hit,                   // return the face hit
    LLVector4a* intersection,         // return the intersection point
    LLVector2* tex_coord,            // return the texture coordinates of the intersection point
    LLVector4a* normal,               // return the surface normal at the intersection point
    LLVector4a* tangent         // return the surface tangent at the intersection point
)

{
    LLOctreeIntersect intersect(start, end, pick_transparent, pick_rigged, pick_unselectable, pick_reflection_probe, face_hit, intersection, tex_coord, normal, tangent);
    LLDrawable* drawable = intersect.check(getOctreeNode());

    return drawable;
}


LLDrawInfo::LLDrawInfo(U16 start, U16 end, U32 count, U32 offset,
                       LLViewerTexture* texture, LLVertexBuffer* buffer,
                       bool fullbright, U8 bump)
:   mVertexBuffer(buffer),
    mTexture(texture),
    mStart(start),
    mEnd(end),
    mCount(count),
    mOffset(offset),
    mFullbright(fullbright),
    mBump(bump),
    mBlendFuncSrc(LLRender::BF_SOURCE_ALPHA),
    mBlendFuncDst(LLRender::BF_ONE_MINUS_SOURCE_ALPHA),
    mHasGlow(false),
    mEnvIntensity(0.0f),
    mAlphaMaskCutoff(0.5f)
{
    mVertexBuffer->validateRange(mStart, mEnd, mCount, mOffset);
}

LLDrawInfo::~LLDrawInfo()
{
    // CF-CUT(GL): if (gDebugGL) gPipeline.checkReferences(this);
}

LLColor4U LLDrawInfo::getDebugColor() const
{
    LLColor4U color;

    LLCRC hash;
    hash.update((U8*)this + sizeof(S32), sizeof(LLDrawInfo) - sizeof(S32));

    *((U32*) color.mV) = hash.getCRC();

    color.mV[3] = 200;

    return color;
}

void LLDrawInfo::validate()
{
    mVertexBuffer->validateRange(mStart, mEnd, mCount, mOffset);
}

U64 LLDrawInfo::getSkinHash()
{
    return mSkinInfo ? mSkinInfo->mHash : 0;
}

LLCullResult::LLCullResult()
{
    mVisibleGroupsAllocated = 0;
    mAlphaGroupsAllocated = 0;
    mRiggedAlphaGroupsAllocated = 0;
    mOcclusionGroupsAllocated = 0;
    mDrawableGroupsAllocated = 0;
    mVisibleListAllocated = 0;
    mVisibleBridgeAllocated = 0;

    mVisibleGroups.clear();
    mVisibleGroups.push_back(NULL);
    mVisibleGroupsEnd = &mVisibleGroups[0];
    mAlphaGroups.clear();
    mAlphaGroups.push_back(NULL);
    mAlphaGroupsEnd = &mAlphaGroups[0];
    mRiggedAlphaGroups.clear();
    mRiggedAlphaGroups.push_back(NULL);
    mRiggedAlphaGroupsEnd = &mRiggedAlphaGroups[0];
    mOcclusionGroups.clear();
    mOcclusionGroups.push_back(NULL);
    mOcclusionGroupsEnd = &mOcclusionGroups[0];
    mDrawableGroups.clear();
    mDrawableGroups.push_back(NULL);
    mDrawableGroupsEnd = &mDrawableGroups[0];
    mVisibleList.clear();
    mVisibleList.push_back(NULL);
    mVisibleListEnd = &mVisibleList[0];
    mVisibleBridge.clear();
    mVisibleBridge.push_back(NULL);
    mVisibleBridgeEnd = &mVisibleBridge[0];

    for (U32 i = 0; i < LLRenderPass::NUM_RENDER_TYPES; i++)
    {
        mRenderMap[i].clear();
        mRenderMap[i].push_back(NULL);
        mRenderMapEnd[i] = &mRenderMap[i][0];
        mRenderMapAllocated[i] = 0;
    }

    memset( mRenderMapSize, 0, sizeof(mRenderMapSize) ); // <FS:ND> Initialize with 0.

    clear();
}

template <class T, class V>
void LLCullResult::pushBack(T& head, U32& count, V* val)
{
    head[count] = val;
    head.push_back(NULL);
    count++;
}

void LLCullResult::clear()
{
    mVisibleGroupsSize = 0;
    mVisibleGroupsEnd = &mVisibleGroups[0];

    mAlphaGroupsSize = 0;
    mAlphaGroupsEnd = &mAlphaGroups[0];

    mRiggedAlphaGroupsSize = 0;
    mRiggedAlphaGroupsEnd = &mRiggedAlphaGroups[0];

    mOcclusionGroupsSize = 0;
    mOcclusionGroupsEnd = &mOcclusionGroups[0];

    mDrawableGroupsSize = 0;
    mDrawableGroupsEnd = &mDrawableGroups[0];

    mVisibleListSize = 0;
    mVisibleListEnd = &mVisibleList[0];

    mVisibleBridgeSize = 0;
    mVisibleBridgeEnd = &mVisibleBridge[0];


    for (U32 i = 0; i < LLRenderPass::NUM_RENDER_TYPES; i++)
    {
        drawinfo_list_t& render_map = mRenderMap[i];
        U32 render_map_size = llmin((U32)render_map.size(), mRenderMapSize[i]);
        for (U32 j = 0; j < render_map_size; j++)
        {
            render_map[j] = 0;
        }
        mRenderMapSize[i] = 0;
        mRenderMapEnd[i] = &render_map.front();
    }
}

LLCullResult::sg_iterator LLCullResult::beginVisibleGroups()
{
    return &mVisibleGroups[0];
}

LLCullResult::sg_iterator LLCullResult::endVisibleGroups()
{
    return mVisibleGroupsEnd;
}

LLCullResult::sg_iterator LLCullResult::beginAlphaGroups()
{
    return &mAlphaGroups[0];
}

LLCullResult::sg_iterator LLCullResult::endAlphaGroups()
{
    return mAlphaGroupsEnd;
}

LLCullResult::sg_iterator LLCullResult::beginRiggedAlphaGroups()
{
    return &mRiggedAlphaGroups[0];
}

LLCullResult::sg_iterator LLCullResult::endRiggedAlphaGroups()
{
    return mRiggedAlphaGroupsEnd;
}

LLCullResult::sg_iterator LLCullResult::beginOcclusionGroups()
{
    return &mOcclusionGroups[0];
}

LLCullResult::sg_iterator LLCullResult::endOcclusionGroups()
{
    return mOcclusionGroupsEnd;
}

LLCullResult::sg_iterator LLCullResult::beginDrawableGroups()
{
    return &mDrawableGroups[0];
}

LLCullResult::sg_iterator LLCullResult::endDrawableGroups()
{
    return mDrawableGroupsEnd;
}

LLCullResult::drawable_iterator LLCullResult::beginVisibleList()
{
    return &mVisibleList[0];
}

LLCullResult::drawable_iterator LLCullResult::endVisibleList()
{
    return mVisibleListEnd;
}

LLCullResult::bridge_iterator LLCullResult::beginVisibleBridge()
{
    return &mVisibleBridge[0];
}

LLCullResult::bridge_iterator LLCullResult::endVisibleBridge()
{
    return mVisibleBridgeEnd;
}

LLCullResult::drawinfo_iterator LLCullResult::beginRenderMap(U32 type)
{
    return &mRenderMap[type][0];
}

LLCullResult::drawinfo_iterator LLCullResult::endRenderMap(U32 type)
{
    return mRenderMapEnd[type];
}

void LLCullResult::pushVisibleGroup(LLSpatialGroup* group)
{
    if (mVisibleGroupsSize < mVisibleGroupsAllocated)
    {
        mVisibleGroups[mVisibleGroupsSize] = group;
    }
    else
    {
        pushBack(mVisibleGroups, mVisibleGroupsAllocated, group);
    }
    ++mVisibleGroupsSize;
    mVisibleGroupsEnd = &mVisibleGroups[mVisibleGroupsSize];
}

void LLCullResult::pushAlphaGroup(LLSpatialGroup* group)
{
    if (mAlphaGroupsSize < mAlphaGroupsAllocated)
    {
        mAlphaGroups[mAlphaGroupsSize] = group;
    }
    else
    {
        pushBack(mAlphaGroups, mAlphaGroupsAllocated, group);
    }
    ++mAlphaGroupsSize;
    mAlphaGroupsEnd = &mAlphaGroups[mAlphaGroupsSize];
}

void LLCullResult::pushRiggedAlphaGroup(LLSpatialGroup* group)
{
    if (mRiggedAlphaGroupsSize < mRiggedAlphaGroupsAllocated)
    {
        mRiggedAlphaGroups[mRiggedAlphaGroupsSize] = group;
    }
    else
    {
        pushBack(mRiggedAlphaGroups, mRiggedAlphaGroupsAllocated, group);
    }
    ++mRiggedAlphaGroupsSize;
    mRiggedAlphaGroupsEnd = &mRiggedAlphaGroups[mRiggedAlphaGroupsSize];
}

void LLCullResult::pushOcclusionGroup(LLSpatialGroup* group)
{
    if (mOcclusionGroupsSize < mOcclusionGroupsAllocated)
    {
        mOcclusionGroups[mOcclusionGroupsSize] = group;
    }
    else
    {
        pushBack(mOcclusionGroups, mOcclusionGroupsAllocated, group);
    }
    ++mOcclusionGroupsSize;
    mOcclusionGroupsEnd = &mOcclusionGroups[mOcclusionGroupsSize];
}

void LLCullResult::pushDrawableGroup(LLSpatialGroup* group)
{
#if LL_DEBUG_CULL_RESULT
    // group must NOT be in the drawble groups list already
    llassert(std::find(&mDrawableGroups[0], mDrawableGroupsEnd, group) == mDrawableGroupsEnd);
#endif
    if (mDrawableGroupsSize < mDrawableGroupsAllocated)
    {
        mDrawableGroups[mDrawableGroupsSize] = group;
    }
    else
    {
        pushBack(mDrawableGroups, mDrawableGroupsAllocated, group);
    }
    ++mDrawableGroupsSize;
    mDrawableGroupsEnd = &mDrawableGroups[mDrawableGroupsSize];
}

void LLCullResult::pushDrawable(LLDrawable* drawable)
{
#if LL_DEBUG_CULL_RESULT
    // drawable must NOT be in the visible list already
    llassert(std::find(&mVisibleList[0], mVisibleListEnd, drawable) == mVisibleListEnd);
#endif
    if (mVisibleListSize < mVisibleListAllocated)
    {
        mVisibleList[mVisibleListSize] = drawable;
    }
    else
    {
        pushBack(mVisibleList, mVisibleListAllocated, drawable);
    }
    ++mVisibleListSize;
    mVisibleListEnd = &mVisibleList[mVisibleListSize];
}

void LLCullResult::pushBridge(LLSpatialBridge* bridge)
{
    if (mVisibleBridgeSize < mVisibleBridgeAllocated)
    {
        mVisibleBridge[mVisibleBridgeSize] = bridge;
    }
    else
    {
        pushBack(mVisibleBridge, mVisibleBridgeAllocated, bridge);
    }
    ++mVisibleBridgeSize;
    mVisibleBridgeEnd = &mVisibleBridge[mVisibleBridgeSize];
}

void LLCullResult::pushDrawInfo(U32 type, LLDrawInfo* draw_info)
{
    if (mRenderMapSize[type] < mRenderMapAllocated[type])
    {
        mRenderMap[type][mRenderMapSize[type]] = draw_info;
    }
    else
    {
        pushBack(mRenderMap[type], mRenderMapAllocated[type], draw_info);
    }
    ++mRenderMapSize[type];
    mRenderMapEnd[type] = &(mRenderMap[type][mRenderMapSize[type]]);
}


void LLCullResult::assertDrawMapsEmpty()
{
    for (U32 i = 0; i < LLRenderPass::NUM_RENDER_TYPES; i++)
    {
        if (mRenderMapSize[i] != 0)
        {
            LL_ERRS() << "Stale LLDrawInfo's in LLCullResult!"
                << " (mRenderMapSize[" << i << "] = " << mRenderMapSize[i] << ")" << LL_ENDL;
        }
    }
}
