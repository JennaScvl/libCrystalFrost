/**
 * libcrystalfrost port of newview/llviewerparceloverlay.cpp: the parcel ownership grid (ParcelOverlay) the mini map
 * draws, verbatim; the GL texture and 3D property lines are cut (marked).
 *
 * @file llviewerparceloverlay.cpp
 * @brief LLViewerParcelOverlay class implementation
 *
 * $LicenseInfo:firstyear=2002&license=viewerlgpl$
 * Second Life Viewer Source Code
 * Copyright (C) 2010, Linden Research, Inc.
 *
 * This library is free software; you can redistribute it and/or
 * modify it under the terms of the GNU Lesser General Public
 * License as published by the Free Software Foundation;
 * version 2.1 of the License only.
 *
 * This library is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the GNU
 * Lesser General Public License for more details.
 *
 * You should have received a copy of the GNU Lesser General Public
 * License along with this library; if not, write to the Free Software
 * Foundation, Inc., 51 Franklin Street, Fifth Floor, Boston, MA  02110-1301  USA
 *
 * Linden Research, Inc., 945 Battery Street, San Francisco, CA  94111  USA
 * $/LicenseInfo$
 */

#include "llviewerprecompiledheaders.h"

#include "llviewerparceloverlay.h"

// indra includes
#include "llparcel.h"
#include "llfloaterreg.h"
#include "llgl.h"
#include "llrender.h"
#include "lluicolor.h"
#include "lluicolortable.h"     // libcrystalfrost: Firestorm gets it through its precompiled header chain
#include "v4color.h"
#include "v2math.h"

// newview includes
#include "llagentcamera.h"
#include "llviewertexture.h"
#include "llviewercontrol.h"
#include "llsurface.h"
#include "llviewerregion.h"
#include "llviewercamera.h"
#include "llviewertexturelist.h"
#include "llselectmgr.h"
// CF-CUT(GL): #include "llfloatertools.h" (renderPropertyLines(), cut below)
#include "llglheaders.h"
#include "pipeline.h"

// libcrystalfrost: llgl.cpp is not compiled (no GL); LLGLUpdate's queue (the class this one derives from) is defined
// here. The pipeline seam does not run it: idleUpdate() below calls updateGL() where Firestorm queues it.
std::list<LLGLUpdate*> LLGLUpdate::sGLQ;


static constexpr U8  OVERLAY_IMG_COMPONENTS = 4;
static constexpr F32 LINE_WIDTH = 0.0625f;

bool LLViewerParcelOverlay::sColorSetInitialized = false;
LLUIColor LLViewerParcelOverlay::sAvailColor;
LLUIColor LLViewerParcelOverlay::sOwnedColor;
LLUIColor LLViewerParcelOverlay::sGroupColor;
LLUIColor LLViewerParcelOverlay::sSelfColor;
LLUIColor LLViewerParcelOverlay::sForSaleColor;
LLUIColor LLViewerParcelOverlay::sAuctionColor;

// [SL:KB] - Patch: World-MinimapOverlay | Checked: 2012-06-20 (Catznip-3.3)
LLViewerParcelOverlay::update_signal_t* LLViewerParcelOverlay::mUpdateSignal = NULL;
// [/SL:KB]

LLViewerParcelOverlay::LLViewerParcelOverlay(LLViewerRegion* region, F32 region_width_meters)
:   mRegion( region ),
    mParcelGridsPerEdge( S32( region_width_meters / PARCEL_GRID_STEP_METERS ) ),
// <FS:CR> Aurora Sim
    mRegionSize(S32(region_width_meters)),
// </FS:CR> Aurora Sim
    mDirty( false ),
    mTimeSinceLastUpdate(),
    mOverlayTextureIdx(-1)
{
    if (!sColorSetInitialized)
    {
        sColorSetInitialized = true;
        sAvailColor = LLUIColorTable::instance().getColor("PropertyColorAvail").get();
        sOwnedColor = LLUIColorTable::instance().getColor("PropertyColorOther").get();
        sGroupColor = LLUIColorTable::instance().getColor("PropertyColorGroup").get();
        sSelfColor = LLUIColorTable::instance().getColor("PropertyColorSelf").get();
        sForSaleColor = LLUIColorTable::instance().getColor("PropertyColorForSale").get();
        sAuctionColor = LLUIColorTable::instance().getColor("PropertyColorAuction").get();
    }

    // Create a texture to hold color information.
    // 4 components
    // Use mipmaps = false, clamped, NEAREST filter, for sharp edges
    mImageRaw = new LLImageRaw(mParcelGridsPerEdge, mParcelGridsPerEdge, OVERLAY_IMG_COMPONENTS);
    mTexture = LLViewerTextureManager::getLocalTexture(mImageRaw.get(), false);
    mTexture->setAddressMode(LLTexUnit::TAM_CLAMP);
    mTexture->setFilteringOption(LLTexUnit::TFO_POINT);

    //
    // Initialize the GL texture with empty data.
    //
    // Create the base texture.
    U8* raw = mImageRaw->getData();
    const S32 COUNT = mParcelGridsPerEdge * mParcelGridsPerEdge * OVERLAY_IMG_COMPONENTS;
    for (S32 i = 0; i < COUNT; i++)
    {
        raw[i] = 0;
    }
    //mTexture->setSubImage(mImageRaw, 0, 0, mParcelGridsPerEdge, mParcelGridsPerEdge);

    // Create storage for ownership information from simulator
    // and initialize it.
    mOwnership = new U8[ mParcelGridsPerEdge * mParcelGridsPerEdge ];
    for (S32 i = 0; i < mParcelGridsPerEdge * mParcelGridsPerEdge; i++)
    {
        mOwnership[i] = PARCEL_PUBLIC;
    }

    // CF-CUT(GL): gPipeline.markGLRebuild(this); (the GL texture upload, LLPipeline::updateGL(); nothing here
    //             draws the 3D land overlay texture)
}


LLViewerParcelOverlay::~LLViewerParcelOverlay()
{
    delete[] mOwnership;
    mOwnership = NULL;
    mImageRaw = NULL;
}

//---------------------------------------------------------------------------
// ACCESSORS
//---------------------------------------------------------------------------
bool LLViewerParcelOverlay::isOwned(const LLVector3& pos) const
{
    S32 row =    S32(pos.mV[VY] / PARCEL_GRID_STEP_METERS);
    S32 column = S32(pos.mV[VX] / PARCEL_GRID_STEP_METERS);
    return (PARCEL_PUBLIC != ownership(row, column));
}

bool LLViewerParcelOverlay::isOwnedSelf(const LLVector3& pos) const
{
    S32 row =    S32(pos.mV[VY] / PARCEL_GRID_STEP_METERS);
    S32 column = S32(pos.mV[VX] / PARCEL_GRID_STEP_METERS);
    return (PARCEL_SELF == ownership(row, column));
}

bool LLViewerParcelOverlay::isOwnedGroup(const LLVector3& pos) const
{
    S32 row =    S32(pos.mV[VY] / PARCEL_GRID_STEP_METERS);
    S32 column = S32(pos.mV[VX] / PARCEL_GRID_STEP_METERS);
    return (PARCEL_GROUP == ownership(row, column));
}

bool LLViewerParcelOverlay::isOwnedOther(const LLVector3& pos) const
{
    S32 row =    S32(pos.mV[VY] / PARCEL_GRID_STEP_METERS);
    S32 column = S32(pos.mV[VX] / PARCEL_GRID_STEP_METERS);
    U8 overlay = ownership(row, column);
    return (PARCEL_OWNED == overlay || PARCEL_FOR_SALE == overlay);
}

bool LLViewerParcelOverlay::encroachesOwned(const std::vector<LLBBox>& boxes) const
{
    // boxes are expected to already be axis aligned
    for (U32 i = 0; i < boxes.size(); ++i)
    {
        LLVector3 min = boxes[i].getMinAgent();
        LLVector3 max = boxes[i].getMaxAgent();

        S32 left   = S32(llclamp((min.mV[VX] / PARCEL_GRID_STEP_METERS), 0.f, REGION_WIDTH_METERS - 1.f));
        S32 right  = S32(llclamp((max.mV[VX] / PARCEL_GRID_STEP_METERS), 0.f, REGION_WIDTH_METERS - 1.f));
        S32 top    = S32(llclamp((min.mV[VY] / PARCEL_GRID_STEP_METERS), 0.f, REGION_WIDTH_METERS - 1.f));
        S32 bottom = S32(llclamp((max.mV[VY] / PARCEL_GRID_STEP_METERS), 0.f, REGION_WIDTH_METERS - 1.f));

        for (S32 row = top; row <= bottom; row++)
        {
            for (S32 column = left; column <= right; column++)
            {
                U8 type = ownership(row, column);
                if ((PARCEL_SELF == type)
                    || (PARCEL_GROUP == type))
                {
                    return true;
                }
            }
        }
    }
    return false;
}
bool LLViewerParcelOverlay::encroachesOnUnowned(const std::vector<LLBBox>& boxes) const
{
    // boxes are expected to already be axis aligned
    for (U32 i = 0; i < boxes.size(); ++i)
    {
        LLVector3 min = boxes[i].getMinAgent();
        LLVector3 max = boxes[i].getMaxAgent();

        S32 left   = S32(llclamp((min.mV[VX] / PARCEL_GRID_STEP_METERS), 0.f, REGION_WIDTH_METERS - 1.f));
        S32 right  = S32(llclamp((max.mV[VX] / PARCEL_GRID_STEP_METERS), 0.f, REGION_WIDTH_METERS - 1.f));
        S32 top    = S32(llclamp((min.mV[VY] / PARCEL_GRID_STEP_METERS), 0.f, REGION_WIDTH_METERS - 1.f));
        S32 bottom = S32(llclamp((max.mV[VY] / PARCEL_GRID_STEP_METERS), 0.f, REGION_WIDTH_METERS - 1.f));

        for (S32 row = top; row <= bottom; row++)
        {
            for (S32 column = left; column <= right; column++)
            {
                U8 type = ownership(row, column);
                if ((PARCEL_SELF != type))
                {
                    return true;
                }
            }
        }
    }
    return false;
}

bool LLViewerParcelOverlay::encroachesOnNearbyParcel(const std::vector<LLBBox>& boxes) const
{
    // boxes are expected to already be axis aligned
    for (U32 i = 0; i < boxes.size(); ++i)
    {
        LLVector3 min = boxes[i].getMinAgent();
        LLVector3 max = boxes[i].getMaxAgent();

        // If an object crosses region borders it crosses a parcel
        if (   min.mV[VX] < 0
            || min.mV[VY] < 0
            || max.mV[VX] > REGION_WIDTH_METERS
            || max.mV[VY] > REGION_WIDTH_METERS)
        {
            return true;
        }

        S32 left   = S32(llclamp((min.mV[VX] / PARCEL_GRID_STEP_METERS), 0.f, REGION_WIDTH_METERS - 1.f));
        S32 right  = S32(llclamp((max.mV[VX] / PARCEL_GRID_STEP_METERS), 0.f, REGION_WIDTH_METERS - 1.f));
        S32 bottom = S32(llclamp((min.mV[VY] / PARCEL_GRID_STEP_METERS), 0.f, REGION_WIDTH_METERS - 1.f));
        S32 top    = S32(llclamp((max.mV[VY] / PARCEL_GRID_STEP_METERS), 0.f, REGION_WIDTH_METERS - 1.f));

        const S32 GRIDS_PER_EDGE = mParcelGridsPerEdge;

        for (S32 row = bottom; row <= top; row++)
        {
            for (S32 col = left; col <= right; col++)
            {
                // This is not the rightmost column
                if (col < GRIDS_PER_EDGE-1)
                {
                    U8 east_overlay = mOwnership[row*GRIDS_PER_EDGE+col+1];
                    // If the column to the east of the current one marks
                    // the other parcel's west edge and the box extends
                    // to the west it crosses the parcel border.
                    if ((east_overlay & PARCEL_WEST_LINE) && col < right)
                    {
                        return true;
                    }
                }

                // This is not the topmost column
                if (row < GRIDS_PER_EDGE-1)
                {
                    U8 north_overlay = mOwnership[(row+1)*GRIDS_PER_EDGE+col];
                    // If the row to the north of the current one marks
                    // the other parcel's south edge and the box extends
                    // to the south it crosses the parcel border.
                    if ((north_overlay & PARCEL_SOUTH_LINE) && row < top)
                    {
                        return true;
                    }
                }
            }
        }
    }
    return false;
}

bool LLViewerParcelOverlay::isSoundLocal(const LLVector3& pos) const
{
    S32 row =    S32(pos.mV[VY] / PARCEL_GRID_STEP_METERS);
    S32 column = S32(pos.mV[VX] / PARCEL_GRID_STEP_METERS);
    return parcelFlags(row, column, PARCEL_SOUND_LOCAL);
}

U8 LLViewerParcelOverlay::ownership( const LLVector3& pos) const
{
    S32 row =    S32(pos.mV[VY] / PARCEL_GRID_STEP_METERS);
    S32 column = S32(pos.mV[VX] / PARCEL_GRID_STEP_METERS);
    return ownership(row, column);
}

U8 LLViewerParcelOverlay::parcelLineFlags(const LLVector3& pos) const
{
    S32 row = S32(pos.mV[VY] / PARCEL_GRID_STEP_METERS);
    S32 column = S32(pos.mV[VX] / PARCEL_GRID_STEP_METERS);
    return parcelFlags(row, column, PARCEL_WEST_LINE | PARCEL_SOUTH_LINE);
}
U8 LLViewerParcelOverlay::parcelLineFlags(S32 row, S32 col) const
{
    return parcelFlags(row, col, PARCEL_WEST_LINE | PARCEL_SOUTH_LINE);
}

U8 LLViewerParcelOverlay::parcelFlags(S32 row, S32 col, U8 flags) const
{
    if (row >= mParcelGridsPerEdge
        || col >= mParcelGridsPerEdge
        || row < 0
        || col < 0)
    {
        LL_WARNS() << "Attempted to get ownership out of region's overlay, row: " << row << " col: " << col << LL_ENDL;
        return flags;
    }
    return mOwnership[row * mParcelGridsPerEdge + col] & flags;
}

F32 LLViewerParcelOverlay::getOwnedRatio() const
{
    S32 size = mParcelGridsPerEdge * mParcelGridsPerEdge;
    S32 total = 0;

    for (S32 i = 0; i < size; i++)
    {
        if ((mOwnership[i] & PARCEL_COLOR_MASK) != PARCEL_PUBLIC)
        {
            total++;
        }
    }

    return (F32)total / (F32)size;
}

//---------------------------------------------------------------------------
// MANIPULATORS
//---------------------------------------------------------------------------

// Color tables for owned land
// Available = index 0
// Other     = index 1
// Group     = index 2
// Self      = index 3

// Make sure the texture colors match the ownership data.
// Note: Assumes that the ownership array and
void LLViewerParcelOverlay::updateOverlayTexture()
{
    if (mOverlayTextureIdx < 0)
    {
        if (!mDirty)
            return;
        mOverlayTextureIdx = 0;
    }

    const LLColor4U avail = sAvailColor.get();
    const LLColor4U owned = sOwnedColor.get();
    const LLColor4U group = sGroupColor.get();
    const LLColor4U self  = sSelfColor.get();
    const LLColor4U for_sale = sForSaleColor.get();
    const LLColor4U auction = sAuctionColor.get();

    // Create the base texture.
    U8* raw = mImageRaw->getData();
    const S32 COUNT = mParcelGridsPerEdge * mParcelGridsPerEdge;
    S32 max = mOverlayTextureIdx + mParcelGridsPerEdge;
    if (max > COUNT) max = COUNT;
    S32 pixel_index = mOverlayTextureIdx * OVERLAY_IMG_COMPONENTS;
    S32 i;
    for (i = mOverlayTextureIdx; i < max; i++)
    {
        U8 ownership = mOwnership[i];

        U8 r,g,b,a;

        // Color stored in low three bits
        switch (ownership & 0x7)
        {
        case PARCEL_PUBLIC:
            r = avail.mV[VRED];
            g = avail.mV[VGREEN];
            b = avail.mV[VBLUE];
            a = avail.mV[VALPHA];
            break;
        case PARCEL_OWNED:
            r = owned.mV[VRED];
            g = owned.mV[VGREEN];
            b = owned.mV[VBLUE];
            a = owned.mV[VALPHA];
            break;
        case PARCEL_GROUP:
            r = group.mV[VRED];
            g = group.mV[VGREEN];
            b = group.mV[VBLUE];
            a = group.mV[VALPHA];
            break;
        case PARCEL_SELF:
            r = self.mV[VRED];
            g = self.mV[VGREEN];
            b = self.mV[VBLUE];
            a = self.mV[VALPHA];
            break;
        case PARCEL_FOR_SALE:
            r = for_sale.mV[VRED];
            g = for_sale.mV[VGREEN];
            b = for_sale.mV[VBLUE];
            a = for_sale.mV[VALPHA];
            break;
        case PARCEL_AUCTION:
            r = auction.mV[VRED];
            g = auction.mV[VGREEN];
            b = auction.mV[VBLUE];
            a = auction.mV[VALPHA];
            break;
        default:
            r = self.mV[VRED];
            g = self.mV[VGREEN];
            b = self.mV[VBLUE];
            a = self.mV[VALPHA];
            break;
        }

        raw[pixel_index + VRED]   = (U8)r;
        raw[pixel_index + VGREEN] = (U8)g;
        raw[pixel_index + VBLUE]  = (U8)b;
        raw[pixel_index + VALPHA] = (U8)a;

        pixel_index += OVERLAY_IMG_COMPONENTS;
    }

    // Copy data into GL texture from raw data
    if (i >= COUNT)
    {
        if (!mTexture->hasGLTexture())
        {
            mTexture->createGLTexture(0, mImageRaw);
        }
        mTexture->setSubImage(mImageRaw, 0, 0, mParcelGridsPerEdge, mParcelGridsPerEdge);
        mOverlayTextureIdx = -1;
    }
    else
    {
        mOverlayTextureIdx = i;
    }
}

void LLViewerParcelOverlay::uncompressLandOverlay(S32 chunk, U8* packed_overlay)
{
    // Unpack the message data into the ownership array
    S32 size = mParcelGridsPerEdge * mParcelGridsPerEdge;

// <FS:CR> Aurora Sim
    //S32 chunk_size = size / PARCEL_OVERLAY_CHUNKS;
    S32 mParcelOverLayChunks = mRegionSize * mRegionSize / (128 * 128);
    S32 chunk_size = size / mParcelOverLayChunks;
// <FS:CR> Aurora Sim

    memcpy(mOwnership + chunk*chunk_size, packed_overlay, chunk_size);      /*Flawfinder: ignore*/

    // Force property lines and overlay texture to update
    setDirty();
}

// CF-CUT(GL): the 3D property lines drawn on the land (ShowPropertyLines): their geometry follows the terrain
//             heights (LLSurface, the renderer's terrain here) and LLPipeline renders them. updatePropertyLines() and
//             addPropertyLine() are cut; updatePropertyLines() keeps its early-out so idleUpdate() is unchanged.
void LLViewerParcelOverlay::updatePropertyLines()
{
    static LLCachedControl<bool> show(gSavedSettings, "ShowPropertyLines");

    if (!show)
        return;

    // CF-CUT(GL): the property line edges (mEdges, addPropertyLine())
}

void LLViewerParcelOverlay::addPropertyLine(F32 start_x, F32 start_y, F32 dx, F32 dy, F32 tick_dx, F32 tick_dy, const LLColor4U& color)
{
    // CF-CUT(GL): see updatePropertyLines()
}

void LLViewerParcelOverlay::setDirty()
{
    mDirty = true;
}

void LLViewerParcelOverlay::updateGL()
{
    LL_PROFILE_ZONE_SCOPED;
    updateOverlayTexture();
}

void LLViewerParcelOverlay::idleUpdate(bool force_update)
{
    if (gGLManager.mIsDisabled)
    {
        return;
    }
    if (mOverlayTextureIdx >= 0 && (!(mDirty && force_update)))
    {
        // We are in the middle of updating the overlay texture
        // libcrystalfrost: gPipeline.markGLRebuild(this); Firestorm's pipeline calls updateGL() for the queue in this
        // frame's display; here it runs now.
        updateGL();
        return;
    }
    // Only if we're dirty and it's been a while since the last update.
    if (mDirty)
    {
        if (force_update || mTimeSinceLastUpdate.getElapsedTimeF32() > 4.0f)
        {
            updateOverlayTexture();
            updatePropertyLines();
// [SL:KB] - Patch: World-MinimapOverlay | Checked: 2012-06-20 (Catznip-3.3)
            if (mUpdateSignal)
                (*mUpdateSignal)(mRegion);
// [/SL:KB]
            mTimeSinceLastUpdate.reset();
        }
    }
}

void LLViewerParcelOverlay::renderPropertyLines()
{
    // CF-CUT(GL): the 3D property lines (see updatePropertyLines())
}

// Draw half of a single cell (no fill) in a grid drawn from left to right and from bottom to top
void grid_2d_part_lines(const F32 left, const F32 top, const F32 right, const F32 bottom, bool has_left, bool has_bottom)
{
    gGL.begin(LLRender::LINES);

    if (has_left)
    {
        gGL.vertex2f(left, bottom);
        gGL.vertex2f(left, top);
    }
    if (has_bottom)
    {
        gGL.vertex2f(left, bottom);
        gGL.vertex2f(right, bottom);
    }

    gGL.end();
}

void LLViewerParcelOverlay::renderPropertyLinesOnMinimap(F32 scale_pixels_per_meter, const F32* parcel_outline_color)
{
    static LLCachedControl<bool> show(gSavedSettings, "MiniMapShowPropertyLines");

    if (!mOwnership || !show)
    {
        return;
    }

    LLVector3 origin_agent     = mRegion->getOriginAgent();
    LLVector3 rel_region_pos   = origin_agent - gAgentCamera.getCameraPositionAgent();
    F32       region_left      = rel_region_pos.mV[VX] * scale_pixels_per_meter;
    F32       region_bottom    = rel_region_pos.mV[VY] * scale_pixels_per_meter;
    F32       map_parcel_width = PARCEL_GRID_STEP_METERS * scale_pixels_per_meter;
    const S32 GRIDS_PER_EDGE   = mParcelGridsPerEdge;

    gGL.getTexUnit(0)->unbind(LLTexUnit::TT_TEXTURE);
    gGL.setLineWidth(1.0f);
    gGL.color4fv(parcel_outline_color);
    for (S32 i = 0; i <= GRIDS_PER_EDGE; i++)
    {
        const F32 bottom = region_bottom + (i * map_parcel_width);
        const F32 top    = bottom + map_parcel_width;
        for (S32 j = 0; j <= GRIDS_PER_EDGE; j++)
        {
            const F32  left               = region_left + (j * map_parcel_width);
            const F32  right              = left + map_parcel_width;
            const bool is_region_boundary = i == GRIDS_PER_EDGE || j == GRIDS_PER_EDGE;
            const U8   overlay            = is_region_boundary ? 0 : mOwnership[(i * GRIDS_PER_EDGE) + j];
            // The property line vertices are three-dimensional, but here we only care about the x and y coordinates, as we are drawing on a
            // 2D map
            const bool has_left   = i != GRIDS_PER_EDGE && (j == GRIDS_PER_EDGE || (overlay & PARCEL_WEST_LINE));
            const bool has_bottom = j != GRIDS_PER_EDGE && (i == GRIDS_PER_EDGE || (overlay & PARCEL_SOUTH_LINE));
            grid_2d_part_lines(left, top, right, bottom, has_left, has_bottom);
        }
    }
}

// [SL:KB] - Patch: World-MinimapOverlay | Checked: 2012-06-20 (Catznip-3.3)
boost::signals2::connection LLViewerParcelOverlay::setUpdateCallback(const update_signal_t::slot_type& cb)
{
    if (!mUpdateSignal)
        mUpdateSignal = new update_signal_t();
    return mUpdateSignal->connect(cb);
}
// [/SL:KB]
