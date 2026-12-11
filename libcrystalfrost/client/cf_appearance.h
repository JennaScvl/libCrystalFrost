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

        // The session's definitions (set by init()), for the UI's previews (port/cf_upload_model.cpp); null
        // before. Library thread.
        static const Appearance* current();

        // Login: loads the definitions (once) and pushes CF_EVENT_AVATAR_MESHES.
        bool emitMeshes();

        // Loads the definitions (once; emitMeshes() does too). False if they could not be read.
        bool load() { return loadDefinitions(); }

        // Per body part (CF_EVENT_AVATAR_MESHES order), per morph: the visual parameter ID whose weight is
        // the blend shape weight (0: none). Null until the definitions loaded.
        const std::vector<std::vector<S32>>* morphParams() const;

        // CF_EVENT_VISUAL_PARAMS ("Renderer visual parameters" in libcrystalfrost.h): the visual parameters named
        // (looked up case-insensitively, as LLCharacter::getVisualParam(name)) and everything they drive.
        struct VisualParamTable
        {
            std::vector<U8>   payload;                // the event's data
            std::vector<S32>  ids;                    // table order (ascending)
            std::vector<S32>  groups;                 // EVisualParamGroup, per entry
            std::vector<U8>   types;                  // cf_visual_param_type, per entry
            std::vector<U8>   drivenByTable;          // per entry: a table driver drives it
            std::vector<std::vector<U8>> ownedMorphs; // per body part, per morph: a table morph weights it
            std::vector<U8>   ownedSkeletonJoints;    // per CF_EVENT_AVATAR_SKELETON joint: a table parameter moves it
            std::vector<S32>  ownedJoints;            // the same, as joint numbers (ascending)
            std::vector<std::string> ownedJointNames; // their names
            std::vector<S32>  ownedJointSkeletonIndex;// their CF_EVENT_AVATAR_SKELETON index
            S32               boneCount = 0;
            S32               typeCounts[4] = {};     // by cf_visual_param_type
            S32               roots = 0;              // named parameters found
            std::vector<std::string> missing;         // names not found (or naming several IDs)
        };
        // Built once, from the first `roots`; null until the definitions loaded (or if the skeleton is missing).
        const VisualParamTable* visualParamTable(const std::vector<std::string>& roots) const;
        // API 71: the same layout with every avatar_lad.xml parameter (all of them roots), for the appearance
        // editor's self preview (cf_wearable_bridge.h). Built once; null as above.
        const VisualParamTable* fullVisualParamTable() const;

        struct Definitions; // parsed avatar_lad.xml and meshes

    private:
        bool loadDefinitions();

        std::string                    mDataDir;
        std::unique_ptr<Definitions>   mDefs;
        bool                           mDefsTried = false;
        std::unique_ptr<VisualParamTable> buildVisualParamTable(const std::vector<std::string>& roots, bool all) const;

        mutable std::unique_ptr<VisualParamTable> mParamTable;
        mutable std::unique_ptr<VisualParamTable> mFullParamTable;
    };
}
