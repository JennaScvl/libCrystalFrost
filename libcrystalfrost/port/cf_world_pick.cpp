/**
 * libcrystalfrost: world picking's bounding volume hierarchy and the ground (see cf_world_pick.h).
 *
 * This library is derived from the Firestorm viewer and is licensed under
 * the GNU Lesser General Public License, version 2.1.
 */
#include "llviewerprecompiledheaders.h"

#include "cf_world_pick.h"

#include "llagent.h"
#include "llbbox.h"
#include "lldrawable.h"
#include "llframetimer.h"
#include "llviewerobject.h"
#include "llviewerobjectlist.h"
#include "llviewerregion.h"
#include "llvoavatar.h"
#include "llvolume.h"           // LLLineSegmentBoxIntersect
#include "llvosurfacepatch.h"
#include "llworld.h"

#include <algorithm>
#include <map>
#include <vector>

namespace cf::pick
{
    namespace
    {
        struct Leaf
        {
            LLDrawable* drawable;
            LLVector3   min;
            LLVector3   max;
            LLVector3   centroid;
            U32         partition;
        };

        struct Node
        {
            LLVector3   min;
            LLVector3   max;
            S32         left = -1;      // children (internal) or -1
            S32         right = -1;
            S32         first = 0;      // leaves [first, first + count) when count > 0
            S32         count = 0;
            U32         partitions = 0; // union of the leaves' partitions
        };

        constexpr S32 MAX_LEAF_SIZE = 4;

        std::vector<Leaf> sLeaves;
        std::vector<Node> sNodes;
        U32 sBuiltFrame = U32_MAX;

        bool finite_box(const LLVector3& min, const LLVector3& max)
        {
            return min.isFinite() && max.isFinite() && min.mV[VX] <= max.mV[VX]
                && min.mV[VY] <= max.mV[VY] && min.mV[VZ] <= max.mV[VZ];
        }

        // An object's agent-space box: avatars by their animated extents, everything else by its oriented
        // bounding box (LLViewerObject::getBoundingBoxAgent()) made axis aligned.
        bool leaf_box(LLViewerObject* objectp, LLDrawable* drawablep, LLVector3& min, LLVector3& max)
        {
            if (drawablep->isAvatar())
            {
                LLVOAvatar* avatarp = objectp->asAvatar();
                if (!avatarp)
                {
                    return false;
                }
                const LLVector3* extents = avatarp->getLastAnimExtents();
                if (extents[0] != extents[1] && finite_box(extents[0], extents[1]))
                {
                    min = extents[0];
                    max = extents[1];
                    return true;
                }
                const LLVector3 half = objectp->getScale() * 0.5f;
                min = drawablep->getPositionAgent() - half;
                max = drawablep->getPositionAgent() + half;
                return finite_box(min, max);
            }
            const LLBBox box = objectp->getBoundingBoxAgent().getAxisAligned();
            min = box.getMinAgent();
            max = box.getMaxAgent();
            return finite_box(min, max);
        }

        void add_leaf(LLViewerObject* objectp, U32 partition)
        {
            LLDrawable* drawablep = objectp ? (LLDrawable*)objectp->mDrawable : NULL;
            if (!drawablep || drawablep->isDead() || objectp->isDead())
            {
                return;
            }
            Leaf leaf;
            if (!leaf_box(objectp, drawablep, leaf.min, leaf.max))
            {
                return;
            }
            leaf.drawable = drawablep;
            leaf.centroid = (leaf.min + leaf.max) * 0.5f;
            leaf.partition = partition;
            sLeaves.push_back(leaf);
        }

        S32 build_node(S32 first, S32 count)
        {
            const S32 index = (S32)sNodes.size();
            sNodes.emplace_back();
            Node node;
            node.min = sLeaves[first].min;
            node.max = sLeaves[first].max;
            LLVector3 cmin = sLeaves[first].centroid, cmax = cmin;
            for (S32 i = first; i < first + count; ++i)
            {
                const Leaf& leaf = sLeaves[i];
                node.min.set(llmin(node.min.mV[VX], leaf.min.mV[VX]), llmin(node.min.mV[VY], leaf.min.mV[VY]), llmin(node.min.mV[VZ], leaf.min.mV[VZ]));
                node.max.set(llmax(node.max.mV[VX], leaf.max.mV[VX]), llmax(node.max.mV[VY], leaf.max.mV[VY]), llmax(node.max.mV[VZ], leaf.max.mV[VZ]));
                cmin.set(llmin(cmin.mV[VX], leaf.centroid.mV[VX]), llmin(cmin.mV[VY], leaf.centroid.mV[VY]), llmin(cmin.mV[VZ], leaf.centroid.mV[VZ]));
                cmax.set(llmax(cmax.mV[VX], leaf.centroid.mV[VX]), llmax(cmax.mV[VY], leaf.centroid.mV[VY]), llmax(cmax.mV[VZ], leaf.centroid.mV[VZ]));
                node.partitions |= leaf.partition;
            }
            if (count <= MAX_LEAF_SIZE)
            {
                node.first = first;
                node.count = count;
                sNodes[index] = node;
                return index;
            }
            // split at the median along the centroids' longest axis
            const LLVector3 spread = cmax - cmin;
            const S32 axis = spread.mV[VX] >= spread.mV[VY] && spread.mV[VX] >= spread.mV[VZ] ? VX
                           : spread.mV[VY] >= spread.mV[VZ] ? VY : VZ;
            const S32 half = count / 2;
            std::nth_element(sLeaves.begin() + first, sLeaves.begin() + first + half, sLeaves.begin() + first + count,
                             [axis](const Leaf& a, const Leaf& b) { return a.centroid.mV[axis] < b.centroid.mV[axis]; });
            node.left = build_node(first, half);
            node.right = build_node(first + half, count - half);
            sNodes[index] = node;
            return index;
        }

        void build()
        {
            const U32 frame = LLFrameTimer::getFrameCount();
            if (frame == sBuiltFrame)
            {
                return;
            }
            sBuiltFrame = frame;
            sLeaves.clear();
            sNodes.clear();
            for (S32 i = 0; i < gObjectList.getNumObjects(); ++i)
            {
                LLViewerObject* objectp = gObjectList.getObject(i);
                if (!objectp || objectp->isDead() || objectp->isHUDAttachment())
                {
                    continue;   // the HUD is the HUD partition's (LLPipeline::lineSegmentIntersectInHUD())
                }
                // The partition Firestorm files it in (LLVOAvatar / LLVOVolume::getPartitionType()): animated objects,
                // worn or not, and their control avatars are PARTITION_CONTROL_AV, which the world pass walks.
                LLVOAvatar* avatarp = objectp->asAvatar();
                const bool animated = avatarp ? avatarp->isControlAvatar()
                                              : (objectp->isAnimatedObject() && objectp->getControlAvatar());
                add_leaf(objectp, (!animated && (avatarp || objectp->isAttachment())) ? PART_AVATAR : PART_WORLD);
            }
            if (!sLeaves.empty())
            {
                sNodes.reserve(sLeaves.size() * 2 / MAX_LEAF_SIZE + 2);
                build_node(0, (S32)sLeaves.size());
            }
        }

        bool crosses(const LLVector4a& start, const LLVector4a& end, const LLVector3& min, const LLVector3& max)
        {
            const LLVector3 center = (min + max) * 0.5f;
            const LLVector3 size = (max - min) * 0.5f;
            return LLLineSegmentBoxIntersect(LLVector3(start.getF32ptr()), LLVector3(end.getF32ptr()), center, size);
        }

        // the distance along the ray to a box's centre, to visit nearer children first
        F32 order(const LLVector4a& start, const LLVector3& min, const LLVector3& max)
        {
            return dist_vec_squared(LLVector3(start.getF32ptr()), (min + max) * 0.5f);
        }
    }

    void forEachCandidate(const LLVector4a& start, LLVector4a& end, U32 partitions,
                          const std::function<void(LLDrawable* drawable)>& visit)
    {
        build();
        if (sNodes.empty())
        {
            return;
        }
        std::vector<S32> stack;
        stack.push_back(0);
        while (!stack.empty())
        {
            const Node node = sNodes[stack.back()];
            stack.pop_back();
            if (!(node.partitions & partitions) || !crosses(start, end, node.min, node.max))
            {
                continue;
            }
            if (node.count > 0)
            {
                for (S32 i = node.first; i < node.first + node.count; ++i)
                {
                    const Leaf& leaf = sLeaves[i];
                    if ((leaf.partition & partitions) && crosses(start, end, leaf.min, leaf.max))
                    {
                        visit(leaf.drawable);
                    }
                }
                continue;
            }
            // push the farther child first so the nearer is visited first
            const Node& l = sNodes[node.left];
            const Node& r = sNodes[node.right];
            if (order(start, l.min, l.max) <= order(start, r.min, r.max))
            {
                stack.push_back(node.right);
                stack.push_back(node.left);
            }
            else
            {
                stack.push_back(node.left);
                stack.push_back(node.right);
            }
        }
    }

    bool intersectLand(const LLVector4a& start, const LLVector4a& end, LLVector4a& intersection,
                       LLVector4a& normal, LLViewerObject*& land_object)
    {
        const LLVector3 a(start.getF32ptr());
        const LLVector3 b(end.getF32ptr());
        const F32 length = dist_vec(a, b);
        if (length <= 0.f)
        {
            return false;
        }
        const LLVector3 dir = (b - a) / length;
        LLWorld* world = LLWorld::getInstance();

        // above (> 0) or below the ground at a distance along the segment; no land under it = no answer
        auto height_above = [&](F32 t, bool& valid) -> F32
        {
            const LLVector3 p = a + dir * t;
            const LLVector3d global = gAgent.getPosGlobalFromAgent(p);
            valid = world->getRegionFromPosGlobal(global) != NULL;
            return valid ? p.mV[VZ] - world->resolveLandHeightGlobal(global) : 0.f;
        };

        // walk the segment at the grid's metre, then halve down to a centimetre
        constexpr F32 STEP = 0.5f;
        bool valid_prev = false;
        F32 t_prev = 0.f;
        F32 h_prev = height_above(0.f, valid_prev);
        for (F32 t = STEP; t_prev < length; t += STEP)
        {
            t = llmin(t, length);
            bool valid = false;
            const F32 h = height_above(t, valid);
            if (valid && valid_prev && h_prev >= 0.f && h < 0.f)
            {
                F32 lo = t_prev, hi = t;
                for (S32 i = 0; i < 16 && hi - lo > 0.01f; ++i)
                {
                    const F32 mid = (lo + hi) * 0.5f;
                    bool v = false;
                    (height_above(mid, v) >= 0.f ? lo : hi) = mid;
                }
                const LLVector3 hit = a + dir * hi;
                intersection.load3(hit.mV);

                // the surface normal from the heightfield around the hit (one grid step either way)
                const LLVector3d g = gAgent.getPosGlobalFromAgent(hit);
                const F32 dzdx = (world->resolveLandHeightGlobal(g + LLVector3d(1.0, 0.0, 0.0))
                                - world->resolveLandHeightGlobal(g - LLVector3d(1.0, 0.0, 0.0))) * 0.5f;
                const F32 dzdy = (world->resolveLandHeightGlobal(g + LLVector3d(0.0, 1.0, 0.0))
                                - world->resolveLandHeightGlobal(g - LLVector3d(0.0, 1.0, 0.0))) * 0.5f;
                LLVector3 n(-dzdx, -dzdy, 1.f);
                n.normalize();
                normal.load3(n.mV);

                // the region's surface patch stand-in (one per region, made on its first hit)
                static std::map<U64, LLPointer<LLViewerObject>> sPatches;
                LLViewerRegion* regionp = world->getRegionFromPosGlobal(g);
                land_object = NULL;
                if (regionp)
                {
                    LLPointer<LLViewerObject>& patch = sPatches[regionp->getHandle()];
                    if (patch.isNull() || patch->getRegion() != regionp)
                    {
                        patch = new LLVOSurfacePatch(LLUUID::null, LLViewerObject::LL_VO_SURFACE_PATCH, regionp);
                    }
                    land_object = patch;
                }
                return land_object != NULL;
            }
            valid_prev = valid;
            h_prev = h;
            t_prev = t;
        }
        return false;
    }
}
