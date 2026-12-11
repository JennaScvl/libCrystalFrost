// Part of libcrystalfrost; licensed under the GNU Lesser General Public License, version 2.1.
// llui's menu geometry (indra/llui/llmenugl.cpp), for menus whose items the library publishes (the menu bar's
// "menubar" channel, port/cf_menubar_model.h): the items' nominal sizes, LLMenuGL::arrange (vertical menus with the
// spillover "More" branch and scrolling, horizontal menus), LLMenuBarGL::arrange, where a drop-down
// (LLMenuItemBranchDownGL::openMenu) and a submenu (LLMenuItemBranchGL::openMenu) open, and LLMenuGL's keyboard
// navigation (highlightNextItem / highlightPrevItem, jump keys). Rects are llui's: pixels, origin bottom-left, each
// item's rect in its menu, each menu's rect in the menu holder.

using System;
using System.Collections.Generic;

namespace CrystalFrost.Runtime.UI.Layout
{
    public enum LLMenuItemKind
    {
        Call,
        Check,
        Branch,             // LLMenuItemBranchGL: a submenu in a menu
        BranchDown,         // LLMenuItemBranchDownGL: a menu in the bar
        Separator,
        VerticalSeparator,  // LLMenuItemVerticalSeparatorGL ("|", in a horizontal menu)
        Spillover,          // LLMenuGL::createSpilloverBranch's "More" branch
        ScrollUp,           // LLMenuScrollItem
        ScrollDown,
        TearOff,            // LLMenuItemTearOffGL: the first item of a menu that can tear off
    }

    /// <summary>An item of a menu (LLMenuItemGL and its subclasses), with the library's published state.</summary>
    public sealed class LLMenuItemGL
    {
        // llmenugl.cpp constants
        public const int LEFT_PAD_PIXELS = 3;
        public const int LEFT_WIDTH_PIXELS = 15;
        public const int LEFT_PLAIN_PIXELS = LEFT_PAD_PIXELS + LEFT_WIDTH_PIXELS;
        public const int RIGHT_PAD_PIXELS = 7;
        public const int RIGHT_WIDTH_PIXELS = 15;
        public const int RIGHT_PLAIN_PIXELS = RIGHT_PAD_PIXELS + RIGHT_WIDTH_PIXELS;
        public const int PLAIN_PAD_PIXELS = LEFT_PAD_PIXELS + LEFT_WIDTH_PIXELS + RIGHT_PAD_PIXELS + RIGHT_WIDTH_PIXELS;
        public const int BRIEF_PAD_PIXELS = 2;
        public const int SEPARATOR_HEIGHT_PIXELS = 8;
        public const int TEAROFF_SEPARATOR_HEIGHT_PIXELS = 10;
        public const int MENU_ITEM_PADDING = 4;
        public const int LABEL_BOTTOM_PAD_PIXELS = 1;
        public const string BOOLEAN_TRUE_PREFIX = "✔";
        public const string BRANCH_SUFFIX = "▸";

        public string Name = "";
        public LLMenuItemKind Kind;
        public string Label = "";
        /// <summary>mDrawAccelLabel (LLKeyboard::stringFromAccelerator), "" for none.</summary>
        public string Accel = "";
        /// <summary>The jump key (upper case), '\0' for none.</summary>
        public char Jump;
        public string Font = "SansSerifSmall";
        public bool Italic;
        public bool Brief;
        public bool Visible = true;
        public bool Enabled = true;
        public bool Checked;
        public bool Unported;
        /// <summary>The status bar's menu search matched it (SearchableControl::getHighlighted: drawn highlighted).</summary>
        public bool Found;
        /// <summary>The submenu of a Branch / BranchDown / Spillover item.</summary>
        public LLMenuGL Branch;
        /// <summary>The menu the item belongs to (its path's parent).</summary>
        public LLMenuGL Menu;
        /// <summary>The menu that shows it after arrange: <see cref="Menu"/>, or its spillover "More" menu.</summary>
        public LLMenuGL ShownIn;
        /// <summary>The item's rect in its menu (set by the menu's arrange).</summary>
        public LLRect Rect;
        /// <summary>Scrolled out of view (LLMenuGL::arrange moves such items right of the menu region).</summary>
        public bool ScrolledOut;
        /// <summary>The renderer's visual.</summary>
        public object RendererData;

        public bool IsSeparator => Kind == LLMenuItemKind.Separator || Kind == LLMenuItemKind.VerticalSeparator;
        public bool IsBranch => Kind == LLMenuItemKind.Branch || Kind == LLMenuItemKind.BranchDown || Kind == LLMenuItemKind.Spillover;

        /// <summary>LLMenuItemGL::getNominalHeight (LLMenuItemSeparatorGL: SEPARATOR_HEIGHT_PIXELS).</summary>
        public int NominalHeight(LLUIContext ui)
        {
            if (Kind == LLMenuItemKind.Separator)
            {
                return SEPARATOR_HEIGHT_PIXELS;
            }
            if (Kind == LLMenuItemKind.TearOff)
            {
                return TEAROFF_SEPARATOR_HEIGHT_PIXELS;
            }
            return ui.LineHeight(Font) + MENU_ITEM_PADDING;
        }

        /// <summary>LLMenuItemGL::getNominalWidth (LLMenuItemBranchDownGL's own for the bar's menus).</summary>
        public int NominalWidth(LLUIContext ui)
        {
            if (Kind == LLMenuItemKind.BranchDown)
            {
                return LEFT_PAD_PIXELS + LEFT_WIDTH_PIXELS + RIGHT_PAD_PIXELS + ui.TextWidth(Label, Font);
            }
            int width = Brief ? BRIEF_PAD_PIXELS : PLAIN_PAD_PIXELS;
            if (!string.IsNullOrEmpty(Accel))
            {
                width += Menu != null ? Menu.ShortcutPad : 0;
                width += ui.TextWidth(Accel, Font);
            }
            width += ui.TextWidth(Label, Font);
            return width;
        }

        /// <summary>LLMenuItemGL::getEnabled as keyboard navigation sees it (separators are never highlighted).</summary>
        public bool Selectable => Visible && Enabled && !IsSeparator;

        /// <summary>The item's path of names from the bar down (the "menubar" channel's paths).</summary>
        public List<string> Path()
        {
            var path = new List<string>();
            LLMenuItemGL item = this;
            while (item != null)
            {
                path.Insert(0, item.Name);
                item = item.Menu?.ParentItem;
            }
            return path;
        }
    }

    /// <summary>A menu (LLMenuGL): its items and llui's arrange.</summary>
    public class LLMenuGL
    {
        public string Name = "";
        public string Label = "";
        public readonly List<LLMenuItemGL> Items = new();
        public bool HorizontalLayout;
        public bool Scrollable;
        public int MaxScrollableItems = int.MaxValue;
        /// <summary>mPreferredWidth (-1: none).</summary>
        public int PreferredWidth = -1;
        public int ShortcutPad = 15;
        public bool KeepFixedSize;
        /// <summary>LLMenuGL::getCanTearOff: its first item is the tear-off item.</summary>
        public bool CanTearOff;
        public string Font = "SansSerifSmall";
        /// <summary>The item that opens this menu (null for the bar).</summary>
        public LLMenuItemGL ParentItem;
        /// <summary>The menu's rect in the menu holder (after arrange and the opener's placement).</summary>
        public LLRect Rect;
        public bool Visible;
        /// <summary>The highlighted item (LLMenuGL::getHighlightedItem), or null.</summary>
        public LLMenuItemGL Highlighted;
        /// <summary>The renderer's visual.</summary>
        public object RendererData;

        // LLMenuGL::arrange's spillover and scrolling state
        public LLMenuItemGL SpilloverBranch { get; private set; }
        public LLMenuItemGL ArrowUp { get; private set; }
        public LLMenuItemGL ArrowDown { get; private set; }
        public LLMenuItemGL FirstVisibleItem;
        /// <summary>The items arrange shows, in order: the menu's own visible items, then the spillover branch.</summary>
        public readonly List<LLMenuItemGL> Shown = new();

        public void Add(LLMenuItemGL item)
        {
            item.Menu = this;
            Items.Add(item);
            if (item.Branch != null)
            {
                item.Branch.ParentItem = item;
            }
        }

        /// <summary>
        /// LLMenuGL::arrange: sizes the menu from its visible items and sets every item's rect. Items that don't fit
        /// in <paramref name="menuRegion"/> move into a "More" spillover branch (or the menu scrolls, when
        /// scrollable). The menu keeps its top left corner.
        /// </summary>
        public virtual void Arrange(LLUIContext ui, LLRect menuRegion, string moreLabel = "More")
        {
            LLRect initial = Rect;
            int width = 0;
            int height = LLMenuItemGL.MENU_ITEM_PADDING;
            Shown.Clear();
            SpilloverBranch = null;
            foreach (LLMenuItemGL item in Items)
            {
                item.ScrolledOut = false;
            }

            if (Items.Count > 0)
            {
                int maxWidth = menuRegion.Width;
                int maxHeight = menuRegion.Height;
                int spilloverWidth = LLMenuItemGL.PLAIN_PAD_PIXELS + ui.TextWidth(moreLabel, "SansSerif");
                int spilloverHeight = ui.LineHeight("SansSerif") + LLMenuItemGL.MENU_ITEM_PADDING;

                int firstVisibleIndex = -1;
                int firstHiddenIndex = -1;
                int heightBeforeFirstVisible = -1;
                int visibleItemsHeight = 0;
                int scrollableCount = 0;
                List<LLMenuItemGL> spilled = null;

                if (HorizontalLayout)
                {
                    for (int i = 0; i < Items.Count; i++)
                    {
                        LLMenuItemGL item = Items[i];
                        if (!item.Visible)
                        {
                            continue;
                        }
                        if (width + item.NominalWidth(ui) > maxWidth - spilloverWidth)
                        {
                            spilled = Items.GetRange(i, Items.Count - i);
                            CreateSpillover(moreLabel, spilled);
                            height = Math.Max(height, SpilloverBranch.NominalHeight(ui));
                            width += SpilloverBranch.NominalWidth(ui);
                            break;
                        }
                        height = Math.Max(height, item.NominalHeight(ui));
                        width += item.NominalWidth(ui);
                        Shown.Add(item);
                    }
                }
                else
                {
                    for (int i = 0; i < Items.Count; i++)
                    {
                        LLMenuItemGL item = Items[i];
                        if (!item.Visible)
                        {
                            continue;
                        }
                        if (!Scrollable && height + item.NominalHeight(ui) > maxHeight - spilloverHeight)
                        {
                            // don't show only one item
                            int visibleItems = 0;
                            for (int j = i; j < Items.Count; j++)
                            {
                                if (Items[j].Visible)
                                {
                                    visibleItems++;
                                }
                            }
                            if (visibleItems > 1)
                            {
                                spilled = Items.GetRange(i, Items.Count - i);
                                CreateSpillover(moreLabel, spilled);
                                height += SpilloverBranch.NominalHeight(ui);
                                width = Math.Max(width, SpilloverBranch.NominalWidth(ui));
                                break;
                            }
                        }

                        height += item.NominalHeight(ui);
                        width = Math.Max(width, item.NominalWidth(ui));
                        Shown.Add(item);

                        if (Scrollable)
                        {
                            if (FirstVisibleItem == null)
                            {
                                FirstVisibleItem = item;
                            }
                            if (item == FirstVisibleItem)
                            {
                                heightBeforeFirstVisible = height - item.NominalHeight(ui);
                                firstVisibleIndex = Shown.Count - 1;
                                scrollableCount = 0;
                            }
                            if (heightBeforeFirstVisible != -1 && visibleItemsHeight == 0
                                && (++scrollableCount > MaxScrollableItems
                                    || height - heightBeforeFirstVisible > maxHeight - spilloverHeight * 2))
                            {
                                firstHiddenIndex = Shown.Count - 1;
                                visibleItemsHeight = height - heightBeforeFirstVisible - item.NominalHeight(ui);
                                scrollableCount--;
                            }
                        }
                    }

                    if (PreferredWidth >= 0)
                    {
                        width = Math.Min(PreferredWidth, maxWidth);
                    }

                    if (Scrollable && firstVisibleIndex >= 0)
                    {
                        int maxItemsHeight = maxHeight - spilloverHeight * 2;
                        if (visibleItemsHeight == 0)
                        {
                            visibleItemsHeight = height - heightBeforeFirstVisible;
                        }
                        // Fix mFirstVisibleItem if it doesn't allow showing all the items that fit
                        if (visibleItemsHeight < maxItemsHeight && scrollableCount < MaxScrollableItems)
                        {
                            int tmp = firstVisibleIndex;
                            int idx = firstVisibleIndex;
                            while (visibleItemsHeight < maxItemsHeight && scrollableCount < MaxScrollableItems && idx > 0)
                            {
                                tmp = idx;
                                idx--;
                                visibleItemsHeight += Shown[idx].NominalHeight(ui);
                                heightBeforeFirstVisible -= Shown[idx].NominalHeight(ui);
                                scrollableCount++;
                            }
                            // Roll back one item that doesn't fit
                            if (visibleItemsHeight > maxItemsHeight)
                            {
                                visibleItemsHeight -= Shown[idx].NominalHeight(ui);
                                heightBeforeFirstVisible += Shown[idx].NominalHeight(ui);
                                scrollableCount--;
                                idx = tmp;
                            }
                            firstVisibleIndex = idx;
                            FirstVisibleItem = Shown[idx];
                        }
                    }
                }

                if (SpilloverBranch != null)
                {
                    Shown.Add(SpilloverBranch);
                }

                int curHeight = Math.Min(maxHeight, height);
                bool scrolling = Scrollable && firstVisibleIndex >= 0
                    && (heightBeforeFirstVisible > LLMenuItemGL.MENU_ITEM_PADDING
                        || heightBeforeFirstVisible + visibleItemsHeight < height);
                if (scrolling)
                {
                    // Reserving 2 extra slots for arrow items
                    curHeight = visibleItemsHeight + spilloverHeight * 2;
                }

                Rect = new LLRect(Rect.Left, Rect.Top, Rect.Left + width, Rect.Top - curHeight);

                int curWidth = 0;
                bool hidden = false;
                ArrowUp = ArrowDown = null;
                if (scrolling)
                {
                    ArrowUp = new LLMenuItemGL { Name = "^^^^^^^", Kind = LLMenuItemKind.ScrollUp, Menu = this, Font = "SansSerif" };
                    ArrowDown = new LLMenuItemGL { Name = "vvvvvvv", Kind = LLMenuItemKind.ScrollDown, Menu = this, Font = "SansSerif" };
                    int arrowHeight = ArrowUp.NominalHeight(ui);
                    ArrowUp.Rect = LLRect.FromLeftTop(0, curHeight, width, arrowHeight);
                    ArrowUp.Enabled = heightBeforeFirstVisible > LLMenuItemGL.MENU_ITEM_PADDING;
                    ArrowDown.Rect = LLRect.FromLeftTop(0, arrowHeight, width, arrowHeight);
                    ArrowDown.Enabled = heightBeforeFirstVisible + visibleItemsHeight < height;
                    curHeight -= arrowHeight;
                    hidden = true;      // items before the first visible one are moved out of view
                }

                for (int i = 0; i < Shown.Count; i++)
                {
                    LLMenuItemGL item = Shown[i];
                    item.ShownIn = this;
                    if (scrolling)
                    {
                        if (i == firstVisibleIndex)
                        {
                            hidden = false;
                        }
                        else if (i == firstHiddenIndex)
                        {
                            hidden = true;
                        }
                    }
                    if (HorizontalLayout)
                    {
                        item.Rect = LLRect.FromLeftTop(curWidth, height, item.NominalWidth(ui), height);
                        curWidth += item.NominalWidth(ui);
                    }
                    else
                    {
                        item.ScrolledOut = hidden;
                        item.Rect = LLRect.FromLeftTop(hidden ? menuRegion.Right : 0, curHeight, width, item.NominalHeight(ui));
                        if (!hidden)
                        {
                            curHeight -= item.NominalHeight(ui);
                        }
                    }
                }
            }
            if (KeepFixedSize)
            {
                Rect = LLRect.FromLeftTop(Rect.Left, Rect.Top, initial.Width, initial.Height);
            }
        }

        private void CreateSpillover(string moreLabel, List<LLMenuItemGL> spilled)
        {
            var menu = new LLMenuGL { Name = "More", Label = moreLabel, ShortcutPad = ShortcutPad, Font = Font };
            var branch = new LLMenuItemGL
            {
                Name = "More", Kind = LLMenuItemKind.Spillover, Label = moreLabel, Font = "SansSerif", Italic = true,
                Branch = menu, Menu = this,
            };
            menu.ParentItem = branch;
            foreach (LLMenuItemGL item in spilled)
            {
                // the items stay this menu's (their paths do not change); the spillover menu only shows them
                menu.Items.Add(item);
            }
            SpilloverBranch = branch;
        }


        /// <summary>LLMenuGL::scrollItems: moves the first visible item by one (SD_UP / SD_DOWN), then arrange.</summary>
        public bool ScrollItems(bool up, LLUIContext ui, LLRect menuRegion)
        {
            if (!Scrollable || FirstVisibleItem == null)
            {
                return false;
            }
            var visible = new List<LLMenuItemGL>();
            foreach (LLMenuItemGL item in Items)
            {
                if (item.Visible)
                {
                    visible.Add(item);
                }
            }
            int index = visible.IndexOf(FirstVisibleItem);
            if (index < 0)
            {
                return false;
            }
            if (up)
            {
                if (index == 0)
                {
                    return false;
                }
                FirstVisibleItem = visible[index - 1];
            }
            else
            {
                if (ArrowDown == null || !ArrowDown.Enabled || index + 1 >= visible.Count)
                {
                    return false;
                }
                FirstVisibleItem = visible[index + 1];
            }
            LLRect keep = Rect;
            Arrange(ui, menuRegion);
            Rect = LLRect.FromLeftTop(keep.Left, keep.Top, Rect.Width, Rect.Height);
            return true;
        }

        /// <summary>
        /// llui's mItems after arrange: the menu's own items without the ones moved into the spillover menu, then the
        /// spillover branch.
        /// </summary>
        public List<LLMenuItemGL> NavItems()
        {
            var list = new List<LLMenuItemGL>();
            if (SpilloverBranch == null)
            {
                list.AddRange(Items);
                return list;
            }
            var spilled = new HashSet<LLMenuItemGL>(SpilloverBranch.Branch.Items);
            foreach (LLMenuItemGL item in Items)
            {
                if (!spilled.Contains(item))
                {
                    list.Add(item);
                }
            }
            list.Add(SpilloverBranch);
            return list;
        }

        /// <summary>The items the mouse can reach: arrange's shown items that are not scrolled out of view.</summary>
        public IEnumerable<LLMenuItemGL> Reachable()
        {
            foreach (LLMenuItemGL item in Shown)
            {
                if (!item.ScrolledOut)
                {
                    yield return item;
                }
            }
        }

        private static bool Highlightable(LLMenuItemGL item) => item.Enabled && item.Visible && !item.IsSeparator;

        /// <summary>
        /// LLMenuGL::highlightNextItem (menus here have no tear-off item): the item after <paramref name="current"/>
        /// that is enabled, visible and not a separator, wrapping; a scrollable menu scrolls to keep it in view.
        /// </summary>
        public LLMenuItemGL NextItem(LLMenuItemGL current, LLUIContext ui, LLRect menuRegion, bool skipDisabled = true)
        {
            List<LLMenuItemGL> items = NavItems();
            if (items.Count == 0)
            {
                return null;
            }
            int cur = current != null ? items.IndexOf(current) : -1;
            if (cur < 0)
            {
                cur = items.Count;      // mItems.end()
            }
            int next;
            if (cur == items.Count)
            {
                next = 0;
            }
            else
            {
                next = cur + 1;
                int firstVisible = FirstVisibleItem != null ? items.IndexOf(FirstVisibleItem) : -1;
                if (firstVisible < 0)
                {
                    firstVisible = items.Count;
                }
                if (next == items.Count)
                {
                    next = 0;
                    // If current item is the last in the list, the menu is scrolled to the beginning
                    if (Scrollable && !ScrollToEnd(true, ui, menuRegion))
                    {
                        return null;
                    }
                }
                else if (Scrollable && Math.Abs(next - firstVisible) >= MaxScrollableItems)
                {
                    // If current item is the last visible, the menu is scrolled one item down
                    if (ScrollItems(false, ui, menuRegion))
                    {
                        return NextItem(current, ui, menuRegion, skipDisabled);
                    }
                    return null;
                }
            }
            // when first highlighting a menu, skip over tear off menu item
            if (current == null && items[0].Kind == LLMenuItemKind.TearOff)
            {
                // we know the first item is the tear off menu item
                cur = 0;
                next++;
                if (next == items.Count)
                {
                    next = 0;
                }
            }
            while (true)
            {
                if (Highlightable(items[next]))
                {
                    return items[next];
                }
                if (!skipDisabled || next == cur)
                {
                    break;
                }
                next++;
                if (next == items.Count)
                {
                    if (cur == items.Count)
                    {
                        break;
                    }
                    next = 0;
                }
            }
            return null;
        }

        /// <summary>LLMenuGL::highlightPrevItem (menus here have no tear-off item).</summary>
        public LLMenuItemGL PrevItem(LLMenuItemGL current, LLUIContext ui, LLRect menuRegion, bool skipDisabled = true)
        {
            List<LLMenuItemGL> items = NavItems();
            if (items.Count == 0)
            {
                return null;
            }
            // reverse iterator positions: r = Count - 1 - index, rend() = Count
            int curIndex = current != null ? items.IndexOf(current) : -1;
            int cur = curIndex < 0 ? items.Count : items.Count - 1 - curIndex;
            int prev;
            if (cur == items.Count)
            {
                prev = 0;
            }
            else
            {
                prev = cur + 1;
                int fv = FirstVisibleItem != null ? items.IndexOf(FirstVisibleItem) : -1;
                int firstVisible = fv < 0 ? items.Count : items.Count - 1 - fv;
                if (prev == items.Count)
                {
                    prev = 0;
                    // If current item is the first in the list, the menu is scrolled to the end
                    if (Scrollable && !ScrollToEnd(false, ui, menuRegion))
                    {
                        return null;
                    }
                }
                else if (Scrollable && cur - firstVisible <= 0)
                {
                    // If current item is the first visible, the menu is scrolled one item up
                    if (ScrollItems(true, ui, menuRegion))
                    {
                        return PrevItem(current, ui, menuRegion, skipDisabled);
                    }
                    return null;
                }
            }
            while (true)
            {
                LLMenuItemGL item = items[items.Count - 1 - prev];
                if (Highlightable(item))
                {
                    return item;
                }
                if (!skipDisabled || prev == cur)
                {
                    break;
                }
                prev++;
                if (prev == items.Count)
                {
                    if (cur == items.Count)
                    {
                        break;
                    }
                    prev = 0;
                }
            }
            return null;
        }

        /// <summary>LLMenuGL::scrollItems(SD_BEGIN / SD_END): the first / last visible item becomes the first shown, then arrange.</summary>
        public bool ScrollToEnd(bool begin, LLUIContext ui, LLRect menuRegion)
        {
            if (!Scrollable)
            {
                return false;
            }
            LLMenuItemGL target = null;
            for (int n = 0; n < Items.Count; n++)
            {
                LLMenuItemGL item = Items[begin ? n : Items.Count - 1 - n];
                if (item.Visible)
                {
                    target = item;
                    break;
                }
            }
            if (target == null)
            {
                return false;
            }
            FirstVisibleItem = target;
            LLRect keep = Rect;
            Arrange(ui, menuRegion);
            Rect = LLRect.FromLeftTop(keep.Left, keep.Top, Rect.Width, Rect.Height);
            return true;
        }

        /// <summary>LLMenuGL::handleJumpKey's lookup: the item with jump key <paramref name="key"/> (the library's createJumpKeys), if enabled.</summary>
        public LLMenuItemGL JumpItem(char key)
        {
            key = char.ToUpperInvariant(key);
            foreach (LLMenuItemGL item in NavItems())
            {
                if (item.Jump == key)
                {
                    return item.Enabled ? item : null;
                }
            }
            return null;
        }
    }

    /// <summary>LLMenuBarGL: the bar's geometry and where its drop-downs and their submenus open.</summary>
    public sealed class LLMenuBarGL : LLMenuGL
    {
        public LLMenuBarGL()
        {
            HorizontalLayout = true;
            KeepFixedSize = true;
        }

        /// <summary>LLMenuBarGL::arrange: the visible menus side by side; the bar's width ends at the last one.</summary>
        public void ArrangeBar(LLUIContext ui)
        {
            int pos = 0;
            int height = Rect.Height;
            Shown.Clear();
            LLRect rect = new LLRect(0, height, 0, 0);
            foreach (LLMenuItemGL item in Items)
            {
                if (!item.Visible)
                {
                    continue;
                }
                rect.Left = pos;
                pos += item.NominalWidth(ui);
                rect.Right = pos;
                item.Rect = rect;
                item.ShownIn = this;
                Shown.Add(item);
            }
            Rect = LLRect.FromLeftTop(Rect.Left, Rect.Top, rect.Right, height);
        }

        /// <summary>LLMenuBarGL::getRightmostMenuEdge.</summary>
        public int RightmostMenuEdge()
        {
            for (int i = Items.Count - 1; i >= 0; i--)
            {
                if (Items[i].Visible)
                {
                    return Items[i].Rect.Right;
                }
            }
            return 0;
        }

        /// <summary>
        /// LLMenuItemBranchDownGL::openMenu: arranges the bar item's menu and puts it below the item (bar rect and
        /// item rect in holder coordinates), moved left to stay inside the window.
        /// </summary>
        public static void PlaceDropDown(LLUIContext ui, LLMenuItemGL barItem, LLRect barRectInHolder, int windowWidth, LLRect menuRegion)
        {
            LLMenuGL branch = barItem.Branch;
            branch.Arrange(ui, menuRegion);
            int left = barRectInHolder.Left + barItem.Rect.Left;
            int top = barRectInHolder.Bottom + barItem.Rect.Bottom;
            LLRect rect = LLRect.FromLeftTop(left, top, branch.Rect.Width, branch.Rect.Height);
            int deltaX = 0;
            if (left > windowWidth - rect.Width)
            {
                deltaX = (windowWidth - rect.Width) - left;
            }
            rect.Translate(deltaX, 0);
            branch.Rect = rect;
            branch.Visible = true;
        }

        /// <summary>
        /// LLMenuItemBranchGL::openMenu: arranges the item's submenu and puts it right of the item, top aligned,
        /// opening upwards past the region's bottom and to the left past its right edge.
        /// </summary>
        public static void PlaceSubmenu(LLUIContext ui, LLMenuItemGL item, LLRect menuRegion)
        {
            LLMenuGL branch = item.Branch;
            LLMenuGL menu = item.ShownIn ?? item.Menu;
            branch.Arrange(ui, menuRegion);
            int left = menu.Rect.Left + item.Rect.Right;
            int top = menu.Rect.Bottom + item.Rect.Top;
            LLRect rect = LLRect.FromLeftTop(left, top, branch.Rect.Width, branch.Rect.Height);
            if (branch.CanTearOff)
            {
                rect.Translate(0, LLMenuItemGL.TEAROFF_SEPARATOR_HEIGHT_PIXELS);
            }
            int x = rect.Left;
            int y = rect.Bottom;
            int deltaX = 0;
            int deltaY = 0;
            if (y < menuRegion.Bottom)
            {
                // open upwards if menu extends past bottom
                if (y + 2 * rect.Height - item.Rect.Height > menuRegion.Top)
                {
                    // overlaps with top border, align with top
                    deltaY = menuRegion.Top - y - rect.Height;
                }
                else
                {
                    deltaY = rect.Height - item.Rect.Height;
                }
            }
            if (x + rect.Width > menuRegion.Right)
            {
                // move sub-menu over to left side
                deltaX = Math.Max(-x, -(rect.Width + item.Rect.Width));
            }
            rect.Translate(deltaX, deltaY);
            branch.Rect = rect;
            branch.Visible = true;
        }

        /// <summary>LLViewerMenuHolderGL::getMenuRect: the holder less the menu bar's height at the top and the status bar height at the bottom.</summary>
        public static LLRect ViewerMenuRect(int holderWidth, int holderHeight, int menuBarHeight = 18, int statusBarHeight = 26)
            => new LLRect(0, holderHeight - menuBarHeight, holderWidth, statusBarHeight);
    }
}
