/**
 * libcrystalfrost seam standing in for newview/lltoolbrush.h.
 *
 * CF-PORT-NEXT(LAND-TOOLS): the terraform brush (LLToolBrushLand, lltoolbrush.cpp: the build floater's Land tool
 * "flatten / raise / lower / smooth / roughen / revert") is not ported: it reads and dirties the region's terrain
 * heights (LLSurface grids and patches, LLRegionPosition), which the library's LLSurface seam doesn't hold, and draws
 * the brush outline (GL). Until it is ported the tool exists with Firestorm's interface so the build floater can
 * select it and show its radio buttons, sliders and status text: hovering, selecting / deselecting, the terraform
 * permission checks and Undo (UndoLand) are Firestorm's, verbatim (seams/lltoolbrush.cpp); a click and
 * "Apply to selection" change no land (handleMouseDown(), modifyLandInSelectionGlobal(), brush()).
 *
 * This library is derived from the Firestorm viewer and is licensed under
 * the GNU Lesser General Public License, version 2.1.
 */
#ifndef LL_LLTOOLBRUSH_H
#define LL_LLTOOLBRUSH_H

#include "lltool.h"
#include "v3math.h"
#include "lleditmenuhandler.h"

class LLSurface;
class LLVector3d;
class LLViewerRegion;

// lltoolbrush.h, verbatim
//~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~
// Class LLToolBrushLand
//
// A toolbrush that modifies the land.
//~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~

class LLToolBrushLand : public LLTool, public LLEditMenuHandler, public LLSingleton<LLToolBrushLand>
{
    LLSINGLETON(LLToolBrushLand);
    typedef std::set<LLViewerRegion*> region_list_t;

public:

    // x,y in window coords, 0,0 = left,bot
    virtual bool handleMouseDown( S32 x, S32 y, MASK mask ) override;
    virtual bool handleMouseUp( S32 x, S32 y, MASK mask ) override;
    virtual bool handleHover( S32 x, S32 y, MASK mask ) override;
    virtual void handleSelect() override;
    virtual void handleDeselect() override;

    // isAlwaysRendered() - return true if this is a tool that should
    // always be rendered regardless of selection.
    virtual bool isAlwaysRendered()  override { return true; }

    // Draw the area that will be affected.
    virtual void render() override;

    // on Idle is where the land modification actually occurs
    static void onIdle(void* brush_tool);

    void onMouseCaptureLost() override;

    void modifyLandInSelectionGlobal();
    virtual void    undo() override;
    virtual bool    canUndo() const  override { return true; }

protected:
    void brush( void );
    void modifyLandAtPointGlobal( const LLVector3d &spot, MASK mask );

    void determineAffectedRegions(region_list_t& regions,
                                  const LLVector3d& spot) const;
    // CF-PORT-NEXT(LAND-TOOLS): void renderOverlay(LLSurface& land, const LLVector3& pos_region,
    //                                              const LLVector3& pos_world); (GL)

    // Does region allow terraform, or are we a god?
    bool canTerraformRegion(LLViewerRegion* regionp) const;

    bool canTerraformParcel(LLViewerRegion* regionp) const;

    // Modal dialog that you can't terraform the region
    void alertNoTerraformRegion(LLViewerRegion* regionp);

    void alertNoTerraformParcel();

protected:
    F32 mStartingZ;
    S32 mMouseX;
    S32 mMouseY;
    F32 mBrushSize;
    bool mGotHover;
    bool mBrushSelected;
    // Order doesn't matter and we do check for existance of regions, so use a set
    region_list_t mLastAffectedRegions;

private:
    U8 getBrushIndex();
};


#endif // LL_LLTOOLBRUSH_H
