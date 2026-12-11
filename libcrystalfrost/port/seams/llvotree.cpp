/**
 * libcrystalfrost seam standing in for newview/llvotree.cpp and llvograss.cpp (see seams/llvotree.h, llvograss.h):
 * the tree and grass species tables the build tools read. CF-PORT-NEXT(FLORA): the objects themselves.
 *
 * This library is derived from the Firestorm viewer and is licensed under
 * the GNU Lesser General Public License, version 2.1.
 */
#include "llviewerprecompiledheaders.h"

#include "llvotree.h"
#include "llvograss.h"

#include "lldir.h"
#include "llnotificationsutil.h"
#include "llstl.h"
#include "llxmltree.h"

// llvotree.cpp, verbatim
LLVOTree::SpeciesMap LLVOTree::sSpeciesTable;
S32 LLVOTree::sMaxTreeSpecies = 0;

// llvograss.cpp, verbatim
S32 LLVOGrass::sMaxGrassSpecies = 0;
LLVOGrass::SpeciesMap LLVOGrass::sSpeciesTable;

// llvotree.cpp LLVOTree::initClass(), verbatim but for the fields the build tools don't use
void LLVOTree::initClass()
{
    std::string xml_filename = gDirUtilp->getExpandedFilename(LL_PATH_APP_SETTINGS,"trees.xml");

    LLXmlTree tree_def_tree;

    if (!tree_def_tree.parseFile(xml_filename))
    {
        // libcrystalfrost: Firestorm stops here (LL_ERRS: "Please re-install the viewer!"); the library keeps running
        // without the tree list (the build floater's combo stays empty, new trees get species 0).
        LL_WARNS() << "Failed to parse tree file " << xml_filename << LL_ENDL;
        return;
    }

    LLXmlTreeNode* rootp = tree_def_tree.getRoot();

    for (LLXmlTreeNode* tree_def = rootp->getFirstChild();
        tree_def;
        tree_def = rootp->getNextChild())
        {
            if (!tree_def->hasName("tree"))
            {
                LL_WARNS() << "Invalid tree definition node " << tree_def->getName() << LL_ENDL;
                continue;
            }
            LLUUID id;

            // <FS:Ansariel> FIRE-7802: Grass and tree selection in build tool
            std::string name;

            bool success{ true };
            S32 species;
            static LLStdStringHandle species_id_string = LLXmlTree::addAttributeString("species_id");
            if (!tree_def->getFastAttributeS32(species_id_string, species))
            {
                LL_WARNS() << "No species id defined" << LL_ENDL;
                continue;
            }

            if (species < 0)
            {
                LL_WARNS() << "Invalid species id " << species << LL_ENDL;
                continue;
            }

            if (sSpeciesTable.count(species))
            {
                LL_WARNS() << "Tree species " << species << " already defined! Duplicate discarded." << LL_ENDL;
                continue;
            }

            TreeSpeciesData* newTree = new TreeSpeciesData();

            static LLStdStringHandle texture_id_string = LLXmlTree::addAttributeString("texture_id");
            success &= tree_def->getFastAttributeUUID(texture_id_string, id);
            newTree->mTextureID = id;

            // CF-PORT-NEXT(FLORA): droop, twist, branches, depth, scale_step, trunk_depth, branch_length,
            // trunk_length, leaf_scale, billboard_scale, billboard_ratio, trunk_aspect, branch_aspect, leaf_rotate,
            // noise_mag, noise_scale, taper, repeat_z (the tree's shape)

            // <FS:Ansariel> FIRE-7802: Grass and tree selection in build tool
            static LLStdStringHandle name_string = LLXmlTree::addAttributeString("name"); // MC
            tree_def->getFastAttributeString(name_string, name);
            newTree->mName = name;
            // </FS:Ansariel>

            sSpeciesTable[species] = newTree;

            if (species >= sMaxTreeSpecies) sMaxTreeSpecies = species + 1;

            if (!success)
            {
                LL_WARNS() << "Incomplete definition of tree " << name << LL_ENDL;
            }
        }

        bool have_all_trees {true};
        std::string err;

        for (S32 i=0;i<sMaxTreeSpecies;++i)
        {
            if (!sSpeciesTable.count(i))
            {
                err.append(llformat(" %d",i));
                have_all_trees = false;
            }
        }

        if (!have_all_trees)
        {
            LLSD args;
            args["SPECIES"] = err;
            LLNotificationsUtil::add("ErrorUndefinedTrees", args);
        }
};

//static, verbatim
void LLVOTree::cleanupClass()
{
    std::for_each(sSpeciesTable.begin(), sSpeciesTable.end(), DeletePairedPointer());
    sSpeciesTable.clear();
}

// llvograss.cpp LLVOGrass::initClass(), verbatim but for the fields the build tools don't use
void LLVOGrass::initClass()
{
    // CF-PORT-NEXT(FLORA): LLVector3 pos; F32 x, y, rot (the blades' distribution, below)

    std::string xml_filename = gDirUtilp->getExpandedFilename(LL_PATH_APP_SETTINGS,"grass.xml");

    LLXmlTree grass_def_grass;

    if (!grass_def_grass.parseFile(xml_filename))
    {
        // libcrystalfrost: LL_WARNS instead of Firestorm's LL_ERRS (see LLVOTree::initClass())
        LL_WARNS() << "Failed to parse grass file." << LL_ENDL;
        return;
    }

    LLXmlTreeNode* rootp = grass_def_grass.getRoot();

    for (LLXmlTreeNode* grass_def = rootp->getFirstChild();
        grass_def;
        grass_def = rootp->getNextChild())
    {
        if (!grass_def->hasName("grass"))
        {
            LL_WARNS() << "Invalid grass definition node " << grass_def->getName() << LL_ENDL;
            continue;
        }
        LLUUID id;
        // <FS:Ansariel> FIRE-7802: Grass and tree selection in build tool
        std::string name;

        bool success{ true };

        S32 species;
        static LLStdStringHandle species_id_string = LLXmlTree::addAttributeString("species_id");
        if (!grass_def->getFastAttributeS32(species_id_string, species))
        {
            LL_WARNS() << "No species id defined" << LL_ENDL;
            continue;
        }

        if (species < 0)
        {
            LL_WARNS() << "Invalid species id " << species << LL_ENDL;
            continue;
        }

        GrassSpeciesData* newGrass = new GrassSpeciesData();


        static LLStdStringHandle texture_id_string = LLXmlTree::addAttributeString("texture_id");
        grass_def->getFastAttributeUUID(texture_id_string, id);
        newGrass->mTextureID = id;

        // CF-PORT-NEXT(FLORA): blade_size_x, blade_size_y

        // <FS:Ansariel> FIRE-7802: Grass and tree selection in build tool
        static LLStdStringHandle name_string = LLXmlTree::addAttributeString("name");
        grass_def->getFastAttributeString(name_string, name);
        newGrass->mName = name;
        // </FS:Ansariel>

        if (sSpeciesTable.count(species))
        {
            LL_INFOS() << "Grass species " << species << " already defined! Duplicate discarded." << LL_ENDL;
            delete newGrass;
            continue;
        }
        else
        {
            sSpeciesTable[species] = newGrass;
        }

        if (species >= sMaxGrassSpecies) sMaxGrassSpecies = species + 1;

        if (!success)
        {
            LL_WARNS() << "Incomplete definition of grass " << name << LL_ENDL;
        }
    }

    bool have_all_grass{ true };
    std::string err;

    for (S32 i=0;i<sMaxGrassSpecies;++i)
    {
        if (!sSpeciesTable.count(i))
        {
            err.append(llformat(" %d",i));
            have_all_grass = false;
        }
    }

    if (!have_all_grass)
    {
        LLSD args;
        args["SPECIES"] = err;
        LLNotificationsUtil::add("ErrorUndefinedGrasses", args);
    }

    // CF-PORT-NEXT(FLORA): the blades' random distribution (exp_x, exp_y, rot_x, rot_y, dz_x, dz_y, w_mod)
}

//static, verbatim
void LLVOGrass::cleanupClass()
{
    std::for_each(sSpeciesTable.begin(), sSpeciesTable.end(), DeletePairedPointer());
    sSpeciesTable.clear();
}
