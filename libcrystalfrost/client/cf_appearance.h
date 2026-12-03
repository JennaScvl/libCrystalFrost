/*
 * libcrystalfrost - system avatar body definitions.
 *
 * The body meshes (.llm, with their LODs, skin weights and morph targets)
 * named by character/avatar_lad.xml, read as LLPolyMeshSharedData does,
 * and which visual parameter drives each morph. They go to the renderer
 * once per login (CF_EVENT_AVATAR_MESHES); the render bridge
 * (cf_render_emit.cpp) reads the morph order when it builds each avatar's
 * CF_EVENT_AVATAR_APPEARANCE from the ported LLVOAvatar.
 *
 * Everything per avatar (AvatarAppearance, visual parameter values, drivers,
 * skeletal distortions, joint overrides, bakes) is the ported LLVOAvatar's.
 *
 * Network thread only.
 *
 * This library is derived from the Firestorm viewer and is licensed under
 * the GNU Lesser General Public License, version 2.1.
 */
#pragma once

#include <map>
#include <memory>
#include <string>
#include <vector>

#include "llmath.h"
#include "lluuid.h"
#include "v3math.h"

namespace cf
{
    class Appearance
    {
    public:
        Appearance();
        ~Appearance();

        void init(const std::string& data_dir);

        static const Appearance* current();

        bool emitMeshes();

        bool load() { return loadDefinitions(); }

        const std::vector<std::vector<S32>>* morphParams() const;

        struct VisualParamTable
        {
            std::vector<U8>   payload;
            std::vector<S32>  ids;
            std::vector<S32>  groups;
            std::vector<U8>   types;
            std::vector<U8>   drivenByTable;
            std::vector<std::vector<U8>> ownedMorphs;
            std::vector<U8>   ownedSkeletonJoints;
            std::vector<S32>  ownedJoints;
            std::vector<std::string> ownedJointNames;
            S32               boneCount = 0;
            S32               typeCounts[4] = {};
            S32               roots = 0;
            std::vector<std::string> missing;
        };
        const VisualParamTable* visualParamTable(const std::vector<std::string>& roots) const;

        struct Definitions;

    private:
        bool loadDefinitions();

        std::string                    mDataDir;
        std::unique_ptr<Definitions>   mDefs;
        bool                           mDefsTried = false;
        mutable std::unique_ptr<VisualParamTable> mParamTable;
    };
}
