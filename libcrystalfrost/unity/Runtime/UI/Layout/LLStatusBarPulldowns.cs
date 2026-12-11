// Part of libcrystalfrost; licensed under the GNU Lesser General Public License, version 2.1.
// Where the status bar's pulldowns go: LLStatusBar::onMouseEnterPresetsCamera, onMouseEnterPresets,
// onMouseEnterVolume and onMouseEnterNearbyMedia (llstatusbar.cpp) place the panel against the status bar's own
// layout, in the status bar's coordinates (the pulldowns are its children), flush with the popup holder's right edge;
// LLPanelNearByMedia::draw (llpanelnearbymedia.cpp) keeps the nearby media panel's bottom on screen. The library runs
// the same code against its own status bar; the renderer runs this against the status bar it laid out
// (LLStatusBarLayout) with its own text widths. The library's protocol: libcrystalfrost/port/cf_pulldown_model.h.

namespace CrystalFrost.Runtime.UI.Layout
{
    public static class LLStatusBarPulldowns
    {
        /// <summary>The panel keys of port/cf_pulldown_model.h.</summary>
        public const string Volume = "volume";
        public const string PresetsCamera = "presets_camera";
        public const string Presets = "presets";
        public const string NearbyMedia = "nearby_media";

        /// <summary>The XUI file of a panel key.</summary>
        public static string XuiFile(string panel) => panel switch
        {
            Volume => "panel_volume_pulldown.xml",
            PresetsCamera => "panel_presets_camera_pulldown.xml",
            Presets => "panel_presets_pulldown.xml",
            NearbyMedia => "panel_nearby_media.xml",
            _ => null,
        };

        /// <summary>The status bar button whose hover opens a panel (LLStatusBar::postBuild's setMouseEnterCallback).</summary>
        public static string Button(string panel) => panel switch
        {
            Volume => "volume_btn",
            PresetsCamera => "presets_icon_camera",
            Presets => "presets_icon_graphic",
            NearbyMedia => "media_toggle_btn",
            _ => null,
        };

        /// <summary>
        /// The panel's rect in the status bar's coordinates, as LLStatusBar's onMouseEnter* sets it, for a panel of
        /// <paramref name="pulldownRect"/>'s size and a popup holder (the window) <paramref name="popupHolderWidth"/>
        /// wide. Null when the status bar lacks the view the placement reads.
        /// </summary>
        public static LLRect? Place(string panel, LLView statusBar, LLRect pulldownRect, int popupHolderWidth)
        {
            switch (panel)
            {
                case PresetsCamera:
                case Presets:
                {
                    // onMouseEnterPresetsCamera / onMouseEnterPresets (identical but for the icon)
                    LLView icon = statusBar.FindChild(Button(panel));
                    if (icon == null)
                    {
                        return null;
                    }
                    LLRect iconRect = icon.Rect;
                    pulldownRect.SetLeftTopAndSize(iconRect.Left -
                         (pulldownRect.Width - iconRect.Width),
                                   iconRect.Bottom,
                                   pulldownRect.Width,
                                   pulldownRect.Height);

                    pulldownRect.Translate(popupHolderWidth - pulldownRect.Right, 0);
                    return pulldownRect;
                }
                case Volume:
                {
                    // onMouseEnterVolume
                    LLView volbtn = statusBar.FindChild("volume_btn");
                    LLView mediaPanel = statusBar.FindChild("time_and_media_bg");
                    if (volbtn == null || mediaPanel == null)
                    {
                        return null;
                    }
                    LLRect volBtnRect = volbtn.Rect;
                    LLRect mediaPanelRect = mediaPanel.Rect;
                    LLRect volumePulldownRect = pulldownRect;
                    volumePulldownRect.SetLeftTopAndSize(
                        (volBtnRect.Left + mediaPanelRect.Left) -
                        (volumePulldownRect.Width - volBtnRect.Width),
                                   volBtnRect.Bottom,
                                   volumePulldownRect.Width,
                                   volumePulldownRect.Height);

                    volumePulldownRect.Translate(popupHolderWidth - volumePulldownRect.Right, 0);
                    return volumePulldownRect;
                }
                case NearbyMedia:
                {
                    // onMouseEnterNearbyMedia
                    LLView nearbyMediaBtn = statusBar.FindChild("media_toggle_btn");
                    if (nearbyMediaBtn == null)
                    {
                        return null;
                    }
                    LLRect nearbyMediaRect = pulldownRect;
                    LLRect nearbyMediaBtnRect = nearbyMediaBtn.Rect;
                    nearbyMediaRect.SetLeftTopAndSize(nearbyMediaBtnRect.Left -
                                                      (nearbyMediaRect.Width - nearbyMediaBtnRect.Width) / 2,
                                                      nearbyMediaBtnRect.Bottom,
                                                      nearbyMediaRect.Width,
                                                      nearbyMediaRect.Height);
                    // force onscreen
                    nearbyMediaRect.Translate(popupHolderWidth - nearbyMediaRect.Right, 0);
                    return nearbyMediaRect;
                }
            }
            return null;
        }

        /// <summary>
        /// LLPanelNearByMedia::draw: "keep bottom of panel on screen". <paramref name="rect"/> is the panel's rect in
        /// its parent's coordinates and <paramref name="screenBottom"/> its bottom in the window's (calcScreenRect);
        /// below the window's bottom, the panel's bottom is raised to it (the panel gets shorter).
        /// </summary>
        public static LLRect KeepBottomOnScreen(LLRect rect, int screenBottom)
        {
            if (screenBottom < 0)
            {
                LLRect newRect = rect;
                newRect.Bottom += 0 - screenBottom;
                return newRect;
            }
            return rect;
        }
    }
}
