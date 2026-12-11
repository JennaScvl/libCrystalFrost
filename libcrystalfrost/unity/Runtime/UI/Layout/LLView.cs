// Part of libcrystalfrost; licensed under the GNU Lesser General Public License, version 2.1.
// Port of llui's view geometry (llview.cpp / llrect.h): rectangles, follows flags and reshaping, so a Frost Glass
// window built from a Firestorm XUI layout moves and resizes its parts exactly as llui does. Geometry only: the
// renderer draws the views and handles input.

using System;
using System.Collections.Generic;
using CrystalFrost.Runtime.UI.Xui;

namespace CrystalFrost.Runtime.UI.Layout
{
    /// <summary>LLRect: integer rectangle, origin bottom-left, y up (left, top, right, bottom).</summary>
    public struct LLRect : IEquatable<LLRect>
    {
        public int Left, Top, Right, Bottom;

        public LLRect(int left, int top, int right, int bottom)
        {
            Left = left;
            Top = top;
            Right = right;
            Bottom = bottom;
        }

        public static readonly LLRect Null = new LLRect(0, 0, 0, 0);

        public int Width => Right - Left;
        public int Height => Top - Bottom;
        public bool IsEmpty => Left == Right || Bottom == Top;
        public bool IsValid => Left <= Right && Bottom <= Top;

        public static LLRect FromLeftBottom(int left, int bottom, int width, int height)
            => new LLRect(left, bottom + height, left + width, bottom);

        public static LLRect FromLeftTop(int left, int top, int width, int height)
            => new LLRect(left, top, left + width, top - height);

        public void SetLeftTopAndSize(int left, int top, int width, int height)
        {
            Left = left;
            Top = top;
            Right = left + width;
            Bottom = top - height;
        }

        public void SetOriginAndSize(int left, int bottom, int width, int height)
        {
            Left = left;
            Top = bottom + height;
            Right = left + width;
            Bottom = bottom;
        }

        public void Translate(int dx, int dy)
        {
            Left += dx;
            Right += dx;
            Top += dy;
            Bottom += dy;
        }

        /// <summary>LLRect::stretch (then makeValid).</summary>
        public void Stretch(int dx, int dy)
        {
            Left -= dx;
            Right += dx;
            Top += dy;
            Bottom -= dy;
            Left = Math.Min(Left, Right);
            Bottom = Math.Min(Bottom, Top);
        }

        public void Stretch(int delta) => Stretch(delta, delta);

        public void UnionWith(LLRect o)
        {
            Left = Math.Min(Left, o.Left);
            Right = Math.Max(Right, o.Right);
            Bottom = Math.Min(Bottom, o.Bottom);
            Top = Math.Max(Top, o.Top);
        }

        public void IntersectWith(LLRect o)
        {
            Left = Math.Max(Left, o.Left);
            Right = Math.Min(Right, o.Right);
            Bottom = Math.Max(Bottom, o.Bottom);
            Top = Math.Min(Top, o.Top);
            if (Left > Right)
            {
                Left = Right;
            }
            if (Bottom > Top)
            {
                Bottom = Top;
            }
        }

        public bool Overlaps(LLRect r) => !(Left > r.Right || Right < r.Left || Bottom > r.Top || Top < r.Bottom);

        public bool Contains(LLRect r) => Left <= r.Left && Right >= r.Right && Bottom <= r.Bottom && Top >= r.Top;

        public bool PointInRect(int x, int y) => x >= Left && x < Right && y >= Bottom && y < Top;

        public bool Equals(LLRect o) => Left == o.Left && Top == o.Top && Right == o.Right && Bottom == o.Bottom;
        public override bool Equals(object obj) => obj is LLRect r && Equals(r);
        public override int GetHashCode() => HashCode.Combine(Left, Top, Right, Bottom);
        public static bool operator ==(LLRect a, LLRect b) => a.Equals(b);
        public static bool operator !=(LLRect a, LLRect b) => !a.Equals(b);
        public override string ToString() => $"[{Left}, {Bottom}, {Width}, {Height}]";
    }

    /// <summary>
    /// The LLSD a view sends up with LLView::notifyParent, for the notifications that change geometry:
    /// {"action": "size_changes", "width", "height"} (LLScrollingPanelList, LLFlatListView, LLAccordionCtrlTab) and
    /// {"child_visibility_change": bool} (LLAccordionCtrlTab).
    /// </summary>
    public sealed class LLNotifyInfo
    {
        public string Action;
        public int Width;
        public int Height;
        public bool? ChildVisibilityChange;

        public static LLNotifyInfo SizeChanges(int width, int height)
            => new LLNotifyInfo { Action = "size_changes", Width = width, Height = height };
    }

    /// <summary>llmath helpers the layout code uses.</summary>
    public static class LLMath
    {
        /// <summary>ll_round(F32): floor(x + 0.5).</summary>
        public static int Round(float x) => (int)MathF.Floor(x + 0.5f);
        public static float Lerp(float a, float b, float u) => a + (b - a) * u;
        public static int Clamp(int v, int min, int max) => v < min ? min : (v > max ? max : v);
        public static float Clamp(float v, float min, float max) => v < min ? min : (v > max ? max : v);
    }

    /// <summary>
    /// LLSmoothInterpolation (llcriticaldamp): frame-rate independent interpolants. The host calls
    /// <see cref="UpdateInterpolants"/> once a frame with the frame's duration.
    /// </summary>
    public static class LLSmoothInterpolation
    {
        private static float sTimeDelta;

        public static void UpdateInterpolants(float deltaSeconds) => sTimeDelta = deltaSeconds;

        public static float GetInterpolant(float timeConstant)
        {
            if (timeConstant == 0f)
            {
                return 1f;
            }
            return LLMath.Clamp(1f - MathF.Pow(2f, -sTimeDelta / timeConstant), 0f, 1f);
        }
    }

    /// <summary>
    /// LLView's geometry: a rectangle in the parent's coordinates, follows flags, visibility, children in drawing order
    /// (llui's child list reversed: the last child is drawn last, on top), and llui's reshape rules.
    /// <see cref="Version"/> changes whenever the rectangle or visibility changes, so the renderer copies only what
    /// moved.
    /// <para>
    /// Views built from XUI (<see cref="XuiViewBuilder"/>) or by a widget in code (<see cref="LLUIFactory"/>) go
    /// through llui's construction sequence: the LLView constructor's part (name, rect, follows, visibility), the
    /// class's constructor body (<see cref="Construct"/>), initFromParams (<see cref="InitFromParams"/>), the parent's
    /// addChild, the XUI children, then postBuild (<see cref="OnPostBuild"/>).
    /// </para>
    /// </summary>
    public class LLView
    {
        public string Name;
        public string Tag;
        public XuiNode Node;
        public LLView Parent { get; private set; }
        public readonly List<LLView> Children = new();
        public Follows Follows = Follows.Left | Follows.Top;
        /// <summary>The renderer's object for this view (whatever it keeps there).</summary>
        public object RendererData;
        /// <summary>The metrics and settings this view lays out with (the builder's / the creating widget's).</summary>
        public LLUIContext Ui;
        /// <summary>LLView::mFromXUI.</summary>
        public bool FromXui;

        private LLRect _rect;
        private bool _visible = true;
        private bool _enabled = true;
        public int Version { get; private set; }

        public LLRect Rect => _rect;
        public LLRect LocalRect => new LLRect(0, _rect.Height, _rect.Width, 0);

        public bool Visible
        {
            get => _visible;
            set => SetVisible(value);
        }

        public virtual void SetVisible(bool visible)
        {
            if (_visible != visible)
            {
                _visible = visible;
                Version++;
            }
        }

        /// <summary>LLView::setVisibleDirect: the flag without the class's setVisible logic.</summary>
        public void SetVisibleDirect(bool visible)
        {
            if (_visible != visible)
            {
                _visible = visible;
                Version++;
            }
        }

        /// <summary>LLView::getEnabled / setEnabled (the renderer greys a disabled control).</summary>
        public bool Enabled
        {
            get => _enabled;
            set => SetEnabled(value);
        }

        public virtual void SetEnabled(bool enabled)
        {
            if (_enabled != enabled)
            {
                _enabled = enabled;
                Version++;
            }
        }

        /// <summary>LLView::isInVisibleChain.</summary>
        public bool IsInVisibleChain()
        {
            for (LLView v = this; v != null; v = v.Parent)
            {
                if (!v._visible)
                {
                    return false;
                }
            }
            return true;
        }

        /// <summary>Sets the rectangle without the reshape logic (LLView::setRect).</summary>
        public virtual void SetRect(LLRect rect)
        {
            if (_rect != rect)
            {
                _rect = rect;
                Version++;
            }
        }

        /// <summary>LLView::setOrigin.</summary>
        public void SetOrigin(int x, int y)
        {
            LLRect r = _rect;
            r.Translate(x - r.Left, y - r.Bottom);
            if (r != _rect)
            {
                _rect = r;
                Version++;
            }
        }

        public void Touch() => Version++;

        /// <summary>LLView::addChild: the child is drawn last (llui puts it at the front of its child list).</summary>
        public virtual void AddChild(LLView child)
        {
            child.Parent?.RemoveChild(child);
            child.Parent = this;
            Children.Add(child);
            child.Ui ??= Ui;
        }

        /// <summary>LLView::addChildInBack.</summary>
        public void AddChildInBack(LLView child)
        {
            AddChild(child);
            SendChildToBack(child);
        }

        public virtual void RemoveChild(LLView child)
        {
            if (child.Parent == this && Children.Remove(child))
            {
                child.Parent = null;
            }
        }

        /// <summary>LLView::sendChildToFront: drawn last.</summary>
        public void SendChildToFront(LLView child)
        {
            if (child != null && child.Parent == this && Children[Children.Count - 1] != child)
            {
                Children.Remove(child);
                Children.Add(child);
                Touch();
            }
        }

        /// <summary>LLView::sendChildToBack: drawn first.</summary>
        public void SendChildToBack(LLView child)
        {
            if (child != null && child.Parent == this && Children[0] != child)
            {
                Children.Remove(child);
                Children.Insert(0, child);
                Touch();
            }
        }

        public LLView FindChild(string name, bool recurse = true)
        {
            foreach (LLView c in Children)
            {
                if (c.Name == name)
                {
                    return c;
                }
            }
            if (recurse)
            {
                foreach (LLView c in Children)
                {
                    LLView found = c.FindChild(name, true);
                    if (found != null)
                    {
                        return found;
                    }
                }
            }
            return null;
        }

        public T FindChild<T>(string name) where T : LLView => FindChild(name) as T;

        public bool FollowsLeft => (Follows & Follows.Left) != 0;
        public bool FollowsRight => (Follows & Follows.Right) != 0;
        public bool FollowsTop => (Follows & Follows.Top) != 0;
        public bool FollowsBottom => (Follows & Follows.Bottom) != 0;

        /// <summary>LLView::translate.</summary>
        public virtual void Translate(int dx, int dy)
        {
            if (dx != 0 || dy != 0)
            {
                _rect.Translate(dx, dy);
                Version++;
            }
        }

        /// <summary>LLView::getRequiredRect.</summary>
        public virtual LLRect GetRequiredRect() => _rect;

        /// <summary>LLView::notifyParent: passed up to the parent (classes that handle a notification override it).</summary>
        public virtual int NotifyParent(LLNotifyInfo info) => Parent != null ? Parent.NotifyParent(info) : 0;

        /// <summary>LLView::reshape: resize, and move / resize the children by their follows flags.</summary>
        public virtual void Reshape(int width, int height, bool calledFromParent = true)
        {
            int deltaWidth = width - _rect.Width;
            int deltaHeight = height - _rect.Height;

            if (deltaWidth != 0 || deltaHeight != 0)
            {
                _rect.Right = _rect.Left + width;
                _rect.Top = _rect.Bottom + height;
                Version++;

                // llui walks its child list front to back: the newest child first
                for (int i = Children.Count - 1; i >= 0; i--)
                {
                    if (i >= Children.Count)
                    {
                        continue;
                    }
                    LLView viewp = Children[i];
                    LLRect childRect = viewp._rect;

                    if (viewp.FollowsRight && viewp.FollowsLeft)
                    {
                        childRect.Right += deltaWidth;
                    }
                    else if (viewp.FollowsRight)
                    {
                        childRect.Left += deltaWidth;
                        childRect.Right += deltaWidth;
                    }

                    if (viewp.FollowsTop && viewp.FollowsBottom)
                    {
                        childRect.Top += deltaHeight;
                    }
                    else if (viewp.FollowsTop)
                    {
                        childRect.Top += deltaHeight;
                        childRect.Bottom += deltaHeight;
                    }

                    int dx = childRect.Left - viewp._rect.Left;
                    int dy = childRect.Bottom - viewp._rect.Bottom;
                    viewp.Translate(dx, dy);
                    if (childRect.Width != viewp._rect.Width || childRect.Height != viewp._rect.Height)
                    {
                        viewp.Reshape(childRect.Width, childRect.Height);
                    }
                }
            }

            if (!calledFromParent && Parent != null)
            {
                Parent.Reshape(Parent._rect.Width, Parent._rect.Height, false);
            }
        }

        /// <summary>LLView::setShape.</summary>
        public void SetShape(LLRect newRect, bool byUser = false)
        {
            if (newRect != _rect)
            {
                HandleReshape(newRect, byUser);
            }
        }

        /// <summary>LLView::handleReshape.</summary>
        public virtual void HandleReshape(LLRect newRect, bool byUser)
        {
            Reshape(newRect.Width, newRect.Height);
            Translate(newRect.Left - _rect.Left, newRect.Bottom - _rect.Bottom);
        }

        // ---- llui's construction sequence (see the class comment) ----

        /// <summary>The class's C++ constructor body: its own state from <see cref="Node"/> and its code-made children.</summary>
        protected internal virtual void Construct()
        {
        }

        /// <summary>LLView::initFromParams: reshape to at least the required size.</summary>
        protected internal virtual void InitFromParams()
        {
            LLRect required = GetRequiredRect();
            Reshape(Math.Max(_rect.Width, required.Width), Math.Max(_rect.Height, required.Height));
        }

        /// <summary>postBuild (after the XUI children were built).</summary>
        protected internal virtual void OnPostBuild()
        {
        }

        // ---- the frame ----

        /// <summary>
        /// The layout llui does each frame before the renderer reads the geometry: LLAccordionCtrl::updateClass (the
        /// pending arranges), LLLayoutStack::updateClass (every
        /// layout stack under this view, shown or not), then the draw pass's layout (<see cref="DrawLayout"/>: layout
        /// stacks, tab buttons, scroll bars, column headers, text reflow ... of the views llui would draw).
        /// </summary>
        public void UpdateLayout()
        {
            // LLViewerWindow::updateUI: the accordions' postponed arranges, then the layout stacks
            LLAccordionCtrl.UpdateClass();
            UpdateLayoutStacks(this);
            if (_visible)
            {
                DrawLayout();
            }
        }

        private static void UpdateLayoutStacks(LLView view)
        {
            if (view is LLLayoutStack stack)
            {
                stack.UpdateClass();
            }
            for (int i = 0; i < view.Children.Count; i++)
            {
                UpdateLayoutStacks(view.Children[i]);
            }
        }

        /// <summary>
        /// The geometry side of the view's draw(): LLView::draw draws its children back to front (here: in order),
        /// the shown ones with a valid rectangle (LLView::drawChildren). Widgets whose draw() lays out override this.
        /// </summary>
        protected internal virtual void DrawLayout()
        {
            DrawChildren();
        }

        /// <summary>LLView::drawChildren.</summary>
        protected void DrawChildren()
        {
            for (int i = 0; i < Children.Count; i++)
            {
                DrawChild(Children[i]);
            }
        }

        /// <summary>LLView::drawChild.</summary>
        protected void DrawChild(LLView child, bool forceDraw = false)
        {
            if (child != null && child.Parent == this && ((child._visible && child._rect.IsValid) || forceDraw))
            {
                child.DrawLayout();
            }
        }

        /// <summary>LLView::getLayout: the "layout" parameter, else the parent's (applyXUILayout resolves it into the
        /// widget's parameters; the builder sets <see cref="XuiLayout"/>).</summary>
        public string Layout => XuiLayout ?? (Node != null ? Node.Get("layout") : "");

        /// <summary>The layout applyXUILayout resolved for this view (null: its own parameter).</summary>
        public string XuiLayout;

        /// <summary>get_last_child_rect (llview.cpp): the rect of the newest child built from XUI.</summary>
        private static bool GetLastChildRect(LLView parent, ref LLRect rect)
        {
            for (int i = parent.Children.Count - 1; i >= 0; i--)
            {
                if (parent.Children[i].FromXui)
                {
                    rect = parent.Children[i]._rect;
                    return true;
                }
            }
            return false;
        }

        private struct RectParam
        {
            public int Value;
            public bool Provided;

            public RectParam(IReadOnlyDictionary<string, string> attrs, string key)
            {
                Provided = attrs.TryGetValue(key, out string v)
                           && float.TryParse(v, System.Globalization.NumberStyles.Float,
                                             System.Globalization.CultureInfo.InvariantCulture, out float f);
                Value = Provided ? (int)float.Parse(v, System.Globalization.CultureInfo.InvariantCulture) : 0;
            }

            public void Set(int value, bool provided)
            {
                Value = value;
                Provided = provided;
            }
        }

        /// <summary>
        /// LLView::applyXUILayout(p, parent) and the rect the parameters then make (ParamValue&lt;LLRect&gt;::
        /// updateValueFromBlock), for a widget laid out against the live <paramref name="parent"/>: its local rect,
        /// its layout, and its newest from-XUI child (get_last_child_rect). <paramref name="layout"/> is the
        /// widget's layout afterwards (its own, else the parent's).
        /// </summary>
        public static LLRect ApplyXuiLayout(IReadOnlyDictionary<string, string> attrs, LLView parent, out string layout)
        {
            const int VPAD = 4;
            const int MIN_WIDGET_HEIGHT = 10;

            layout = attrs.TryGetValue("layout", out string l) ? l : "";
            // *NOTE:  This will confuse export of floater/panel coordinates unless
            // the default is also "topleft".  JC
            if (string.IsNullOrEmpty(layout))
            {
                layout = parent.Layout;
            }
            LLRect layoutRect = parent.LocalRect;

            // overwrite uninitialized rect params, using context
            LLRect defaultRect = parent.LocalRect;
            bool layoutTopleft = layout == "topleft";

            var left = new RectParam(attrs, "left");
            var right = new RectParam(attrs, "right");
            var top = new RectParam(attrs, "top");
            var bottom = new RectParam(attrs, "bottom");
            var width = new RectParam(attrs, "width");
            var height = new RectParam(attrs, "height");
            var bottomDelta = new RectParam(attrs, "bottom_delta");
            var topPad = new RectParam(attrs, "top_pad");
            var topDelta = new RectParam(attrs, "top_delta");
            var leftDelta = new RectParam(attrs, "left_delta");
            var leftPad = new RectParam(attrs, "left_pad");

            // convert negative or centered coordinates to parent relative values
            // Note: some of this logic matches the logic in TypedParam<LLRect>::setValueFromBlock()
            if (left.Provided)
            {
                left.Value += left.Value >= 0 ? layoutRect.Left : layoutRect.Right;
            }
            if (right.Provided)
            {
                right.Value += right.Value >= 0 ? layoutRect.Left : layoutRect.Right;
            }
            if (bottom.Provided)
            {
                bottom.Value += bottom.Value >= 0 ? layoutRect.Bottom : layoutRect.Top;
                if (layoutTopleft)
                {
                    //invert top to bottom
                    bottom.Value = layoutRect.Bottom + layoutRect.Top - bottom.Value;
                }
            }
            if (top.Provided)
            {
                top.Value += top.Value >= 0 ? layoutRect.Bottom : layoutRect.Top;
                if (layoutTopleft)
                {
                    //invert top to bottom
                    top.Value = layoutRect.Bottom + layoutRect.Top - top.Value;
                }
            }

            // DEPRECATE: automatically fall back to height of MIN_WIDGET_HEIGHT pixels
            if (!height.Provided && !top.Provided && height.Value == 0)
            {
                height.Set(MIN_WIDGET_HEIGHT, true);
            }

            defaultRect.Translate(0, defaultRect.Height);

            // If there was a recently constructed child, use its rectangle
            GetLastChildRect(parent, ref defaultRect);

            if (layoutTopleft)
            {
                // Invert the sense of bottom_delta for topleft layout
                if (bottomDelta.Provided)
                {
                    bottomDelta.Value = -bottomDelta.Value;
                }
                else if (topPad.Provided)
                {
                    bottomDelta.Set(-(height.Value + topPad.Value), true);
                }
                else if (topDelta.Provided)
                {
                    bottomDelta.Set(-(topDelta.Value + height.Value - defaultRect.Height), true);
                }
                else if (!leftDelta.Provided && !leftPad.Provided)
                {
                    // set default position is just below last rect
                    bottomDelta.Set(-(height.Value + VPAD), false);
                }
                else
                {
                    bottomDelta.Set(0, false);
                }

                // default to same left edge
                if (!leftDelta.Provided)
                {
                    leftDelta.Set(0, false);
                }
                if (leftPad.Provided)
                {
                    // left_pad is based on prior widget's right edge
                    leftDelta.Set(leftPad.Value + defaultRect.Width, false);
                }
                defaultRect.Translate(leftDelta.Value, bottomDelta.Value);
            }
            else
            {
                // set default position is just below last rect
                if (!bottomDelta.Provided)
                {
                    bottomDelta.Set(-(height.Value + VPAD), false);
                }
                if (!leftDelta.Provided)
                {
                    leftDelta.Set(0, false);
                }
                defaultRect.Translate(leftDelta.Value, bottomDelta.Value);
            }

            // this handles case where *both* x and x_delta are provided
            // ignore x in favor of default x + x_delta
            if (bottomDelta.Provided)
            {
                bottom.Set(0, false);
            }
            if (leftDelta.Provided)
            {
                left.Set(0, false);
            }

            // selectively apply rectangle defaults, making sure that
            // params are not flagged as having been "provided"
            // as rect params are overconstrained and rely on provided flags
            if (!left.Provided)
            {
                left.Set(defaultRect.Left, false);
            }
            if (!bottom.Provided)
            {
                bottom.Set(defaultRect.Bottom, false);
            }
            if (!top.Provided)
            {
                top.Set(defaultRect.Top, false);
            }
            if (!right.Provided)
            {
                right.Set(defaultRect.Right, false);
            }
            if (!width.Provided)
            {
                width.Set(defaultRect.Width, false);
            }
            if (!height.Provided)
            {
                height.Set(defaultRect.Height, false);
            }

            // ParamValue<LLRect>::updateValueFromBlock
            var r = new LLRect();
            if (left.Provided && right.Provided)
            {
                r.Left = left.Value;
                r.Right = right.Value;
            }
            else if (width.Provided)
            {
                if (right.Provided)
                {
                    r.Right = right.Value;
                    r.Left = right.Value - width.Value;
                }
                else
                {
                    r.Left = left.Value;
                    r.Right = left.Value + width.Value;
                }
            }
            else
            {
                r.Left = left.Value;
                r.Right = right.Value;
            }
            if (bottom.Provided && top.Provided)
            {
                r.Bottom = bottom.Value;
                r.Top = top.Value;
            }
            else if (height.Provided)
            {
                if (top.Provided)
                {
                    r.Top = top.Value;
                    r.Bottom = top.Value - height.Value;
                }
                else
                {
                    r.Bottom = bottom.Value;
                    r.Top = bottom.Value + height.Value;
                }
            }
            else
            {
                r.Bottom = bottom.Value;
                r.Top = top.Value;
            }
            return r;
        }

        /// <summary>The rectangle in an ancestor's coordinates (null ancestor: the root's parent).</summary>
        public LLRect RectIn(LLView ancestor)
        {
            LLRect r = _rect;
            for (LLView p = Parent; p != null && p != ancestor; p = p.Parent)
            {
                r.Translate(p._rect.Left, p._rect.Bottom);
            }
            return r;
        }

        /// <summary>LLView::localRectToOtherView.</summary>
        public LLRect LocalRectToOtherView(LLRect local, LLView other)
        {
            LLRect r = local;
            for (LLView v = this; v != null; v = v.Parent)
            {
                if (v == other)
                {
                    return r;
                }
                r.Translate(v._rect.Left, v._rect.Bottom);
            }
            // into the other view: subtract its screen origin
            LLRect o = other.RectIn(null);
            r.Translate(-o.Left, -o.Bottom);
            return r;
        }
    }
}
