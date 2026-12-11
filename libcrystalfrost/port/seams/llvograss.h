/**
 * libcrystalfrost seam standing in for newview/llvograss.h.
 *
 * CF-PORT-NEXT(FLORA): grass is not rendered or built here (LLViewerObject::createObject() makes no LLVOGrass). What
 * stands in is the species table the build tools read: Firestorm's <FS:Ansariel> FIRE-7802 grass selection (the build
 * floater's tree/grass combo, LLToolPlacer's get_selected_plant()) lists LLVOGrass::sSpeciesTable by mName and rezzes
 * with a species index below sMaxGrassSpecies. LLVOGrass::initClass() (seams/llvotree.cpp) reads
 * app_settings/grass.xml as Firestorm does, keeping only the fields the build tools use (species id, name, texture).
 *
 * This library is derived from the Firestorm viewer and is licensed under
 * the GNU Lesser General Public License, version 2.1.
 */
#ifndef LL_VO_GRASS_
#define LL_VO_GRASS_

#include "lluuid.h"

#include <map>
#include <string>

class LLVOGrass
{
public:
    static void initClass();
    static void cleanupClass();

    static S32 sMaxGrassSpecies;

    // llvograss.h, the fields the build tools use (CF-PORT-NEXT(FLORA): the blade sizes)
    struct GrassSpeciesData
    {
        LLUUID  mTextureID;

        // <FS:Ansariel> FIRE-7802: Grass and tree selection in build tool
        std::string mName;
    };

    typedef std::map<U32, GrassSpeciesData*> SpeciesMap;

// <FS:Ansariel> FIRE-7802: Grass and tree selection in build tool
public:
// </FS:Ansariel>
    static SpeciesMap sSpeciesTable;
};
#endif // LL_VO_GRASS_
