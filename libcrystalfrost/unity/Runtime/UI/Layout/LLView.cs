// Part of libcrystalfrost; licensed under the GNU Lesser General Public License, version 2.1.

using System;
using System.Collections.Generic;
using CrystalFrost.Runtime.UI.Xui;

namespace CrystalFrost.Runtime.UI.Layout
{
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

    public static class LLMath
    {
        public static int Round(float x) => (int)MathF.Floor(x + 0.5f);
        public static float Lerp(float a, float b, float u) => a + (b - a) * u;
        public static int Clamp(int v, int min, int max) => v < min ? min : (v > max ? max : v);
        public static float Clamp(float v, float min, float max) => v < min ? min : (v > max ? max : v);
    }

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

    public class LLView
    {
        public string Name;
        public string Tag;
        public XuiNode Node;
        public LLView Parent { get; private set; }
        public readonly List<LLView> Children = new();
        public Follows Follows = Follows.Left | Follows.Top;
        public object RendererData;
        public LLUIContext Ui;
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

        public void SetVisibleDirect(bool visible)
        {
            if (_visible != visible)
            {
                _visible = visible;
                Version++;
            }
        }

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

        public virtual void SetRect(LLRect rect)
        {
            if (_rect != rect)
            {
                _rect = rect;
                Version++;
            }
        }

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

        public virtual void AddChild(LLView child)
        {
            child.Parent?.RemoveChild(child);
            child.Parent = this;
            Children.Add(child);
            child.Ui ??= Ui;
        }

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

        public void SendChildToFront(LLView child)
        {
            if (child != null && child.Parent == this && Children[Children.Count - 1] != child)
            {
                Children.Remove(child);
                Children.Add(child);
                Touch();
            }
        }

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

        public virtual void Translate(int dx, int dy)
        {
            if (dx != 0 || dy != 0)
            {
                _rect.Translate(dx, dy);
                Version++;
            }
        }

        public virtual LLRect GetRequiredRect() => _rect;

        public virtual void Reshape(int width, int height, bool calledFromParent = true)
        {
            int deltaWidth = width - _rect.Width;
            int deltaHeight = height - _rect.Height;

            if (deltaWidth != 0 || deltaHeight != 0)
            {
                _rect.Right = _rect.Left + width;
                _rect.Top = _rect.Bottom + height;
                Version++;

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

        public void SetShape(LLRect newRect, bool byUser = false)
        {
            if (newRect != _rect)
            {
                HandleReshape(newRect, byUser);
            }
        }

        public virtual void HandleReshape(LLRect newRect, bool byUser)
        {
            Reshape(newRect.Width, newRect.Height);
            Translate(newRect.Left - _rect.Left, newRect.Bottom - _rect.Bottom);
        }


        protected internal virtual void Construct()
        {
        }

        protected internal virtual void InitFromParams()
        {
            LLRect required = GetRequiredRect();
            Reshape(Math.Max(_rect.Width, required.Width), Math.Max(_rect.Height, required.Height));
        }

        protected internal virtual void OnPostBuild()
        {
        }


        public void UpdateLayout()
        {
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

        protected internal virtual void DrawLayout()
        {
            DrawChildren();
        }

        protected void DrawChildren()
        {
            for (int i = 0; i < Children.Count; i++)
            {
                DrawChild(Children[i]);
            }
        }

        protected void DrawChild(LLView child, bool forceDraw = false)
        {
            if (child != null && child.Parent == this && ((child._visible && child._rect.IsValid) || forceDraw))
            {
                child.DrawLayout();
            }
        }

        public string Layout => XuiLayout ?? (Node != null ? Node.Get("layout") : "");

        public string XuiLayout;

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

        public LLRect RectIn(LLView ancestor)
        {
            LLRect r = _rect;
            for (LLView p = Parent; p != null && p != ancestor; p = p.Parent)
            {
                r.Translate(p._rect.Left, p._rect.Bottom);
            }
            return r;
        }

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
            LLRect o = other.RectIn(null);
            r.Translate(-o.Left, -o.Bottom);
            return r;
        }
    }
}
