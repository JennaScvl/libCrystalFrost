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
    struct Joint
    {
        std::string name;
        S32         parent = -1;
        bool        bone = true;
        bool        extended = false;
        LLVector3   position;
        LLVector3   rotation;
        LLVector3   scale{ 1.f, 1.f, 1.f };
        LLVector3   pivot;
        LLVector3   end;
        std::vector<S32> children;
    };

    const std::vector<Joint>* load(const std::string& data_dir);

    S32 find(const std::string& name);

    bool emit(const std::string& data_dir);
}
