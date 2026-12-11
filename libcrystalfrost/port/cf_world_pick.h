/**
 * libcrystalfrost: what world picking walks (LLPipeline::lineSegmentIntersectInWorld()).
 *
 * Firestorm walks each region's spatial partitions (render octrees) along the
 * pick ray. The library has no render octrees: a bounding volume hierarchy
 * over every world drawable's agent-space box (objects, trees and grass,
 * attachments, avatars; not HUD attachments) stands in for them. It is
 * rebuilt on the first pick of each frame, so it always matches what moved.
 * The candidates it returns get Firestorm's own tests (the drawable checks of
 * LLOctreeIntersect::check() and each object's lineSegmentIntersect()).
 *
 * The ground: Firestorm's terrain partition holds the surface patch objects
 * (their patch geometry); here the ray meets the regions' heightfields
 * (LLWorld::resolveLandHeightGlobal(), the heights the patches are built from).
 *
 * This library is derived from the Firestorm viewer and is licensed under
 * the GNU Lesser General Public License, version 2.1.
 */
#ifndef CF_WORLD_PICK_H
#define CF_WORLD_PICK_H

#include "llvector4a.h"

#include <functional>

class LLDrawable;
class LLViewerObject;

namespace cf::pick
{
    enum Partition : U32
    {
        PART_WORLD = 1,     // PARTITION_VOLUME, BRIDGE, CONTROL_AV, TREE, GRASS
        PART_AVATAR = 2,    // PARTITION_AVATAR: avatars and their (non-HUD) attachments
    };

    // Every drawable in the given partitions whose box the segment crosses, nearest box first. The visitor
    // gets the current end of the segment (it may shorten it, as the octree traversal's mEnd).
    void forEachCandidate(const LLVector4a& start, LLVector4a& end, U32 partitions,
                          const std::function<void(LLDrawable* drawable)>& visit);

    // The ground along the segment: true with the point (agent space) and the surface normal when it meets
    // a region's heightfield before end; the region's surface patch stand-in in land_object.
    bool intersectLand(const LLVector4a& start, const LLVector4a& end, LLVector4a& intersection,
                       LLVector4a& normal, LLViewerObject*& land_object);
}

#endif // CF_WORLD_PICK_H
