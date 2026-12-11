/**
 * libcrystalfrost seam standing in for newview/llfloatergltfasseteditor.h.
 *
 * CF-PORT-NEXT(UI): the GLTF asset editor ("gltf_asset_editor") is not registered, so no instance exists.
 *
 * This library is derived from the Firestorm viewer and is licensed under
 * the GNU Lesser General Public License, version 2.1.
 */
#ifndef LL_LLFLOATERGLTFASSETEDITOR_H
#define LL_LLFLOATERGLTFASSETEDITOR_H

#include "llfloater.h"

class LLFloaterGLTFAssetEditor : public LLFloater
{
public:
    void dirty() {}
};

#endif // LL_LLFLOATERGLTFASSETEDITOR_H
