// Part of libcrystalfrost; licensed under the GNU Lesser General Public License, version 2.1.
// Port of the geometry of llui's lltextbase.cpp (LLTextBase: the text's lines, the document view "text_contents"
// and its scroller), lltextbox.cpp (LLTextBox, reshapeToFitText) and lltexteditor.cpp (LLTextEditor's border).
// The line breaking itself is the renderer's (LLUIContext.LayoutLines: its font); where each line goes, the
// document's size and the scrolling are llui's.

using System;
using System.Collections.Generic;
using CrystalFrost.Runtime.UI.Xui;

namespace CrystalFrost.Runtime.UI.Layout
{
    /// <summary>LLTextBase.</summary>
    public class LLTextBase : LLUICtrl
    {
        public enum HAlignment { Left, Right, HCenter }
        public enum VAlignment { None, Top, VCenter, Baseline, Bottom }

        /// <summary>A laid out line (LLTextBase::line_info): its characters and its rectangle in the document.</summary>
        public struct LineInfo
        {
            public int DocIndexStart;
            public int DocIndexEnd;
            public LLRect Rect;
            public int LineNum;
        }

        private readonly List<LineInfo> mLineInfoList = new();
        private readonly List<LLTextLine> mLayout = new();
        private string mText = "";
        private string mFontName = "SansSerifSmall";
        private int mReflowIndex = int.MaxValue;
        private int mScrollIndex = -1;
        private LLRect mVisibleTextRect;
        private LLRect mTextBoundingRect;

        protected int mHPad, mVPad;
        protected HAlignment mHAlign;
        protected VAlignment mVAlign;
        protected float mLineSpacingMult = 1f;
        protected int mLineSpacingPixels;
        protected bool mWordWrap;
        protected bool mTrackEnd;
        protected bool mReadOnly;
        protected bool mBorderVisible;
        protected bool mClip;
        protected bool mUseEllipses;

        public LLScrollContainer Scroller { get; private set; }
        /// <summary>The document view ("text_contents"): the laid out text's area.</summary>
        public LLView DocumentView { get; private set; }

        public string Text => mText;
        public new string Font => mFontName;
        public IReadOnlyList<LineInfo> Lines => mLineInfoList;
        public int LineCount => mLineInfoList.Count;
        public float LineSpacingMult => mLineSpacingMult;
        public int LineSpacingPixels => mLineSpacingPixels;
        public int HPad => mHPad;
        public int VPad => mVPad;
        public HAlignment HAlign => mHAlign;
        public VAlignment VAlign => mVAlign;
        public bool WordWrap => mWordWrap;
        public bool UseEllipses => mUseEllipses;
        public bool ReadOnly => mReadOnly;
        /// <summary>mVisibleTextRect: where text shows (widget local; the scroller's content window).</summary>
        public LLRect VisibleTextRect => mVisibleTextRect;
        /// <summary>mTextBoundingRect: the lines' union (document coordinates).</summary>
        public LLRect TextBoundingRect => mTextBoundingRect;

        internal static HAlignment ParseHAlign(string s) => s switch
        {
            "right" => HAlignment.Right,
            "center" => HAlignment.HCenter,
            _ => HAlignment.Left,
        };

        internal static VAlignment ParseVAlign(string s) => s switch
        {
            "top" => VAlignment.Top,
            "center" => VAlignment.VCenter,
            "baseline" => VAlignment.Baseline,
            "bottom" => VAlignment.Bottom,
            _ => VAlignment.None,     // not provided: LLFontGL::VAlign(0), matched by no case
        };

        /// <summary>LLTextBase::LLTextBase.</summary>
        protected internal override void Construct()
        {
            mFontName = PS("font", "SansSerif");
            mHPad = P("h_pad");
            mVPad = P("v_pad");
            mHAlign = ParseHAlign(PS("halign", "left"));
            mVAlign = ParseVAlign(PS("valign", ""));
            mLineSpacingMult = Node.GetFloat("line_spacing.multiple", 1f);
            mLineSpacingPixels = P("line_spacing.pixels", 0);
            mWordWrap = PB("wrap", PB("word_wrap", false));
            mTrackEnd = PB("track_end", PB("track_bottom", false));
            mReadOnly = PB("read_only");
            mBorderVisible = PB("border_visible");
            mClip = PB("clip", true);
            mUseEllipses = PB("use_ellipses");

            if (PB("allow_scroll", true))
            {
                var sp = new LLUIParams("scroll_container")
                {
                    Name = "text scroller",
                    Rect = LocalRect,
                    FollowsFlags = Follows.All,
                };
                sp.Set("opaque", false).Set("mouse_opaque", false).Set("min_auto_scroll_rate", 200)
                  .Set("max_auto_scroll_rate", 800);
                Scroller = LLUIFactory.Create<LLScrollContainer>(sp, Ui);
                AddChild(Scroller);
            }

            var vp = new LLUIParams("view")
            {
                Name = "text_contents",
                Rect = new LLRect(0, 500, 500, 0),
            };
            vp.Set("mouse_opaque", false);
            DocumentView = LLUIFactory.Create<LLView>(vp, Ui);
            if (Scroller != null)
            {
                Scroller.AddChild(DocumentView);
            }
            else
            {
                AddChild(DocumentView);
            }

            UpdateRects();
        }

        /// <summary>LLTextBase::initFromParams (LLUICtrl's: the initial value).</summary>
        protected internal override void InitFromParams()
        {
            base.InitFromParams();
            if (Provided("value") && !Provided("control_name"))
            {
                SetText(InitialValue);
            }
        }

        /// <summary>LLTextBase::setText: the text changed; it is laid out again before the next draw.</summary>
        public virtual void SetText(string text)
        {
            mText = (text ?? "").Replace("\r", "");
            NeedsReflow(0);
            if (!mTrackEnd && Scroller != null)
            {
                // startOfDoc
                Scroller.GoToTop();
            }
            Touch();
        }

        public void SetWordWrap(bool wrap) => mWordWrap = wrap;

        public void SetHAlign(string halign)
        {
            mHAlign = ParseHAlign(halign);
            NeedsReflow(0);
        }

        /// <summary>LLTextBase::needsReflow.</summary>
        public void NeedsReflow(int index = 0) => mReflowIndex = Math.Min(mReflowIndex, index);

        /// <summary>LLTextBase::reshape.</summary>
        public override void Reshape(int width, int height, bool calledFromParent = true)
        {
            if (width != Rect.Width || height != Rect.Height)
            {
                bool scrolledToBottom = Scroller != null && Scroller.IsAtBottom;

                base.Reshape(width, height, calledFromParent);

                if (Scroller != null && scrolledToBottom && mTrackEnd)
                {
                    // keep bottom of text buffer visible
                    Scroller.GoToBottom();
                }

                // do this first after reshape, because other things depend on
                // up-to-date mVisibleTextRect
                UpdateRects();

                NeedsReflow();
            }
        }

        /// <summary>LLTextBase::draw's layout: reflow, then the scroller / document view.</summary>
        protected internal override void DrawLayout()
        {
            // reflow if needed, on demand
            Reflow();
            if (Scroller != null)
            {
                DrawChild(Scroller);
            }
            else
            {
                DrawChild(DocumentView);
            }
            DocumentView.SetVisibleDirect(false);
            DrawChildren();
            DocumentView.SetVisibleDirect(true);
        }

        private int GetLeftOffset(int width)
        {
            switch (mHAlign)
            {
                case HAlignment.HCenter:
                    return mHPad + Math.Max(0, (mVisibleTextRect.Width - width - mHPad) / 2);
                case HAlignment.Right:
                {
                    // Font's rendering rounds string size, if value gets rounded
                    // down last symbol might not have enough space to render,
                    // compensate by adding an extra pixel as padding
                    const int rightPadding = 1;
                    return Math.Max(mHPad, mVisibleTextRect.Width - width - rightPadding);
                }
                default:
                    return mHPad;
            }
        }

        /// <summary>LLTextBase::reflow: the lines' rectangles (one pass over the whole text).</summary>
        public void Reflow()
        {
            if (mReflowIndex == int.MaxValue)
            {
                return;
            }

            bool scrolledToBottom = Scroller != null && Scroller.IsAtBottom;

            int firstLine = GetFirstVisibleLine();

            // if scroll anchor not on first line, update it to first character of first line
            if (firstLine < mLineInfoList.Count
                && (mScrollIndex < mLineInfoList[firstLine].DocIndexStart || mScrollIndex >= mLineInfoList[firstLine].DocIndexEnd))
            {
                mScrollIndex = mLineInfoList[firstLine].DocIndexStart;
            }
            LLRect firstCharRect = GetLocalRectFromDocIndex(mScrollIndex);
            // store in top-left relative coordinates to avoid issues with horizontal scrollbar appearing and disappearing
            firstCharRect.Top = mVisibleTextRect.Top - firstCharRect.Top;
            firstCharRect.Bottom = mVisibleTextRect.Top - firstCharRect.Bottom;

            LLUIContext ui = UiOrDefault;
            int reflowCount = 0;
            while (mReflowIndex < int.MaxValue)
            {
                // we can get into an infinite loop if the document height does not monotonically increase
                // with decreasing width (embedded ui elements with alternate layouts).  In that case,
                // we want to stop reflowing after 2 iterations.
                if (++reflowCount > 2)
                {
                    break;
                }
                mReflowIndex = int.MaxValue;

                // shrink document to minimum size (visible portion of text widget)
                // to force inlined widgets with follows set to shrink
                if (mWordWrap)
                {
                    DocumentView.Reshape(mVisibleTextRect.Width, DocumentView.Rect.Height);
                }

                int curTop = 0;
                int textAvailableWidth = mVisibleTextRect.Width - mHPad;  // reserve room for margin
                mLineInfoList.Clear();
                ui.LayoutLines(mText, mFontName, Math.Max(0, textAvailableWidth), mWordWrap, mLayout);
                if (mLayout.Count == 0)
                {
                    mLayout.Add(new LLTextLine { Width = 0, Height = ui.LineHeight(mFontName), Start = 0, End = mText.Length + 1 });
                }
                for (int i = 0; i < mLayout.Count; i++)
                {
                    LLTextLine line = mLayout[i];
                    int textLeft = GetLeftOffset(line.Width);
                    mLineInfoList.Add(new LineInfo
                    {
                        DocIndexStart = line.Start,
                        DocIndexEnd = i == mLayout.Count - 1 ? Math.Max(line.End, mText.Length + 1) : line.End,
                        Rect = new LLRect(textLeft, curTop, textLeft + line.Width, curTop - line.Height),
                        LineNum = i,
                    });
                    curTop -= LLMath.Round(line.Height * mLineSpacingMult) + mLineSpacingPixels;
                    curTop -= ui.Settings.FSFontLineSpacingAdjustment;
                }

                // calculate visible region for diplaying text
                UpdateRects();
            }

            // apply scroll constraints after reflowing text
            if (Scroller != null)
            {
                if (scrolledToBottom && mTrackEnd)
                {
                    // keep bottom of text buffer visible (endOfDoc)
                    Scroller.GoToBottom();
                }
                else
                {
                    // keep first line of text visible
                    LLRect newFirstCharRect = GetDocRectFromDocIndex(mScrollIndex);

                    // pass in desired rect in the coordinate frame of the document viewport
                    LLRect oldFirstCharRect = firstCharRect;
                    oldFirstCharRect.Top = mVisibleTextRect.Top - firstCharRect.Top;
                    oldFirstCharRect.Bottom = mVisibleTextRect.Top - firstCharRect.Bottom;

                    Scroller.ScrollToShowRect(newFirstCharRect, oldFirstCharRect);
                }
            }
        }

        /// <summary>LLTextBase::getFirstVisibleLine.</summary>
        private int GetFirstVisibleLine()
        {
            LLRect visibleRegion = GetVisibleDocumentRect();
            // lower_bound with compare_bottom: the first line whose bottom is not above the region's top
            int i = 0;
            while (i < mLineInfoList.Count && mLineInfoList[i].Rect.Bottom > visibleRegion.Top)
            {
                i++;
            }
            return i;
        }

        /// <summary>LLTextBase::getVisibleDocumentRect.</summary>
        public LLRect GetVisibleDocumentRect()
        {
            if (Scroller != null)
            {
                return Scroller.GetVisibleContentRect();
            }
            if (mClip)
            {
                LLRect visibleTextRect = mVisibleTextRect;
                LLRect docRect = DocumentView.Rect;
                visibleTextRect.Translate(-docRect.Left, -docRect.Bottom);

                // reject partially visible lines
                LLRect visibleLinesRect = default;
                bool clipPartial = PB("clip_partial", true) && !PB("allow_scroll", true);
                foreach (LineInfo line in mLineInfoList)
                {
                    bool lineVisible = clipPartial ? visibleTextRect.Contains(line.Rect) : visibleTextRect.Overlaps(line.Rect);
                    if (lineVisible)
                    {
                        if (visibleLinesRect.IsEmpty)
                        {
                            visibleLinesRect = line.Rect;
                        }
                        else
                        {
                            visibleLinesRect.UnionWith(line.Rect);
                        }
                    }
                }
                return visibleLinesRect;
            }
            // entire document rect is visible
            LLRect r = DocumentView.LocalRect;
            r.Left -= DocumentView.Rect.Left;
            r.Bottom -= DocumentView.Rect.Bottom;
            return r;
        }

        /// <summary>LLTextBase::getDocRectFromDocIndex for a line's first character (the scroll anchor).</summary>
        private LLRect GetDocRectFromDocIndex(int pos)
        {
            if (mLineInfoList.Count == 0)
            {
                return default;
            }
            // clamp pos to valid values
            pos = LLMath.Clamp(pos, 0, mLineInfoList[mLineInfoList.Count - 1].DocIndexEnd - 1);
            int index = 0;
            while (index < mLineInfoList.Count - 1 && !(pos < mLineInfoList[index].DocIndexEnd))
            {
                index++;
            }
            LineInfo line = mLineInfoList[index];
            int left = line.Rect.Left + (pos > line.DocIndexStart
                ? UiOrDefault.TextWidth(mText.Substring(line.DocIndexStart, Math.Min(pos, mText.Length) - line.DocIndexStart), mFontName)
                : 0);
            return new LLRect(left, line.Rect.Top, left, line.Rect.Bottom);
        }

        /// <summary>LLTextBase::getLocalRectFromDocIndex.</summary>
        private LLRect GetLocalRectFromDocIndex(int pos)
        {
            LLRect contentWindowRect = Scroller != null ? Scroller.GetContentWindowRect() : LocalRect;
            LLRect localRect;
            if (mLineInfoList.Count == 0)
            {
                // return default height rect in upper left
                localRect = contentWindowRect;
                localRect.Bottom = localRect.Top - UiOrDefault.LineHeight(mFontName);
                return localRect;
            }
            // get the rect in document coordinates
            LLRect docRect = GetDocRectFromDocIndex(pos);
            // compensate for scrolled, inset view of doc
            LLRect scrolledViewRect = GetVisibleDocumentRect();
            localRect = docRect;
            localRect.Translate(contentWindowRect.Left - scrolledViewRect.Left, contentWindowRect.Bottom - scrolledViewRect.Bottom);
            return localRect;
        }

        private int VAlignDelta(LLRect textBounding)
        {
            switch (mVAlign)
            {
                case VAlignment.Top:
                    return Math.Max(mVisibleTextRect.Height - textBounding.Top, -textBounding.Bottom);
                case VAlignment.VCenter:
                    return (Math.Max(mVisibleTextRect.Height - textBounding.Top, -textBounding.Bottom)
                            + (mVisibleTextRect.Bottom - textBounding.Bottom)) / 2;
                case VAlignment.Bottom:
                    return mVisibleTextRect.Bottom - textBounding.Bottom;
                default:
                    // BASELINE: do nothing
                    return 0;
            }
        }

        private void PushDocToTop(ref LLRect docRect)
        {
            switch (mVAlign)
            {
                case VAlignment.Top:
                    docRect.Translate(0, mVisibleTextRect.Height - docRect.Top);
                    break;
                case VAlignment.VCenter:
                    docRect.Translate(0, (mVisibleTextRect.Height - docRect.Top) / 2);
                    break;
            }
        }

        private void TranslateLines(int deltaPos)
        {
            for (int i = 0; i < mLineInfoList.Count; i++)
            {
                LineInfo li = mLineInfoList[i];
                li.Rect.Translate(0, deltaPos);
                mLineInfoList[i] = li;
            }
        }

        /// <summary>LLTextBase::updateRects: the visible text rectangle and the document view's size.</summary>
        public void UpdateRects()
        {
            LLRect oldTextRect = mVisibleTextRect;
            mVisibleTextRect = Scroller != null ? Scroller.GetContentWindowRect() : LocalRect;

            if (mLineInfoList.Count == 0)
            {
                mTextBoundingRect = new LLRect(0, mVPad, mHPad, 0);
            }
            else
            {
                mTextBoundingRect = mLineInfoList[0].Rect;
                for (int i = 1; i < mLineInfoList.Count; i++)
                {
                    mTextBoundingRect.UnionWith(mLineInfoList[i].Rect);
                }

                mTextBoundingRect.Top += mVPad;

                int deltaPos = VAlignDelta(mTextBoundingRect);
                // move line segments to fit new document rect
                TranslateLines(deltaPos);
                mTextBoundingRect.Translate(0, deltaPos);
            }

            // update document container dimensions according to text contents
            var docRect = new LLRect();
            // use old mVisibleTextRect constraint document to width of viewable region
            docRect.Bottom = Math.Min(mVisibleTextRect.Bottom, mTextBoundingRect.Bottom);
            docRect.Left = 0;

            // allow horizontal scrolling?
            // if so, use entire width of text contents
            // otherwise, stop at width of mVisibleTextRect
            docRect.Right = Scroller != null
                ? Math.Max(mVisibleTextRect.Width, mTextBoundingRect.Right)
                : mVisibleTextRect.Width;
            docRect.Top = Math.Max(mVisibleTextRect.Top, mTextBoundingRect.Top);

            if (Scroller == null)
            {
                // push doc rect to top of text widget
                PushDocToTop(ref docRect);
            }

            DocumentView.SetShape(docRect);

            //update mVisibleTextRect *after* mDocumentView has been resized
            // so that scrollbars are added if document needs to scroll
            // since mVisibleTextRect does not include scrollbars
            mVisibleTextRect = Scroller != null ? Scroller.GetContentWindowRect() : LocalRect;
            if (mVisibleTextRect != oldTextRect)
            {
                NeedsReflow();
            }

            // update mTextBoundingRect after mVisibleTextRect took scrolls into account
            if (mLineInfoList.Count > 0 && Scroller != null)
            {
                int deltaPos = VAlignDelta(mTextBoundingRect);
                // move line segments to fit new visible rect
                if (deltaPos != 0)
                {
                    TranslateLines(deltaPos);
                    mTextBoundingRect.Translate(0, deltaPos);
                }
            }

            // update document container again, using new mVisibleTextRect (that has scrollbars enabled as needed)
            docRect.Bottom = Math.Min(mVisibleTextRect.Bottom, mTextBoundingRect.Bottom);
            docRect.Left = 0;
            docRect.Right = Scroller != null
                ? Math.Max(mVisibleTextRect.Width, mTextBoundingRect.Right)
                : mVisibleTextRect.Width;
            docRect.Top = Math.Max(mVisibleTextRect.Height, mTextBoundingRect.Height) + docRect.Bottom;
            if (Scroller == null)
            {
                // push doc rect to top of text widget
                PushDocToTop(ref docRect);
            }
            DocumentView.SetShape(docRect);
        }

        /// <summary>LLTextBase::getTextBoundingRect (reflows first).</summary>
        public LLRect GetTextBoundingRect()
        {
            Reflow();
            return mTextBoundingRect;
        }
    }

    /// <summary>LLTextBox.</summary>
    public class LLTextBox : LLTextBase
    {
        public int TextPixelWidth => GetTextBoundingRect().Width;
        public int TextPixelHeight => GetTextBoundingRect().Height;

        /// <summary>LLTextBox::reshapeToFitText.</summary>
        public void ReshapeToFitText(bool calledFromParent = false)
        {
            Reflow();
            int width = TextPixelWidth;
            int height = TextPixelHeight;
            //consider investigating reflow() to find missing width pixel (see SL-17045 changes)
            Reshape(width + 2 * mHPad + 1, height + 2 * mVPad, calledFromParent);
        }
    }

    /// <summary>LLTextEditor (and Firestorm's LLViewerTextEditor): its border.</summary>
    public class LLTextEditor : LLTextBase
    {
        public LLViewBorder Border { get; private set; }

        protected internal override void Construct()
        {
            base.Construct();
            var bp = new LLUIParams("view_border")
            {
                Name = "text ed border",
                Rect = LocalRect,
                Visible = mBorderVisible,
            };
            bp.Set("bevel_style", "in").Set("border_thickness", 1);
            Border = LLUIFactory.Create<LLViewBorder>(bp, Ui);
            AddChild(Border);
            SetText(PS("default_text"));
        }
    }
}
