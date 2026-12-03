// Part of libcrystalfrost; licensed under the GNU Lesser General Public License, version 2.1.

using System;

namespace CrystalFrost.Runtime.UI.Layout
{
    public struct LLButtonGeometry
    {
        public LLRect Overlay;
        public int LabelX, LabelCenterY;
        public int TextLeft, TextRight, TextWidth;
    }

    public static class LLButtonLayout
    {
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
