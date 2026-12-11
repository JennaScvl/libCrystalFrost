// Part of libcrystalfrost; licensed under the GNU Lesser General Public License, version 2.1.
// Port of the geometry of llui's llflatlistview.cpp (LLFlatListView): a scroll container whose items panel stacks
// item panels top down (rearrangeItems), with the "no items" comment text. The renderer builds the item views
// (AddItem) and draws them where the list puts them.

using System;
using System.Collections.Generic;
using CrystalFrost.Runtime.UI.Xui;

namespace CrystalFrost.Runtime.UI.Layout
{
    /// <summary>LLFlatListView.</summary>
    public class LLFlatListView : LLScrollContainer
    {
        private readonly List<LLView> mItems = new();
        private readonly List<LLView> mSelected = new();
        private int mItemPad;
        private int mBorderThickness;
        private int mItemsNoScrollWidth;
        private bool mKeepSelectionVisibleOnReshape;
        private int mMagicalHackyHeightPadding;
        private LLRect mPrevNotifyParentRect;

        public LLPanel ItemsPanel { get; private set; }
        public LLViewBorder SelectedItemsBorder { get; private set; }
        public LLTextBox NoItemsCommentTextbox { get; private set; }
        public IReadOnlyList<LLView> Items => mItems;
        public LLRect ItemsRect => ItemsPanel.Rect;

        /// <summary>LLFlatListView::LLFlatListView.</summary>
        protected internal override void Construct()
        {
            base.Construct();
            mItemPad = P("item_pad");
            mKeepSelectionVisibleOnReshape = PB("keep_selection_visible_on_reshape");
            mMagicalHackyHeightPadding = P("magical_hacky_height_padding");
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

        /// <summary>LLFlatListView::reshape.</summary>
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

        /// <summary>LLFlatListView::addItem: an item panel at the bottom (or top).</summary>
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
            NotifyParentItemsRectChanged();
        }

        public void RemoveItem(LLView item)
        {
            mItems.Remove(item);
            mSelected.Remove(item);
            ItemsPanel.RemoveChild(item);
            RearrangeItems();
            NotifyParentItemsRectChanged();
        }

        /// <summary>LLFlatListView::clear.</summary>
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
            NotifyParentItemsRectChanged();
        }

        /// <summary>LLFlatListView::notifyParentItemsRectChanged: the items' (or the comment's) height to the parent
        /// ("size_changes": an accordion tab sizes itself to it).</summary>
        public void NotifyParentItemsRectChanged()
        {
            int commentHeight = 0;

            // take into account comment text height if exists
            if (NoItemsCommentTextbox != null && NoItemsCommentTextbox.Visible)
            {
                // top text padding inside the textbox is included into the height
                commentHeight = NoItemsCommentTextbox.TextPixelHeight;

                // take into account a distance from parent's top border to textbox's top
                commentHeight += Rect.Height - NoItemsCommentTextbox.Rect.Top;
            }

            LLRect reqRect = ItemsRect;

            // get maximum of items total height and comment text height
            reqRect.SetOriginAndSize(reqRect.Left, reqRect.Bottom, reqRect.Width, Math.Max(reqRect.Height, commentHeight));

            // take into account border size.
            reqRect.Stretch(GetBorderWidth());

            if (reqRect == mPrevNotifyParentRect)
            {
                return;
            }

            mPrevNotifyParentRect = reqRect;

            if (Parent != null) // dummy widgets don't have a parent
            {
                Parent.NotifyParent(LLNotifyInfo.SizeChanges(reqRect.Width, reqRect.Height + mMagicalHackyHeightPadding));
            }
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

        /// <summary>LLFlatListView::rearrangeItems.</summary>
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

        /// <summary>LLFlatListView::ensureSelectedVisible.</summary>
        public void EnsureSelectedVisible()
        {
            LLRect selectedRc = GetLastSelectedItemRect();
            if (selectedRc.IsValid)
            {
                ScrollToShowRect(selectedRc, GetContentWindowRect());
            }
        }
    }

    /// <summary>LLFlatListViewEx (llflatlistview.cpp): LLFlatListView with the "no items" / "no filtered items"
    /// messages. Its constructor adds nothing to the geometry.</summary>
    public class LLFlatListViewEx : LLFlatListView
    {
        public string NoItemsMsg => PS("no_items_msg");
        public string NoFilteredItemsMsg => PS("no_filtered_items_msg");
    }

    /// <summary>LLInventoryItemsList (newview llinventoryitemslist.cpp): an LLFlatListViewEx of inventory item
    /// panels. Its constructor adds nothing to the geometry.</summary>
    public class LLInventoryItemsList : LLFlatListViewEx
    {
    }

    /// <summary>LLWearableItemsList (newview llwearableitemslist.cpp, "wearable_items_list"): the appearance
    /// floater's outfit and wearing lists. Its constructor adds nothing to the geometry.</summary>
    public sealed class LLWearableItemsList : LLInventoryItemsList
    {
        public bool Standalone => Node == null || Node.GetBool("standalone", true);
        public bool WornIndicationEnabled => Node == null || Node.GetBool("worn_indication_enabled", true);
        public bool ShowItemWidgets => PB("show_item_widgets");
        public bool ShowCreateNew => Node == null || Node.GetBool("show_create_new", true);
        public bool ShowComplexity => PB("show_complexity");
    }

    /// <summary>LLAvatarList (llavatarlist.cpp, "avatar_list"): an LLFlatListViewEx of LLAvatarListItem panels.
    /// The items are the model's rows; its constructor adds nothing to the geometry.</summary>
    public sealed class LLAvatarList : LLFlatListViewEx
    {
        public bool ShowVoiceVolume => PB("show_voice_volume");
        public bool ShowSpeakingIndicator => Node == null || Node.GetBool("show_speaking_indicator", true);
    }
}
