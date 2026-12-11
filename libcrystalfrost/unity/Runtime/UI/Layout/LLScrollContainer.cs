// Part of libcrystalfrost; licensed under the GNU Lesser General Public License, version 2.1.
// Port of the geometry of llui's llscrollbar.cpp (LLScrollbar: its line buttons and its thumb) and
// llscrollcontainer.cpp (LLScrollContainer: border, scroll bars, the scrolled view's position). The renderer draws
// them, sends the user's scrolling (thumb drags, wheel, line / page buttons) to these, and reads the results.

using System;
using CrystalFrost.Runtime.UI.Xui;

namespace CrystalFrost.Runtime.UI.Layout
{
    /// <summary>LLScrollbar.</summary>
    public sealed class LLScrollbar : LLUICtrl
    {
        private const int THUMB_MIN_LENGTH = 16;

        private int mDocSize;
        private int mDocPos;
        private int mPageSize;
        private int mStepSize = 1;
        private int mThickness;
        private LLRect mThumbRect;
        private LLRect mOrigRect;
        private int mDragStartX, mDragStartY, mLastDelta;
        private bool mDocChanged;

        public bool Vertical { get; private set; }
        public LLButton LineUpButton { get; private set; }
        public LLButton LineDownButton { get; private set; }

        /// <summary>LLScrollbar's change callback (the new document position).</summary>
        public Action<int, LLScrollbar> ChangeCallback;

        public int DocSize => mDocSize;
        public int DocPos => mDocPos;
        public int PageSize => mPageSize;
        public int StepSize => mStepSize;
        public int Thickness => mThickness;
        /// <summary>The thumb's rectangle (scroll bar local; LLScrollbar::updateThumbRect).</summary>
        public LLRect ThumbRect => mThumbRect;
        public int DocPosMax => Math.Max(0, mDocSize - mPageSize);
        public bool IsAtBeginning => mDocPos == 0;
        public bool IsAtEnd => mDocPos == DocPosMax;

        protected internal override void Construct()
        {
            Vertical = PS("orientation", "horizontal") == "vertical";
            mDocSize = P("doc_size");
            mDocPos = P("doc_pos");
            mPageSize = P("page_size");
            mStepSize = P("step_size", 1);
            mThickness = Provided("thickness") ? P("thickness") : UiOrDefault.Settings.UIScrollbarSize;

            UpdateThumbRect();

            // Page up and page down buttons
            LLRect lineUpRect;
            LLRect lineDownRect;
            if (Vertical)
            {
                lineUpRect = LLRect.FromLeftTop(0, Rect.Height, mThickness, mThickness);
                lineDownRect = LLRect.FromLeftBottom(0, 0, mThickness, mThickness);
            }
            else // HORIZONTAL
            {
                lineUpRect = LLRect.FromLeftBottom(0, 0, mThickness, mThickness);
                lineDownRect = LLRect.FromLeftBottom(Rect.Width - mThickness, 0, mThickness, mThickness);
            }

            var up = new LLUIParams("button")
            {
                Name = "Line Up",
                Rect = lineUpRect,
                FollowsFlags = Vertical ? (Follows.Right | Follows.Top) : (Follows.Left | Follows.Bottom),
            };
            up.Set("tab_stop", false);
            up.From(Node, Vertical ? "up_button." : "left_button.");
            LineUpButton = LLUIFactory.Create<LLButton>(up, Ui);
            AddChild(LineUpButton);

            var down = new LLUIParams("button")
            {
                Name = "Line Down",
                Rect = lineDownRect,
                FollowsFlags = Follows.Right | Follows.Bottom,
            };
            down.Set("tab_stop", false);
            down.From(Node, Vertical ? "down_button." : "right_button.");
            LineDownButton = LLUIFactory.Create<LLButton>(down, Ui);
            AddChild(LineDownButton);
        }

        /// <summary>LLScrollbar::setDocParams.</summary>
        public void SetDocParams(int size, int pos)
        {
            mDocSize = size;
            SetDocPos(pos);
            mDocChanged = true;
            UpdateThumbRect();
        }

        /// <summary>LLScrollbar::setDocPos: true if the position changed.</summary>
        public bool SetDocPos(int pos, bool updateThumb = true)
        {
            pos = LLMath.Clamp(pos, 0, DocPosMax);
            if (pos != mDocPos)
            {
                mDocPos = pos;
                mDocChanged = true;
                ChangeCallback?.Invoke(mDocPos, this);
                if (updateThumb)
                {
                    UpdateThumbRect();
                }
                Touch();
                return true;
            }
            return false;
        }

        public void SetDocSize(int size)
        {
            if (size != mDocSize)
            {
                mDocSize = size;
                SetDocPos(mDocPos);
                mDocChanged = true;
                UpdateThumbRect();
            }
        }

        public void SetPageSize(int pageSize)
        {
            if (pageSize != mPageSize)
            {
                mPageSize = pageSize;
                SetDocPos(mDocPos);
                mDocChanged = true;
                UpdateThumbRect();
            }
        }

        public void SetThickness(int thickness)
        {
            mThickness = thickness < 0 ? UiOrDefault.Settings.UIScrollbarSize : thickness;
        }

        /// <summary>LLScrollbar::updateThumbRect.</summary>
        public void UpdateThumbRect()
        {
            int windowLength = !Vertical ? Rect.Width : Rect.Height;
            int thumbBgLength = Math.Max(0, windowLength - 2 * mThickness);
            int visibleLines = Math.Min(mDocSize, mPageSize);
            int thumbLength = mDocSize != 0
                ? Math.Min(Math.Max(visibleLines * thumbBgLength / mDocSize, THUMB_MIN_LENGTH), thumbBgLength)
                : thumbBgLength;
            int variableLines = mDocSize - visibleLines;

            if (Vertical)
            {
                int thumbStartMax = thumbBgLength + mThickness;
                int thumbStartMin = mThickness + THUMB_MIN_LENGTH;
                int thumbStart = variableLines != 0
                    ? Math.Min(Math.Max(thumbStartMax - (mDocPos * (thumbBgLength - thumbLength)) / variableLines, thumbStartMin), thumbStartMax)
                    : thumbStartMax;
                mThumbRect = new LLRect(0, thumbStart, mThickness, thumbStart - thumbLength);
            }
            else
            {
                // Horizontal
                int thumbStartMax = thumbBgLength + mThickness - thumbLength;
                int thumbStartMin = mThickness;
                int thumbStart = variableLines != 0
                    ? Math.Min(Math.Max(thumbStartMin + (mDocPos * (thumbBgLength - thumbLength)) / variableLines, thumbStartMin), thumbStartMax)
                    : thumbStartMin;
                mThumbRect = new LLRect(thumbStart, mThickness, thumbStart + thumbLength, 0);
            }
        }

        /// <summary>LLScrollbar::reshape: the line buttons and the thumb.</summary>
        public override void Reshape(int width, int height, bool calledFromParent = true)
        {
            if (width == Rect.Width && height == Rect.Height)
            {
                return;
            }
            base.Reshape(width, height, calledFromParent);
            if (LineUpButton == null)
            {
                return;
            }
            if (Vertical)
            {
                LineUpButton.Reshape(LineUpButton.Rect.Width, Math.Min(Rect.Height / 2, mThickness));
                LineDownButton.Reshape(LineDownButton.Rect.Width, Math.Min(Rect.Height / 2, mThickness));
                LineUpButton.SetOrigin(0, Rect.Height - LineUpButton.Rect.Height);
                LineDownButton.SetOrigin(0, 0);
            }
            else
            {
                LineUpButton.Reshape(Math.Min(Rect.Width / 2, mThickness), LineUpButton.Rect.Height);
                LineDownButton.Reshape(Math.Min(Rect.Width / 2, mThickness), LineDownButton.Rect.Height);
                LineUpButton.SetOrigin(0, 0);
                LineDownButton.SetOrigin(Rect.Width - LineDownButton.Rect.Width, 0);
            }
            UpdateThumbRect();
        }

        // ---- the user's input (LLScrollbar::handleMouseDown / handleHover / handleScrollWheel, the buttons) ----

        /// <summary>LLScrollbar::changeLine.</summary>
        public bool ChangeLine(int delta, bool updateThumb = true) => SetDocPos(mDocPos + delta, updateThumb);

        public void LineUp() => ChangeLine(-mStepSize);
        public void LineDown() => ChangeLine(mStepSize);

        public void PageUp(int overlap)
        {
            if (mDocSize > mPageSize)
            {
                ChangeLine(-(mPageSize - overlap));
            }
        }

        public void PageDown(int overlap)
        {
            if (mDocSize > mPageSize)
            {
                ChangeLine(mPageSize - overlap);
            }
        }

        /// <summary>LLScrollbar::handleScrollWheel.</summary>
        public bool ScrollWheel(int clicks) => ChangeLine(clicks * mStepSize);

        /// <summary>LLScrollbar::handleMouseDown away from the buttons (scroll bar local): starts a thumb drag (true)
        /// or pages up / down.</summary>
        public bool MouseDown(int x, int y)
        {
            if (mThumbRect.PointInRect(x, y))
            {
                mDragStartX = x;
                mDragStartY = y;
                mOrigRect = mThumbRect;
                mLastDelta = 0;
                return true;
            }
            if ((Vertical && mThumbRect.Top < y) || (!Vertical && x < mThumbRect.Left))
            {
                PageUp(0);
            }
            else if ((Vertical && y < mThumbRect.Bottom) || (!Vertical && mThumbRect.Right < x))
            {
                PageDown(0);
            }
            return false;
        }

        /// <summary>LLScrollbar::handleHover while dragging the thumb (scroll bar local).</summary>
        public void DragThumb(int x, int y)
        {
            int height = Rect.Height;
            int width = Rect.Width;
            if (Vertical)
            {
                int deltaPixels = y - mDragStartY;
                if (mOrigRect.Bottom + deltaPixels < mThickness)
                {
                    deltaPixels = mThickness - mOrigRect.Bottom - 1;
                }
                else if (mOrigRect.Top + deltaPixels > height - mThickness)
                {
                    deltaPixels = height - mThickness - mOrigRect.Top + 1;
                }
                mThumbRect.Top = mOrigRect.Top + deltaPixels;
                mThumbRect.Bottom = mOrigRect.Bottom + deltaPixels;
                int thumbLength = mThumbRect.Height;
                int thumbTrackLength = height - 2 * mThickness;
                if (deltaPixels != mLastDelta || mDocChanged)
                {
                    // Note: delta_pixels increases as you go up.  mDocPos increases down (line 0 is at the top of the page).
                    int usableTrackLength = thumbTrackLength - thumbLength;
                    if (0 < usableTrackLength)
                    {
                        int variableLines = DocPosMax;
                        int pos = mThumbRect.Top;
                        float ratio = (float)(pos - mThickness - thumbLength) / usableTrackLength;
                        int newPos = LLMath.Clamp((int)(variableLines - ratio * variableLines + 0.5f), 0, variableLines);
                        ChangeLine(newPos - mDocPos, false);
                    }
                }
                mLastDelta = deltaPixels;
            }
            else
            {
                int deltaPixels = x - mDragStartX;
                if (mOrigRect.Left + deltaPixels < mThickness)
                {
                    deltaPixels = mThickness - mOrigRect.Left - 1;
                }
                else if (mOrigRect.Right + deltaPixels > width - mThickness)
                {
                    deltaPixels = width - mThickness - mOrigRect.Right + 1;
                }
                mThumbRect.Left = mOrigRect.Left + deltaPixels;
                mThumbRect.Right = mOrigRect.Right + deltaPixels;
                int thumbLength = mThumbRect.Width;
                int thumbTrackLength = width - 2 * mThickness;
                if (deltaPixels != mLastDelta || mDocChanged)
                {
                    int usableTrackLength = thumbTrackLength - thumbLength;
                    if (0 < usableTrackLength)
                    {
                        int variableLines = DocPosMax;
                        int pos = mThumbRect.Left;
                        float ratio = (float)(pos - mThickness) / usableTrackLength;
                        int newPos = LLMath.Clamp((int)(ratio * variableLines + 0.5f), 0, variableLines);
                        ChangeLine(newPos - mDocPos, false);
                    }
                }
                mLastDelta = deltaPixels;
            }
            mDocChanged = false;
            Touch();
        }

        /// <summary>The thumb drag ended (LLScrollbar::handleMouseUp): the thumb snaps to the position.</summary>
        public void EndDrag() => UpdateThumbRect();
    }

    /// <summary>LLScrollContainer.</summary>
    public class LLScrollContainer : LLUICtrl
    {
        private const int VERTICAL_MULTIPLE = 16;

        protected LLScrollbar mVertical;
        protected LLScrollbar mHorizontal;
        protected LLViewBorder mBorder;
        private LLView mScrolledView;
        private LLRect mInnerRect;
        private bool mHideScrollbar;
        private bool mReserveScrollCorner;
        private bool mKeepScrollPos;
        private int mSize = -1;
        private int mStoredDocPosV, mStoredDocPosH;

        public LLScrollbar VerticalScrollbar => mVertical;
        public LLScrollbar HorizontalScrollbar => mHorizontal;
        public LLViewBorder Border => mBorder;
        /// <summary>The scrolled view (the first child added after construction).</summary>
        public LLView ScrolledView => mScrolledView;
        public LLRect InnerRect => mInnerRect;
        public bool IsAtTop => mVertical.IsAtBeginning;
        public bool IsAtBottom => mVertical.IsAtEnd;

        private int ScrollbarSize => mSize == -1 ? UiOrDefault.Settings.UIScrollbarSize : mSize;

        protected internal override void Construct()
        {
            mHideScrollbar = PB("hide_scrollbar");
            mReserveScrollCorner = PB("reserve_scroll_corner");
            mKeepScrollPos = PB("keep_scroll_pos");
            mSize = P("size", -1);
            int scrollbarSize = ScrollbarSize;

            var borderRect = new LLRect(0, Rect.Height, Rect.Width, 0);
            var bp = new LLUIParams("view_border")
            {
                Name = "scroll border",
                Rect = borderRect,
                Visible = PB("border_visible"),
            };
            bp.Set("bevel_style", "in");
            mBorder = LLUIFactory.Create<LLViewBorder>(bp, Ui);
            base.AddChild(mBorder);

            mInnerRect = LocalRect;
            mInnerRect.Stretch(-GetBorderWidth());

            LLRect verticalScrollRect = mInnerRect;
            verticalScrollRect.Left = verticalScrollRect.Right - scrollbarSize;
            var sb = new LLUIParams("scroll_bar")
            {
                Name = "scrollable vertical",
                Rect = verticalScrollRect,
                FollowsFlags = Follows.Right | Follows.Top | Follows.Bottom,
                Visible = false,
            };
            sb.Set("orientation", "vertical").Set("doc_size", mInnerRect.Height).Set("doc_pos", 0)
              .Set("page_size", mInnerRect.Height).Set("step_size", VERTICAL_MULTIPLE);
            mVertical = LLUIFactory.Create<LLScrollbar>(sb, Ui);
            base.AddChild(mVertical);

            var horizontalScrollRect = new LLRect(0, scrollbarSize, mInnerRect.Width, 0);
            var sh = new LLUIParams("scroll_bar")
            {
                Name = "scrollable horizontal",
                Rect = horizontalScrollRect,
                FollowsFlags = Follows.Left | Follows.Right | Follows.Bottom,
                Visible = false,
            };
            sh.Set("orientation", "horizontal").Set("doc_size", mInnerRect.Width).Set("doc_pos", 0)
              .Set("page_size", mInnerRect.Width).Set("step_size", VERTICAL_MULTIPLE);
            mHorizontal = LLUIFactory.Create<LLScrollbar>(sh, Ui);
            base.AddChild(mHorizontal);
        }

        /// <summary>LLScrollContainer::addChild: the first view added is the scrolled one; the bars stay on top.</summary>
        public override void AddChild(LLView view)
        {
            if (mVertical == null)
            {
                // still constructing
                base.AddChild(view);
                return;
            }
            if (mScrolledView == null)
            {
                // Use the first panel or container as the scrollable view (bit of a hack)
                mScrolledView = view;
            }
            base.AddChild(view);
            //bring the scrollbars to the front
            SendChildToFront(mHorizontal);
            SendChildToFront(mVertical);
        }

        public int GetBorderWidth() => mBorder != null && mBorder.Visible ? mBorder.BorderWidth : 0;

        public void SetBorderVisible(bool visible)
        {
            mBorder.SetVisible(visible);
            mInnerRect = LocalRect;
            mInnerRect.Stretch(-GetBorderWidth());
        }

        public LLRect GetScrolledViewRect() => mScrolledView != null ? mScrolledView.Rect : LLRect.Null;

        // internal scrollbar handlers
        private void ScrollHorizontal(int newPos)
        {
            if (mScrolledView != null)
            {
                LLRect docRect = mScrolledView.Rect;
                int oldPos = -(docRect.Left - mInnerRect.Left);
                mScrolledView.Translate(-(newPos - oldPos), 0);
            }
        }

        private void ScrollVertical(int newPos)
        {
            if (mScrolledView != null)
            {
                LLRect docRect = mScrolledView.Rect;
                int oldPos = docRect.Top - mInnerRect.Top;
                mScrolledView.Translate(0, newPos - oldPos);
            }
        }

        /// <summary>LLScrollContainer::reshape.</summary>
        public override void Reshape(int width, int height, bool calledFromParent = true)
        {
            base.Reshape(width, height, calledFromParent);
            if (mVertical == null)
            {
                return;
            }

            mInnerRect = LocalRect;
            mInnerRect.Stretch(-GetBorderWidth());

            if (mScrolledView != null)
            {
                LLRect scrolledRect = mScrolledView.Rect;
                CalcVisibleSize(out int visibleWidth, out int visibleHeight, out _, out _);

                mVertical.SetDocSize(scrolledRect.Height);
                mVertical.SetPageSize(visibleHeight);

                mHorizontal.SetDocSize(scrolledRect.Width);
                mHorizontal.SetPageSize(visibleWidth);
                UpdateScroll();
            }
        }

        /// <summary>LLScrollContainer::calcVisibleSize.</summary>
        public void CalcVisibleSize(out int visibleWidth, out int visibleHeight, out bool showHScrollbar, out bool showVScrollbar)
        {
            LLRect docRect = GetScrolledViewRect();
            int scrollbarSize = ScrollbarSize;
            int docWidth = docRect.Width;
            int docHeight = docRect.Height;

            int borderWidth = GetBorderWidth();
            visibleWidth = Rect.Width - 2 * borderWidth;
            visibleHeight = Rect.Height - 2 * borderWidth;

            showVScrollbar = false;
            showHScrollbar = false;

            if (!mHideScrollbar)
            {
                // Note: 1 pixel change can happen on final animation and should not trigger
                // the display of sliders.
                if ((docHeight - visibleHeight) > 1)
                {
                    showVScrollbar = true;
                    visibleWidth -= scrollbarSize;
                }
                if ((docWidth - visibleWidth) > 1)
                {
                    showHScrollbar = true;
                    visibleHeight -= scrollbarSize;
                    // Note: Do *not* recompute *show_v_scrollbar here because with
                    // The view inside the scroll container should not be extended
                    // to container's full height to ensure the correct computation
                    // of *show_v_scrollbar after subtracting horizontal scrollbar_size.
                    if (!showVScrollbar && ((docHeight - visibleHeight) > 1))
                    {
                        showVScrollbar = true;
                        visibleWidth -= scrollbarSize;
                    }
                }
            }
        }

        /// <summary>LLScrollContainer::draw's layout: updateScroll, the scrolled view, then the other children.</summary>
        protected internal override void DrawLayout()
        {
            if (!Rect.IsValid)
            {
                return;
            }
            if (mScrolledView != null)
            {
                UpdateScroll();
                DrawChild(mScrolledView);
            }
            for (int i = 0; i < Children.Count; i++)
            {
                LLView viewp = Children[i];
                if (viewp != mScrolledView && viewp.Visible)
                {
                    DrawChild(viewp);
                }
            }
        }

        /// <summary>LLScrollContainer::updateScroll: the bars' visibility and size, the scrolled view's position.</summary>
        public void UpdateScroll()
        {
            if (!Visible || mScrolledView == null)
            {
                return;
            }
            int scrollbarSize = ScrollbarSize;

            LLRect docRect = mScrolledView.Rect;
            int docWidth = docRect.Width;
            int docHeight = docRect.Height;
            CalcVisibleSize(out int visibleWidth, out int visibleHeight, out bool showHScrollbar, out bool showVScrollbar);

            int borderWidth = GetBorderWidth();
            if (mKeepScrollPos)
            {
                if (showVScrollbar && mVertical.Visible)
                {
                    mStoredDocPosV = mVertical.DocPos;
                }
                if (showHScrollbar && mHorizontal.Visible)
                {
                    mStoredDocPosH = mHorizontal.DocPos;
                }
            }

            if (showVScrollbar)
            {
                if (docRect.Top < Rect.Height - borderWidth)
                {
                    mScrolledView.Translate(0, Rect.Height - borderWidth - docRect.Top);
                }

                ScrollVertical(mVertical.DocPos);
                mVertical.SetVisible(true);

                int vScrollbarHeight = visibleHeight;
                if (!showHScrollbar && mReserveScrollCorner)
                {
                    vScrollbarHeight -= scrollbarSize;
                }
                mVertical.Reshape(scrollbarSize, vScrollbarHeight, true);

                // Make room for the horizontal scrollbar (or not)
                int vScrollbarOffset = 0;
                if (showHScrollbar || mReserveScrollCorner)
                {
                    vScrollbarOffset = scrollbarSize;
                }
                LLRect r = mVertical.Rect;
                r.Translate(0, mInnerRect.Bottom - r.Bottom + vScrollbarOffset);
                mVertical.SetRect(r);
            }
            else
            {
                mScrolledView.Translate(0, Rect.Height - borderWidth - docRect.Top);

                mVertical.SetVisible(false);
                mVertical.SetDocPos(0);
            }

            if (showHScrollbar)
            {
                if (docRect.Left > borderWidth)
                {
                    mScrolledView.Translate(borderWidth - docRect.Left, 0);
                    mHorizontal.SetDocPos(0);
                }
                else
                {
                    ScrollHorizontal(mHorizontal.DocPos);
                }

                mHorizontal.SetVisible(true);
                int hScrollbarWidth = visibleWidth;
                if (!showVScrollbar && mReserveScrollCorner)
                {
                    hScrollbarWidth -= scrollbarSize;
                }
                mHorizontal.Reshape(hScrollbarWidth, scrollbarSize, true);
            }
            else
            {
                mScrolledView.Translate(borderWidth - docRect.Left, 0);

                mHorizontal.SetVisible(false);
                mHorizontal.SetDocPos(0);
            }

            mHorizontal.SetDocSize(docWidth);
            mHorizontal.SetPageSize(visibleWidth);

            mVertical.SetDocSize(docHeight);
            mVertical.SetPageSize(visibleHeight);

            if (mKeepScrollPos)
            {
                if (showVScrollbar)
                {
                    mVertical.SetDocPos(mStoredDocPosV);
                }
                if (showHScrollbar)
                {
                    mHorizontal.SetDocPos(mStoredDocPosH);
                }
            }
        }

        /// <summary>LLScrollContainer::getVisibleContentRect: the shown part of the scrolled view (its coordinates).</summary>
        public LLRect GetVisibleContentRect()
        {
            UpdateScroll();
            LLRect visibleRect = GetContentWindowRect();
            LLRect contentsRect = mScrolledView.Rect;
            visibleRect.Translate(-contentsRect.Left, -contentsRect.Bottom);
            return visibleRect;
        }

        /// <summary>LLScrollContainer::getContentWindowRect: where the scrolled view shows (container local).</summary>
        public LLRect GetContentWindowRect()
        {
            UpdateScroll();
            CalcVisibleSize(out int visibleWidth, out int visibleHeight, out bool showHScrollbar, out _);
            int borderWidth = GetBorderWidth();
            return LLRect.FromLeftBottom(borderWidth, showHScrollbar ? mHorizontal.Rect.Top : borderWidth,
                                         visibleWidth, visibleHeight);
        }

        /// <summary>LLScrollContainer::scrollToShowRect: rect in document coordinates, constraint in the content
        /// window's.</summary>
        public void ScrollToShowRect(LLRect rect, LLRect constraint)
        {
            if (mScrolledView == null)
            {
                return;
            }
            LLRect contentWindowRect = GetContentWindowRect();
            // get document rect
            LLRect scrolledRect = mScrolledView.Rect;

            // shrink target rect to fit within constraint region, biasing towards top left
            LLRect rectToConstrain = rect;
            rectToConstrain.Bottom = Math.Max(rectToConstrain.Bottom, rectToConstrain.Top - constraint.Height);
            rectToConstrain.Right = Math.Min(rectToConstrain.Right, rectToConstrain.Left + constraint.Width);

            // calculate allowable positions for scroller window in document coordinates
            var allowableScrollRect = new LLRect(rectToConstrain.Right - constraint.Right,
                                                 rectToConstrain.Bottom - constraint.Bottom,
                                                 rectToConstrain.Left - constraint.Left,
                                                 rectToConstrain.Top - constraint.Top);

            // translate from allowable region for lower left corner to upper left corner
            allowableScrollRect.Translate(0, contentWindowRect.Height);

            int vertPos = LLMath.Clamp(mVertical.DocPos,
                                       mVertical.DocSize - allowableScrollRect.Top, // min vertical scroll
                                       mVertical.DocSize - allowableScrollRect.Bottom); // max vertical scroll

            mVertical.SetDocSize(scrolledRect.Height);
            mVertical.SetPageSize(contentWindowRect.Height);
            mVertical.SetDocPos(vertPos);

            int horizontalPos = LLMath.Clamp(mHorizontal.DocPos, allowableScrollRect.Left, allowableScrollRect.Right);

            mHorizontal.SetDocSize(scrolledRect.Width);
            mHorizontal.SetPageSize(contentWindowRect.Width);
            mHorizontal.SetDocPos(horizontalPos);

            // propagate scroll to document
            UpdateScroll();
        }

        public void PageUp(int overlap)
        {
            mVertical.PageUp(overlap);
            UpdateScroll();
        }

        public void PageDown(int overlap)
        {
            mVertical.PageDown(overlap);
            UpdateScroll();
        }

        public void GoToTop()
        {
            mVertical.SetDocPos(0);
            UpdateScroll();
        }

        public void GoToBottom()
        {
            mVertical.SetDocPos(mVertical.DocSize);
            UpdateScroll();
        }

        /// <summary>The user scrolled with the wheel (LLScrollContainer::handleScrollWheel: the vertical bar).</summary>
        public void ScrollWheel(int clicks)
        {
            if (mVertical.Visible && mVertical.Enabled)
            {
                mVertical.ScrollWheel(clicks);
                UpdateScroll();
            }
        }

        /// <summary>
        /// The scrolled view's content size changed (e.g. a panel's items): its top left stays, then updateScroll
        /// shows / hides the bars and keeps the position in range.
        /// </summary>
        public void SetScrolledViewSize(int width, int height)
        {
            if (mScrolledView == null)
            {
                return;
            }
            LLRect r = mScrolledView.Rect;
            mScrolledView.SetShape(LLRect.FromLeftTop(r.Left, r.Top, width, height));
            UpdateScroll();
        }

        /// <summary>LLScrollContainer::setSize.</summary>
        public void SetSize(int size)
        {
            mSize = size;
            mVertical.SetThickness(size);
            mHorizontal.SetThickness(size);
        }
    }
}
