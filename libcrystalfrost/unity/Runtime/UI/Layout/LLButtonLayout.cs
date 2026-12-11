// Part of libcrystalfrost; licensed under the GNU Lesser General Public License, version 2.1.
// The geometry of llui's LLButton::draw: where the overlay image and the label go (getOverlayImageSize, the
// overlay alignment, the text area, the "depressed" offset). The renderer draws them there.

using System;

namespace CrystalFrost.Runtime.UI.Layout
{
    public struct LLButtonGeometry
    {
        /// <summary>The overlay image's rectangle (button-local, origin bottom-left); empty when there is none.</summary>
        public LLRect Overlay;
        /// <summary>The label's anchor x (per HAlign: its left, centre or right) and its vertical centre.</summary>
        public int LabelX, LabelCenterY;
        /// <summary>The label's area (text_left .. text_right); the label is clipped / ellipsized to TextWidth.</summary>
        public int TextLeft, TextRight, TextWidth;
    }

    public static class LLButtonLayout
    {
        /// <summary>
        /// LLButton::draw's layout. overlayW / overlayH: the overlay image's size (0: none); alignment / hAlign:
        /// "left" | "center" | "right"; pressed: pressed and mDisplayPressedState (the "depressed" one-pixel shift).
        /// </summary>
        public static LLButtonGeometry Compute(int width, int height, int overlayW, int overlayH, string alignment,
                                               string hAlign, int leftHPad, int rightHPad, int bottomVPad,
                                               int imageTopPad, int imageBottomPad, int imgOverlayLabelSpace,
                                               int imageOverlayRightDelta, bool pressed)
        {
            var g = new LLButtonGeometry();

            // let overlay image and text play well together
            int textLeft = leftHPad;
            int textRight = width - rightHPad;
            int textWidth = width - leftHPad - rightHPad;

            if (overlayW > 0 && overlayH > 0)
            {
                // getOverlayImageSize
                float scaleFactor = MathF.Min(MathF.Min(width / (float)overlayW, height / (float)overlayH), 1f);
                int ow = LLMath.Round(overlayW * scaleFactor);
                int oh = LLMath.Round(overlayH * scaleFactor);

                int centerX = width / 2;
                int centerY = height / 2;
                //FUGLY HACK FOR "DEPRESSED" BUTTONS
                if (pressed)
                {
                    centerY--;
                    centerX++;
                }
                centerY += imageBottomPad - imageTopPad;

                if (imageOverlayRightDelta > 0)
                {
                    g.Overlay = LLRect.FromLeftBottom(width - ow - imageOverlayRightDelta, centerY - oh / 2, ow, oh);
                }
                else
                {
                    switch (alignment)
                    {
                        case "left":
                            textLeft += ow + imgOverlayLabelSpace;
                            textWidth -= ow + imgOverlayLabelSpace;
                            g.Overlay = LLRect.FromLeftBottom(leftHPad, centerY - oh / 2, ow, oh);
                            break;
                        case "center":
                        case "hcenter":
                            g.Overlay = LLRect.FromLeftBottom(centerX - ow / 2, centerY - oh / 2, ow, oh);
                            break;
                        case "right":
                            textRight -= ow + imgOverlayLabelSpace;
                            textWidth -= ow + imgOverlayLabelSpace;
                            g.Overlay = LLRect.FromLeftBottom(width - rightHPad - ow, centerY - oh / 2, ow, oh);
                            break;
                    }
                }
            }

            int x = hAlign switch
            {
                "right" => textRight,
                "center" or "hcenter" => textLeft + textWidth / 2,
                _ => textLeft,
            };
            if (pressed)
            {
                x++;
            }
            g.LabelX = x;
            g.LabelCenterY = height / 2 + bottomVPad;
            g.TextLeft = textLeft;
            g.TextRight = textRight;
            g.TextWidth = textWidth;
            return g;
        }
    }
}
