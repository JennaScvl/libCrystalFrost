/**
 * libcrystalfrost seam standing in for newview/llpreviewtexture.h.
 *
 * CF-PORT-NEXT(PREVIEWS): the texture, sound, animation and gesture preview
 * floaters are not registered, so LLFloaterReg finds no instance of them and
 * opening such an item opens nothing. (Notecards and scripts are ported:
 * port/llpreviewnotecard.cpp, port/llpreviewscript.cpp.)
 *
 * This library is derived from the Firestorm viewer and is licensed under
 * the GNU Lesser General Public License, version 2.1.
 */
#ifndef LL_LLPREVIEWTEXTURE_H
#define LL_LLPREVIEWTEXTURE_H

#include "llpreview.h"
#include "lluuid.h"

#include <string>

// An LLPreview, as in Firestorm (the notecards' embedded textures call LLPreview's setAuxItem / setNotecardInfo on
// it); never created.
class LLPreviewTexture : public LLPreview
{
public:
    void setUpdateDimensions(bool update) { }
    void openToSave() { }
    void saveAs() { }
    void saveMultipleToFile(const std::string& file_name = "") { }
    static void saveMultiple(uuid_vec_t ids) { }
};

#endif // LL_LLPREVIEWTEXTURE_H
