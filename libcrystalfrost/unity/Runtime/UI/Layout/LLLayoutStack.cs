// Part of libcrystalfrost; licensed under the GNU Lesser General Public License, version 2.1.
// Port of llui's lllayoutstack.cpp (LLLayoutStack, LLLayoutPanel) and the geometry of llresizebar.cpp
// (LLResizeBar), including Firestorm's <FS:Zi> save_sizes. The renderer draws the panels and resize bars and sends
// resize-bar drags to LLResizeBar.Drag.

using System;
using System.Collections.Generic;
using CrystalFrost.Runtime.UI.Xui;

namespace CrystalFrost.Runtime.UI.Layout
{
    public enum EOrientation
    {
        Horizontal,
        Vertical,
    }

    /// <summary>LLResizeBar: the drag strip after a layout panel (geometry, limits and the drag).</summary>
    public sealed class LLResizeBar : LLView
    {
        public enum Side { Left, Top, Right, Bottom }

        public Side BarSide;
        public LLView ResizingView;
        public int MinSize;
        public int MaxSize = int.MaxValue;

        /// <summary>LLResizeBar::LLResizeBar: "generically good follow code" by side.</summary>
        public void SetSide(Side side)
        {
            BarSide = side;
            Follows = side switch
            {
                Side.Left => Follows.Left | Follows.Top | Follows.Bottom,
                Side.Top => Follows.Top | Follows.Left | Follows.Right,
                Side.Right => Follows.Right | Follows.Top | Follows.Bottom,
                _ => Follows.Bottom | Follows.Left | Follows.Right,
            };
        }

        public void SetResizeLimits(int minSize, int maxSize)
        {
            MinSize = minSize;
            MaxSize = maxSize;
        }

        /// <summary>LLResizeBar::canResize.</summary>
        public bool CanResize => Enabled && MaxSize > MinSize;

        /// <summary>
        /// LLResizeBar::handleHover while dragging: the pointer moved by (deltaX, deltaY) UI pixels since the last
        /// call (y up). Returns the delta it used (the caller adds the rest to its next delta, as the bar's last
        /// screen position does in llui).
        /// </summary>
        public (int usedX, int usedY) Drag(int deltaX, int deltaY)
        {
            if (ResizingView == null)
            {
                return (0, 0);
            }
            LLRect origRect = ResizingView.Rect;
            LLRect scaledRect = origRect;
            int newWidth = origRect.Width;
            int newHeight = origRect.Height;

            switch (BarSide)
            {
                case Side.Left:
                    newWidth = LLMath.Clamp(origRect.Width - deltaX, MinSize, MaxSize);
                    deltaX = origRect.Width - newWidth;
                    scaledRect.Translate(deltaX, 0);
                    break;
                case Side.Top:
                    newHeight = LLMath.Clamp(origRect.Height + deltaY, MinSize, MaxSize);
                    deltaY = newHeight - origRect.Height;
                    break;
                case Side.Right:
                    newWidth = LLMath.Clamp(origRect.Width + deltaX, MinSize, MaxSize);
                    deltaX = newWidth - origRect.Width;
                    break;
                case Side.Bottom:
                    newHeight = LLMath.Clamp(origRect.Height - deltaY, MinSize, MaxSize);
                    deltaY = origRect.Height - newHeight;
                    scaledRect.Translate(0, deltaY);
                    break;
            }

            scaledRect.Top = scaledRect.Bottom + newHeight;
            scaledRect.Right = scaledRect.Left + newWidth;
            // change view shape as user operation
            ResizingView.SetShape(scaledRect, true);

            // update last valid mouse cursor position based on resized view's actual size
            LLRect newRect = ResizingView.Rect;
            switch (BarSide)
            {
                case Side.Left: return (newRect.Left - origRect.Left, 0);
                case Side.Top: return (0, newRect.Top - origRect.Top);
                case Side.Right: return (newRect.Right - origRect.Right, 0);
                default: return (0, newRect.Bottom - origRect.Bottom);
            }
        }
    }

    /// <summary>LLLayoutPanel.</summary>
    public class LLLayoutPanel : LLPanel
    {
        internal int mExpandedMinDim;
        internal int mMinDim;
        internal int mMaxDim;
        internal bool mAutoResize;
        internal bool mUserResize;
        internal bool mCollapsed;
        internal float mCollapseAmt;
        internal float mVisibleAmt = 1f;
        internal LLResizeBar mResizeBar;
        internal float mFractionalSize;
        internal int mTargetDim;
        internal bool mIgnoreReshape;
        internal EOrientation mOrientation = EOrientation.Horizontal;

        /// <summary>FS:Ansariel's reshape callback (mReshapePanelCallback).</summary>
        public event Action<LLLayoutPanel, LLRect> ReshapePanelCallback;

        public LLResizeBar ResizeBar => mResizeBar;
        public bool AutoResize => mAutoResize;
        public bool UserResize => mUserResize;
        public bool IsCollapsed => mCollapsed;
        public float VisibleAmount => mVisibleAmt;

        /// <summary>LLLayoutPanel::LLLayoutPanel(const Params&amp;): LLPanel's, then its own.</summary>
        protected internal override void Construct()
        {
            base.Construct();
            if (Node != null)
            {
                InitFromXui(Node);
            }
        }

        /// <summary>LLLayoutPanel::initFromParams: LLPanel's, then setFollowsNone().</summary>
        protected internal override void InitFromParams()
        {
            base.InitFromParams();
            Follows = Follows.None;
        }

        /// <summary>LLLayoutPanel::LLLayoutPanel(const Params&amp;) from the XUI parameters.</summary>
        public void InitFromXui(XuiNode node)
        {
            mMinDim = node.Has("min_dim") ? node.GetInt("min_dim") : node.Has("min_width") ? node.GetInt("min_width")
                    : node.Has("min_height") ? node.GetInt("min_height") : -1;
            int maxDim = node.Has("max_dim") ? node.GetInt("max_dim") : node.Has("max_width") ? node.GetInt("max_width")
                       : node.Has("max_height") ? node.GetInt("max_height") : -1;
            mExpandedMinDim = node.Has("expanded_min_dim") ? node.GetInt("expanded_min_dim") : mMinDim;
            mAutoResize = node.GetBool("auto_resize", true);
            mUserResize = node.GetBool("user_resize", false);
            // panels initialized as hidden should not start out partially visible
            if (!Visible)
            {
                mVisibleAmt = 0f;
            }
            SetMaxDim(maxDim);
            Follows = Follows.None;     // LLLayoutPanel::initFromParams: setFollowsNone()
        }

        public float GetAutoResizeFactor() => mVisibleAmt * (1f - mCollapseAmt);

        public int GetLayoutDim() => mOrientation == EOrientation.Horizontal ? Rect.Width : Rect.Height;

        public int GetTargetDim() => mTargetDim;

        public void SetTargetDim(int value)
        {
            value = Math.Min(value, mMaxDim);
            LLRect newRect = Rect;
            if (mOrientation == EOrientation.Horizontal)
            {
                newRect.Right = newRect.Left + value;
            }
            else
            {
                newRect.Top = newRect.Bottom + value;
            }
            SetShape(newRect, true);
        }

        public int GetMinDim() => Math.Max(0, mMinDim);
        public void SetMinDim(int value) => mMinDim = value;
        public int GetMaxDim() => mMaxDim;
        public void SetMaxDim(int value) => mMaxDim = value < 0 ? int.MaxValue : value;
        public int GetExpandedMinDim() => mExpandedMinDim >= 0 ? mExpandedMinDim : GetMinDim();

        public int GetRelevantMinDim()
        {
            int minDim = mMinDim;
            if (!mCollapsed)
            {
                minDim = GetExpandedMinDim();
            }
            return minDim;
        }

        public int GetVisibleDim()
        {
            float minDim = GetRelevantMinDim();
            return LLMath.Round(mVisibleAmt * (minDim + ((mTargetDim - minDim) * (1f - mCollapseAmt))));
        }

        public void SetOrientation(EOrientation orientation)
        {
            mOrientation = orientation;
            int layoutDim = mOrientation == EOrientation.Horizontal ? Rect.Width : Rect.Height;
            if (!mAutoResize && mUserResize && mMinDim == -1)
            {
                SetMinDim(layoutDim);
            }
            mTargetDim = Math.Max(layoutDim, GetMinDim());
            mTargetDim = Math.Min(mTargetDim, mMaxDim);
        }

        public override void SetVisible(bool visible)
        {
            if (visible != Visible && Parent is LLLayoutStack stackp)
            {
                stackp.mNeedsLayout = true;
            }
            base.SetVisible(visible);
        }

        public override void Reshape(int width, int height, bool calledFromParent = true)
        {
            if (width == Rect.Width && height == Rect.Height)
            {
                return;
            }
            if (!mIgnoreReshape && !mAutoResize)
            {
                mTargetDim = mOrientation == EOrientation.Horizontal ? width : height;
                mTargetDim = Math.Min(mTargetDim, mMaxDim);
                if (Parent is LLLayoutStack stackp)
                {
                    stackp.mNeedsLayout = true;
                }
            }
            base.Reshape(width, height, calledFromParent);
        }

        public override void HandleReshape(LLRect newRect, bool byUser)
        {
            if (Parent is LLLayoutStack stackp)
            {
                if (byUser)
                {
                    // tell layout stack to account for new shape
                    // make sure that panels have already been auto resized
                    stackp.UpdateStackLayout();
                    // now apply requested size to panel
                    stackp.UpdatePanelRect(this, newRect);
                }
                stackp.mNeedsLayout = true;
            }
            base.HandleReshape(newRect, byUser);
            ReshapePanelCallback?.Invoke(this, newRect);
        }

        public void SetIgnoreReshape(bool ignore) => mIgnoreReshape = ignore;
    }

    /// <summary>LLLayoutStack.</summary>
    public class LLLayoutStack : LLView
    {
        private const float MIN_FRACTIONAL_SIZE = 0.00001f;
        private const float MAX_FRACTIONAL_SIZE = 1f;

        /// <summary>UIResizeBarHeight (settings.xml default 3): the default border_size. The host sets the user's value.</summary>
        public static int DefaultResizeBarHeight = 3;

        public readonly List<LLLayoutPanel> Panels = new();
        public EOrientation Orientation;
        public int PanelSpacing;
        public bool Animate = true;
        public bool Clip = true;
        public float OpenTimeConstant = 0.02f;
        public float CloseTimeConstant = 0.03f;
        public int ResizeBarOverlap = 1;
        public bool ShowDragHandle;
        public int DragHandleFirstIndent, DragHandleSecondIndent, DragHandleThickness = 5, DragHandleShift = 2;
        internal bool mNeedsLayout = true;
        private bool mAnimatedThisFrame;

        // <FS:Zi> save_sizes
        public bool SaveSizes;
        public string SizeControlName;
        /// <summary>The saved sizes ("layout_size_&lt;name&gt;"), read at construction; rewritten by each layout.</summary>
        public List<int> SavedSizes = new();
        /// <summary>The panels' sizes changed (the host saves <see cref="SavedSizes"/> to the account setting).</summary>
        public event Action<LLLayoutStack> SavedSizesChanged;

        public void InitFromXui(XuiNode node, IReadOnlyList<int> savedSizes)
        {
            Orientation = node.Get("orientation") == "horizontal" ? EOrientation.Horizontal : EOrientation.Vertical;
            Animate = node.GetBool("animate", true);
            SaveSizes = node.GetBool("save_sizes", false);
            Clip = node.GetBool("clip", true);
            OpenTimeConstant = node.GetFloat("open_time_constant", 0.02f);
            CloseTimeConstant = node.GetFloat("close_time_constant", 0.03f);
            ResizeBarOverlap = node.GetInt("resize_bar_overlap", 1);
            PanelSpacing = node.Has("border_size") ? node.GetInt("border_size")
                         : node.Has("drag_handle_gap") ? node.GetInt("drag_handle_gap") : DefaultResizeBarHeight;
            ShowDragHandle = node.GetBool("show_drag_handle", false);
            DragHandleFirstIndent = node.GetInt("drag_handle_first_indent", 0);
            DragHandleSecondIndent = node.GetInt("drag_handle_second_indent", 0);
            DragHandleThickness = node.GetInt("drag_handle_thickness", 5);
            DragHandleShift = node.GetInt("drag_handle_shift", 2);
            if (SaveSizes)
            {
                SizeControlName = ("layout_size_" + Name).Replace(' ', '_');
                if (savedSizes != null)
                {
                    SavedSizes = new List<int>(savedSizes);
                }
            }
        }

        public bool NeedsLayout => mNeedsLayout;
        /// <summary>The XUI builder is adding the stack's panels (see AddChild).</summary>
        internal bool Building;

        /// <summary>LLLayoutStack::addChild: panels join the stack (with their resize bar).</summary>
        public override void AddChild(LLView child)
        {
            if (child is LLLayoutPanel panelp)
            {
                // <FS:Zi> Restore previously saved sizes (getChildCount() counts the resize bars too). The XUI builder
                // skips this: the generated rects already have it, and it applies the user's sizes after the build.
                if (SaveSizes && SavedSizes.Count != 0 && !Building)
                {
                    int width = panelp.Rect.Width;
                    int height = panelp.Rect.Height;
                    int index = Children.Count;
                    int dim = index < SavedSizes.Count ? SavedSizes[index] : 0;
                    if (Orientation == EOrientation.Horizontal)
                    {
                        width = dim;
                    }
                    else
                    {
                        height = dim;
                    }
                    panelp.Reshape(width, height, true);
                }
                panelp.SetOrientation(Orientation);
                Panels.Add(panelp);
                base.AddChild(child);
                CreateResizeBar(panelp);
                mNeedsLayout = true;
            }
            else
            {
                base.AddChild(child);
            }
            UpdateFractionalSizes();
        }

        public override void RemoveChild(LLView view)
        {
            if (view is LLLayoutPanel panelp)
            {
                Panels.Remove(panelp);
                if (panelp.mResizeBar != null)
                {
                    base.RemoveChild(panelp.mResizeBar);
                    panelp.mResizeBar = null;
                }
            }
            base.RemoveChild(view);
            UpdateFractionalSizes();
            mNeedsLayout = true;
        }

        public void CollapsePanel(LLLayoutPanel panel, bool collapsed)
        {
            if (!Panels.Contains(panel))
            {
                return;
            }
            panel.mCollapsed = collapsed;
            mNeedsLayout = true;
        }

        public LLLayoutPanel FindEmbeddedPanelByName(string name) => Panels.Find(p => p.Name == name);

        private void CreateResizeBar(LLLayoutPanel panelp)
        {
            foreach (LLLayoutPanel lp in Panels)
            {
                if (lp.mResizeBar == null)
                {
                    var resizeBar = new LLResizeBar
                    {
                        Name = "resize",
                        Tag = "resize_bar",
                        ResizingView = lp,
                        MinSize = lp.GetRelevantMinDim(),
                        BarSide = Orientation == EOrientation.Horizontal ? LLResizeBar.Side.Right : LLResizeBar.Side.Bottom,
                    };
                    // LLResizeBar::LLResizeBar: "generically good follow code" by side
                    resizeBar.Follows = resizeBar.BarSide == LLResizeBar.Side.Right
                        ? Follows.Right | Follows.Top | Follows.Bottom
                        : Follows.Bottom | Follows.Left | Follows.Right;
                    lp.mResizeBar = resizeBar;
                    if (ShowDragHandle)
                    {
                        // LLLayoutStack::createResizeBar: the drag handle's background panel and its image, at the
                        // bar's local rect as created
                        var bgP = new LLUIParams("panel")
                        {
                            Name = "resize_handle_bg_panel",
                            Rect = resizeBar.LocalRect,
                            FollowsFlags = Follows.All,
                        };
                        bgP.Set("tab_stop", false).Set("background_visible", true).Set("border", true);
                        LLPanel bg = LLUIFactory.Create<LLPanel>(bgP, Ui);
                        var iconP = new LLUIParams("icon")
                        {
                            Name = "resize_handle_image",
                            Rect = resizeBar.LocalRect,
                            FollowsFlags = Follows.All,
                        };
                        iconP.Set("image_name", Orientation == EOrientation.Horizontal ? "Vertical Drag Handle" : "Horizontal Drag Handle");
                        bg.AddChild(LLUIFactory.Create<LLIconCtrl>(iconP, Ui));
                        resizeBar.AddChild(bg);
                    }
                    base.AddChild(resizeBar);
                }
            }
        }

        /// <summary>LLLayoutStack::updateClass for this stack (every frame, shown or not).</summary>
        public void UpdateClass()
        {
            UpdateStackLayout();
            mAnimatedThisFrame = false;
        }

        /// <summary>LLLayoutStack::draw's layout: updateLayout, then the shown panels and their resize bars.</summary>
        protected internal override void DrawLayout()
        {
            UpdateStackLayout();
            foreach (LLLayoutPanel panelp in Panels)
            {
                if ((!panelp.Visible || panelp.mCollapsed) && (panelp.mVisibleAmt < 0.001f || !Animate))
                {
                    // essentially invisible
                    continue;
                }
                // clip to layout rectangle, not bounding rectangle
                LLRect clipRect = panelp.Rect;
                // scale clipping rectangle by visible amount
                if (Orientation == EOrientation.Horizontal)
                {
                    clipRect.Right = clipRect.Left + panelp.GetVisibleDim();
                }
                else
                {
                    clipRect.Bottom = clipRect.Top - panelp.GetVisibleDim();
                }
                // only force drawing invisible children if visible amount is non-zero
                DrawChild(panelp, !clipRect.IsEmpty);
                if (panelp.mResizeBar.Visible)
                {
                    DrawChild(panelp.mResizeBar);
                }
            }
        }

        /// <summary>LLLayoutStack::updateLayout.</summary>
        public void UpdateStackLayout()
        {
            if (!mNeedsLayout)
            {
                return;
            }

            bool continueAnimating = AnimatePanels();
            float totalVisibleFraction = 0f;
            int spaceToDistribute = Orientation == EOrientation.Horizontal ? Rect.Width : Rect.Height;

            // first, assign minimum dimensions
            foreach (LLLayoutPanel panelp in Panels)
            {
                if (panelp.mAutoResize)
                {
                    panelp.mTargetDim = panelp.GetRelevantMinDim();
                }
                spaceToDistribute -= panelp.GetVisibleDim() + LLMath.Round(PanelSpacing * panelp.mVisibleAmt);
                totalVisibleFraction += panelp.mFractionalSize * panelp.GetAutoResizeFactor();
            }

            // don't need spacing after last panel
            if (Panels.Count > 0)
            {
                spaceToDistribute += LLMath.Round(PanelSpacing * Panels[Panels.Count - 1].mVisibleAmt);
            }

            int remainingSpace = spaceToDistribute;
            if (spaceToDistribute > 0 && totalVisibleFraction > 0f)
            {
                // give space proportionally to visible auto resize panels
                foreach (LLLayoutPanel panelp in Panels)
                {
                    if (panelp.mAutoResize)
                    {
                        float fractionToDistribute = panelp.mFractionalSize * panelp.GetAutoResizeFactor() / totalVisibleFraction;
                        int delta = LLMath.Round(spaceToDistribute * fractionToDistribute);
                        panelp.mTargetDim += delta;
                        panelp.mTargetDim = Math.Min(panelp.mTargetDim, panelp.mMaxDim);
                        remainingSpace -= delta;
                    }
                }
            }

            // distribute any left over pixels to non-collapsed, visible panels
            foreach (LLLayoutPanel panelp in Panels)
            {
                if (remainingSpace == 0)
                {
                    break;
                }
                if (panelp.mAutoResize && !panelp.mCollapsed && panelp.Visible)
                {
                    int spaceForPanel = remainingSpace > 0 ? 1 : -1;
                    panelp.mTargetDim += spaceForPanel;
                    panelp.mTargetDim = Math.Min(panelp.mTargetDim, panelp.mMaxDim);
                    remainingSpace -= spaceForPanel;
                }
            }

            float curPos = Orientation == EOrientation.Horizontal ? 0f : Rect.Height;

            // <FS:Zi> Record new size for this panel
            var saved = new List<int>(Panels.Count);
            foreach (LLLayoutPanel panelp in Panels)
            {
                float panelDim = Math.Max(panelp.GetExpandedMinDim(), panelp.mTargetDim);

                LLRect panelRect = default;
                if (Orientation == EOrientation.Horizontal)
                {
                    panelRect.SetLeftTopAndSize(LLMath.Round(curPos), Rect.Height, LLMath.Round(panelDim), Rect.Height);
                }
                else
                {
                    panelRect.SetLeftTopAndSize(0, LLMath.Round(curPos), Rect.Width, LLMath.Round(panelDim));
                }

                LLRect resizeBarRect = panelRect;
                float panelSpacing = PanelSpacing * panelp.mVisibleAmt;
                float panelVisibleDim = panelp.GetVisibleDim();
                int panelSpacingRound = LLMath.Round(panelSpacing);

                if (Orientation == EOrientation.Horizontal)
                {
                    curPos += panelVisibleDim + panelSpacing;
                    if (ShowDragHandle && panelSpacingRound > DragHandleThickness)
                    {
                        resizeBarRect.Left = panelRect.Right + DragHandleShift;
                        resizeBarRect.Right = resizeBarRect.Left + DragHandleThickness;
                    }
                    else
                    {
                        resizeBarRect.Left = panelRect.Right - ResizeBarOverlap;
                        resizeBarRect.Right = panelRect.Right + panelSpacingRound + ResizeBarOverlap;
                    }
                    if (ShowDragHandle)
                    {
                        resizeBarRect.Bottom += DragHandleSecondIndent;
                        resizeBarRect.Top -= DragHandleFirstIndent;
                    }
                }
                else
                {
                    curPos -= panelVisibleDim + panelSpacing;
                    if (ShowDragHandle && panelSpacingRound > DragHandleThickness)
                    {
                        resizeBarRect.Top = panelRect.Bottom - DragHandleShift;
                        resizeBarRect.Bottom = resizeBarRect.Top - DragHandleThickness;
                    }
                    else
                    {
                        resizeBarRect.Top = panelRect.Bottom + ResizeBarOverlap;
                        resizeBarRect.Bottom = panelRect.Bottom - panelSpacingRound - ResizeBarOverlap;
                    }
                    if (ShowDragHandle)
                    {
                        resizeBarRect.Left += DragHandleFirstIndent;
                        resizeBarRect.Right -= DragHandleSecondIndent;
                    }
                }

                panelp.SetIgnoreReshape(true);
                panelp.SetShape(panelRect);
                panelp.SetIgnoreReshape(false);
                panelp.mResizeBar.SetShape(resizeBarRect);

                saved.Add(panelp.mTargetDim);
            }
            if (SaveSizes && !SameSizes(saved, SavedSizes))
            {
                SavedSizes = saved;
                SavedSizesChanged?.Invoke(this);
            }

            UpdateResizeBarLimits();

            // clear animation flag at end, since panel resizes will set it
            // and leave it set if there is any animation in progress
            mNeedsLayout = continueAnimating;
        }

        private static bool SameSizes(List<int> a, List<int> b)
        {
            if (a.Count != b.Count)
            {
                return false;
            }
            for (int i = 0; i < a.Count; i++)
            {
                if (a[i] != b[i])
                {
                    return false;
                }
            }
            return true;
        }

        public override void Reshape(int width, int height, bool calledFromParent = true)
        {
            mNeedsLayout = true;
            base.Reshape(width, height, calledFromParent);
        }

        public void UpdateFractionalSizes()
        {
            float totalResizableDim = 0f;
            foreach (LLLayoutPanel panelp in Panels)
            {
                if (panelp.mAutoResize)
                {
                    totalResizableDim += Math.Max(MIN_FRACTIONAL_SIZE, panelp.GetLayoutDim() - panelp.GetRelevantMinDim());
                }
            }
            foreach (LLLayoutPanel panelp in Panels)
            {
                if (panelp.mAutoResize)
                {
                    float panelResizableDim = Math.Max(MIN_FRACTIONAL_SIZE, panelp.GetLayoutDim() - panelp.GetRelevantMinDim());
                    panelp.mFractionalSize = panelResizableDim > 0f
                        ? LLMath.Clamp(panelResizableDim / totalResizableDim, MIN_FRACTIONAL_SIZE, MAX_FRACTIONAL_SIZE)
                        : MIN_FRACTIONAL_SIZE;
                }
            }
            NormalizeFractionalSizes();
        }

        private void NormalizeFractionalSizes()
        {
            int numAutoResizePanels = 0;
            float totalFractionalSize = 0f;
            foreach (LLLayoutPanel panelp in Panels)
            {
                if (panelp.mAutoResize)
                {
                    totalFractionalSize += panelp.mFractionalSize;
                    numAutoResizePanels++;
                }
            }
            if (totalFractionalSize == 0f)
            {
                // equal distribution
                foreach (LLLayoutPanel panelp in Panels)
                {
                    if (panelp.mAutoResize)
                    {
                        panelp.mFractionalSize = MAX_FRACTIONAL_SIZE / numAutoResizePanels;
                    }
                }
            }
            else
            {
                // renormalize
                foreach (LLLayoutPanel panelp in Panels)
                {
                    if (panelp.mAutoResize)
                    {
                        panelp.mFractionalSize /= totalFractionalSize;
                    }
                }
            }
        }

        private bool AnimatePanels()
        {
            bool continueAnimating = false;

            // animate visibility
            foreach (LLLayoutPanel panelp in Panels)
            {
                if (panelp.Visible)
                {
                    if (Animate && panelp.mVisibleAmt < 1f)
                    {
                        if (!mAnimatedThisFrame)
                        {
                            panelp.mVisibleAmt = LLMath.Lerp(panelp.mVisibleAmt, 1f, LLSmoothInterpolation.GetInterpolant(OpenTimeConstant));
                            if (panelp.mVisibleAmt > 0.99f)
                            {
                                panelp.mVisibleAmt = 1f;
                            }
                        }
                        mAnimatedThisFrame = true;
                        continueAnimating = true;
                    }
                    else if (panelp.mVisibleAmt != 1f)
                    {
                        panelp.mVisibleAmt = 1f;
                        mAnimatedThisFrame = true;
                    }
                }
                else
                {
                    if (Animate && panelp.mVisibleAmt > 0f)
                    {
                        if (!mAnimatedThisFrame)
                        {
                            panelp.mVisibleAmt = LLMath.Lerp(panelp.mVisibleAmt, 0f, LLSmoothInterpolation.GetInterpolant(CloseTimeConstant));
                            if (panelp.mVisibleAmt < 0.001f)
                            {
                                panelp.mVisibleAmt = 0f;
                            }
                        }
                        continueAnimating = true;
                        mAnimatedThisFrame = true;
                    }
                    else if (panelp.mVisibleAmt != 0f)
                    {
                        panelp.mVisibleAmt = 0f;
                        mAnimatedThisFrame = true;
                    }
                }

                float collapseState = panelp.mCollapsed ? 1f : 0f;
                if (panelp.mCollapseAmt != collapseState)
                {
                    if (Animate)
                    {
                        if (!mAnimatedThisFrame)
                        {
                            panelp.mCollapseAmt = LLMath.Lerp(panelp.mCollapseAmt, collapseState, LLSmoothInterpolation.GetInterpolant(CloseTimeConstant));
                        }
                        if (Math.Abs(panelp.mCollapseAmt - collapseState) < 0.001f)
                        {
                            panelp.mCollapseAmt = collapseState;
                        }
                        mAnimatedThisFrame = true;
                        continueAnimating = true;
                    }
                    else
                    {
                        panelp.mCollapseAmt = collapseState;
                        mAnimatedThisFrame = true;
                    }
                }
            }

            if (mAnimatedThisFrame)
            {
                mNeedsLayout = true;
            }
            return continueAnimating;
        }

        /// <summary>LLLayoutStack::updatePanelRect: a user resize of one panel.</summary>
        public void UpdatePanelRect(LLLayoutPanel resizedPanel, LLRect newRect)
        {
            int newDim = Orientation == EOrientation.Horizontal ? newRect.Width : newRect.Height;
            int deltaPanelDim = newDim - resizedPanel.GetVisibleDim();
            if (deltaPanelDim == 0)
            {
                return;
            }

            float totalVisibleFraction = 0f;
            float deltaAutoResizeHeadroom = 0f;
            float oldAutoResizeHeadroom = 0f;

            LLLayoutPanel otherResizePanel = null;
            LLLayoutPanel followingPanel = null;

            for (int i = Panels.Count - 1; i >= 0; i--)
            {
                LLLayoutPanel panelp = Panels[i];
                if (panelp.mAutoResize)
                {
                    oldAutoResizeHeadroom += panelp.mTargetDim - panelp.GetRelevantMinDim();
                    if (panelp.Visible && !panelp.mCollapsed)
                    {
                        totalVisibleFraction += panelp.mFractionalSize;
                    }
                }
                if (panelp == resizedPanel)
                {
                    otherResizePanel = followingPanel;
                }
                if (panelp.Visible && !panelp.mCollapsed)
                {
                    followingPanel = panelp;
                }
            }

            if (resizedPanel.mAutoResize)
            {
                if (otherResizePanel == null || !otherResizePanel.mAutoResize)
                {
                    deltaAutoResizeHeadroom += deltaPanelDim;
                }
            }
            else
            {
                if (otherResizePanel == null || otherResizePanel.mAutoResize)
                {
                    deltaAutoResizeHeadroom -= deltaPanelDim;
                }
            }

            float fractionGivenUp = 0f;
            float fractionRemaining = 1f;
            float newAutoResizeHeadroom = oldAutoResizeHeadroom + deltaAutoResizeHeadroom;

            int whichPanel = 0;     // BEFORE_RESIZED_PANEL, RESIZED_PANEL, NEXT_PANEL, AFTER_RESIZED_PANEL
            foreach (LLLayoutPanel panelp in Panels)
            {
                if (!panelp.Visible || panelp.mCollapsed)
                {
                    if (panelp.mAutoResize)
                    {
                        fractionRemaining -= panelp.mFractionalSize;
                    }
                    continue;
                }

                if (panelp == resizedPanel)
                {
                    whichPanel = 1;
                }

                switch (whichPanel)
                {
                    case 0:
                        if (panelp.mAutoResize)
                        {
                            // freeze current size as fraction of overall auto_resize space
                            float fractionalAdjustmentFactor = newAutoResizeHeadroom == 0f ? 1f : oldAutoResizeHeadroom / newAutoResizeHeadroom;
                            float newFractionalSize = LLMath.Clamp(panelp.mFractionalSize * fractionalAdjustmentFactor,
                                                                   MIN_FRACTIONAL_SIZE, MAX_FRACTIONAL_SIZE);
                            fractionGivenUp -= newFractionalSize - panelp.mFractionalSize;
                            fractionRemaining -= panelp.mFractionalSize;
                            panelp.mFractionalSize = newFractionalSize;
                        }
                        break;
                    case 1:
                        if (panelp.mAutoResize)
                        {
                            // freeze new size as fraction
                            float newFractionalSize = newAutoResizeHeadroom == 0f
                                ? MAX_FRACTIONAL_SIZE
                                : LLMath.Clamp(totalVisibleFraction * (newDim - panelp.GetRelevantMinDim()) / newAutoResizeHeadroom,
                                               MIN_FRACTIONAL_SIZE, MAX_FRACTIONAL_SIZE);
                            fractionGivenUp -= newFractionalSize - panelp.mFractionalSize;
                            fractionRemaining -= panelp.mFractionalSize;
                            panelp.mFractionalSize = newFractionalSize;
                        }
                        else
                        {
                            // freeze new size as original size
                            panelp.mTargetDim = newDim;
                        }
                        whichPanel = 2;
                        break;
                    case 2:
                        if (panelp.mAutoResize)
                        {
                            fractionRemaining -= panelp.mFractionalSize;
                            if (resizedPanel.mAutoResize)
                            {
                                panelp.mFractionalSize = LLMath.Clamp(panelp.mFractionalSize + fractionGivenUp, MIN_FRACTIONAL_SIZE, MAX_FRACTIONAL_SIZE);
                                fractionGivenUp = 0f;
                            }
                            else
                            {
                                if (newAutoResizeHeadroom < 1f)
                                {
                                    newAutoResizeHeadroom = 1f;
                                }
                                float newFractionalSize = LLMath.Clamp(
                                    totalVisibleFraction * (panelp.mTargetDim - panelp.GetRelevantMinDim() + deltaAutoResizeHeadroom) / newAutoResizeHeadroom,
                                    MIN_FRACTIONAL_SIZE, MAX_FRACTIONAL_SIZE);
                                fractionGivenUp -= newFractionalSize - panelp.mFractionalSize;
                                panelp.mFractionalSize = newFractionalSize;
                            }
                        }
                        else
                        {
                            panelp.mTargetDim -= deltaPanelDim;
                        }
                        whichPanel = 3;
                        break;
                    case 3:
                        if (panelp.mAutoResize && fractionGivenUp != 0f)
                        {
                            panelp.mFractionalSize = LLMath.Clamp(panelp.mFractionalSize + (panelp.mFractionalSize / fractionRemaining) * fractionGivenUp,
                                                                  MIN_FRACTIONAL_SIZE, MAX_FRACTIONAL_SIZE);
                        }
                        break;
                }
            }
            UpdateStackLayout();
        }

        private void UpdateResizeBarLimits()
        {
            LLLayoutPanel previousVisiblePanelp = null;
            for (int i = Panels.Count - 1; i >= 0; i--)
            {
                LLLayoutPanel visiblePanelp = Panels[i];
                if (!visiblePanelp.Visible || visiblePanelp.mCollapsed)
                {
                    visiblePanelp.mResizeBar.SetVisible(false);
                    continue;
                }

                // toggle resize bars based on panel visibility, resizability, etc
                if (previousVisiblePanelp != null
                    && (visiblePanelp.mUserResize || previousVisiblePanelp.mUserResize)
                    && (visiblePanelp.mAutoResize || visiblePanelp.mUserResize)
                    && (previousVisiblePanelp.mAutoResize || previousVisiblePanelp.mUserResize))
                {
                    visiblePanelp.mResizeBar.SetVisible(true);
                    int previousPanelHeadroom = previousVisiblePanelp.GetVisibleDim() - previousVisiblePanelp.GetRelevantMinDim();
                    visiblePanelp.mResizeBar.SetResizeLimits(visiblePanelp.GetRelevantMinDim(),
                                                             visiblePanelp.GetVisibleDim() + previousPanelHeadroom);
                }
                else
                {
                    visiblePanelp.mResizeBar.SetVisible(false);
                }
                previousVisiblePanelp = visiblePanelp;
            }
        }

        /// <summary>FS:Ansariel's refreshFromSettings: applies saved sizes (the account setting changed).</summary>
        public void RefreshFromSettings(IReadOnlyList<int> dimensions)
        {
            if (!SaveSizes || dimensions == null || dimensions.Count < Panels.Count)
            {
                return;
            }
            for (int i = 0; i < Panels.Count; i++)
            {
                LLLayoutPanel panelp = Panels[i];
                int width = panelp.Rect.Width;
                int height = panelp.Rect.Height;
                int dim = dimensions[i];
                if (Orientation == EOrientation.Horizontal)
                {
                    width = dim;
                }
                else
                {
                    height = dim;
                }
                panelp.Reshape(width, height, true);
            }
            mNeedsLayout = true;
        }

        /// <summary>LLLayoutStack::postBuild.</summary>
        public void PostBuild() => UpdateStackLayout();

        protected internal override void OnPostBuild() => PostBuild();
    }
}
