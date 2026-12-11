// libcrystalfrost - LLStatusBar's own layout code (indra/newview/llstatusbar.cpp, Firestorm), ported to C#: the parts of
// the status bar that Firestorm places at run time (the parcel icons and the parcel text, the balance, the menu search
// and the omnifilter panels). The renderer builds panel_status_bar.xml with the XUI layout port, applies the library's
// published state to it (visibility, texts), then runs these in the order LLStatusBar runs them, with its own text
// widths.
//
// This library is derived from the Firestorm viewer and is licensed under
// the GNU Lesser General Public License, version 2.1.

using System;

namespace CrystalFrost.Runtime.UI.Layout
{
    public sealed class LLStatusBarLayout
    {
        private const int MENU_PARCEL_SPACING = 1;  // llstatusbar.cpp: distance from right of menu item to parcel information

        // LLStatusBar::EParcelIcon order
        private static readonly string[] ParcelIconNames =
        {
            "voice_icon", "fly_icon", "push_icon", "build_icon", "scripts_icon", "see_avs_icon",
            "pathfinding_dirty_icon", "pathfinding_disabled_icon", "damage_icon",
        };

        private readonly LLUIContext mUi;
        public LLView Root { get; }
        private readonly LLView mParcelInfoPanel;
        private readonly LLTextBase mParcelInfoText;
        private readonly LLView mBalancePanel;
        private readonly LLTextBase mBoxBalance;
        private readonly LLView mBuyL;
        private readonly LLView mSearchPanel;
        private readonly LLView mOmnifilterPanel;
        private readonly LLView mScriptOut;
        private readonly LLView mDamageText;
        private readonly LLView mBuyParcelBtn;
        private readonly LLView[] mParcelIcon = new LLView[ParcelIconNames.Length];

        /// <summary>The status bar (gStatusBar: panel_status_bar.xml's "status"), built from the XUI, shaped to its
        /// container (main_view.xml status_bar_container: the window's width, 19 high) as llui's constructor and
        /// LLViewerWindow::initWorldUI shape it.</summary>
        public LLStatusBarLayout(LLView status, LLUIContext ui, int windowWidth, int containerHeight = 19)
        {
            Root = status;
            mUi = ui;
            // LLStatusBar::LLStatusBar: setRect(rect) after buildFromFile; initWorldUI: setShape(container's local rect)
            Root.SetShape(new LLRect(0, containerHeight, windowWidth, 0));
            mParcelInfoPanel = Root.FindChild("parcel_info_panel");
            mParcelInfoText = Root.FindChild<LLTextBase>("parcel_info_text");
            mBalancePanel = Root.FindChild("balance_bg");
            mBoxBalance = Root.FindChild<LLTextBase>("balance");
            mBuyL = Root.FindChild("buyL");
            mSearchPanel = Root.FindChild("menu_search_panel");
            mOmnifilterPanel = Root.FindChild("omnifilter_controls_panel");
            mScriptOut = Root.FindChild("scriptout");
            mDamageText = Root.FindChild("damage_text");
            mBuyParcelBtn = Root.FindChild("buy_land_btn");
            for (int i = 0; i < ParcelIconNames.Length; i++)
            {
                mParcelIcon[i] = Root.FindChild(ParcelIconNames[i]);
            }
        }

        /// <summary>The window was resized (status_bar_container follows the window's width).</summary>
        public void SetWindowWidth(int windowWidth, int containerHeight = 19)
        {
            Root.SetShape(new LLRect(0, containerHeight, windowWidth, 0));
        }

        /// <summary>
        /// The layout llui reaches after the status bar's state changed: postBuild / setBalance's
        /// updateBalancePanelPosition then updateMenuSearchPosition / updateOmnifilterPanelPosition, draw()'s refresh
        /// (updateParcelPanel), updateParcelInfoText (setParcelInfoText) and updateParcelIcons (layoutParcelIcons).
        /// </summary>
        /// <param name="menuRight">gMenuBarView->getRightmostMenuEdge()</param>
        /// <param name="menuSearch">the MenuSearch setting</param>
        public void Layout(int menuRight, bool menuSearch)
        {
            UpdateBalancePanelPosition();
            if (mSearchPanel != null && (menuSearch && mSearchPanel.Visible))
            {
                UpdateMenuSearchPosition();
            }
            UpdateOmnifilterPanelPosition(menuSearch);
            LayoutParcelIcons();
            SetParcelInfoText(mParcelInfoText != null ? mParcelInfoText.Text : "");
            UpdateParcelPanel(menuRight);
        }

        /// <summary>LLStatusBar::updateBalancePanelPosition.</summary>
        public void UpdateBalancePanelPosition()
        {
            if (mBalancePanel == null || mBoxBalance == null || mBuyL == null)
            {
                return;
            }
            // Resize the L$ balance background to be wide enough for your balance plus the buy button
            const int HPAD = 24;
            mBoxBalance.Reflow();
            LLRect balanceRect = mBoxBalance.TextBoundingRect;
            LLRect buyRect = mBuyL.Rect;
            LLRect balanceBgRect = mBalancePanel.Rect;
            balanceBgRect.Left = balanceBgRect.Right - (buyRect.Width + balanceRect.Width + HPAD);
            mBalancePanel.SetShape(balanceBgRect);
        }

        /// <summary>LLStatusBar::updateMenuSearchPosition.</summary>
        public void UpdateMenuSearchPosition()
        {
            const int HPAD = 12;
            LLRect balanceRect = mBalancePanel.Rect;
            LLRect searchRect = mSearchPanel.Rect;
            int w = searchRect.Width;
            searchRect.Left = balanceRect.Left - w - HPAD;
            searchRect.Right = searchRect.Left + w;
            mSearchPanel.SetShape(searchRect);
        }

        /// <summary>LLStatusBar::updateOmnifilterPanelPosition.</summary>
        public void UpdateOmnifilterPanelPosition(bool menuSearch)
        {
            if (mOmnifilterPanel == null || mBalancePanel == null || mSearchPanel == null)
            {
                return;
            }
            LLRect balanceRect = mBalancePanel.Rect;
            LLRect searchRect = mSearchPanel.Rect;
            LLRect omnifilterRect = mOmnifilterPanel.Rect;
            int w = omnifilterRect.Width;
            omnifilterRect.Left = (menuSearch ? searchRect.Left : balanceRect.Left) - w;
            omnifilterRect.Right = omnifilterRect.Left + w;
            mOmnifilterPanel.SetShape(omnifilterRect);
        }

        /// <summary>LLStatusBar::layoutParcelIcons.</summary>
        public void LayoutParcelIcons()
        {
            const int FIRST_ICON_HPAD = 2; // 2 padding; See also ICON_HEAD
            int left = FIRST_ICON_HPAD;
            left = LayoutWidget(mScriptOut, left);
            left = LayoutWidget(mDamageText, left);
            for (int i = mParcelIcon.Length - 1; i >= 0; --i)
            {
                left = LayoutWidget(mParcelIcon[i], left);
            }
            left = LayoutWidget(mBuyParcelBtn, left);
            if (mParcelInfoText != null)
            {
                LLRect infoTextRect = mParcelInfoText.Rect;
                infoTextRect.Left = left;
                mParcelInfoText.SetRect(infoTextRect);
            }
        }

        /// <summary>LLStatusBar::layoutWidget.</summary>
        private static int LayoutWidget(LLView ctrl, int left)
        {
            const int ICON_HPAD = 2;
            if (ctrl != null && ctrl.Visible)
            {
                LLRect rect = ctrl.Rect;
                rect.Right = left + rect.Width;
                rect.Left = left;
                ctrl.SetRect(rect);
                left += rect.Width + ICON_HPAD;
            }
            return left;
        }

        /// <summary>LLStatusBar::setParcelInfoText (the text itself is the library's).</summary>
        public void SetParcelInfoText(string newText)
        {
            if (mParcelInfoText == null || mParcelInfoPanel == null)
            {
                return;
            }
            const int ParcelInfoSpacing = 5;
            int newTextWidth = mUi.TextWidth(newText, mParcelInfoText.Font);

            LLRect rect = mParcelInfoText.Rect;
            rect = LLRect.FromLeftBottom(rect.Left, rect.Bottom, newTextWidth, rect.Height);   // setOriginAndSize

            // Recalculate panel size so we are able to click the whole text
            LLRect panelParcelInfoRect = mParcelInfoPanel.Rect;
            LLRect panelBalanceRect = mBalancePanel != null ? mBalancePanel.Rect : new LLRect(0, 0, Root.Rect.Width, 0);

            // The menu search editor is left from the balance rect. If it is shown, use that rect
            if (mSearchPanel != null && mSearchPanel.Visible)
            {
                panelBalanceRect = mSearchPanel.Rect;
            }
            if (mOmnifilterPanel != null && mOmnifilterPanel.Visible)
            {
                panelBalanceRect = mOmnifilterPanel.Rect;
            }

            panelParcelInfoRect.Right = panelParcelInfoRect.Left + rect.Right;
            int borderRight = panelBalanceRect.Left - ParcelInfoSpacing;

            // If we're about to float away under the L$ balance, cut off
            // the parcel description so it doesn't happen.
            if (panelParcelInfoRect.Right > borderRight)
            {
                panelParcelInfoRect.Right = borderRight;
                rect.Right = panelParcelInfoRect.Width;
            }

            mParcelInfoText.Reshape(rect.Width, rect.Height, true);
            mParcelInfoText.SetRect(rect);
            mParcelInfoPanel.SetRect(panelParcelInfoRect);
        }

        /// <summary>LLStatusBar::updateParcelPanel.</summary>
        public void UpdateParcelPanel(int menuRight)
        {
            if (mParcelInfoPanel == null)
            {
                return;
            }
            int left = menuRight + MENU_PARCEL_SPACING;
            LLRect rect = mParcelInfoPanel.Rect;
            rect.Right = left + rect.Width;
            rect.Left = left;
            mParcelInfoPanel.SetRect(rect);
        }
    }
}
