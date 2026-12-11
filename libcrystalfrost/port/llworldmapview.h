/**
 * @file llworldmapview.h
 * @brief LLWorldMapView class header file
 *
 * $LicenseInfo:firstyear=2001&license=viewerlgpl$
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
 *
 * libcrystalfrost: Firestorm's llworldmapview.h as the model of the renderer's world map canvas
 * (port/cf_world_map_model.h). LLWorldMapView is not an LLPanel here: the renderer draws the map, pans it with the
 * mouse and animates its pan and zoom, and reports its view (the pan in pixels from the camera's position, the scale
 * in pixels per region and the canvas size: setView()). draw() runs Firestorm's draw logic once per library frame
 * while the world map is shown, and records what Firestorm would draw (the tiles of the mipmap levels, the regions
 * with their names, overlays and tooltips, the items, the agents, home, you, the frustum and the tracking) instead of
 * drawing it; the clicks (handleClick / handleDoubleClick) and hover tooltips (handleToolTip) are Firestorm's, on the
 * renderer's pixel coordinates (origin bottom left, as llui's). The statics the mini map shares (llnetmap.cpp, "shared
 * draw code") are verbatim. Edits are marked `// libcrystalfrost:`.
 */

// View of the global map of the world

// The data (model) for the global map (a singleton, unique to the application instance) is
// in LLWorldMap and is typically accessed using LLWorldMap::getInstance()

#ifndef LL_LLWORLDMAPVIEW_H
#define LL_LLWORLDMAPVIEW_H

// libcrystalfrost: CF-CUT(UI): llpanel.h (not a panel)
#include "llworldmap.h"
#include "llrect.h"
#include "llslurl.h"    // libcrystalfrost: llnetmap.cpp gets LLSLURL through Firestorm's header chain from here
#include "lluiimage.h"
#include "v4color.h"

#include <functional>
#include <map>
#include <string>

const S32 DEFAULT_TRACKING_ARROW_SIZE = 16;

class LLUUID;
class LLVector3d;
class LLVector3;
class LLTextBox;


class LLWorldMapView    // libcrystalfrost: : public LLPanel
{
public:
    static void initClass();
    static void cleanupClass();

    LLWorldMapView();
    virtual ~LLWorldMapView();

    virtual bool    postBuild();

    // CF-CUT(UI): reshape (the renderer's canvas reports its size with setView)
    virtual void    setVisible(bool visible);

    // libcrystalfrost: the renderer's mouse. handleMouseDown / handleMouseUp / handleHover (the drag pan and the cursor)
    // are the renderer's; a click that was not a drag reaches handleClick (handleMouseUp's), a double click
    // handleDoubleClick, both with the canvas's pixel coordinates (origin bottom left).
    virtual bool    handleDoubleClick( S32 x, S32 y, MASK mask );
    // libcrystalfrost: the tooltip text of the point (the region's, as handleToolTip shows it); "" for none
    std::string     getToolTip( S32 x, S32 y );

    bool            checkItemHit(S32 x, S32 y, LLItemInfo& item, LLUUID* id, bool track);
    void            handleClick(S32 x, S32 y, MASK mask, S32* hit_type, LLUUID* id);

    // Scale, aka zoom, is shared across all instances! (i.e. Terrain and Objects maps are always registered)
    // Zoom is used for UI and will interpolate the map scale over multiple frames.
    void zoom(F32 zoom);
    void zoomWithPivot(F32 zoom, S32 x, S32 y);
    F32 getZoom();
    // Scale is a linear scaling factor of in-world coordinates
    F32 getScale();
    // setScaleSetting/getScaleSetting are for the default map setting on login
    static void setScaleSetting(F32 scaleSetting);
    static F32 getScaleSetting();
    // Pan is in pixels relative to the center of the map.
    void translatePan( S32 delta_x, S32 delta_y );
    void setPan( S32 x, S32 y, bool snap = true );
    void setPanWithInterpTime(S32 x, S32 y, bool snap, F32 interp_time);
    // Return true if the current scale level is above the threshold for accessing region info
    bool showRegionInfo();

    LLVector3       globalPosToView(const LLVector3d& global_pos);
    LLVector3d      viewPosToGlobal(S32 x,S32 y);

    // libcrystalfrost: Firestorm's draw logic, recording instead of drawing (see the header comment); fills mView / mSelf
    virtual void    draw();
    void            drawGenericItems(const LLSimInfo::item_info_list_t& items, LLUIImagePtr image);
    void            drawGenericItem(const LLItemInfo& item, LLUIImagePtr image);
    void            drawImage(const LLVector3d& global_pos, LLUIImagePtr image, const LLColor4& color = LLColor4::white);
    void            drawImageStack(const LLVector3d& global_pos, LLUIImagePtr image, U32 count, F32 offset, const LLColor4& color);
    void            drawAgents();
    void            drawItems();
    void            drawFrustum();
    void            drawMipmap(S32 width, S32 height);
    bool            drawMipmapLevel(S32 width, S32 height, S32 level, bool load = true);

    static void     cleanupTextures();

    // Draw the tracking indicator, doing the right thing if it's outside
    // the view area.
    void            drawTracking( const LLVector3d& pos_global, const LLColor4& color, bool draw_arrow = true,
                                  const std::string& label = std::string(), const std::string& tooltip = std::string(),
                                  S32 vert_offset = 0);
    static void     drawTrackingArrow(const LLRect& view_rect, S32 x, S32 y,
                                      const LLColor4& color,
                                      S32 arrow_size = DEFAULT_TRACKING_ARROW_SIZE);
    static void     drawTrackingDot(F32 x_pixels,
                                    F32 y_pixels,
                                    const LLColor4& color,
                                    F32 relative_z = 0.f,
                                    F32 dot_radius = 5.f);

    static void     drawTrackingCircle( const LLRect& rect, S32 x, S32 y,
                                        const LLColor4& color,
                                        S32 min_thickness,
                                        S32 overlap );
    static void     drawAvatar( F32 x_pixels,
                                F32 y_pixels,
                                const LLColor4& color,
                                F32 relative_z = 0.f,
                                F32 dot_radius = 3.f,
                                bool reached_max_z = false);
    static void     drawIconName(F32 x_pixels,
                                    F32 y_pixels,
                                    const LLColor4& color,
                                    const std::string& first_line,
                                    const std::string& second_line);

    // Prevents accidental double clicks
    static void     clearLastClick() { sHandledLastClick = false; }

    // if the view changes, download additional sim info as needed
    void            updateVisibleBlocks();

    // ---- libcrystalfrost: the renderer's canvas ----
    // The renderer's view: its pan (pixels from the camera's position, Firestorm's mPanX / mPanY), its scale (pixels
    // per region, mMapScale) and the canvas size (getRect()).
    void            setView(F32 pan_x, F32 pan_y, F32 scale, S32 width, S32 height);
    // What draw() recorded: "view" (tiles, regions, items, agents, home: changes with the view) and "self" (the
    // camera, you, the frustum, the tracking: changes as the agent moves). See port/cf_world_map_model.h.
    LLSD            mView;
    LLSD            mSelf;
    // A pan the library asks for (setPan / setPanWithInterpTime): {x, y, snap, time}; taken by the publisher
    LLSD            mPanRequest;
    // A zoom about a point (zoomWithPivot): {zoom, x, y}; taken by the publisher
    LLSD            mZoomRequest;
    // the canvas (LLView::getRect / getLocalRect / pointInView)
    LLRect          getRect() const { return LLRect(0, mHeight, mWidth, 0); }
    LLRect          getLocalRect() const { return getRect(); }
    bool            pointInView(S32 x, S32 y) const { return x >= 0 && y >= 0 && x < mWidth && y < mHeight; }
    bool            hasView() const { return mWidth > 0 && mHeight > 0 && mMapScale > 0.f; }
    std::function<std::string(const std::string&, const LLStringUtil::format_map_t&)> mGetString;  // panel_world_map.xml
    std::string     getString(const std::string& name, const LLStringUtil::format_map_t& args = LLStringUtil::format_map_t()) const
    {
        return mGetString ? mGetString(name, args) : name;
    }

protected:
    // CF-CUT(UI): setDirectionPos / updateDirections (the compass labels are the renderer's)

public:
    LLColor4        mBackgroundColor;

    static LLUIImagePtr sAvatarSmallImage;
    static LLUIImagePtr sAvatarYouImage;
    static LLUIImagePtr sAvatarYouLargeImage;
    static LLUIImagePtr sAvatarLevelImage;
    static LLUIImagePtr sAvatarAboveImage;
    static LLUIImagePtr sAvatarBelowImage;
    static LLUIImagePtr sAvatarUnknownImage;

    static LLUIImagePtr sTelehubImage;
    static LLUIImagePtr sInfohubImage;
    static LLUIImagePtr sHomeImage;
    static LLUIImagePtr sEventImage;
    static LLUIImagePtr sEventMatureImage;
    static LLUIImagePtr sEventAdultImage;
    static LLUIImagePtr sTrackCircleImage;
    static LLUIImagePtr sTrackArrowImage;
    static LLUIImagePtr sClassifiedsImage;
    static LLUIImagePtr sForSaleImage;
    static LLUIImagePtr sForSaleAdultImage;

    bool            mItemPicked;

    F32 mPanX; // in pixels
    F32 mPanY; // in pixels
    F32 mTargetPanX; // in pixels
    F32 mTargetPanY; // in pixels
    static S32      sTrackingArrowX;
    static S32      sTrackingArrowY;
    static bool     sVisibleTilesLoaded;

    // Are we mid-pan from a user drag?
    bool            mPanning;
    S32             mMouseDownPanX;     // value at start of drag
    S32             mMouseDownPanY;     // value at start of drag
    S32             mMouseDownX;
    S32             mMouseDownY;

    // CF-CUT(UI): the compass text boxes (mTextBoxEast ... mTextBoxScrollHint)

    static bool     sHandledLastClick;
    S32             mSelectIDStart;

    // Keep the list of regions that are displayed on screen. Avoids iterating through the whole region map after draw().
    typedef std::vector<U64> handle_list_t;
    handle_list_t mVisibleRegions; // set every frame

    static std::map<std::string,std::string> sStringsMap;

private:
    // CF-CUT(GL): drawTileOutline (DEBUG_DRAW_TILE)

    void setScale(F32 scale, bool snap = true);

    static F32 scaleFromZoom(F32 zoom);
    static F32 zoomFromScale(F32 scale);

    F32 mMapScale;
    F32 mTargetMapScale;
    F32 mMapRatio;
    static F32 sMapScaleSetting;
    static LLVector2 sZoomPivot;
    static LLFrameTimer sZoomTimer;

    F32 mMapIterpTime;

    // libcrystalfrost: the canvas size the renderer reports (getRect()), and what draw() is recording
    S32  mWidth = 0;
    S32  mHeight = 0;
    LLSD mTiles;
    LLSD mRegions;
    LLSD mItems;
    LLSD mAgents;
    LLSD mTracking;
    LLSD* mItemList = nullptr;      // the item kind drawGenericItems() records into
    std::string mItemKind;
};

#endif
