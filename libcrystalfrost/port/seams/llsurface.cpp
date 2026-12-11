/**
 * libcrystalfrost seam standing in for newview/llsurface.cpp (see seams/llsurface.h): the surface texture only,
 * verbatim. The map tile comes from LLWorldMipmap::loadObjectsTile() (port/llworldmipmap.cpp).
 *
 * This library is derived from the Firestorm viewer and is licensed under
 * the GNU Lesser General Public License, version 2.1.
 */
#include "llviewerprecompiledheaders.h"

#include "llsurface.h"

#include "llregionhandle.h"
#include "llviewertexture.h"
#include "llviewerregion.h"
#include "llworldmipmap.h"

namespace
{
    // ---------------- Local Constants ---------------
    static constexpr float MIN_TEXTURE_REQUEST_INTERVAL = 5.0f;
}

// <FS:CR> Aurora Sim
S32 LLSurface::sTextureSize = 256;
// </FS:CR> Aurora Sim

// ---------------- LLSurface:: Public Members ---------------

LLSurface::LLSurface(U32 type, LLViewerRegion *regionp) :
    mSTexturep(nullptr),
    mType(type),
    mOriginGlobal(0.0, 0.0, 0.0),
    mRegionp(regionp)
{
    // CF-CUT(GL): the surface and patch data, the water object (see the header)
}


LLSurface::~LLSurface()
{
    // CF-CUT(GL): the patch data and the terrain draw pool
}

void LLSurface::create(const S32 grids_per_edge,
                       const S32 grids_per_patch_edge,
                       const LLVector3d &origin_global,
                       const F32 width)
{
    // CF-CUT(GL): the grid and patch constants (the height field is the session's)
// <FS:CR> Aurora Sim
    sTextureSize = (S32)width;

    // Trap non-power of 2 widths to avoid GLtexture issues.
    if ((sTextureSize & (sTextureSize - 1)) != 0)
    {
        // Not a power of 2, find the next power of 2
        sTextureSize = 1 << static_cast<S32>( ceil(log2(sTextureSize)) ) ;
    }

    // Clamp to maximum limit
    sTextureSize = std::min(sTextureSize, 1024);
// </FS:CR> Aurora Sim

    mOriginGlobal.setVec(origin_global);

    // CF-CUT(GL): mPVArray.create(), the surface Z and normal arrays, createPatchData()

    ///////////////////////
    //
    // Initialize textures
    //

    initTextures();

    // Has to be done after texture initialization
    // CF-CUT(GL): createPatchData();
}

// verbatim
LLViewerTexture* LLSurface::getSTexture()
{
    if (mSTexturep.notNull() && !mSTexturep->hasGLTexture())
    {
        createSTexture();
    }
    return mSTexturep;
}

// verbatim
void LLSurface::createSTexture()
{
    if (mSTexturep.isNull())
    {
        mTimer.setTimerExpirySec(MIN_TEXTURE_REQUEST_INTERVAL);
    }
    else if (mSTexturep->hasGLTexture())
    {
        // Unexpected: createSTexture() called when a valid texture already exists.
        // This may indicate a logic error in the caller, as textures should not be recreated unnecessarily.
        LL_WARNS() << "Called LLSurface::createSTexture() while we already have a valid texture!" << LL_ENDL;
        return;
    }
    else if (!mTimer.checkExpirationAndReset(MIN_TEXTURE_REQUEST_INTERVAL))
    {
        // We haven't gotten a valid texture yet, but throttle the number of requests to avoid server flooding
        return;
    }

    U64 handle = mRegionp->getHandle();
    U32 grid_x, grid_y;

    grid_from_region_handle(handle, &grid_x, &grid_y);

    mSTexturep = LLWorldMipmap::loadObjectsTile(grid_x, grid_y, 1);
}

void LLSurface::initTextures()
{
    ///////////////////////
    //
    // Main surface texture
    //
    createSTexture();

    // CF-CUT(GL): the water object (LLVOWater; the renderer draws water)
}

// libcrystalfrost: LLWorldMipmap::loadObjectsTile() is port/llworldmipmap.cpp (the world map port)
