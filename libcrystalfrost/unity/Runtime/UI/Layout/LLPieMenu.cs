// libcrystalfrost - Firestorm's pie menu geometry and its mouse rules (indra/newview/piemenu.cpp, <FS:Zi>), ported to
// C# so the renderer draws and runs the pie itself: the eight slots, the hovered segment, where the pie opens, the
// popup effect's scale, and the first-click / borderless-click behaviour of PieMenu::handleMouseButtonUp.
//
// This library is derived from the Firestorm viewer and is licensed under
// the GNU Lesser General Public License, version 2.1.

using System;

namespace CrystalFrost.Runtime.UI.Layout
{
    public sealed class LLPieMenu
    {
        public const int MaxSlices = 8;                  // PIE_MAX_SLICES
        public const int InnerSize = 20;                 // radius of the inner pie circle
        public const float PopupFactor = 1.7f;           // pie menu size factor on popup
        public const float PopupTime = 0.25f;            // time to shrink from popup size to regular size
        public const int OuterSize = 96;                 // radius of the outer pie circle
        public const float OuterShadeFactor = 1.09f;     // size factor of the outer shading ring
        public const float SliceDividerWidth = 0.04f;    // width of a slice divider in radians

        // label centres per slot, from the pie's centre
        public static readonly int[] LabelX = { 64, 45, 0, -45, -63, -45, 0, 45 };
        public static readonly int[] LabelY = { 0, 44, 73, 44, 0, -44, -73, -44 };

        /// <summary>The pie's centre (window UI units, GL).</summary>
        public int CenterX, CenterY;

        /// <summary>mFirstClick: the click that opened the pie has not been released off a slice yet.</summary>
        public bool FirstClick;

        /// <summary>mPopupTimer: seconds since it was started, or negative when stopped.</summary>
        public float PopupElapsed = -1f;

        /// <summary>mCurrentSegment: the hovered slot, -1 none.</summary>
        public int CurrentSegment = -1;

        /// <summary>
        /// PieMenu::show: where the pie opens for a click at (x, y), kept inside the menu region (its centre at least
        /// OuterSize from each edge). FirstClick is set; the renderer moves the pointer to the centre as Firestorm does.
        /// </summary>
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

        /// <summary>PieMenu::getScaleFactor: the popup effect's size factor (advance PopupElapsed by the frame time).</summary>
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

        /// <summary>PieMenu::handleHover: the hovered slot for the pointer at (x, y) (window UI units).</summary>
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

        /// <summary>A slot's start angle in radians (PieMenu::draw's segmentStart).</summary>
        public static float SegmentStart(int slot) => (float)Math.PI / (MaxSlices / 2f) * slot - (float)Math.PI / MaxSlices;

        /// <summary>A slot's angular width (PIE_MAX_SLICES slots around the circle).</summary>
        public static float SegmentWidth => (float)Math.PI / (MaxSlices / 2f);

        /// <summary>What a button release does (PieMenu::handleMouseButtonUp), given the slot it is over.</summary>
        public enum Release
        {
            StartPopup,     // the opening click, released off any slice: the pie stays, the popup effect starts
            Commit,         // a slice: commit it, the pie closes
            EnterSubmenu,   // a sub-pie: its slices replace the pie's, which stays (popup effect again)
            Close,          // anywhere else: the pie closes
        }

        /// <summary>
        /// PieMenu::handleMouseButtonUp. hoveredKind is the hovered slot's item ("slice", "pie", or null for an empty
        /// slot, a separator, a disabled item or none).
        /// </summary>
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
