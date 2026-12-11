// Part of libcrystalfrost; licensed under the GNU Lesser General Public License, version 2.1.
// Port of the geometry of llui's llscrollingpanellist.cpp (LLScrollingPanelList, "scrolling_panel_list"): panels
// stacked top down (or left to right) with padding and spacing; the list sizes itself to them and tells its parent
// (an accordion tab: "size_changes"). The panels outside the parent's rect are hidden while drawing.

using System;
using System.Collections.Generic;
using CrystalFrost.Runtime.UI.Xui;

namespace CrystalFrost.Runtime.UI.Layout
{
    /// <summary>LLScrollingPanelList.</summary>
    public class LLScrollingPanelList : LLUICtrl
    {
        public const int DEFAULT_SPACING = 6;
        public const int DEFAULT_PADDING = 2;

        private readonly List<LLView> mPanelList = new();
        private bool mIsHorizontal;
        private int mPadding;
        private int mSpacing;

        public IReadOnlyList<LLView> PanelList => mPanelList;
        public bool IsHorizontal => mIsHorizontal;
        public int Padding => mPadding;
        public int Spacing => mSpacing;

        /// <summary>LLScrollingPanelList::LLScrollingPanelList.</summary>
        protected internal override void Construct()
        {
            mIsHorizontal = PB("is_horizontal");
            mPadding = Provided("padding") ? P("padding") : DEFAULT_PADDING;
            mSpacing = Provided("spacing") ? P("spacing") : DEFAULT_SPACING;
        }

        /// <summary>LLScrollingPanelList::clearPanels.</summary>
        public void ClearPanels()
        {
            // deleteAllChildren
            for (int i = Children.Count - 1; i >= 0; i--)
            {
                RemoveChild(Children[i]);
            }
            mPanelList.Clear();
            Rearrange();
        }

        /// <summary>LLScrollingPanelList::addPanel: the list's new width (horizontal) or height.</summary>
        public int AddPanel(LLView panel, bool back = true)
        {
            if (back)
            {
                AddChild(panel);
                mPanelList.Add(panel);
            }
            else
            {
                AddChildInBack(panel);
                mPanelList.Insert(0, panel);
            }

            Rearrange();

            return mIsHorizontal ? Rect.Width : Rect.Height;
        }

        /// <summary>LLScrollingPanelList::removePanel.</summary>
        public void RemovePanel(LLView panel)
        {
            if (mPanelList.Count > 0 && mPanelList.Contains(panel))
            {
                RemoveChild(panel);
                mPanelList.Remove(panel);
                Rearrange();
            }
        }

        public void RemovePanel(int panelIndex)
        {
            if (panelIndex < 0 || panelIndex >= mPanelList.Count)
            {
                return;
            }
            RemoveChild(mPanelList[panelIndex]);
            mPanelList.RemoveAt(panelIndex);
            Rearrange();
        }

        /// <summary>LLScrollingPanelList::rearrange.</summary>
        public void Rearrange()
        {
            // Resize this view
            int newWidth, newHeight;
            if (mPanelList.Count > 0)
            {
                newWidth = newHeight = mPadding * 2;
                foreach (LLView childp in mPanelList)
                {
                    LLRect rect = childp.Rect;
                    if (mIsHorizontal)
                    {
                        newWidth += rect.Width + mSpacing;
                        newHeight = Math.Max(newHeight, rect.Height);
                    }
                    else
                    {
                        newHeight += rect.Height + mSpacing;
                        newWidth = Math.Max(newWidth, rect.Width);
                    }
                }

                if (mIsHorizontal)
                {
                    newWidth -= mSpacing;
                }
                else
                {
                    newHeight -= mSpacing;
                }
            }
            else
            {
                newWidth = newHeight = 1;
            }

            LLRect rc = Rect;
            if (mIsHorizontal || !FollowsRight)
            {
                rc.Right = rc.Left + newWidth;
            }
            if (!mIsHorizontal || !FollowsBottom)
            {
                rc.Bottom = rc.Top - newHeight;
            }

            if (rc.Right != Rect.Right || rc.Bottom != Rect.Bottom)
            {
                SetRect(rc);
                NotifySizeChanged();
            }

            // Reposition each of the child views
            int pos = mIsHorizontal ? mPadding : rc.Height - mPadding;
            foreach (LLView childp in mPanelList)
            {
                LLRect rect = childp.Rect;
                if (mIsHorizontal)
                {
                    childp.Translate(pos - rect.Left, rc.Height - mPadding - rect.Top);
                    pos += rect.Width + mSpacing;
                }
                else
                {
                    childp.Translate(mPadding - rect.Left, pos - rect.Top);
                    pos -= rect.Height + mSpacing;
                }
            }
        }

        /// <summary>LLScrollingPanelList::updatePanelVisiblilty: a panel is shown while it overlaps the parent (less
        /// the padding).</summary>
        private void UpdatePanelVisibility()
        {
            if (Parent == null)
            {
                return;
            }
            // Determine visibility of children.
            LLRect parentScreen = Parent.RectIn(null);
            var parentScreenRect = new LLRect(
                parentScreen.Left + mPadding,
                parentScreen.Bottom + Parent.Rect.Height - mPadding,
                parentScreen.Left + Parent.Rect.Width - mPadding,
                parentScreen.Bottom + mPadding);

            foreach (LLView childp in mPanelList)
            {
                LLRect screenRect = childp.RectIn(null);

                bool intersects =
                    ((screenRect.Right > parentScreenRect.Left) && (screenRect.Left < parentScreenRect.Right)) &&
                    ((screenRect.Top > parentScreenRect.Bottom) && (screenRect.Bottom < parentScreenRect.Top));

                childp.SetVisible(intersects);
            }
        }

        /// <summary>LLScrollingPanelList::draw.</summary>
        protected internal override void DrawLayout()
        {
            UpdatePanelVisibility();
            base.DrawLayout();
        }

        /// <summary>LLScrollingPanelList::notifySizeChanged.</summary>
        private void NotifySizeChanged() => NotifyParent(LLNotifyInfo.SizeChanges(Rect.Width, Rect.Height));
    }
}
