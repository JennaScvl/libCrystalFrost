/*
 * libcrystalfrost - the avatar skeleton definition: bones and collision volumes
 * from character/avatar_skeleton.xml and attachment points from
 * character/avatar_lad.xml, as LLAvatarAppearance and LLVOAvatar read them.
 *
 * This library is derived from the Firestorm viewer and is licensed under
 * the GNU Lesser General Public License, version 2.1.
 */
#pragma once

#include <string>
#include <vector>

#include "llmath.h"
#include "v3math.h"

namespace cf::skeleton
{
    // One joint as written in avatar_skeleton.xml (SL axes). Joints are in
    // file order: depth first, parents before children; 0 is mPelvis.
    struct Joint
    {
        std::string name;
        S32         parent = -1;       // index; -1 = mRoot (the avatar root)
        bool        bone = true;       // false: collision volume
        bool        extended = false;  // support="extended" (Bento)
        LLVector3   position;          // "pos" (mPelvis forced to zero, SL-315)
        LLVector3   rotation;          // "rot", Euler degrees (mayaQ XYZ)
        LLVector3   scale{ 1.f, 1.f, 1.f };
        LLVector3   pivot;             // skin offset (bones only)
        LLVector3   end;
        std::vector<S32> children;     // bones and volumes, file order
    };

    // Parses avatar_skeleton.xml under `data_dir` once; null on failure.
    const std::vector<Joint>* load(const std::string& data_dir);

    // Index of a joint by name or alias, or -1.
    S32 find(const std::string& name);

    // Pushes CF_EVENT_AVATAR_SKELETON. Network thread. Returns false (and
    // logs) if the character files are missing or invalid.
    bool emit(const std::string& data_dir);
}
