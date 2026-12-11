// Part of libcrystalfrost; licensed under the GNU Lesser General Public License, version 2.1.
// Port of the geometry of llui's llaccordionctrl.cpp (LLAccordionCtrl: tabs stacked top down, single expansion,
// fit_parent, its scroll bar and "no tabs" text) and llaccordionctrltab.cpp (LLAccordionCtrlTab and its
// LLAccordionCtrlTabHeader: the header, the content view, its own scroll bar when fit_panel is off). The renderer
// draws them, sends the header clicks to LLAccordionCtrlTab.ChangeOpenClose and the scrolling to the scroll bars.

using System;
using System.Collections.Generic;
using CrystalFrost.Runtime.UI.Xui;

namespace CrystalFrost.Runtime.UI.Layout
{
    /// <summary>LLAccordionCtrl ("accordion").</summary>
    public class LLAccordionCtrl : LLPanel
    {
        private const int BORDER_MARGIN = 2;
        private const int PARENT_BORDER_MARGIN = 5;
        private const int VERTICAL_MULTIPLE = 16;

        private static readonly HashSet<LLAccordionCtrl> sPendingArrange = new();

        private readonly List<LLAccordionCtrlTab> mAccordionTabs = new();
        private LLRect mInnerRect;
        private LLScrollbar mScrollbar;
        private bool mSingleExpansion;
        private bool mFitParent;
        private bool mArrangePending;
        private LLTextBox mNoVisibleTabsHelpText;
        private string mNoMatchedTabsOrigString = "";
        private string mNoVisibleTabsOrigString = "";
        private LLAccordionCtrlTab mSelectedTab;
        private Comparison<LLAccordionCtrlTab> mTabComparator;

        public IReadOnlyList<LLAccordionCtrlTab> AccordionTabs => mAccordionTabs;
        public LLScrollbar Scrollbar => mScrollbar;
        public LLTextBox NoVisibleTabsHelpText => mNoVisibleTabsHelpText;
        public bool FitParent => mFitParent;
        public bool SingleExpansion => mSingleExpansion;
        public LLAccordionCtrlTab SelectedTab => mSelectedTab;

        /// <summary>LLAccordionCtrl::LLAccordionCtrl(const Params&amp;).</summary>
        protected internal override void Construct()
        {
            base.Construct();
            mFitParent = PB("fit_parent");
            mNoVisibleTabsOrigString = PS("no_visible_tabs_text.value");
            InitNoTabsWidget();
            mSingleExpansion = PB("single_expansion");
        }

        /// <summary>LLAccordionCtrl::initNoTabsWidget(p.no_matched_tabs_text).</summary>
        private void InitNoTabsWidget()
        {
            var tp = new LLUIParams("text");
            tp.From(Node, "no_matched_tabs_text.");
            tp.Name = tp.Has("name") ? tp.Get("name") : null;
            tp.Rect = LocalRect;
            mNoMatchedTabsOrigString = tp.Get("value");
            mNoVisibleTabsHelpText = LLUIFactory.Create<LLTextBox>(tp, Ui, this);
        }

        /// <summary>LLAccordionCtrl::postBuild.</summary>
        protected internal override void OnPostBuild()
        {
            int scrollbarSize = UiOrDefault.Settings.UIScrollbarSize;

            LLRect scrollRect = default;
            scrollRect.SetOriginAndSize(Rect.Width - scrollbarSize, 1, scrollbarSize, Rect.Height - 1);

            var sb = new LLUIParams("scroll_bar")
            {
                Name = "scrollable vertical",
                Rect = scrollRect,
                FollowsFlags = Follows.Right | Follows.Top | Follows.Bottom,
            };
            sb.Set("orientation", "vertical").Set("doc_size", mInnerRect.Height).Set("doc_pos", 0)
              .Set("page_size", mInnerRect.Height).Set("step_size", VERTICAL_MULTIPLE);
            mScrollbar = LLUIFactory.Create<LLScrollbar>(sb, Ui);
            mScrollbar.ChangeCallback = OnScrollPosChangeCallback;
            AddChild(mScrollbar);
            mScrollbar.SetVisible(false);
            mScrollbar.Follows = Follows.Right | Follows.Top | Follows.Bottom;

            //if it was created from xml...
            // (llui walks its child list newest first and adds them in reverse: oldest first)
            var accordionTabs = new List<LLAccordionCtrlTab>();
            foreach (LLView viewp in Children)
            {
                if (viewp is LLAccordionCtrlTab accordionTab && !mAccordionTabs.Contains(accordionTab))
                {
                    accordionTabs.Add(accordionTab);
                }
            }
            foreach (LLAccordionCtrlTab tab in accordionTabs)
            {
                AddCollapsibleCtrl(tab);
            }

            Arrange();

            if (mSingleExpansion && mAccordionTabs.Count > 0)
            {
                if (!mAccordionTabs[0].DisplayChildren)
                {
                    mAccordionTabs[0].SetDisplayChildren(true);
                }
                for (int i = 1; i < mAccordionTabs.Count; ++i)
                {
                    if (mAccordionTabs[i].DisplayChildren)
                    {
                        mAccordionTabs[i].SetDisplayChildren(false);
                    }
                }
            }

            UpdateNoTabsHelpTextVisibility();
        }

        /// <summary>LLAccordionCtrl::reshape: its own rect and the help text; the tabs wait for the arrange.</summary>
        public override void Reshape(int width, int height, bool calledFromParent = true)
        {
            // adjust our rectangle
            LLRect rcLocal = Rect;
            rcLocal.Right = rcLocal.Left + width;
            rcLocal.Top = rcLocal.Bottom + height;

            // get textbox a chance to reshape its content
            mNoVisibleTabsHelpText?.Reshape(width, height, calledFromParent);

            SetRect(rcLocal);

            // assume that help text is always fit accordion.
            // necessary text paddings can be set via h_pad and v_pad
            mNoVisibleTabsHelpText?.SetRect(LocalRect);

            ScheduleArrange();
        }

        private void ShiftAccordionTabs(int panelNum, int delta)
        {
            for (int i = panelNum; i < mAccordionTabs.Count; ++i)
            {
                CtrlShiftVertical(mAccordionTabs[i], delta);
            }
        }

        /// <summary>LLAccordionCtrl::onCollapseCtrlCloseOpen.</summary>
        private void OnCollapseCtrlCloseOpen(int panelNum)
        {
            if (mSingleExpansion)
            {
                for (int i = 0; i < mAccordionTabs.Count; ++i)
                {
                    if (i == panelNum)
                    {
                        continue;
                    }
                    if (mAccordionTabs[i].DisplayChildren)
                    {
                        mAccordionTabs[i].SetDisplayChildren(false);
                    }
                }
            }
            Arrange();
        }

        private void ShowHideScrollbar(int width, int height)
        {
            CalcRecuiredHeight();
            if (RecuiredHeight > height)
            {
                ShowScrollbar(width, height);
            }
            else
            {
                HideScrollbar(width, height);
            }
        }

        private void ShowScrollbar(int width, int height)
        {
            bool wasVisible = mScrollbar.Visible;

            mScrollbar.SetVisible(true);

            int scrollbarSize = UiOrDefault.Settings.UIScrollbarSize;

            CtrlSetLeftTopAndSize(mScrollbar, width - scrollbarSize - PARENT_BORDER_MARGIN / 2, height - PARENT_BORDER_MARGIN,
                                  scrollbarSize, height - PARENT_BORDER_MARGIN * 2);

            mScrollbar.SetPageSize(height);
            mScrollbar.SetDocParams(mInnerRect.Height, mScrollbar.DocPos);

            if (wasVisible)
            {
                int scrollPos = Math.Min(mScrollbar.DocPos, RecuiredHeight - height - 1);
                mScrollbar.SetDocPos(scrollPos);
            }
        }

        private void HideScrollbar(int width, int height)
        {
            if (!mScrollbar.Visible)
            {
                return;
            }
            mScrollbar.SetVisible(false);

            int panelWidth = width - 2 * BORDER_MARGIN;

            // Reshape all accordions and shift all draggers
            foreach (LLAccordionCtrlTab tab in mAccordionTabs)
            {
                LLRect panelRect = tab.Rect;
                CtrlSetLeftTopAndSize(tab, panelRect.Left, panelRect.Top, panelWidth, panelRect.Height);
            }

            mScrollbar.SetDocPos(0);

            if (mAccordionTabs.Count > 0)
            {
                int panelTop = height - BORDER_MARGIN; // Top coordinate of the first panel
                int diff = panelTop - mAccordionTabs[0].Rect.Top;
                ShiftAccordionTabs(0, diff);
            }
        }

        private int CalcRecuiredHeight()
        {
            int recHeight = 0;
            foreach (LLAccordionCtrlTab tab in mAccordionTabs)
            {
                if (tab != null && tab.Visible)
                {
                    recHeight += tab.Rect.Height;
                }
            }

            mInnerRect.SetLeftTopAndSize(0, recHeight + BORDER_MARGIN * 2, Rect.Width, recHeight + BORDER_MARGIN);

            return mInnerRect.Height;
        }

        private int RecuiredHeight => mInnerRect.Height;

        private static void CtrlSetLeftTopAndSize(LLView panel, int left, int top, int width, int height)
        {
            if (panel == null)
            {
                return;
            }
            LLRect panelRect = panel.Rect;
            panelRect.SetLeftTopAndSize(left, top, width, height);
            panel.Reshape(width, height, true);
            panel.SetRect(panelRect);
        }

        private static void CtrlShiftVertical(LLView panel, int delta) => panel?.Translate(0, delta);

        /// <summary>LLAccordionCtrl::addCollapsibleCtrl.</summary>
        public void AddCollapsibleCtrl(LLAccordionCtrlTab accordionTab)
        {
            if (accordionTab == null)
            {
                return;
            }
            if (!Children.Contains(accordionTab))
            {
                AddChild(accordionTab);
            }
            mAccordionTabs.Add(accordionTab);

            int panelNum = mAccordionTabs.Count - 1;
            accordionTab.DropDownStateChanged += (tab, open) => OnCollapseCtrlCloseOpen(panelNum);
            ScheduleArrange();
        }

        /// <summary>LLAccordionCtrl::removeCollapsibleCtrl.</summary>
        public void RemoveCollapsibleCtrl(LLAccordionCtrlTab accordionTab)
        {
            if (accordionTab == null)
            {
                return;
            }

            if (Children.Contains(accordionTab))
            {
                RemoveChild(accordionTab);
            }

            mAccordionTabs.Remove(accordionTab);

            // if removed is selected - reset selection
            if (mSelectedTab == accordionTab)
            {
                mSelectedTab = null;
            }
        }

        private void UpdateNoTabsHelpTextVisibility()
        {
            bool visibleExists = false;
            foreach (LLAccordionCtrlTab tab in mAccordionTabs)
            {
                if (tab.Visible)
                {
                    visibleExists = true;
                    break;
                }
            }

            mNoVisibleTabsHelpText.SetVisible(!visibleExists);
        }

        private void ArrangeSingle()
        {
            int panelLeft = BORDER_MARGIN; // Margin from left side of Splitter
            int panelTop = Rect.Height - BORDER_MARGIN; // Top coordinate of the first panel
            int panelWidth = Rect.Width - 4;
            int panelHeight;

            int collapsedHeight = 0;

            foreach (LLAccordionCtrlTab tab in mAccordionTabs)
            {
                if (!tab.Visible) // Skip hidden accordion tabs
                {
                    continue;
                }
                if (!tab.IsExpanded)
                {
                    collapsedHeight += tab.Rect.Height;
                }
            }

            int expandedHeight = Rect.Height - BORDER_MARGIN - collapsedHeight;

            foreach (LLAccordionCtrlTab tab in mAccordionTabs)
            {
                if (!tab.Visible) // Skip hidden accordion tabs
                {
                    continue;
                }
                if (!tab.IsExpanded)
                {
                    panelHeight = tab.Rect.Height;
                }
                else
                {
                    if (mFitParent)
                    {
                        panelHeight = expandedHeight;
                    }
                    else
                    {
                        if (tab.AccordionView != null)
                        {
                            panelHeight = tab.AccordionView.Rect.Height + tab.HeaderHeight + BORDER_MARGIN * 2;
                        }
                        else
                        {
                            panelHeight = tab.Rect.Height;
                        }
                    }
                }

                // make sure at least header is shown
                panelHeight = Math.Max(panelHeight, tab.HeaderHeight);

                CtrlSetLeftTopAndSize(tab, panelLeft, panelTop, panelWidth, panelHeight);
                panelTop -= tab.Rect.Height;
            }

            ShowHideScrollbar(Rect.Width, Rect.Height);
            UpdateTabsLayout(Rect.Width, Rect.Height);
        }

        private void ArrangeMultiple()
        {
            int panelLeft = BORDER_MARGIN; // Margin from left side of Splitter
            int panelTop = Rect.Height - BORDER_MARGIN; // Top coordinate of the first panel
            int panelWidth = Rect.Width - 4;

            //Calculate params
            for (int i = 0; i < mAccordionTabs.Count; i++)
            {
                LLAccordionCtrlTab tab = mAccordionTabs[i];
                if (!tab.Visible) // Skip hidden accordion tabs
                {
                    continue;
                }

                if (!tab.IsExpanded)
                {
                    CtrlSetLeftTopAndSize(tab, panelLeft, panelTop, panelWidth, tab.Rect.Height);
                    panelTop -= tab.Rect.Height;
                }
                else
                {
                    int panelHeight = tab.Rect.Height;

                    if (mFitParent)
                    {
                        // All expanded tabs will have equal height
                        panelHeight = CalcExpandedTabHeight(i, panelTop);
                        CtrlSetLeftTopAndSize(tab, panelLeft, panelTop, panelWidth, panelHeight);

                        // Try to make accordion tab fit accordion view height.
                        // Accordion View should implement getRequiredRect() and provide valid height
                        int optimalHeight = tab.AccordionView.GetRequiredRect().Height;
                        optimalHeight += tab.HeaderHeight + 2 * BORDER_MARGIN;
                        if (optimalHeight < panelHeight)
                        {
                            panelHeight = optimalHeight;
                        }

                        // minimum tab height is equal to header height
                        if (tab.HeaderHeight > panelHeight)
                        {
                            panelHeight = tab.HeaderHeight;
                        }
                    }

                    CtrlSetLeftTopAndSize(tab, panelLeft, panelTop, panelWidth, panelHeight);
                    panelTop -= panelHeight;
                }
            }

            ShowHideScrollbar(Rect.Width, Rect.Height);

            UpdateTabsLayout(Rect.Width, Rect.Height);
        }

        /// <summary>LLAccordionCtrl::arrange.</summary>
        public void Arrange()
        {
            UpdateNoTabsHelpTextVisibility();

            if (mAccordionTabs.Count == 0)
            {
                // Nothing to arrange
                return;
            }

            if (mAccordionTabs.Count == 1)
            {
                int panelTop = Rect.Height - BORDER_MARGIN; // Top coordinate of the first panel
                int panelWidth = Rect.Width - 4;

                LLAccordionCtrlTab tab = mAccordionTabs[0];

                LLRect panelRect = tab.Rect;

                int panelHeight = Rect.Height - BORDER_MARGIN * 2;
                if (tab.FitPanel)
                {
                    panelHeight = tab.Rect.Height;
                }

                CtrlSetLeftTopAndSize(tab, panelRect.Left, panelTop, panelWidth, panelHeight);

                ShowHideScrollbar(Rect.Width, Rect.Height);
                return;
            }

            if (mSingleExpansion)
            {
                ArrangeSingle();
            }
            else
            {
                ArrangeMultiple();
            }
        }

        /// <summary>LLAccordionCtrl::updateLayout: the tabs stacked from the scroll position.</summary>
        private void UpdateTabsLayout(int width, int height)
        {
            int panelTop = height - BORDER_MARGIN;
            if (mScrollbar.Visible)
            {
                panelTop += mScrollbar.DocPos;
            }

            int panelWidth = width - BORDER_MARGIN * 2;

            int scrollbarSize = UiOrDefault.Settings.UIScrollbarSize;
            if (mScrollbar.Visible)
            {
                panelWidth -= scrollbarSize;
            }

            // set sizes for first panels and dragbars
            foreach (LLAccordionCtrlTab tab in mAccordionTabs)
            {
                if (!tab.Visible)
                {
                    continue;
                }
                LLRect panelRect = tab.Rect;
                CtrlSetLeftTopAndSize(tab, panelRect.Left, panelTop, panelWidth, panelRect.Height);
                panelTop -= panelRect.Height;
            }
        }

        private void OnScrollPosChangeCallback(int pos, LLScrollbar scrollbar) => UpdateTabsLayout(Rect.Width, Rect.Height);

        /// <summary>LLAccordionCtrl::notifyParent: the size and visibility notifications.</summary>
        public override int NotifyParent(LLNotifyInfo info)
        {
            if (info.Action != null)
            {
                if (info.Action == "size_changes")
                {
                    // Multiple children can request an arrange,
                    // but only need to do it once so schedule it for later.
                    ScheduleArrange();
                    return 1;
                }
            }
            else if (info.ChildVisibilityChange.HasValue)
            {
                bool newVisibility = info.ChildVisibilityChange.Value;
                if (newVisibility)
                {
                    // there is at least one visible tab
                    mNoVisibleTabsHelpText.SetVisible(false);
                }
                else
                {
                    // it could be the latest visible tab, check all of them
                    UpdateNoTabsHelpTextVisibility();
                }
            }
            return base.NotifyParent(info);
        }

        /// <summary>LLAccordionCtrl::reset.</summary>
        public void Reset() => mScrollbar?.SetDocPos(0);

        /// <summary>LLAccordionCtrl::expandDefaultTab.</summary>
        public void ExpandDefaultTab()
        {
            if (mAccordionTabs.Count > 0)
            {
                LLAccordionCtrlTab tab = mAccordionTabs[0];

                if (!tab.DisplayChildren)
                {
                    tab.SetDisplayChildren(true);
                }

                for (int i = 1; i < mAccordionTabs.Count; ++i)
                {
                    tab = mAccordionTabs[i];

                    if (tab.DisplayChildren)
                    {
                        tab.SetDisplayChildren(false);
                    }
                }

                Arrange();
            }
        }

        /// <summary>LLAccordionCtrl::setComparator / sort.</summary>
        public void SetComparator(Comparison<LLAccordionCtrlTab> comparator) => mTabComparator = comparator;

        public void Sort()
        {
            if (mTabComparator == null)
            {
                return;
            }
            // std::sort: not stable; a stable sort keeps equal tabs in place
            var sorted = new List<LLAccordionCtrlTab>(mAccordionTabs);
            int Index(LLAccordionCtrlTab t) => mAccordionTabs.IndexOf(t);
            sorted.Sort((a, b) =>
            {
                int c = mTabComparator(a, b);
                return c != 0 ? c : Index(a).CompareTo(Index(b));
            });
            mAccordionTabs.Clear();
            mAccordionTabs.AddRange(sorted);
            Arrange();
        }

        /// <summary>LLAccordionCtrl::setFilterSubString: the help text when no tab is visible.</summary>
        public void SetFilterSubString(string filterString)
        {
            string text = string.IsNullOrEmpty(filterString) ? mNoVisibleTabsOrigString : mNoMatchedTabsOrigString;
            text = text.Replace("[SEARCH_TERM]", Uri.EscapeDataString(filterString ?? ""));
            mNoVisibleTabsHelpText.SetText(text);
        }

        /// <summary>LLAccordionCtrl::getExpandedTab.</summary>
        public LLAccordionCtrlTab GetExpandedTab()
        {
            foreach (LLAccordionCtrlTab tab in mAccordionTabs)
            {
                if (tab.IsExpanded)
                {
                    return tab;
                }
            }
            return null;
        }

        private int CalcExpandedTabHeight(int tabIndex, int availableHeight)
        {
            if (tabIndex < 0)
            {
                return availableHeight;
            }

            int collapsedTabsHeight = 0;
            int numExpanded = 0;

            foreach (LLAccordionCtrlTab tab in mAccordionTabs)
            {
                if (!tab.IsExpanded)
                {
                    collapsedTabsHeight += tab.HeaderHeight;
                }
                else
                {
                    ++numExpanded;
                }
            }

            if (numExpanded == 0)
            {
                return availableHeight;
            }

            int expandedTabHeight = availableHeight - collapsedTabsHeight - BORDER_MARGIN; // top BORDER_MARGIN is added in arrange(), here we add bottom BORDER_MARGIN
            expandedTabHeight /= numExpanded;
            return expandedTabHeight;
        }

        /// <summary>LLAccordionCtrl::collapseAllTabs.</summary>
        public void CollapseAllTabs()
        {
            if (mAccordionTabs.Count > 0)
            {
                foreach (LLAccordionCtrlTab tab in mAccordionTabs)
                {
                    if (tab.DisplayChildren)
                    {
                        tab.SetDisplayChildren(false);
                    }
                }
                Arrange();
            }
        }

        /// <summary>LLAccordionCtrl::scheduleArrange.</summary>
        public void ScheduleArrange()
        {
            if (!mArrangePending)
            {
                mArrangePending = true;
                sPendingArrange.Add(this);
            }
        }

        /// <summary>
        /// LLAccordionCtrl::updateClass, once a frame before the layout stacks' (LLViewerWindow::updateUI): the
        /// postponed arranges. Arranges scheduled while it runs wait for the next frame.
        /// </summary>
        public static void UpdateClass()
        {
            if (sPendingArrange.Count == 0)
            {
                return;
            }
            var pending = new List<LLAccordionCtrl>(sPendingArrange);
            sPendingArrange.Clear();
            foreach (LLAccordionCtrl inst in pending)
            {
                inst.mArrangePending = false;
                inst.Arrange();
            }
        }
    }

    /// <summary>LLAccordionCtrlTab ("accordion_tab").</summary>
    public class LLAccordionCtrlTab : LLUICtrl
    {
        public const string DD_BUTTON_NAME = "dd_button";
        public const string DD_TEXTBOX_NAME = "dd_textbox";
        public const string DD_HEADER_NAME = "dd_header";

        public const int HEADER_HEIGHT = 25;
        private const int HEADER_IMAGE_LEFT_OFFSET = 5;
        private const int HEADER_TEXT_LEFT_OFFSET = 30;
        private const int VERTICAL_MULTIPLE = 16;
        private const int PARENT_BORDER_MARGIN = 5;

        /// <summary>LLAccordionCtrlTab::LLAccordionCtrlTabHeader.</summary>
        public sealed class LLAccordionCtrlTabHeader : LLUICtrl
        {
            public LLTextBox HeaderTextbox { get; private set; }
            /// <summary>LLAccordionCtrlTabHeader::setSelected (drawn with the focused image).</summary>
            public bool IsSelected { get; set; }
            /// <summary>The header's tool tip: its title when the title doesn't fit (reshape).</summary>
            public string ToolTip { get; private set; } = "";

            protected internal override void Construct()
            {
                var tp = new LLUIParams("text")
                {
                    Name = DD_TEXTBOX_NAME,
                    FollowsFlags = Follows.None,
                };
                tp.Set("value", PS("title"));
                tp.Set("text_color", PS("header_text_color"));
                tp.Set("font", PS("font", "SansSerif"));
                tp.Set("font_shadow", "none");
                tp.Set("use_ellipses", true);
                tp.Set("bg_visible", false);
                tp.Set("mouse_opaque", false);
                tp.Set("parse_urls", false);
                HeaderTextbox = LLUIFactory.Create<LLTextBox>(tp, Ui);
                AddChild(HeaderTextbox);
            }

            /// <summary>LLAccordionCtrlTabHeader::reshape: the title box centred vertically (the header's own rect
            /// is the tab's setRect).</summary>
            public override void Reshape(int width, int height, bool calledFromParent = true)
            {
                int headerHeight = HeaderTextbox.TextPixelHeight;
                LLRect oldHeaderRect = HeaderTextbox.Rect;

                var textboxRect = new LLRect(HEADER_TEXT_LEFT_OFFSET, (height + headerHeight) / 2, width, (height - headerHeight) / 2);
                if (oldHeaderRect.Height != textboxRect.Height
                    || oldHeaderRect.Left != textboxRect.Left
                    || oldHeaderRect.Top != textboxRect.Top
                    || oldHeaderRect.Width > textboxRect.Width // reducing header's width
                    || (oldHeaderRect.Width < textboxRect.Width && oldHeaderRect.Width < HeaderTextbox.TextPixelWidth))
                {
                    // Expensive text reflow
                    // Update if position or height changes
                    // Update if width reduces
                    // But do not update if text already fits and width increases (arguably LLTextBox::reshape should be smarter, not Accordion)
                    HeaderTextbox.Reshape(textboxRect.Width, textboxRect.Height);
                    HeaderTextbox.SetRect(textboxRect);
                }

                ToolTip = HeaderTextbox.TextPixelWidth > HeaderTextbox.Rect.Width ? HeaderTextbox.Text : "";
            }

            /// <summary>The arrow's place (LLAccordionCtrlTabHeader::draw): HEADER_IMAGE_LEFT_OFFSET, centred.</summary>
            public int ArrowLeft => HEADER_IMAGE_LEFT_OFFSET;
        }

        private bool mDisplayChildren = true;
        private bool mCollapsible = true;
        private bool mHeaderVisible = true;
        private bool mCanOpenClose = true;
        private bool mFitPanel = true;
        private bool mSelectionEnabled;
        private int mExpandedHeight;
        private int mPaddingLeft = 2, mPaddingRight = 2, mPaddingTop = 2, mPaddingBottom = 2;
        private LLAccordionCtrlTabHeader mHeader;
        private LLView mContainerPanel;
        private LLScrollbar mScrollbar;
        private bool mStoredOpenCloseState;
        private bool mWasStateStored;
        private bool mSkipChangesOnNotifyParent;

        /// <summary>LLAccordionCtrlTab's commit signal (setDropDownStateChangedCallback): the tab and whether it is
        /// now open.</summary>
        public event Action<LLAccordionCtrlTab, bool> DropDownStateChanged;

        public LLAccordionCtrlTabHeader Header => mHeader;
        public LLScrollbar Scrollbar => mScrollbar;
        public bool DisplayChildren => mDisplayChildren;
        public bool IsExpanded => mDisplayChildren;
        public bool Collapsible => mCollapsible;
        public bool HeaderVisible => mHeaderVisible;
        public bool FitPanel => mFitPanel;
        public bool SelectionEnabled => mSelectionEnabled;
        public int ExpandedHeight => mExpandedHeight;
        public int PaddingLeft => mPaddingLeft;
        public int PaddingRight => mPaddingRight;
        public int PaddingTop => mPaddingTop;
        public int PaddingBottom => mPaddingBottom;
        /// <summary>LLAccordionCtrlTab::getAccordionView.</summary>
        public LLView AccordionView => mContainerPanel;
        public int HeaderHeight => mHeaderVisible ? HEADER_HEIGHT : 0;
        public string Title => mHeader?.HeaderTextbox?.Text ?? "";

        /// <summary>LLAccordionCtrlTab::canOpenClose.</summary>
        public bool CanOpenClose
        {
            get => mCanOpenClose;
            set => mCanOpenClose = value;
        }

        public bool SkipChangesOnNotifyParent
        {
            get => mSkipChangesOnNotifyParent;
            set => mSkipChangesOnNotifyParent = value;
        }

        /// <summary>LLAccordionCtrlTab::LLAccordionCtrlTab: the header, then reshape(100, 200).</summary>
        protected internal override void Construct()
        {
            mDisplayChildren = PB("expanded", true);
            mCollapsible = PB("collapsible", true);
            mExpandedHeight = 0;
            mHeaderVisible = PB("header_visible", true);
            mPaddingLeft = P("padding_left", 2);
            mPaddingRight = P("padding_right", 2);
            mPaddingTop = P("padding_top", 2);
            mPaddingBottom = P("padding_bottom", 2);
            mCanOpenClose = true;
            mFitPanel = PB("fit_panel", true);
            mSelectionEnabled = PB("selection_enabled");
            mContainerPanel = null;
            mScrollbar = null;

            mStoredOpenCloseState = false;
            mWasStateStored = false;
            mSkipChangesOnNotifyParent = false;

            // LLAccordionCtrlTabHeader::Params: the accordion_tab template's values, the title
            var hp = new LLUIParams("accordion_tab") { Name = DD_HEADER_NAME };
            hp.Set("title", PS("title"));
            mHeader = LLUIFactory.Create<LLAccordionCtrlTabHeader>(hp, Ui);
            AddChild(mHeader);

            Reshape(100, 200, false);
        }

        /// <summary>LLAccordionCtrlTab::setDisplayChildren.</summary>
        public void SetDisplayChildren(bool display)
        {
            mDisplayChildren = display;
            LLRect rect = Rect;

            rect.Bottom = rect.Top - (mDisplayChildren ? mExpandedHeight : HEADER_HEIGHT);
            SetRect(rect);

            mContainerPanel?.SetVisible(mDisplayChildren);

            if (mDisplayChildren)
            {
                AdjustContainerPanel();
            }
            else
            {
                mScrollbar?.SetVisible(false);
            }
        }

        /// <summary>LLAccordionCtrlTab::reshape: the header and the content view (its own rect is its parent's to
        /// set).</summary>
        public override void Reshape(int width, int height, bool calledFromParent = true)
        {
            LLRect headerRect = LLRect.FromLeftTop(0, height, width, HEADER_HEIGHT);
            if (mHeader.Rect != headerRect)
            {
                mHeader.SetRect(headerRect);
                mHeader.Reshape(headerRect.Width, headerRect.Height);
            }

            if (!mDisplayChildren)
            {
                return;
            }

            LLRect childRect = LLRect.FromLeftTop(
                mPaddingLeft,
                height - HeaderHeight - mPaddingTop,
                width - mPaddingLeft - mPaddingRight,
                height - HeaderHeight - mPaddingTop - mPaddingBottom);

            AdjustContainerPanel(childRect);
        }

        /// <summary>LLAccordionCtrlTab::changeOpenClose (a header click: is_open is the current state).</summary>
        public void ChangeOpenClose(bool isOpen)
        {
            if (isOpen)
            {
                mExpandedHeight = Rect.Height;
            }

            SetDisplayChildren(!isOpen);
            Reshape(Rect.Width, Rect.Height, false);
            DropDownStateChanged?.Invoke(this, mDisplayChildren);
        }

        /// <summary>The user clicked the header (LLAccordionCtrlTab::handleMouseDown's header part).</summary>
        public bool ClickHeader()
        {
            if (mCollapsible && mHeaderVisible && mCanOpenClose)
            {
                ChangeOpenClose(mDisplayChildren);
                // Reset stored state
                mWasStateStored = false;
                return true;
            }
            return false;
        }

        /// <summary>LLView::setVisible with LLAccordionCtrlTab::onVisibilityChange (the accordion's help text).</summary>
        public override void SetVisible(bool visible)
        {
            bool changed = visible != Visible;
            base.SetVisible(visible);
            if (changed && (Parent == null || Parent.IsInVisibleChain()))
            {
                NotifyParent(new LLNotifyInfo { ChildVisibilityChange = visible });
            }
        }

        /// <summary>LLAccordionCtrlTab::addChild: a content view sizes the tab to it.</summary>
        public override void AddChild(LLView child)
        {
            if (child.Name != DD_HEADER_NAME)
            {
                Reshape(child.Rect.Width, child.Rect.Height + HEADER_HEIGHT);
                mExpandedHeight = Rect.Height;
            }

            base.AddChild(child);

            if (child.Name != DD_HEADER_NAME)
            {
                if (!mCollapsible)
                {
                    SetDisplayChildren(true);
                }
                else
                {
                    SetDisplayChildren(mDisplayChildren);
                }
            }

            mContainerPanel ??= FindContainerView();
        }

        /// <summary>LLAccordionCtrlTab::setAccordionView.</summary>
        public void SetAccordionView(LLView panel) => AddChild(panel);

        /// <summary>LLAccordionCtrlTab::setTitle (the highlight is the renderer's).</summary>
        public void SetTitle(string title)
        {
            mHeader?.HeaderTextbox?.SetText(title);
        }

        /// <summary>LLAccordionCtrlTab::setSelected.</summary>
        public void SetSelected(bool isSelected)
        {
            if (mHeader != null)
            {
                mHeader.IsSelected = isSelected;
                mHeader.Touch();
            }
        }

        private LLView FindContainerView()
        {
            foreach (LLView child in Children)
            {
                if (child.Name != DD_HEADER_NAME && child.Visible)
                {
                    return child;
                }
            }
            return null;
        }

        /// <summary>LLAccordionCtrlTab::setHeaderVisible.</summary>
        public void SetHeaderVisible(bool value)
        {
            if (mHeaderVisible == value)
            {
                return;
            }

            mHeaderVisible = value;

            mHeader?.SetVisible(value);

            Reshape(Rect.Width, Rect.Height, false);
        }

        /// <summary>LLAccordionCtrlTab::postBuild: the content view, and its scroll bar when fit_panel is off.</summary>
        protected internal override void OnPostBuild()
        {
            mHeader?.SetVisible(mHeaderVisible);

            int scrollbarSize = UiOrDefault.Settings.UIScrollbarSize;

            LLRect scrollRect = default;
            scrollRect.SetOriginAndSize(Rect.Width - scrollbarSize, 1, scrollbarSize, Rect.Height - 1);

            mContainerPanel = FindContainerView();

            if (!mFitPanel)
            {
                var sb = new LLUIParams("scroll_bar")
                {
                    Name = "scrollable vertical",
                    Rect = scrollRect,
                    FollowsFlags = Follows.Right | Follows.Top | Follows.Bottom,
                };
                sb.Set("orientation", "vertical").Set("doc_size", Rect.Height).Set("doc_pos", 0)
                  .Set("page_size", Rect.Height).Set("step_size", VERTICAL_MULTIPLE);
                mScrollbar = LLUIFactory.Create<LLScrollbar>(sb, Ui);
                mScrollbar.ChangeCallback = OnScrollPosChangeCallback;
                // LLView::addChild (not the tab's)
                base.AddChild(mScrollbar);
                mScrollbar.Follows = Follows.Right | Follows.Top | Follows.Bottom;

                mScrollbar.SetVisible(false);
            }

            mContainerPanel?.SetVisible(mDisplayChildren);
        }

        /// <summary>LLAccordionCtrlTab::notifyChildren's "store_state" / "restore_state".</summary>
        public void StoreOpenCloseState()
        {
            if (mWasStateStored)
            {
                return;
            }
            mStoredOpenCloseState = mDisplayChildren;
            mWasStateStored = true;
        }

        public void RestoreOpenCloseState()
        {
            if (!mWasStateStored)
            {
                return;
            }
            if (mDisplayChildren != mStoredOpenCloseState)
            {
                ChangeOpenClose(mDisplayChildren);
            }
            mWasStateStored = false;
        }

        /// <summary>LLAccordionCtrlTab::notifyParent: a content view's size change.</summary>
        public override int NotifyParent(LLNotifyInfo info)
        {
            if (info.Action == "size_changes")
            {
                int height = info.Height;
                height = Math.Max(height, 10) + HEADER_HEIGHT + mPaddingTop + mPaddingBottom;

                mExpandedHeight = height;

                if (IsExpanded && !mSkipChangesOnNotifyParent)
                {
                    LLRect panelRect = Rect;
                    panelRect.SetLeftTopAndSize(panelRect.Left, panelRect.Top, panelRect.Width, height);
                    Reshape(Rect.Width, height);
                    SetRect(panelRect);
                }

                // LLAccordionCtrl should rearrange accordion tab if one of accordions changed its size
                Parent?.NotifyParent(info); // A parent may not be set if tabs are added dynamically.
                return 1;
            }

            return base.NotifyParent(info);
        }

        private void AdjustContainerPanel()
        {
            int width = Rect.Width;
            int height = Rect.Height;

            LLRect childRect = LLRect.FromLeftTop(
                mPaddingLeft,
                height - HeaderHeight - mPaddingTop,
                width - mPaddingLeft - mPaddingRight,
                height - HeaderHeight - mPaddingTop - mPaddingBottom);

            AdjustContainerPanel(childRect);
        }

        private void AdjustContainerPanel(LLRect childRect)
        {
            if (mContainerPanel == null)
            {
                return;
            }

            if (!mFitPanel)
            {
                ShowHideScrollbar(childRect);
                UpdateContainerLayout(childRect);
            }
            else if (mContainerPanel.Rect != childRect)
            {
                mContainerPanel.Reshape(childRect.Width, childRect.Height);
                mContainerPanel.SetRect(childRect);
            }
        }

        private int ChildViewHeight => mContainerPanel?.Rect.Height ?? 0;

        private void ShowHideScrollbar(LLRect childRect)
        {
            if (ChildViewHeight > childRect.Height)
            {
                ShowScrollbar(childRect);
            }
            else
            {
                HideScrollbar(childRect);
            }
        }

        private void ShowScrollbar(LLRect childRect)
        {
            if (mContainerPanel == null || mScrollbar == null)
            {
                return;
            }
            bool wasVisible = mScrollbar.Visible;
            mScrollbar.SetVisible(true);

            int scrollbarSize = UiOrDefault.Settings.UIScrollbarSize;

            CtrlSetLeftTopAndSize(mScrollbar,
                childRect.Width - scrollbarSize,
                childRect.Height - PARENT_BORDER_MARGIN,
                scrollbarSize,
                childRect.Height - PARENT_BORDER_MARGIN * 2);

            LLRect origRect = mContainerPanel.Rect;

            mScrollbar.SetPageSize(childRect.Height);
            mScrollbar.SetDocParams(origRect.Height, mScrollbar.DocPos);

            if (wasVisible)
            {
                int scrollPos = Math.Min(mScrollbar.DocPos, origRect.Height - childRect.Height - 1);
                mScrollbar.SetDocPos(scrollPos);
            }
            else // Shrink child panel
            {
                UpdateContainerLayout(childRect);
            }
        }

        private void HideScrollbar(LLRect childRect)
        {
            if (mContainerPanel == null || mScrollbar == null)
            {
                return;
            }

            if (!mScrollbar.Visible)
            {
                return;
            }

            mScrollbar.SetVisible(false);
            mScrollbar.SetDocPos(0);

            //shrink child panel
            UpdateContainerLayout(childRect);
        }

        private void OnScrollPosChangeCallback(int pos, LLScrollbar scrollbar)
        {
            int width = Rect.Width;
            int height = Rect.Height;

            LLRect childRect = LLRect.FromLeftTop(
                mPaddingLeft,
                height - HeaderHeight - mPaddingTop,
                width - mPaddingLeft - mPaddingRight,
                height - HeaderHeight - mPaddingTop - mPaddingBottom);

            UpdateContainerLayout(childRect);
        }

        /// <summary>LLAccordionCtrlTab::draw's layout: without fit_panel only the header, the scroll bar and the
        /// content view are drawn.</summary>
        protected internal override void DrawLayout()
        {
            if (mFitPanel)
            {
                base.DrawLayout();
            }
            else
            {
                DrawChild(mHeader);
                DrawChild(mScrollbar);
                DrawChild(mContainerPanel);
            }
        }

        /// <summary>LLAccordionCtrlTab::updateLayout: the content view at the scroll position.</summary>
        private void UpdateContainerLayout(LLRect childRect)
        {
            LLView child = AccordionView;
            if (mContainerPanel == null)
            {
                return;
            }

            int panelTop = childRect.Height;
            int panelWidth = childRect.Width;

            int scrollbarSize = UiOrDefault.Settings.UIScrollbarSize;
            if (mScrollbar != null && mScrollbar.Visible)
            {
                panelTop += mScrollbar.DocPos;
                panelWidth -= scrollbarSize;
            }

            // Set sizes for first panels and dragbars
            LLRect panelRect = child.Rect;
            CtrlSetLeftTopAndSize(mContainerPanel, childRect.Left, panelTop, panelWidth, panelRect.Height);
        }

        private static void CtrlSetLeftTopAndSize(LLView panel, int left, int top, int width, int height)
        {
            if (panel == null)
            {
                return;
            }
            LLRect panelRect = panel.Rect;
            panelRect.SetLeftTopAndSize(left, top, width, height);
            panel.Reshape(width, height, true);
            panel.SetRect(panelRect);
        }
    }
}
