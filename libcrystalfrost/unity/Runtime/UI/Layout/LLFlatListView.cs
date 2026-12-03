// Part of libcrystalfrost; licensed under the GNU Lesser General Public License, version 2.1.

using System;
using System.Collections.Generic;
using CrystalFrost.Runtime.UI.Xui;

namespace CrystalFrost.Runtime.UI.Layout
{
    public class LLFlatListView : LLScrollContainer
    {
        private readonly List<LLView> mItems = new();
        private readonly List<LLView> mSelected = new();
        private int mItemPad;
        private int mBorderThickness;
        private int mItemsNoScrollWidth;
        private bool mKeepSelectionVisibleOnReshape;

        public LLPanel ItemsPanel { get; private set; }
        public LLViewBorder SelectedItemsBorder { get; private set; }
        public LLTextBox NoItemsCommentTextbox { get; private set; }
        public IReadOnlyList<LLView> Items => mItems;
        public LLRect ItemsRect => ItemsPanel.Rect;

        protected internal override void Construct()
        {
            base.Construct();
            mItemPad = P("item_pad");
            mKeepSelectionVisibleOnReshape = PB("keep_selection_visible_on_reshape");
            mBorderThickness = GetBorderWidth();

            LLRect scrollRect = Rect;
            SetItemsNoScrollWidth(scrollRect.Width);
            LLRect itemsRect = LLRect.FromLeftTop(mBorderThickness, scrollRect.Height - mBorderThickness, mItemsNoScrollWidth, 0);

            ItemsPanel = LLUIFactory.Create<LLPanel>(new LLUIParams("panel") { Rect = itemsRect }, Ui);
            AddChild(ItemsPanel);

            //we don't need to stretch in vertical direction on reshaping by a parent
            //no bottom following!
            ItemsPanel.Follows = Follows.Left | Follows.Right | Follows.Top;

            var bp = new LLUIParams("view_border")
            {
                Name = "scroll border",
                Rect = GetLastSelectedItemRect(),
                Visible = false,
            };
            bp.Set("bevel_style", "in");
            SelectedItemsBorder = LLUIFactory.Create<LLViewBorder>(bp, Ui);
            ItemsPanel.AddChild(SelectedItemsBorder);

            // create textbox for "No Items" comment text
            var tp = new LLUIParams("text");
            tp.From(Node, "no_items_text.");
            if (!HasRect(tp))
            {
                LLRect commentRect = Rect;
                commentRect.SetOriginAndSize(0, 0, commentRect.Width, commentRect.Height);
                commentRect.Stretch(-GetBorderWidth());
                tp.Rect = commentRect;
            }
            tp.Set("border_visible", false);
            if (!tp.Has("follows"))
            {
                tp.FollowsFlags = Follows.All;
            }
            NoItemsCommentTextbox = LLUIFactory.Create<LLTextBox>(tp, Ui, this);
        }

        private static bool HasRect(LLUIParams p)
            => p.Has("left") || p.Has("right") || p.Has("top") || p.Has("bottom") || p.Has("width") || p.Has("height");

        private void SetItemsNoScrollWidth(int newWidth) => mItemsNoScrollWidth = newWidth - 2 * mBorderThickness;

        private LLRect GetLastSelectedItemRect() => mSelected.Count == 0 ? LLRect.Null : mSelected[mSelected.Count - 1].Rect;

        public override void Reshape(int width, int height, bool calledFromParent = true)
        {
            int delta = height - Rect.Height;
            LLRect selectedRc = GetLastSelectedItemRect();
            bool keepSelectionVisible = false;
            if (delta != 0 && mKeepSelectionVisibleOnReshape && selectedRc.IsValid && ItemsPanel != null)
            {
                LLRect visibleRc = GetVisibleContentRect();
                keepSelectionVisible = visibleRc.Overlaps(selectedRc);
            }

            base.Reshape(width, height, calledFromParent);

            if (ItemsPanel == null)
            {
                return;
            }
            SetItemsNoScrollWidth(width);
            RearrangeItems();

            if (keepSelectionVisible)
            {
                EnsureSelectedVisible();
            }
        }

        public void AddItem(LLView item, bool atTop = false)
        {
            if (atTop)
            {
                mItems.Insert(0, item);
            }
            else
            {
                mItems.Add(item);
            }
            ItemsPanel.AddChild(item);
            RearrangeItems();
        }

        public void RemoveItem(LLView item)
        {
            mItems.Remove(item);
            mSelected.Remove(item);
            ItemsPanel.RemoveChild(item);
            RearrangeItems();
        }

        public void Clear()
        {
            foreach (LLView item in mItems)
            {
                ItemsPanel.RemoveChild(item);
            }
            mItems.Clear();
            mSelected.Clear();
            // also set items panel height to zero. Reshape it to allow reshaping of non-item children
            LLRect rc = ItemsPanel.Rect;
            rc.Bottom = rc.Top;
            ItemsPanel.Reshape(rc.Width, rc.Height);
            ItemsPanel.SetRect(rc);
            SetNoItemsCommentVisible(true);
        }

        public void SetSelected(LLView item, bool selected)
        {
            mSelected.Remove(item);
            if (selected)
            {
                mSelected.Add(item);
            }
            SelectedItemsBorder.SetRect(Stretched(GetLastSelectedItemRect(), -1));
        }

        private static LLRect Stretched(LLRect r, int d)
        {
            r.Stretch(d);
            return r;
        }

        private void SetNoItemsCommentVisible(bool visible) => NoItemsCommentTextbox?.SetVisible(visible);

        public void RearrangeItems()
        {
            int scrollbarSize = UiOrDefault.Settings.UIScrollbarSize;

            SetNoItemsCommentVisible(mItems.Count == 0);

            if (mItems.Count == 0)
            {
                return;
            }

            //calculating required height - assuming items can be of different height
            //list should accommodate all its items
            int height = 0;
            int invisibleChildrenCount = 0;
            foreach (LLView item in mItems)
            {
                // skip invisible child
                if (!item.Visible)
                {
                    ++invisibleChildrenCount;
                    continue;
                }
                height += item.Rect.Height;
            }

            // add paddings between items, excluding invisible ones
            height += mItemPad * (mItems.Count - invisibleChildrenCount - 1);

            LLRect rc = ItemsPanel.Rect;
            int width = mItemsNoScrollWidth;

            // update width to avoid horizontal scrollbar
            if (height > Rect.Height - 2 * mBorderThickness)
            {
                width -= scrollbarSize;
            }

            //changes the bottom, end of the list goes down in the scroll container
            rc.SetLeftTopAndSize(rc.Left, rc.Top, width, height);
            ItemsPanel.SetRect(rc);

            //reshaping items
            int itemNewTop = height;
            foreach (LLView item in mItems)
            {
                // skip invisible child
                if (!item.Visible)
                {
                    continue;
                }
                LLRect r = item.Rect;
                r.SetLeftTopAndSize(r.Left, itemNewTop, width, r.Height);
                item.Reshape(r.Width, r.Height);
                item.SetRect(r);

                // move top for next item in list
                itemNewTop -= r.Height + mItemPad;
            }

            // Stretch selected item rect to ensure it won't be clipped
            SelectedItemsBorder.SetRect(Stretched(GetLastSelectedItemRect(), -1));
        }

        public void EnsureSelectedVisible()
        {
            LLRect selectedRc = GetLastSelectedItemRect();
            if (selectedRc.IsValid)
            {
                ScrollToShowRect(selectedRc, GetContentWindowRect());
            }
        }
    }

    public class LLFlatListViewEx : LLFlatListView
    {
        public string NoItemsMsg => PS("no_items_msg");
        public string NoFilteredItemsMsg => PS("no_filtered_items_msg");
    }

    public sealed class LLAvatarList : LLFlatListViewEx
    {
        public bool ShowVoiceVolume => PB("show_voice_volume");
        public bool ShowSpeakingIndicator => Node == null || Node.GetBool("show_speaking_indicator", true);
    }
}
