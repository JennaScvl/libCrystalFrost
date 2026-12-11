// Part of libcrystalfrost; licensed under the GNU Lesser General Public License, version 2.1.
// Port of the geometry of llui's llscrolllistctrl.cpp (LLScrollListCtrl: item list rectangle, columns, column
// headers, its scroll bar and "comment_text") and llscrolllistcolumn.cpp (LLScrollListColumn, LLScrollColumnHeader
// and their resizing), plus newview's LLNameListCtrl (llnamelistctrl.cpp; no geometry of its own). The rows' content
// is the library's (the models publish them); the list keeps each row's cells' heights for the line height.

using System;
using System.Collections.Generic;
using System.Globalization;
using CrystalFrost.Runtime.UI.Xui;

namespace CrystalFrost.Runtime.UI.Layout
{
    /// <summary>A cell of a row (LLScrollListCell::Params): its column, value and font.</summary>
    public sealed class LLScrollListCell
    {
        public string Column = "";
        public string Value = "";
        public string Font = "EmojiSmall";
        /// <summary>The cell's own width (cell "width"); -1: the column's.</summary>
        public int Width = -1;
        /// <summary>The cell's height (LLScrollListText: its font's line height; an icon: its image's height). -1: from
        /// the font.</summary>
        public int Height = -1;
        public bool IsText = true;
    }

    /// <summary>A row (LLScrollListItem): its cells by column index.</summary>
    public sealed class LLScrollListItem
    {
        public string Value = "";
        public readonly List<LLScrollListCell> Cells = new();
        public bool Selected;
        public bool Enabled = true;
    }

    /// <summary>LLScrollListColumn.</summary>
    public sealed class LLScrollListColumn
    {
        public string Name;
        public string Label;
        public string ToolTip;
        public string SortingColumn;
        public bool SortAscending = true;
        public int Index = -1;
        public bool DynamicWidth;
        public float RelWidth = -1f;
        public int MaxContentWidth;
        public string HAlign = "left";
        public LLScrollColumnHeader Header;
        internal LLScrollListCtrl ParentCtrl;
        private int mWidth;

        public int Width => mWidth;

        /// <summary>LLScrollListColumn::setWidth.</summary>
        public void SetWidth(int width)
        {
            if (!DynamicWidth && RelWidth <= 0f)
            {
                ParentCtrl.UpdateStaticColumnWidth(this, width);
            }
            mWidth = width;
        }

        /// <summary>LLScrollListColumn(params): a column parameter element (&lt;column name= label= width= relwidth=
        /// dynamic_width= .../&gt;).</summary>
        internal static LLScrollListColumn FromParams(IReadOnlyDictionary<string, string> p, LLScrollListCtrl parent)
        {
            var c = new LLScrollListColumn { ParentCtrl = parent };
            c.Name = Get(p, "name");
            c.Label = Get(p, "label");
            c.ToolTip = Get(p, "tool_tip");
            c.SortingColumn = p.ContainsKey("sort_column") ? Get(p, "sort_column") : Get(p, "sort");
            c.HAlign = p.ContainsKey("halign") ? Get(p, "halign") : "left";
            if (p.ContainsKey("sort_ascending"))
            {
                c.SortAscending = Get(p, "sort_ascending") == "true";
            }
            else if (p.ContainsKey("sort_direction"))
            {
                c.SortAscending = Get(p, "sort_direction") != "descending";
            }
            // Width: a choice of dynamic_width / width / relative_width ("relwidth"); dynamic by default. The
            // alternatives not chosen read as their declared values (false, 0, -1).
            int pixel = 0;
            if (p.ContainsKey("width"))
            {
                pixel = (int)ParseFloat(Get(p, "width"));
            }
            else if (p.ContainsKey("relative_width") || p.ContainsKey("relwidth"))
            {
                c.RelWidth = ParseFloat(p.ContainsKey("relative_width") ? Get(p, "relative_width") : Get(p, "relwidth"));
            }
            else if (p.ContainsKey("dynamic_width"))
            {
                c.DynamicWidth = Get(p, "dynamic_width") == "true";
            }
            else
            {
                c.DynamicWidth = true;
            }
            c.SetWidth(pixel);
            return c;
        }

        private static string Get(IReadOnlyDictionary<string, string> p, string k) => p.TryGetValue(k, out string v) ? v : "";

        private static float ParseFloat(string s)
            => float.TryParse(s, NumberStyles.Float, CultureInfo.InvariantCulture, out float f) ? f : 0f;
    }

    /// <summary>LLScrollColumnHeader: a column's header button and its resize bar.</summary>
    public sealed class LLScrollColumnHeader : LLButton
    {
        private const int MIN_COLUMN_WIDTH = 20;

        public LLScrollListColumn Column;
        public LLResizeBar ResizeBar { get; private set; }
        public bool HasResizableElement { get; private set; }

        protected internal override void Construct()
        {
            base.Construct();
            // resize handles on left and right
            const int RESIZE_BAR_THICKNESS = 3;
            var p = new LLUIParams("resize_bar")
            {
                Name = "resize_bar",
                Rect = new LLRect(Rect.Width - RESIZE_BAR_THICKNESS, Rect.Height, Rect.Width, 0),
                Enabled = false,
            };
            ResizeBar = LLUIFactory.Create<LLResizeBar>(p, Ui);
            ResizeBar.ResizingView = this;
            ResizeBar.MinSize = MIN_COLUMN_WIDTH;
            ResizeBar.SetSide(LLResizeBar.Side.Right);
            AddChild(ResizeBar);
        }

        /// <summary>LLScrollColumnHeader::canResize.</summary>
        public bool CanResize() => Visible && (HasResizableElement || Column.DynamicWidth);

        public void SetHasResizableElement(bool resizable)
        {
            if (HasResizableElement != resizable)
            {
                Column.ParentCtrl.DirtyColumns();
                HasResizableElement = resizable;
            }
        }

        /// <summary>LLScrollColumnHeader::updateResizeBars.</summary>
        public void UpdateResizeBars()
        {
            LLScrollListCtrl list = Column.ParentCtrl;
            int numResizableColumns = 0;
            for (int col = 0; col < list.NumColumns; col++)
            {
                LLScrollListColumn columnp = list.GetColumn(col);
                if (columnp?.Header != null && columnp.Header.CanResize())
                {
                    numResizableColumns++;
                }
            }

            int numResizersEnabled = 0;

            // now enable/disable resize handles on resizable columns if we have at least two
            for (int col = 0; col < list.NumColumns; col++)
            {
                LLScrollListColumn columnp = list.GetColumn(col);
                if (columnp?.Header == null)
                {
                    continue;
                }
                bool enable = numResizableColumns >= 2 && numResizersEnabled < (numResizableColumns - 1) && columnp.Header.CanResize();
                columnp.Header.ResizeBar.Enabled = enable;
                if (enable)
                {
                    numResizersEnabled++;
                }
            }
        }

        /// <summary>LLScrollColumnHeader::handleReshape: a user's resize takes width from / gives it to the next
        /// resizable columns, then the list lays out its columns again.</summary>
        public override void HandleReshape(LLRect newRect, bool byUser)
        {
            LLScrollListCtrl list = Column?.ParentCtrl;
            if (list == null)
            {
                base.HandleReshape(newRect, byUser);
                return;
            }
            int newWidth = newRect.Width;
            int deltaWidth = newWidth - Rect.Width;

            if (deltaWidth != 0)
            {
                int remainingWidth = -deltaWidth;
                for (int col = Column.Index + 1; col < list.NumColumns; col++)
                {
                    LLScrollListColumn columnp = list.GetColumn(col);
                    if (columnp == null)
                    {
                        continue;
                    }

                    if (columnp.Header != null && columnp.Header.CanResize())
                    {
                        // how many pixels in width can this column afford to give up?
                        int resizeBufferAmt = Math.Max(0, columnp.Width - MIN_COLUMN_WIDTH);

                        // user shrinking column, need to add width to other columns
                        if (deltaWidth < 0)
                        {
                            if (columnp.Width > 0)
                            {
                                // statically sized column, give all remaining width to this column
                                columnp.SetWidth(columnp.Width + remainingWidth);
                                if (columnp.RelWidth > 0f)
                                {
                                    columnp.RelWidth = (float)columnp.Width / list.ItemListRect.Width;
                                }
                                // all padding went to this widget, we're done
                                break;
                            }
                        }
                        else
                        {
                            // user growing column, need to take width from other columns
                            remainingWidth += resizeBufferAmt;

                            if (columnp.Width > 0)
                            {
                                columnp.SetWidth(columnp.Width - Math.Min(columnp.Width - MIN_COLUMN_WIDTH, deltaWidth));
                                if (columnp.RelWidth > 0f)
                                {
                                    columnp.RelWidth = (float)columnp.Width / list.ItemListRect.Width;
                                }
                            }

                            if (remainingWidth >= 0)
                            {
                                // width sucked up from neighboring columns, done
                                break;
                            }
                        }
                    }
                }

                // clamp resize amount to maximum that can be absorbed by other columns
                if (deltaWidth > 0)
                {
                    deltaWidth += Math.Min(remainingWidth, 0);
                }

                // propagate constrained delta_width to new width for this column
                newWidth = Rect.Width + deltaWidth - list.ColumnPadding;

                // use requested width
                Column.SetWidth(newWidth);

                // update proportional spacing
                if (Column.RelWidth > 0f)
                {
                    Column.RelWidth = (float)newWidth / list.ItemListRect.Width;
                }

                // tell scroll list to layout columns again
                // do immediate update to get proper feedback to resize handle
                // which needs to know how far the resize actually went
                list.UpdateColumns(true);
            }
        }
    }

    /// <summary>LLScrollListCtrl.</summary>
    public class LLScrollListCtrl : LLUICtrl
    {
        private const int HEADING_TEXT_PADDING = 25;
        private const int COLUMN_TEXT_PADDING = 10;

        private readonly Dictionary<string, LLScrollListColumn> mColumns = new(StringComparer.Ordinal);
        private readonly List<LLScrollListColumn> mColumnsIndexed = new();
        private readonly List<LLScrollListItem> mItemList = new();
        private LLRect mItemListRect;
        private int mLineHeight;
        private int mScrollLines;
        private int mPageLines;
        private int mBorderThickness = 2;
        private int mHeadingHeight;
        private bool mDisplayColumnHeaders;
        private int mColumnPadding;
        private int mRowPadding = 2;
        private bool mColumnsDirty;
        private bool mColumnWidthsDirty = true;
        private int mNumDynamicWidthColumns;
        private int mTotalStaticColumnWidth;
        private int mTotalColumnPadding;
        private readonly List<(int column, bool ascending)> mSortColumns = new();

        public LLScrollbar Scrollbar { get; private set; }
        public LLTextBox CommentText { get; private set; }
        public LLViewBorder Border { get; private set; }

        /// <summary>mItemListRect: where the rows show (list local).</summary>
        public LLRect ItemListRect => mItemListRect;
        /// <summary>The row height (the tallest cell plus row_padding).</summary>
        public int LineHeight => mLineHeight;
        public int HeadingHeight => mHeadingHeight;
        public bool DisplayColumnHeaders => mDisplayColumnHeaders;
        public int ColumnPadding => mColumnPadding;
        /// <summary>LLScrollListCtrl::getNumColumns (the indexed columns: up to date after dirtyColumns).</summary>
        public int NumColumns => mColumnsIndexed.Count;
        public IReadOnlyList<LLScrollListColumn> Columns => mColumnsIndexed;
        public IReadOnlyList<LLScrollListItem> Items => mItemList;
        public int ItemCount => mItemList.Count;
        /// <summary>The first shown row (LLScrollListCtrl::getScrollPos).</summary>
        public int ScrollPos => Scrollbar.DocPos;
        /// <summary>(column index, ascending) from the most important down.</summary>
        public IReadOnlyList<(int column, bool ascending)> SortColumns => mSortColumns;

        protected internal override void Construct()
        {
            LLUIContext ui = UiOrDefault;
            mPageLines = P("page_lines");
            mHeadingHeight = P("heading_height");
            mDisplayColumnHeaders = PB("draw_heading");
            mColumnPadding = P("column_padding");
            mRowPadding = P("row_padding", 2);

            mItemListRect = LLRect.FromLeftBottom(mBorderThickness, mBorderThickness,
                                                  Rect.Width - 2 * mBorderThickness, Rect.Height - 2 * mBorderThickness);
            UpdateLineHeight();

            // Init the scrollbar
            int scrollbarSize = ui.Settings.UIScrollbarSize;
            LLRect scrollRect = LLRect.FromLeftBottom(Rect.Width - mBorderThickness - scrollbarSize, mItemListRect.Bottom,
                                                      scrollbarSize, mItemListRect.Height);
            var sb = new LLUIParams("scroll_bar")
            {
                Name = "Scrollbar",
                Rect = scrollRect,
                FollowsFlags = Follows.Right | Follows.Top | Follows.Bottom,
                Visible = false,
            };
            sb.Set("orientation", "vertical").Set("doc_size", ItemCount).Set("doc_pos", mScrollLines)
              .Set("page_size", GetLinesPerPage()).Set("bg_visible", PB("scroll_bar_bg_visible"));
            Scrollbar = LLUIFactory.Create<LLScrollbar>(sb, Ui);
            Scrollbar.ChangeCallback = (pos, bar) => mScrollLines = pos;
            AddChild(Scrollbar);

            // Border
            if (PB("draw_border"))
            {
                var bp = new LLUIParams("view_border") { Rect = LocalRect };
                bp.From(Node, "border.");
                Border = LLUIFactory.Create<LLViewBorder>(bp, Ui);
                AddChild(Border);
                Border.SetRect(LocalRect);
                Border.Reshape(Rect.Width, Rect.Height);
            }

            // <FS:Ansariel> addRow() will call updateLayout() that tries to access the the comment
            //               textbox. So create it first before adding rows!
            var tp = new LLUIParams("text")
            {
                Name = "comment_text",
                Rect = mItemListRect,
                FollowsFlags = Follows.All,
            };
            tp.Set("border_visible", false).Set("wrap", true).Set("allow_scroll", true).Set("track_end", true);
            CommentText = LLUIFactory.Create<LLTextBox>(tp, Ui);
            AddChild(CommentText);

            foreach (XuiParam column in ColumnParams())
            {
                AddColumn(column.Attrs);
            }

            // <FS:Ansariel> Can only set sort column after we created the actual columns
            int sortColumn = P("sort_column", -1);
            if (sortColumn >= 0)
            {
                SetSort(sortColumn, PB("sort_ascending", true));
            }

            foreach (XuiParam row in RowParams())
            {
                var item = new LLScrollListItem { Value = row.Get("value") };
                foreach (XuiParam c in row.Children)
                {
                    if (c.Tag.EndsWith("column", StringComparison.Ordinal) || c.Tag.EndsWith("columns", StringComparison.Ordinal))
                    {
                        // LLScrollListCell::Params: "name" is a synonym of "column"
                        string column = c.Get("column");
                        if (string.IsNullOrEmpty(column))
                        {
                            column = c.Get("name");
                        }
                        item.Cells.Add(new LLScrollListCell { Column = column, Value = c.Get("value", c.Text) });
                    }
                }
                AddRow(item);
            }
        }

        /// <summary>The XUI &lt;column&gt; / &lt;columns&gt; elements (LLScrollListCtrl::Contents).</summary>
        private IEnumerable<XuiParam> ColumnParams()
        {
            foreach (XuiParam p in Node.Params)
            {
                string tag = p.Tag;
                int dot = tag.LastIndexOf('.');
                string last = dot >= 0 ? tag.Substring(dot + 1) : tag;
                if (last == "column" || last == "columns")
                {
                    yield return p;
                }
            }
        }

        private IEnumerable<XuiParam> RowParams()
        {
            foreach (XuiParam p in Node.Params)
            {
                string tag = p.Tag;
                int dot = tag.LastIndexOf('.');
                string last = dot >= 0 ? tag.Substring(dot + 1) : tag;
                if (last == "row" || last == "rows")
                {
                    yield return p;
                }
            }
        }

        /// <summary>LLScrollListCtrl::getRequiredRect.</summary>
        public override LLRect GetRequiredRect()
        {
            int headingSize = mDisplayColumnHeaders ? mHeadingHeight : 0;
            int height = (mLineHeight * ItemCount) + (2 * mBorderThickness) + headingSize;
            int width = Rect.Width;
            return new LLRect(0, height, width, 0);
        }

        /// <summary>LLScrollListCtrl::reshape.</summary>
        public override void Reshape(int width, int height, bool calledFromParent = true)
        {
            base.Reshape(width, height, calledFromParent);
            if (Scrollbar != null)
            {
                UpdateListLayout();
            }
        }

        /// <summary>LLScrollListCtrl::updateLayout: the item list rectangle, comment text and scroll bar.</summary>
        public void UpdateListLayout()
        {
            int scrollbarSize = UiOrDefault.Settings.UIScrollbarSize;
            // reserve room for column headers, if needed
            int headingSize = mDisplayColumnHeaders ? mHeadingHeight : 0;
            mItemListRect = LLRect.FromLeftBottom(mBorderThickness, mBorderThickness,
                                                  Rect.Width - 2 * mBorderThickness,
                                                  Rect.Height - (2 * mBorderThickness) - headingSize);

            CommentText.SetShape(mItemListRect);

            // how many lines of content in a single "page"
            int pageLines = GetLinesPerPage();

            bool scrollbarVisible = mLineHeight * ItemCount > mItemListRect.Height;
            if (scrollbarVisible)
            {
                // provide space on the right for scrollbar
                mItemListRect.Right = Rect.Width - mBorderThickness - scrollbarSize;
            }

            Scrollbar.SetOrigin(Rect.Width - mBorderThickness - scrollbarSize, mItemListRect.Bottom);
            Scrollbar.Reshape(scrollbarSize, mItemListRect.Height + (mDisplayColumnHeaders ? mHeadingHeight : 0));
            Scrollbar.SetPageSize(pageLines);
            Scrollbar.SetDocSize(ItemCount);
            Scrollbar.SetVisible(scrollbarVisible);

            DirtyColumns();
        }

        /// <summary>LLScrollListCtrl::fitContents.</summary>
        public void FitContents(int maxWidth, int maxHeight)
        {
            int height = Math.Min(GetRequiredRect().Height, maxHeight);
            if (mPageLines != 0)
            {
                height = Math.Min(mPageLines * mLineHeight + 2 * mBorderThickness + (mDisplayColumnHeaders ? mHeadingHeight : 0), height);
            }
            int width = Rect.Width;
            Reshape(width, height);
        }

        /// <summary>LLScrollListCtrl::getLinesPerPage.</summary>
        public int GetLinesPerPage()
        {
            if (mPageLines != 0)
            {
                return mPageLines;
            }
            // If mPageLines is NOT provided then display all items
            return mLineHeight != 0 ? mItemListRect.Height / mLineHeight : ItemCount;
        }

        public void SetHeadingHeight(int headingHeight)
        {
            mHeadingHeight = headingHeight;
            UpdateListLayout();
        }

        public void SetPageLines(int pageLines)
        {
            mPageLines = pageLines;
            UpdateListLayout();
        }

        /// <summary>LLScrollListCtrl::setScrollPos (the first shown row).</summary>
        public void SetScrollPos(int pos)
        {
            Scrollbar.SetDocPos(pos);
            mScrollLines = Scrollbar.DocPos;
        }

        /// <summary>LLScrollListCtrl::handleScrollWheel.</summary>
        public void ScrollWheel(int clicks)
        {
            if (Scrollbar.Visible)
            {
                Scrollbar.ScrollWheel(clicks);
            }
        }

        // ---- rows ----

        /// <summary>A cell's height: LLScrollListText's font line height, else the given height.</summary>
        private int CellHeight(LLScrollListCell cell)
        {
            if (cell.Height >= 0)
            {
                return cell.Height;
            }
            return cell.IsText ? UiOrDefault.LineHeight(cell.Font) : 0;
        }

        /// <summary>LLScrollListCtrl::updateLineHeight.</summary>
        private void UpdateLineHeight()
        {
            mLineHeight = 0;
            foreach (LLScrollListItem item in mItemList)
            {
                UpdateLineHeightInsert(item);
            }
        }

        private void UpdateLineHeightInsert(LLScrollListItem item)
        {
            foreach (LLScrollListCell cell in item.Cells)
            {
                if (cell != null)
                {
                    mLineHeight = Math.Max(mLineHeight, CellHeight(cell) + mRowPadding);
                }
            }
        }

        /// <summary>LLScrollListCtrl::addRow: missing columns are created on demand (named by the cell's column, else
        /// its ordinal), then the row is added (addItem).</summary>
        public LLScrollListItem AddRow(LLScrollListItem item, bool atTop = false)
        {
            var cells = new List<LLScrollListCell>(item.Cells);
            item.Cells.Clear();
            int colIndex = 0;
            foreach (LLScrollListCell cell in cells)
            {
                string column = cell.Column;
                // empty columns strings index by ordinal
                if (string.IsNullOrEmpty(column))
                {
                    column = colIndex.ToString(CultureInfo.InvariantCulture);
                }
                LLScrollListColumn columnp = GetColumn(column);
                // create new column on demand
                if (columnp == null)
                {
                    var p = new Dictionary<string, string> { ["name"] = column, ["label"] = column };
                    if (cell.Width >= 0)
                    {
                        p["width"] = cell.Width.ToString(CultureInfo.InvariantCulture);
                    }
                    AddColumn(p);
                    columnp = mColumns[column];
                }
                SetCell(item, columnp.Index, cell);
                if (columnp.Header != null && cell.IsText && !string.IsNullOrEmpty(cell.Value))
                {
                    columnp.Header.SetHasResizableElement(true);
                }
                colIndex++;
            }
            if (cells.Count == 0)
            {
                if (mColumns.Count == 0)
                {
                    AddColumn(new Dictionary<string, string> { ["name"] = "0" });
                }
                var cell = new LLScrollListCell { Value = item.Value };
                SetCell(item, 0, cell);
                LLScrollListColumn first = FirstMapColumn();
                if (first?.Header != null && cell.IsText && !string.IsNullOrEmpty(cell.Value))
                {
                    first.Header.SetHasResizableElement(true);
                }
            }
            // add dummy cells for missing columns
            foreach (LLScrollListColumn c in mColumns.Values)
            {
                if (c.Index >= item.Cells.Count || item.Cells[c.Index] == null)
                {
                    SetCell(item, c.Index, new LLScrollListCell { IsText = false, Height = 0 });
                }
            }
            AddItem(item, atTop);
            return item;
        }

        private static void SetCell(LLScrollListItem item, int index, LLScrollListCell cell)
        {
            while (item.Cells.Count <= index)
            {
                item.Cells.Add(null);
            }
            item.Cells[index] = cell;
        }

        private LLScrollListColumn FirstMapColumn()
        {
            // std::map order: by name
            LLScrollListColumn first = null;
            foreach (LLScrollListColumn c in mColumns.Values)
            {
                if (first == null || string.CompareOrdinal(c.Name, first.Name) < 0)
                {
                    first = c;
                }
            }
            return first;
        }

        /// <summary>LLScrollListCtrl::addSimpleElement (a combo box's item: one EmojiSmall text cell).</summary>
        public LLScrollListItem AddSimpleElement(string value, bool atTop = false)
        {
            var item = new LLScrollListItem { Value = value };
            item.Cells.Add(new LLScrollListCell { Value = value, Font = "EmojiSmall" });
            return AddRow(item, atTop);
        }

        /// <summary>LLScrollListCtrl::addItem.</summary>
        private void AddItem(LLScrollListItem item, bool atTop)
        {
            if (atTop)
            {
                mItemList.Insert(0, item);
            }
            else
            {
                mItemList.Add(item);
            }
            // create new column on demand
            if (mColumns.Count == 0)
            {
                AddColumn(new Dictionary<string, string> { ["name"] = "default_column", ["label"] = "", ["dynamic_width"] = "true" });
            }
            UpdateLineHeightInsert(item);
            UpdateListLayout();
            Touch();
        }

        /// <summary>
        /// The rows as the library publishes them, for their count and height only (each row: one text cell of
        /// <paramref name="font"/>, or rows of <paramref name="lineHeight"/> pixels when given): the list lays out
        /// as llui's does with that many rows.
        /// </summary>
        public void SetRows(int count, string font = "EmojiSmall", int lineHeight = -1)
        {
            mItemList.Clear();
            for (int i = 0; i < count; i++)
            {
                var item = new LLScrollListItem();
                item.Cells.Add(new LLScrollListCell { Font = font, Height = lineHeight >= 0 ? lineHeight - mRowPadding : -1 });
                mItemList.Add(item);
            }
            UpdateLineHeight();
            UpdateListLayout();
            if (mScrollLines > Scrollbar.DocPosMax)
            {
                SetScrollPos(Scrollbar.DocPosMax);
            }
            Touch();
        }

        /// <summary>LLScrollListCtrl::clearRows.</summary>
        public void ClearRows()
        {
            mItemList.Clear();
            // scroll the bar back up to the top.
            Scrollbar.SetDocParams(0, 0);
            mScrollLines = 0;
            UpdateLineHeight();
            Touch();
        }

        /// <summary>The rectangle of row <paramref name="index"/> (list local; LLScrollListCtrl::drawItems /
        /// getRowOffsetFromIndex).</summary>
        public LLRect GetRowRect(int index)
        {
            int rowBottom = mItemListRect.Top - ((index - mScrollLines + 1) * mLineHeight);
            return LLRect.FromLeftBottom(mItemListRect.Left, rowBottom, mItemListRect.Width, mLineHeight);
        }

        /// <summary>The rows drawItems draws: from the scroll position, a page plus a partial line.</summary>
        public (int first, int last) VisibleRows
            => (mScrollLines, Math.Min(mItemList.Count - 1, mScrollLines + GetLinesPerPage()));

        /// <summary>LLScrollListCtrl::getColumnOffsetFromIndex (relative to the item list's left).</summary>
        public int GetColumnOffsetFromIndex(int index)
        {
            int columnOffset = 0;
            foreach (LLScrollListColumn c in mColumnsIndexed)
            {
                if (index-- <= 0)
                {
                    return columnOffset;
                }
                columnOffset += c.Width + mColumnPadding;
            }
            // when running off the end, return the rightmost pixel
            return mItemListRect.Right;
        }

        /// <summary>LLScrollListCtrl::getCellRect.</summary>
        public LLRect GetCellRect(int rowIndex, int columnIndex)
        {
            int rectLeft = GetColumnOffsetFromIndex(columnIndex) + mItemListRect.Left;
            int rectBottom = mItemListRect.Top - ((rowIndex - mScrollLines + 1) * mLineHeight);
            LLScrollListColumn columnp = GetColumn(columnIndex);
            return LLRect.FromLeftBottom(rectLeft, rectBottom, columnp != null ? columnp.Width : 0, mLineHeight);
        }

        // ---- columns ----

        public LLScrollListColumn GetColumn(int index) => index >= 0 && index < mColumnsIndexed.Count ? mColumnsIndexed[index] : null;

        public LLScrollListColumn GetColumn(string name) => mColumns.TryGetValue(name, out LLScrollListColumn c) ? c : null;

        internal void UpdateStaticColumnWidth(LLScrollListColumn col, int newWidth)
            => mTotalStaticColumnWidth += Math.Max(0, newWidth) - Math.Max(0, col.Width);

        /// <summary>LLScrollListCtrl::addColumn.</summary>
        public void AddColumn(IReadOnlyDictionary<string, string> columnParams)
        {
            string name = columnParams.TryGetValue("name", out string n) ? n : "";
            // if no column name provided, just use ordinal as name
            if (string.IsNullOrEmpty(name))
            {
                name = mColumnsIndexed.Count.ToString(CultureInfo.InvariantCulture);
            }
            if (!mColumns.ContainsKey(name))
            {
                // Add column
                LLScrollListColumn newColumn = LLScrollListColumn.FromParams(columnParams, this);
                newColumn.Name = name;
                mColumns[name] = newColumn;
                newColumn.Index = mColumns.Count - 1;

                // Add button
                if (newColumn.Width > 0 || newColumn.RelWidth > 0 || newColumn.DynamicWidth)
                {
                    if (NumColumns > 0)
                    {
                        mTotalColumnPadding += mColumnPadding;
                    }
                    if (newColumn.RelWidth >= 0)
                    {
                        newColumn.SetWidth(LLMath.Round(newColumn.RelWidth * mItemListRect.Width));
                    }
                    else if (newColumn.DynamicWidth)
                    {
                        mNumDynamicWidthColumns++;
                        newColumn.SetWidth((mItemListRect.Width - mTotalStaticColumnWidth - mTotalColumnPadding) / mNumDynamicWidthColumns);
                    }
                    int top = mItemListRect.Top;
                    int left = mItemListRect.Left;
                    foreach (LLScrollListColumn c in mColumns.Values)
                    {
                        if (c.Index < newColumn.Index && c.Width > 0)
                        {
                            left += c.Width + mColumnPadding;
                        }
                    }
                    int right = left + newColumn.Width;
                    if (newColumn.Index != mColumns.Count - 1)
                    {
                        right += mColumnPadding;
                    }

                    var p = new LLUIParams("scroll_column_header")
                    {
                        Name = "btn_" + name,
                        Rect = new LLRect(left, top + mHeadingHeight, right, top),
                        Visible = mDisplayColumnHeaders,
                    };
                    p.Set("tab_stop", false);
                    if (!string.IsNullOrEmpty(newColumn.ToolTip))
                    {
                        p.Set("tool_tip", newColumn.ToolTip);
                    }
                    if (columnParams.TryGetValue("image", out string image) && !string.IsNullOrEmpty(image))
                    {
                        p.Set("image_selected", image).Set("image_unselected", image);
                    }
                    else
                    {
                        p.Set("label", newColumn.Label ?? "");
                    }
                    newColumn.Header = LLUIFactory.Create<LLScrollColumnHeader>(p, Ui);
                    newColumn.Header.Column = newColumn;
                    AddChild(newColumn.Header);
                    SendChildToFront(Scrollbar);
                }
            }
            DirtyColumns();
        }

        /// <summary>LLScrollListCtrl::clearColumns.</summary>
        public void ClearColumns()
        {
            foreach (LLScrollListColumn c in mColumns.Values)
            {
                if (c.Header != null)
                {
                    RemoveChild(c.Header);
                }
            }
            mColumns.Clear();
            mSortColumns.Clear();
            mTotalStaticColumnWidth = 0;
            mTotalColumnPadding = 0;
            // <FS:Ansariel> Reset number of dynamic columns, too
            mNumDynamicWidthColumns = 0;
            DirtyColumns();
        }

        /// <summary>LLScrollListCtrl::dirtyColumns.</summary>
        public void DirtyColumns()
        {
            mColumnsDirty = true;
            mColumnWidthsDirty = true;

            // need to keep mColumnsIndexed up to date
            // just in case someone indexes into it immediately
            mColumnsIndexed.Clear();
            for (int i = 0; i < mColumns.Count; i++)
            {
                mColumnsIndexed.Add(null);
            }
            foreach (LLScrollListColumn c in mColumns.Values)
            {
                mColumnsIndexed[c.Index] = c;
            }
        }

        /// <summary>LLScrollListCtrl::calcMaxContentWidth (header labels and cells in SansSerifSmall).</summary>
        public int CalcMaxContentWidth()
        {
            LLUIContext ui = UiOrDefault;
            int maxItemWidth = 0;
            foreach (LLScrollListColumn column in mColumnsIndexed)
            {
                if (column == null)
                {
                    continue;
                }
                if (mColumnWidthsDirty)
                {
                    // update max content width for this column, by looking at all items
                    column.MaxContentWidth = column.Header != null
                        ? ui.TextWidth(column.Label, "SansSerifSmall") + mColumnPadding + HEADING_TEXT_PADDING : 0;
                    foreach (LLScrollListItem item in mItemList)
                    {
                        LLScrollListCell cellp = column.Index < item.Cells.Count ? item.Cells[column.Index] : null;
                        if (cellp != null)
                        {
                            column.MaxContentWidth = Math.Max(ui.TextWidth(cellp.Value, "SansSerifSmall") + mColumnPadding + COLUMN_TEXT_PADDING,
                                                              column.MaxContentWidth);
                        }
                    }
                }
                maxItemWidth += column.MaxContentWidth;
            }
            mColumnWidthsDirty = false;
            return maxItemWidth;
        }

        /// <summary>LLScrollListCtrl::updateColumnWidths.</summary>
        private bool UpdateColumnWidths()
        {
            bool widthChanged = false;
            foreach (LLScrollListColumn column in mColumnsIndexed)
            {
                if (column == null)
                {
                    continue;
                }
                // update column width
                int newWidth;
                if (column.RelWidth >= 0)
                {
                    newWidth = LLMath.Round(column.RelWidth * mItemListRect.Width);
                }
                else if (column.DynamicWidth)
                {
                    newWidth = (mItemListRect.Width - mTotalStaticColumnWidth - mTotalColumnPadding) / mNumDynamicWidthColumns;
                }
                else
                {
                    newWidth = column.Width;
                }

                if (column.Width != newWidth)
                {
                    column.SetWidth(newWidth);
                    widthChanged = true;
                }
            }
            return widthChanged;
        }

        /// <summary>LLScrollListCtrl::updateColumns: the column widths and the headers' rectangles.</summary>
        public void UpdateColumns(bool forceUpdate = false)
        {
            if (!mColumnsDirty && !forceUpdate)
            {
                return;
            }
            mColumnsDirty = false;

            UpdateColumnWidths();

            // update column headers
            int left = mItemListRect.Left;
            LLScrollColumnHeader lastHeader = null;
            foreach (LLScrollListColumn column in mColumnsIndexed)
            {
                if (column == null || column.Width < 0)
                {
                    // skip hidden columns
                    continue;
                }

                if (column.Header != null)
                {
                    column.Header.UpdateResizeBars();

                    lastHeader = column.Header;
                    int top = mItemListRect.Top;
                    int right = left + column.Width;

                    if (column.Index != mColumnsIndexed.Count - 1)
                    {
                        right += mColumnPadding;
                    }
                    right = Math.Max(left, Math.Min(mItemListRect.Width, right));
                    int headerWidth = right - left;

                    lastHeader.Reshape(headerWidth, mHeadingHeight);
                    lastHeader.Translate(left - lastHeader.Rect.Left, top - lastHeader.Rect.Bottom);
                    lastHeader.SetVisible(mDisplayColumnHeaders && headerWidth > 0);
                    left = right;
                }
            }

            // expand last column header we encountered to full list width
            // <FS:KC> Fixed last column on LLScrollListCtrl expanding on control resize when column width should be fixed or dynamic
            if (lastHeader != null && lastHeader.CanResize())
            {
                int newWidth = Math.Max(0, mItemListRect.Right - lastHeader.Rect.Left);
                lastHeader.Reshape(newWidth, lastHeader.Rect.Height);
                lastHeader.SetVisible(mDisplayColumnHeaders && newWidth > 0);
                if (lastHeader.Column.Width != newWidth)
                {
                    lastHeader.Column.SetWidth(newWidth);
                }
            }
            Touch();
        }

        // ---- sorting (the header arrows; the rows' order is the library's) ----

        /// <summary>LLScrollListCtrl::setSort.</summary>
        public bool SetSort(int columnIdx, bool ascending)
        {
            LLScrollListColumn sortColumn = GetColumn(columnIdx);
            if (sortColumn == null)
            {
                return false;
            }
            sortColumn.SortAscending = ascending;
            var newSortColumn = (columnIdx, ascending);
            if (PB("primary_sort_only"))
            {
                mSortColumns.Clear();
            }
            if (mSortColumns.Count == 0)
            {
                mSortColumns.Add(newSortColumn);
                return true;
            }
            var cur = mSortColumns[mSortColumns.Count - 1];
            mSortColumns.RemoveAll(c => c.column == columnIdx);
            mSortColumns.Add(newSortColumn);
            Touch();
            return cur != newSortColumn;
        }

        /// <summary>The sort column's name (LLScrollListCtrl::getSortColumnName), or "".</summary>
        public string SortColumnName
        {
            get
            {
                if (mSortColumns.Count == 0)
                {
                    return "";
                }
                LLScrollListColumn c = GetColumn(mSortColumns[mSortColumns.Count - 1].column);
                return c != null ? c.Name : "";
            }
        }

        /// <summary>LLScrollListCtrl::draw's layout: the columns, the comment text shown while the list is empty.</summary>
        protected internal override void DrawLayout()
        {
            UpdateColumns();
            CommentText.SetVisible(ItemCount == 0);
            base.DrawLayout();
        }
    }

    /// <summary>LLNameListCtrl (llnamelistctrl.cpp): a scroll list of names; no geometry of its own.</summary>
    public sealed class LLNameListCtrl : LLScrollListCtrl
    {
    }
}
