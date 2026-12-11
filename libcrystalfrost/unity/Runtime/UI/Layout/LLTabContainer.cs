// Part of libcrystalfrost; licensed under the GNU Lesser General Public License, version 2.1.
// Port of the geometry of llui's lltabcontainer.cpp (LLTabContainer): the tab panels' rectangle, the tab buttons
// ("htab_<panel>" / "vtab_<panel>") and their positions, the four scroll arrows, the selected tab, tab visibility and
// scrolling. The renderer draws the buttons and panels and sends clicks to SelectTab / the arrow methods.

using System;
using System.Collections.Generic;
using CrystalFrost.Runtime.UI.Xui;

namespace CrystalFrost.Runtime.UI.Layout
{
    /// <summary>LLTabContainer.</summary>
    public sealed class LLTabContainer : LLPanel
    {
        private const int LLPANEL_BORDER_WIDTH = 1;
        private const int BTN_HEIGHT = 23;

        public enum TabPosition { Top, Bottom, Left }

        /// <summary>LLTabContainer::eInsertionPoint (lltabcontainer.h, SL:KB UI-TabRearrange): where addTabPanel
        /// puts a tab. A value of 0 or more is a tab index (cast it: <c>(InsertionPoint)3</c>).</summary>
        public enum InsertionPoint
        {
            Start = -1,
            End = -2,
            LeftOfCurrent = -3,
            RightOfCurrent = -4,
        }

        /// <summary>LLTabTuple: a tab's panel and button.</summary>
        public sealed class Tab
        {
            public LLPanel Panel;
            public LLButton Button;
            public int Padding;
            /// <summary>setTabVisibility / setTabButtonVisible.</summary>
            public bool Visible = true;
        }

        private readonly List<Tab> mTabList = new();
        private int mCurrentTabIdx = -1;
        private bool mTabsHidden;
        private bool mHideScrollArrows;
        private bool mIsVertical;
        private TabPosition mTabPosition;
        private int mScrollPos;
        private int mScrollPosPixels;
        private int mMaxScrollPos;
        private int mTopBorderHeight = LLPANEL_BORDER_WIDTH;
        private int mMinTabWidth;
        private int mMaxTabWidth;
        private int mTabHeight;
        private int mLabelPadBottom;
        private int mLabelPadLeft;
        private int mRightTabBtnOffset;
        private int mTotalTabWidth;
        private bool mUseTabOffset;
        private string mTabFont;
        private bool mBuilt;

        public LLButton PrevArrowBtn { get; private set; }
        public LLButton NextArrowBtn { get; private set; }
        public LLButton JumpPrevArrowBtn { get; private set; }
        public LLButton JumpNextArrowBtn { get; private set; }

        public IReadOnlyList<Tab> Tabs => mTabList;
        public int TabCount => mTabList.Count;
        public int CurrentPanelIndex => mCurrentTabIdx;
        public LLPanel CurrentPanel => mCurrentTabIdx >= 0 && mCurrentTabIdx < mTabList.Count ? mTabList[mCurrentTabIdx].Panel : null;
        public int ScrollPos => mScrollPos;
        public int MaxScrollPos => mMaxScrollPos;
        public int ScrollPosPixels => mScrollPosPixels;
        public bool TabsHidden => mTabsHidden;
        public bool IsVertical => mIsVertical;
        public TabPosition Position => mTabPosition;
        public int TotalTabWidth => mTotalTabWidth;
        /// <summary>The selection changed (the tab's panel name; LLTabContainer's commit signal).</summary>
        public event Action<LLTabContainer, string> TabSelected;

        private LLUISettings S => UiOrDefault.Settings;

        /// <summary>LLTabContainer::LLTabContainer.</summary>
        protected internal override void Construct()
        {
            base.Construct();
            mTabsHidden = PB("hide_tabs");
            mHideScrollArrows = PB("hide_scroll_arrows");
            mMaxTabWidth = P("tab_max_width");
            mTabHeight = P("tab_height");
            mLabelPadBottom = P("label_pad_bottom");
            mLabelPadLeft = P("label_pad_left");
            mTabPosition = PS("tab_position", "top") switch
            {
                "bottom" => TabPosition.Bottom,
                "left" => TabPosition.Left,
                _ => TabPosition.Top,
            };
            mIsVertical = mTabPosition == TabPosition.Left;
            mRightTabBtnOffset = P("tab_padding_right");
            mUseTabOffset = PB("use_tab_offset");
            mTabFont = PS("font", "SansSerifSmall");

            if (Provided("tab_width"))
            {
                mMinTabWidth = P("tab_width");
            }
            else if (!mIsVertical)
            {
                mMinTabWidth = P("tab_min_width");
            }
            else
            {
                // *HACK: support default min width for legacy vertical
                // tab containers
                mMinTabWidth = S.UITabCntrVertTabMinWidth;
            }

            InitButtons();
            mBuilt = true;
        }

        /// <summary>LLTabContainer::addChild: a panel becomes a tab.</summary>
        public override void AddChild(LLView view)
        {
            if (mBuilt && view is LLPanel panelp)
            {
                AddTabPanel(panelp, panelp.PanelLabel);
            }
            else
            {
                base.AddChild(view);
            }
        }

        protected internal override void OnPostBuild()
        {
            // selectFirstTab
            SelectTab(0);
        }

        /// <summary>LLTabContainer::reshape.</summary>
        public override void Reshape(int width, int height, bool calledFromParent = true)
        {
            base.Reshape(width, height, calledFromParent);
            if (mBuilt)
            {
                UpdateMaxScrollPos();
            }
        }

        private int TopBorderHeight => mTopBorderHeight;

        /// <summary>LLTabContainer::initButtons: the scroll arrows.</summary>
        private void InitButtons()
        {
            // Hack:
            if (Rect.Height == 0 || PrevArrowBtn != null)
            {
                return; // Don't have a rect yet or already got called
            }

            if (mIsVertical)
            {
                // <FS:Ansariel> Nicer scrollbuttons
                int btnTop = Rect.Height;
                // <FS:Zi> Fix vertical tab scrolling
                int btnTopLower = S.UITabCntrvArrowBtnSize;
                LLRect upArrowBtnRect = LLRect.FromLeftTop(S.UITabCntrvPad + LLPANEL_BORDER_WIDTH + 2, btnTop, mMinTabWidth, S.UITabCntrvArrowBtnSize);
                LLRect downArrowBtnRect = LLRect.FromLeftTop(S.UITabCntrvPad + LLPANEL_BORDER_WIDTH + 2, btnTopLower, mMinTabWidth, S.UITabCntrvArrowBtnSize);

                var prev = new LLUIParams("button") { Name = "Up Arrow", Rect = upArrowBtnRect, FollowsFlags = Follows.Top | Follows.Left };
                prev.Set("image_overlay", "up_arrow.tga");
                PrevArrowBtn = LLUIFactory.Create<LLButton>(prev, Ui);

                var next = new LLUIParams("button") { Name = "Down Arrow", Rect = downArrowBtnRect, FollowsFlags = Follows.Bottom | Follows.Left };
                next.Set("image_overlay", "down_arrow.tga");
                NextArrowBtn = LLUIFactory.Create<LLButton>(next, Ui);
            }
            else // Horizontal
            {
                int arrowFudge = 1;        //  match new art better
                int arrowSize = S.UITabCntrArrowBtnSize;

                // Left and right scroll arrows (for when there are too many tabs to show all at once).
                int btnTop = mTabPosition == TabPosition.Top ? Rect.Height - TopBorderHeight : arrowSize + 1;

                LLRect leftArrowBtnRect = LLRect.FromLeftTop(LLPANEL_BORDER_WIDTH + 1 + arrowSize, btnTop + arrowFudge, arrowSize, mTabHeight);
                LLRect jumpLeftArrowBtnRect = LLRect.FromLeftTop(LLPANEL_BORDER_WIDTH + 1, btnTop + arrowFudge, arrowSize, mTabHeight);

                int rightPad = arrowSize + LLPANEL_BORDER_WIDTH + 1;
                LLRect rightArrowBtnRect = LLRect.FromLeftTop(Rect.Width - mRightTabBtnOffset - rightPad - arrowSize, btnTop + arrowFudge, arrowSize, mTabHeight);
                LLRect jumpRightArrowBtnRect = LLRect.FromLeftTop(Rect.Width - mRightTabBtnOffset - rightPad, btnTop + arrowFudge, arrowSize, mTabHeight);

                var p = new LLUIParams("button") { Name = "Jump Left Arrow", Rect = jumpLeftArrowBtnRect, FollowsFlags = Follows.Left };
                p.Set("image_unselected", "jump_left_out.tga").Set("image_selected", "jump_left_in.tga");
                JumpPrevArrowBtn = LLUIFactory.Create<LLButton>(p, Ui);

                p = new LLUIParams("button") { Name = "Left Arrow", Rect = leftArrowBtnRect, FollowsFlags = Follows.Left };
                p.Set("image_unselected", "scrollbutton_left_out_blue.tga").Set("image_selected", "scrollbutton_left_in_blue.tga");
                PrevArrowBtn = LLUIFactory.Create<LLButton>(p, Ui);

                p = new LLUIParams("button") { Name = "Jump Right Arrow", Rect = jumpRightArrowBtnRect, FollowsFlags = Follows.Right };
                p.Set("image_unselected", "jump_right_out.tga").Set("image_selected", "jump_right_in.tga");
                JumpNextArrowBtn = LLUIFactory.Create<LLButton>(p, Ui);

                p = new LLUIParams("button") { Name = "Right Arrow", Rect = rightArrowBtnRect, FollowsFlags = Follows.Right };
                p.Set("image_unselected", "scrollbutton_right_out_blue.tga").Set("image_selected", "scrollbutton_right_in_blue.tga");
                NextArrowBtn = LLUIFactory.Create<LLButton>(p, Ui);

                Follows vertical = mTabPosition == TabPosition.Top ? Follows.Top : Follows.Bottom;
                NextArrowBtn.Follows |= vertical;
                PrevArrowBtn.Follows |= vertical;
                JumpPrevArrowBtn.Follows |= vertical;
                JumpNextArrowBtn.Follows |= vertical;
            }

            base.AddChild(PrevArrowBtn);
            base.AddChild(NextArrowBtn);
            if (JumpPrevArrowBtn != null)
            {
                base.AddChild(JumpPrevArrowBtn);
            }
            if (JumpNextArrowBtn != null)
            {
                base.AddChild(JumpNextArrowBtn);
            }
        }

        /// <summary>LLTabContainer::mLockedTabCount (lockTabs is not ported: no tab is locked).</summary>
        private const int mLockedTabCount = 0;

        /// <summary>
        /// LLTabContainer::addTabPanel(TabPanelParams): the panel takes the tab panel rectangle; its button is made;
        /// the tab goes in at <paramref name="insertAt"/> (TabPanelParams::insert_at, default END; insertTuple).
        /// </summary>
        public void AddTabPanel(LLPanel child, string label, bool select = false, int indent = 0,
                                InsertionPoint insertAt = InsertionPoint.End)
        {
            if (child.Parent == this)
            {
                // already a child of mine
                return;
            }

            string trimmedLabel = (label ?? "").Trim();

            int buttonWidth = mMinTabWidth;
            if (!mIsVertical)
            {
                buttonWidth = LLMath.Clamp(UiOrDefault.TextWidth(trimmedLabel, mTabFont) + S.UITabPadding, mMinTabWidth, mMaxTabWidth);
            }

            // Tab panel
            int tabPanelTop;
            int tabPanelBottom;
            if (!mTabsHidden)
            {
                if (mTabPosition == TabPosition.Top)
                {
                    int tabHeight = mIsVertical ? BTN_HEIGHT : mTabHeight;
                    tabPanelTop = Rect.Height - TopBorderHeight - (tabHeight - S.UITabCntrButtonPanelOverlap);
                    tabPanelBottom = LLPANEL_BORDER_WIDTH;
                }
                else
                {
                    tabPanelTop = Rect.Height - TopBorderHeight;
                    tabPanelBottom = mTabHeight - S.UITabCntrButtonPanelOverlap;  // Run to the edge, covering up the border
                }
            }
            else
            {
                // Skip tab button space if tabs are invisible (EXT-576)
                tabPanelTop = Rect.Height;
                tabPanelBottom = LLPANEL_BORDER_WIDTH;
            }

            LLRect tabPanelRect;
            if (!mTabsHidden && mIsVertical)
            {
                tabPanelRect = new LLRect(mMinTabWidth + mRightTabBtnOffset + (LLPANEL_BORDER_WIDTH * 2) + S.UITabCntrvPad,
                                          Rect.Height - LLPANEL_BORDER_WIDTH,
                                          Rect.Width - LLPANEL_BORDER_WIDTH,
                                          LLPANEL_BORDER_WIDTH);
            }
            else
            {
                int leftOffset = mUseTabOffset ? LLPANEL_BORDER_WIDTH * 3 : LLPANEL_BORDER_WIDTH;
                int rightOffset = mUseTabOffset ? LLPANEL_BORDER_WIDTH * 2 : LLPANEL_BORDER_WIDTH;
                tabPanelRect = new LLRect(leftOffset, tabPanelTop, Rect.Width - rightOffset, tabPanelBottom);
            }
            child.Follows = Follows.All;
            child.Translate(tabPanelRect.Left - child.Rect.Left, tabPanelRect.Bottom - child.Rect.Bottom);
            child.Reshape(tabPanelRect.Width, tabPanelRect.Height, true);
            // add this child later

            child.SetVisible(false);  // Will be made visible when selected

            mTotalTabWidth += buttonWidth;

            // Tab button
            LLRect btnRect;  // Note: btn_rect.mLeft is just a dummy.  Will be updated in draw().
            const int tabFudge = 1;      //  To make new tab art look better, nudge buttons up 1 pel
            string tabImg = null;
            string tabSelectedImg = null;
            if (mIsVertical)
            {
                btnRect = LLRect.FromLeftTop(S.UITabCntrvPad + LLPANEL_BORDER_WIDTH + 2, // JC - Fudge factor
                                             (Rect.Height - TopBorderHeight - LLPANEL_BORDER_WIDTH - 1) - ((BTN_HEIGHT + S.UITabCntrvPad) * TabCount),
                                             mMinTabWidth,
                                             BTN_HEIGHT);
            }
            else if (mTabPosition == TabPosition.Top)
            {
                btnRect = LLRect.FromLeftTop(0, Rect.Height - TopBorderHeight + tabFudge, buttonWidth, mTabHeight);
                tabImg = PS("middle_tab.tab_top_image_unselected");
                tabSelectedImg = PS("middle_tab.tab_top_image_selected");
            }
            else
            {
                btnRect = LLRect.FromLeftBottom(0, 0 + tabFudge, buttonWidth, mTabHeight);
                tabImg = PS("middle_tab.tab_bottom_image_unselected");
                tabSelectedImg = PS("middle_tab.tab_bottom_image_selected");
            }

            var p = new LLUIParams("button") { Rect = btnRect, FollowsFlags = Follows.Left };
            p.Set("font", mTabFont).Set("halign", PS("halign", "center")).Set("label_shadow", PB("label_shadow"))
             .Set("label", trimmedLabel).Set("pad_left", indent != 0 ? indent : mLabelPadLeft)
             .Set("pad_bottom", mLabelPadBottom).Set("scale_image", true).Set("tab_stop", false)
             .Set("handle_right_mouse", false);
            if (mIsVertical)
            {
                p.Name = "vtab_" + child.Name;
                p.Set("image_unselected", PS("middle_tab.tab_left_image_unselected"))
                 .Set("image_selected", PS("middle_tab.tab_left_image_selected"));
                p.FollowsFlags = Follows.Left | Follows.Top;
            }
            else
            {
                p.Name = "htab_" + child.Name;
                p.Visible = false;
                p.Set("image_unselected", tabImg ?? "").Set("image_selected", tabSelectedImg ?? "");
                p.FollowsFlags = Follows.Left | (mTabPosition == TabPosition.Top ? Follows.Top : Follows.Bottom);
                // Try to squeeze in a bit more text
                p.Set("pad_left", mLabelPadLeft).Set("pad_right", 2);
            }
            LLButton btn = LLUIFactory.Create<LLButton>(p, Ui);

            var tuple = new Tab { Panel = child, Button = btn };
            InsertTuple(tuple, insertAt);

            // if new tab was added as a first or last tab, update button image
            // and update button image of any tab it may have affected
            if (tuple == mTabList[0])
            {
                UpdateImages(tuple, "first_tab.");
                if (mTabList.Count == 2)
                {
                    UpdateImages(mTabList[1], "last_tab.");
                }
                else if (mTabList.Count > 2)
                {
                    UpdateImages(mTabList[1], "middle_tab.");
                }
            }
            else if (tuple == mTabList[mTabList.Count - 1])
            {
                UpdateImages(tuple, "last_tab.");
                if (mTabList.Count > 2)
                {
                    UpdateImages(mTabList[mTabList.Count - 2], "middle_tab.");
                }
            }

            base.AddChild(btn);
            base.AddChild(child);

            SendChildToFront(PrevArrowBtn);
            SendChildToFront(NextArrowBtn);
            SendChildToFront(JumpPrevArrowBtn);
            SendChildToFront(JumpNextArrowBtn);

            UpdateMaxScrollPos();

            if (select)
            {
                SelectTab(mTabList.Count - 1);
                mScrollPos = mMaxScrollPos;
            }
        }

        /// <summary>LLTabContainer::removeTabPanel (keyboard focus handling not ported: the renderer owns focus).</summary>
        public void RemoveTabPanel(LLPanel child)
        {
            int index = mTabList.FindIndex(t => t.Panel == child);
            if (index < 0)
            {
                return;
            }
            Tab tuple = mTabList[index];
            if (!mIsVertical)
            {
                // Adjust the total tab width.
                mTotalTabWidth -= tuple.Button.Rect.Width;
            }

            // update tab button images if removing the first or last tab
            if (index == 0 && mTabList.Count > 1)
            {
                UpdateImages(mTabList[1], "first_tab.");
            }
            else if (index == mTabList.Count - 1 && mTabList.Count > 2)
            {
                UpdateImages(mTabList[mTabList.Count - 2], "last_tab.");
            }
            RemoveChild(tuple.Button);
            RemoveChild(tuple.Panel);
            mTabList.RemoveAt(index);

            if (mIsVertical)
            {
                // Fix-up button sizes
                for (int i = 0; i < mTabList.Count; i++)
                {
                    mTabList[i].Button.SetRect(LLRect.FromLeftTop(S.UITabCntrvPad + LLPANEL_BORDER_WIDTH + 2, // JC - Fudge factor
                        (Rect.Height - LLPANEL_BORDER_WIDTH - 1) - ((BTN_HEIGHT + S.UITabCntrvPad) * i),
                        mMinTabWidth, BTN_HEIGHT));
                }
            }

            if (mCurrentTabIdx >= mTabList.Count)
            {
                mCurrentTabIdx = mTabList.Count - 1;
            }
            SelectTab(mCurrentTabIdx);
            UpdateMaxScrollPos();
        }

        /// <summary>LLTabContainer::insertTuple.</summary>
        private void InsertTuple(Tab tuple, InsertionPoint insertionPoint)
        {
            switch (insertionPoint)
            {
                case InsertionPoint.Start:
                    // insert the new tab in the front of the list
                    mTabList.Insert(mLockedTabCount, tuple);
                    break;
                case InsertionPoint.LeftOfCurrent:
                    // insert the new tab before the current tab (but not before mLockedTabCount)
                    mTabList.Insert(Math.Max(mLockedTabCount, mCurrentTabIdx), tuple);
                    break;
                case InsertionPoint.RightOfCurrent:
                    // insert the new tab after the current tab (but not before mLockedTabCount)
                    mTabList.Insert(Math.Max(mLockedTabCount, mCurrentTabIdx + 1), tuple);
                    break;
                case InsertionPoint.End:
                    mTabList.Add(tuple);
                    break;
                // All of the pre-defined insertion points are negative so if we encounter a positive number, assume it's an index
                default:
                    int idxInsertion = (int)insertionPoint;
                    if (idxInsertion >= 0 && idxInsertion < mTabList.Count)
                    {
                        mTabList.Insert(Math.Max(mLockedTabCount, idxInsertion), tuple);
                    }
                    else
                    {
                        mTabList.Add(tuple);
                    }
                    break;
            }
        }

        /// <summary>LLTabContainer::update_images: a tab button's images by its place (first / middle / last).</summary>
        private void UpdateImages(Tab tuple, string prefix)
        {
            string pos = mTabPosition switch
            {
                TabPosition.Top => "tab_top_image_",
                TabPosition.Bottom => "tab_bottom_image_",
                _ => "tab_left_image_",
            };
            tuple.Button.ImageUnselected = PS(prefix + pos + "unselected");
            tuple.Button.ImageSelected = PS(prefix + pos + "selected");
            tuple.Button.Touch();
        }

        /// <summary>LLTabContainer::getVisibleTabCount.</summary>
        public int VisibleTabCount
        {
            get
            {
                int count = 0;
                foreach (Tab t in mTabList)
                {
                    if (t.Visible)
                    {
                        count++;
                    }
                }
                return count;
            }
        }

        public int GetIndexForPanel(LLPanel panel) => mTabList.FindIndex(t => t.Panel == panel);

        /// <summary>LLTabContainer::getPanelByIndex.</summary>
        public LLPanel GetPanelByIndex(int index) => index >= 0 && index < mTabList.Count ? mTabList[index].Panel : null;

        public LLPanel GetPanelByName(string name) => mTabList.Find(t => t.Panel.Name == name)?.Panel;

        /// <summary>LLTabContainer::selectTab: false if the tab can't be selected (disabled or hidden).</summary>
        public bool SelectTab(int which)
        {
            if (which >= TabCount || which < 0)
            {
                return false;
            }
            bool result = SetTab(which);
            if (result)
            {
                TabSelected?.Invoke(this, mTabList[which].Panel.Name);
            }
            return result;
        }

        public bool SelectTabByName(string name)
        {
            int i = mTabList.FindIndex(t => t.Panel.Name == name);
            return i >= 0 && SelectTab(i);
        }

        public bool SelectTabPanel(LLPanel panel)
        {
            int i = GetIndexForPanel(panel);
            return i >= 0 && SelectTab(i);
        }

        /// <summary>LLTabContainer::selectNextTab.</summary>
        public void SelectNextTab()
        {
            if (mTabList.Count == 0)
            {
                return;
            }
            int idx = mCurrentTabIdx + 1;
            if (idx >= mTabList.Count)
            {
                idx = 0;
            }
            while (!SelectTab(idx) && idx != mCurrentTabIdx)
            {
                idx = (idx + 1) % mTabList.Count;
            }
        }

        /// <summary>LLTabContainer::selectPrevTab.</summary>
        public void SelectPrevTab()
        {
            int idx = mCurrentTabIdx - 1;
            if (idx < 0)
            {
                idx = mTabList.Count - 1;
            }
            while (!SelectTab(idx) && idx != mCurrentTabIdx)
            {
                idx = idx - 1;
                if (idx < 0)
                {
                    idx = mTabList.Count - 1;
                }
            }
        }

        /// <summary>LLTabContainer::setTab.</summary>
        private bool SetTab(int which)
        {
            Tab selectedTuple = which >= 0 && which < mTabList.Count ? mTabList[which] : null;
            if (selectedTuple == null)
            {
                return false;
            }

            bool isVisible = false;
            if (selectedTuple.Button.Enabled && selectedTuple.Visible)
            {
                mCurrentTabIdx = which;

                int i = 0;
                foreach (Tab tuple in mTabList)
                {
                    bool isSelected = tuple == selectedTuple;
                    tuple.Button.ToggleState = isSelected;
                    tuple.Panel.SetVisible(isSelected);

                    if (isSelected)
                    {
                        // Make sure selected tab is within scroll region
                        if (mIsVertical)
                        {
                            int numVisible = TabCount - mMaxScrollPos;
                            if (i < mScrollPos || i >= mScrollPos + numVisible)
                            {
                                mScrollPos = Math.Min(i, mMaxScrollPos);
                            }
                            isVisible = true;
                        }
                        else if (!mHideScrollArrows && mMaxScrollPos > 0)
                        {
                            if (i < mScrollPos)
                            {
                                mScrollPos = i;
                            }
                            else
                            {
                                int availableWidthWithArrows = Rect.Width - mRightTabBtnOffset
                                    - 2 * (LLPANEL_BORDER_WIDTH + S.UITabCntrArrowBtnSize + S.UITabCntrArrowBtnSize + 1);
                                int runningTabWidth = tuple.Button.Rect.Width;
                                int j = i - 1;
                                int minScrollPos = i;
                                if (runningTabWidth < availableWidthWithArrows)
                                {
                                    while (j >= 0)
                                    {
                                        Tab other = mTabList[j];
                                        runningTabWidth += other.Button.Rect.Width;
                                        if (runningTabWidth > availableWidthWithArrows)
                                        {
                                            break;
                                        }
                                        j--;
                                    }
                                    minScrollPos = j + 1;
                                }
                                mScrollPos = LLMath.Clamp(mScrollPos, minScrollPos, i);
                                mScrollPos = Math.Min(mScrollPos, mMaxScrollPos);
                            }
                            isVisible = true;
                        }
                        else
                        {
                            isVisible = true;
                        }
                    }
                    i++;
                }
            }
            if (mIsVertical && mCurrentTabIdx >= 0)
            {
                Tab tuple = mTabList[mCurrentTabIdx];
                tuple.Panel.SetVisible(true);
                tuple.Button.ToggleState = true;
            }
            return isVisible;
        }

        /// <summary>LLTabContainer::enableTabButton.</summary>
        public void EnableTabButton(int which, bool enable)
        {
            if (which >= 0 && which < mTabList.Count)
            {
                mTabList[which].Button.Enabled = enable;
            }
        }

        /// <summary>LLTabContainer::setTabVisibility: shows / hides a tab, selects the first shown one (the
        /// container hides when none is).</summary>
        public void SetTabVisibility(LLPanel panel, bool visible)
        {
            foreach (Tab t in mTabList)
            {
                if (t.Panel == panel)
                {
                    t.Visible = visible;
                    break;
                }
            }

            bool foundTab = false;
            for (int i = 0; i < mTabList.Count; i++)
            {
                if (mTabList[i].Visible)
                {
                    SelectTab(i);
                    foundTab = true;
                    break;
                }
            }
            SetVisible(foundTab);
            UpdateMaxScrollPos();
        }

        public bool GetTabVisibility(LLPanel panel) => mTabList.Find(t => t.Panel == panel)?.Visible ?? false;

        /// <summary>LLTabContainer::setTabButtonVisible (FS:PP).</summary>
        public void SetTabButtonVisible(LLPanel panel, bool visible)
        {
            foreach (Tab tuple in mTabList)
            {
                if (tuple.Panel == panel)
                {
                    if (tuple.Visible != visible)
                    {
                        tuple.Visible = visible;
                        tuple.Button.SetVisible(visible);
                        UpdateMaxScrollPos();
                    }
                    break;
                }
            }
        }

        /// <summary>LLTabContainer::reshapeTuple: a tab button's width from its label (after the label changed).</summary>
        public void ReshapeTab(Tab tuple)
        {
            if (!mIsVertical)
            {
                mTotalTabWidth -= tuple.Button.Rect.Width;
                tuple.Padding = UiOrDefault.ImageSize(tuple.Button.ImageOverlay).width;
                tuple.Button.Reshape(LLMath.Clamp(UiOrDefault.TextWidth(tuple.Button.LabelSelected, mTabFont) + S.UITabPadding + tuple.Padding,
                                                  mMinTabWidth, mMaxTabWidth), tuple.Button.Rect.Height);
                mTotalTabWidth += tuple.Button.Rect.Width;
                UpdateMaxScrollPos();
            }
        }

        /// <summary>LLTabContainer::setPanelTitle.</summary>
        public void SetPanelTitle(int index, string title)
        {
            if (index >= 0 && index < TabCount)
            {
                Tab tuple = mTabList[index];
                tuple.Button.SetLabelSelected(title);
                tuple.Button.SetLabelUnselected(title);
                ReshapeTab(tuple);
            }
        }

        // ---- scrolling (the arrow buttons) ----

        public void ScrollPrev() => mScrollPos = Math.Max(0, mScrollPos - 1);
        public void ScrollNext() => mScrollPos = Math.Min(mScrollPos + 1, mMaxScrollPos);

        /// <summary>LLTabContainer::onNextBtn.</summary>
        public void OnNextBtn()
        {
            ScrollNext();
            if (mCurrentTabIdx < mTabList.Count - 1)
            {
                SelectNextTab();
            }
        }

        /// <summary>LLTabContainer::onPrevBtn.</summary>
        public void OnPrevBtn()
        {
            ScrollPrev();
            if (mCurrentTabIdx > 0)
            {
                SelectPrevTab();
            }
        }

        public void OnJumpFirstBtn() => mScrollPos = 0;
        public void OnJumpLastBtn() => mScrollPos = mMaxScrollPos;

        /// <summary>LLTabContainer::updateMaxScrollPos.</summary>
        public void UpdateMaxScrollPos()
        {
            bool noScroll = true;
            if (mIsVertical)
            {
                int tabTotalHeight = (BTN_HEIGHT + S.UITabCntrvPad) * TabCount;
                int availableHeight = Rect.Height - TopBorderHeight;
                if (tabTotalHeight > availableHeight)
                {
                    int availableHeightWithArrows = Rect.Height - 2 * (S.UITabCntrvArrowBtnSize + 3 * S.UITabCntrvPad) - NextArrowBtn.Rect.Bottom;
                    int additionalNeeded = tabTotalHeight - availableHeightWithArrows;
                    mMaxScrollPos = (int)MathF.Ceiling(additionalNeeded / (float)(BTN_HEIGHT + S.UITabCntrvPad));
                    noScroll = false;
                }
            }
            else
            {
                int tabSpace = mTotalTabWidth;
                foreach (Tab tuple in mTabList)
                {
                    if (!tuple.Visible)
                    {
                        tabSpace -= tuple.Button.Rect.Width;
                    }
                }
                int availableSpace = Rect.Width - mRightTabBtnOffset - 2 * (LLPANEL_BORDER_WIDTH + S.UITabCntrTabHPad);

                if (tabSpace > availableSpace)
                {
                    int availableWidthWithArrows = Rect.Width - mRightTabBtnOffset
                        - 2 * (LLPANEL_BORDER_WIDTH + S.UITabCntrArrowBtnSize + S.UITabCntrArrowBtnSize + 1);
                    // subtract off reserved portion on left
                    availableWidthWithArrows -= S.UITabCntrTabPartialWidth;

                    int runningTabWidth = 0;
                    mMaxScrollPos = VisibleTabCount;
                    for (int i = mTabList.Count - 1; i >= 0; i--)
                    {
                        // <FS:Ansariel> Only show button if tab is visible
                        runningTabWidth += mTabList[i].Visible ? mTabList[i].Button.Rect.Width : 0;
                        if (runningTabWidth > availableWidthWithArrows)
                        {
                            break;
                        }
                        mMaxScrollPos--;
                    }
                    // in case last tab doesn't actually fit on screen, make it the last scrolling position
                    mMaxScrollPos = Math.Min(mMaxScrollPos, VisibleTabCount - 1);
                    // <FS:Ansariel> Only show button if tab is visible
                    noScroll = runningTabWidth <= availableWidthWithArrows;
                }
            }
            if (noScroll)
            {
                mMaxScrollPos = 0;
                mScrollPos = 0;
            }
            if (mScrollPos > mMaxScrollPos)
            {
                mScrollPos = mMaxScrollPos; // maybe just enforce this via limits in setScrollPos instead?
            }
        }

        /// <summary>LLTabContainer::draw's layout: the scroll arrows and the tab buttons' positions.</summary>
        protected internal override void DrawLayout()
        {
            int targetPixelScroll = 0;
            int curScrollPos = mScrollPos;
            if (curScrollPos > 0)
            {
                if (mIsVertical)
                {
                    targetPixelScroll = curScrollPos * (BTN_HEIGHT + S.UITabCntrvPad);
                }
                else
                {
                    int availableWidthWithArrows = Rect.Width - mRightTabBtnOffset
                        - 2 * (LLPANEL_BORDER_WIDTH + S.UITabCntrArrowBtnSize + S.UITabCntrArrowBtnSize + 1);
                    foreach (Tab tuple in mTabList)
                    {
                        if (curScrollPos == 0)
                        {
                            break;
                        }
                        if (tuple.Visible)
                        {
                            targetPixelScroll += tuple.Button.Rect.Width;
                        }
                        curScrollPos--;
                    }
                    // Show part of the tab to the left of what is fully visible
                    targetPixelScroll -= S.UITabCntrTabPartialWidth;
                    // clamp so that rightmost tab never leaves right side of screen
                    targetPixelScroll = Math.Min(mTotalTabWidth - availableWidthWithArrows, targetPixelScroll);
                }
            }

            mScrollPosPixels = !mIsVertical
                ? (int)LLMath.Lerp(mScrollPosPixels, targetPixelScroll, LLSmoothInterpolation.GetInterpolant(0.08f))
                : targetPixelScroll;

            bool hasScrollArrows = !mHideScrollArrows && !mTabsHidden && (mMaxScrollPos > 0 || mScrollPosPixels > 0);
            if (!mIsVertical)
            {
                JumpPrevArrowBtn.SetVisible(hasScrollArrows);
                JumpNextArrowBtn.SetVisible(hasScrollArrows);
            }
            PrevArrowBtn.SetVisible(hasScrollArrows);
            NextArrowBtn.SetVisible(hasScrollArrows);

            int left = 0, top = 0;
            if (mIsVertical)
            {
                top = Rect.Height - TopBorderHeight - LLPANEL_BORDER_WIDTH - 1 - (hasScrollArrows ? S.UITabCntrvArrowBtnSize : 0);
                top += mScrollPosPixels;
            }
            else
            {
                // Set the leftmost position of the tab buttons.
                left = LLPANEL_BORDER_WIDTH + (hasScrollArrows ? (S.UITabCntrArrowBtnSize * 2) : S.UITabCntrTabHPad);
                left -= mScrollPosPixels;
            }

            // Hide all the buttons
            if (mTabsHidden)
            {
                foreach (Tab tuple in mTabList)
                {
                    tuple.Button.SetVisible(false);
                }
            }

            DrawChildren();

            // if tabs are hidden, don't draw them and leave them in the invisible state
            if (!mTabsHidden)
            {
                // Show all the buttons
                foreach (Tab tuple in mTabList)
                {
                    tuple.Button.SetVisible(true);
                }

                int maxScrollVisible = VisibleTabCount - mMaxScrollPos + mScrollPos;
                int idx = 0;
                foreach (Tab tuple in mTabList)
                {
                    if (!tuple.Visible)
                    {
                        tuple.Button.SetVisible(false);
                        continue;
                    }

                    tuple.Button.Translate(left != 0 ? left - tuple.Button.Rect.Left : 0,
                                           top != 0 ? top - tuple.Button.Rect.Top : 0);
                    if (top != 0)
                    {
                        top -= BTN_HEIGHT + S.UITabCntrvPad;
                    }
                    if (left != 0)
                    {
                        left += tuple.Button.Rect.Width;
                    }

                    if (mIsVertical)
                    {
                        //  Hide buttons that aren't (fully) visible
                        if (idx < mScrollPos || maxScrollVisible <= idx)
                        {
                            tuple.Button.SetVisible(false);
                        }
                    }
                    idx++;
                }
            }
        }
    }
}
