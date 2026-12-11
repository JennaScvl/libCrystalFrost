/**
 * libcrystalfrost seam standing in for newview/llsurface.h.
 *
 * Firestorm's LLSurface is a region's terrain: the height field, its patches,
 * the water object and the surface texture. In libcrystalfrost the terrain is the
 * session's (client/cf_terrain.cpp) and the renderer draws it, so this
 * stand-in only keeps what the mini map reads: the surface texture
 * (getSTexture(), the region's map tile from the map server,
 * LLWorldMipmap::loadObjectsTile()), with Firestorm's request throttle.
 * CF-CUT(GL): the height field, patches, water and neighbour links.
 *
 * This library is derived from the Firestorm viewer and is licensed under
 * the GNU Lesser General Public License, version 2.1.
 */
#ifndef LL_LLSURFACE_H
#define LL_LLSURFACE_H

#include "llpointer.h"
#include "lltimer.h"
#include "v3dmath.h"

class LLViewerRegion;
class LLViewerTexture;

class LLSurface
{
public:
    LLSurface(U32 type, LLViewerRegion *regionp = NULL);
    virtual ~LLSurface();

    // llsurface.cpp create(), the parts kept (see the file comment): the texture size and initTextures().
    void create(const S32 surface_grid_width,
                const S32 surface_patch_width,
                const LLVector3d &origin_global,
                const F32 width);   // Allocates and initializes surface

    void setRegion(LLViewerRegion *regionp) { mRegionp = regionp; }

    LLViewerTexture* getSTexture();

    LLViewerRegion *getRegion() const       { return mRegionp; }

protected:
    void createSTexture();
    void initTextures();

    LLPointer<LLViewerTexture> mSTexturep;      // Texture for surface

    static S32  sTextureSize;               // Size of the surface texture
    LLTimer     mTimer; // timer to throttle initial requests until the mSTexture is fully fetched

private:
    U32         mType;              // Useful for identifying derived classes
    LLVector3d  mOriginGlobal;      // In absolute frame
    LLViewerRegion *mRegionp; // Patch whose coordinate system this surface is using.
};

#endif // LL_LLSURFACE_H
