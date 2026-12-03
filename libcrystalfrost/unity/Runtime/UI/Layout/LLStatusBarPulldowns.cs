// Part of libcrystalfrost; licensed under the GNU Lesser General Public License, version 2.1.

namespace CrystalFrost.Runtime.UI.Layout
{
    public static class LLStatusBarPulldowns
    {
        public const string Volume = "volume";
        public const string PresetsCamera = "presets_camera";
        public const string Presets = "presets";
        public const string NearbyMedia = "nearby_media";

        public static string XuiFile(string panel) => panel switch
        {
            Volume => "panel_volume_pulldown.xml",
            PresetsCamera => "panel_presets_camera_pulldown.xml",
            Presets => "panel_presets_pulldown.xml",
            NearbyMedia => "panel_nearby_media.xml",
            _ => null,
        };

        public static string Button(string panel) => panel switch
        {
            Volume => "volume_btn",
            PresetsCamera => "presets_icon_camera",
            Presets => "presets_icon_graphic",
            NearbyMedia => "media_toggle_btn",
            _ => null,
        };

        public static LLRect? Place(string panel, LLView statusBar, LLRect pulldownRect, int popupHolderWidth)
        {
            switch (panel)
            {
                case PresetsCamera:
                case Presets:
                {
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
