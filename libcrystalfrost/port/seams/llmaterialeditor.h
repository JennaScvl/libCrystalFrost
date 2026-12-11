/**
 * libcrystalfrost seam standing in for newview/llmaterialeditor.h.
 *
 * CF-PORT-NEXT(UI): the PBR material editor is not ported. Importing a material does nothing. The permission checks
 * the build floater's texture panel asks are Firestorm's (seams/llmaterialeditor.cpp).
 *
 * This library is derived from the Firestorm viewer and is licensed under
 * the GNU Lesser General Public License, version 2.1.
 */
#ifndef LL_LLMATERIALEDITOR_H
#define LL_LLMATERIALEDITOR_H

#include "lluuid.h"
#include "llsd.h"

#include <string>

class LLPermissions;

class LLMaterialEditor
{
public:
    static void importMaterial(const LLUUID dest_folder = LLUUID::null) { }   // CF-PORT-NEXT(UI)

    // llmaterialeditor.h, verbatim (seams/llmaterialeditor.cpp)
    static bool canModifyObjectsMaterial();
    static bool canSaveObjectsMaterial();
    static bool canClipboardObjectsMaterial();
    static bool capabilitiesAvailable();

    // llmaterialeditor.h (seams/llmaterialeditor.cpp): the build floater's "Save" (save_selected_pbr): the selected
    // faces' material into the agent's inventory, named in the "SaveMaterialAs" notification
    static void saveObjectsMaterialAs();
    static void onSaveObjectsMaterialAsMsgCallback(const LLSD& notification, const LLSD& response, const LLPermissions& permissions);
    static void createInventoryItem(const std::string &buffer, const std::string &name, const std::string &desc, const LLPermissions& permissions, const LLUUID& upload_folder);
};


#endif // LL_LLMATERIALEDITOR_H
