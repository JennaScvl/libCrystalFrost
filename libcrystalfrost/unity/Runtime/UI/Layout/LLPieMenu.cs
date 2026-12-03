// This library is derived from the Firestorm viewer and is licensed under
// the GNU Lesser General Public License, version 2.1.

using System;

namespace CrystalFrost.Runtime.UI.Layout
{
    public sealed class LLPieMenu
    {
        public const int MaxSlices = 8;
        public const int InnerSize = 20;                 // radius of the inner pie circle
        public const float PopupFactor = 1.7f;           // pie menu size factor on popup
        public const float PopupTime = 0.25f;            // time to shrink from popup size to regular size
        public const int OuterSize = 96;                 // radius of the outer pie circle
        public const float OuterShadeFactor = 1.09f;     // size factor of the outer shading ring
        public const float SliceDividerWidth = 0.04f;    // width of a slice divider in radians

        public static readonly int[] LabelX = { 64, 45, 0, -45, -63, -45, 0, 45 };
        public static readonly int[] LabelY = { 0, 44, 73, 44, 0, -44, -73, -44 };

        public int CenterX, CenterY;

        public bool FirstClick;

        public float PopupElapsed = -1f;

        public int CurrentSegment = -1;

        public void Show(int x, int y, LLRect menuRegion)
        {
            CurrentSegment = -1;
            if (x - OuterSize < 0)
            {
                x = OuterSize;
            }
            else if (x + OuterSize > menuRegion.Width)
            {
                x = menuRegion.Width - OuterSize;
            }
            if (y - OuterSize < menuRegion.Bottom)
            {
                y = OuterSize + menuRegion.Bottom;
            }
            else if (y + OuterSize - menuRegion.Bottom > menuRegion.Height)
            {
                y = menuRegion.Height - OuterSize + menuRegion.Bottom;
            }
            CenterX = x;
            CenterY = y;
            FirstClick = true;
            PopupElapsed = -1f;
        }

        public float ScaleFactor()
        {
            if (FirstClick)
            {
                return PopupFactor;
            }
            if (PopupElapsed >= 0f)
            {
                if (PopupElapsed > PopupTime)
                {
                    PopupElapsed = -1f;
                    return 1f;
                }
                return PopupFactor - (PopupFactor - 1f) * PopupElapsed / PopupTime;
            }
            return 1f;
        }

        public int Hover(float x, float y)
        {
            float factor = ScaleFactor();
            CurrentSegment = -1;
            float dx = x - CenterX, dy = y - CenterY;
            float distance = (float)Math.Sqrt(dx * dx + dy * dy);
            if (distance > InnerSize && (distance < OuterSize * factor || FirstClick))
            {
                float angle = (float)Math.Acos(dx / distance);
                if (dy < 0f)
                {
                    angle = (float)(Math.PI * 2.0) - angle;
                }
                angle += (float)Math.PI / MaxSlices;
                CurrentSegment = (int)(MaxSlices * angle / (float)(Math.PI * 2.0)) % MaxSlices;
            }
            return CurrentSegment;
        }

        public static float SegmentStart(int slot) => (float)Math.PI / (MaxSlices / 2f) * slot - (float)Math.PI / MaxSlices;

        public static float SegmentWidth => (float)Math.PI / (MaxSlices / 2f);

        public enum Release
        {
            StartPopup,
            Commit,
            EnterSubmenu,
            Close,
        }

        public Release OnButtonUp(string hoveredKind)
        {
            if (FirstClick && hoveredKind == null)
            {
                FirstClick = false;
                PopupElapsed = 0f;
                return Release.StartPopup;
            }
            if (hoveredKind == "slice")
            {
                return Release.Commit;
            }
            if (hoveredKind == "pie")
            {
                FirstClick = false;
                PopupElapsed = 0f;
                return Release.EnterSubmenu;
            }
            return Release.Close;
        }
    }
}
