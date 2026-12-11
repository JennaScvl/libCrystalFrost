/**
 * libcrystalfrost seam standing in for newview/llvotree.h.
 *
 * CF-PORT-NEXT(FLORA): trees are not rendered or built here (LLViewerObject::createObject() makes no LLVOTree). What
 * stands in is the species table the build tools read: Firestorm's <FS:Ansariel> FIRE-7802 tree selection (the build
 * floater's tree/grass combo, LLToolPlacer's get_selected_plant()) lists LLVOTree::sSpeciesTable by mName and rezzes
 * with a species index below sMaxTreeSpecies. LLVOTree::initClass() (seams/llvotree.cpp) reads app_settings/trees.xml
 * as Firestorm does, keeping only the fields the build tools use (species id, name, texture id).
 *
 * This library is derived from the Firestorm viewer and is licensed under
 * the GNU Lesser General Public License, version 2.1.
 */
#ifndef LL_LLVOTREE_H
#define LL_LLVOTREE_H

#include "lluuid.h"

#include <map>
#include <string>

class LLVOTree
{
public:
    static void initClass();
    static void cleanupClass();

    static S32 sMaxTreeSpecies;

    // llvotree.h, the fields the build tools use (CF-PORT-NEXT(FLORA): the tree's shape parameters)
    struct TreeSpeciesData
    {
        LLUUID mTextureID;

        // <FS:Ansariel> FIRE-7802: Grass and tree selection in build tool
        std::string     mName;          //  Designated name in XML
    };

    typedef std::map<U32, TreeSpeciesData*> SpeciesMap;

// <FS:Ansariel> FIRE-7802: Grass and tree selection in build tool
public:
    static SpeciesMap sSpeciesTable;
// </FS:Ansariel>
};

#endif // LL_LLVOTREE_H
