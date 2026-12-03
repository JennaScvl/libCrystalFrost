// Part of libcrystalfrost; licensed under the GNU Lesser General Public License, version 2.1.

using System;
using System.Collections.Generic;
using System.Globalization;
using CrystalFrost.Runtime.UI.Xui;

namespace CrystalFrost.Runtime.UI.Layout
{
    public class LLUICtrl : LLView
    {
        public string Font => Node != null ? Node.Get("font", "SansSerifSmall") : "SansSerifSmall";

        public string LabelParam => Node != null ? Node.Get("label") : "";

        public string InitialValue => Node != null ? Node.Get("value") : "";

        internal int P(string key, int fallback = 0) => Node != null ? Node.GetInt(key, fallback) : fallback;
        internal bool PB(string key, bool fallback = false) => Node != null ? Node.GetBool(key, fallback) : fallback;
        internal string PS(string key, string fallback = "") => Node != null ? Node.Get(key, fallback) : fallback;
        internal bool Provided(string key) => Node != null && Node.Has(key);

        internal LLUIContext UiOrDefault => Ui ?? LLUIContext.Default;
    }

    public class LLPanel : LLUICtrl
    {
        internal bool FactoryPanel;

        public LLViewBorder Border { get; private set; }
        public string PanelLabel => PS("label");

        public virtual bool HasBorder => PB("border", PB("border_visible", false));

        protected internal override void Construct()
        {
            if (!FactoryPanel && HasBorder)
            {
                AddBorder();
            }
        }

        internal LLRect? XuiShape;

        protected internal override void InitFromParams()
        {
            base.InitFromParams();
            if (XuiShape.HasValue)
            {
                SetShape(XuiShape.Value);
            }
            if (HasBorder)
            {
                AddBorder();
            }
        }

        public void AddBorder()
        {
            RemoveBorder();
            var p = new LLUIParams("view_border") { Rect = LocalRect };
            foreach (string k in new[] { "bevel_style", "border_style", "border_thickness", "highlight_light_color",
                                         "highlight_dark_color", "shadow_light_color", "shadow_dark_color" })
            {
                if (Provided(k))
                {
                    p.Set(k, Node.Get(k));
                }
            }
            Border = LLUIFactory.Create<LLViewBorder>(p, Ui);
            AddChild(Border);
        }

        public void RemoveBorder()
        {
            if (Border != null)
            {
                RemoveChild(Border);
                Border = null;
            }
        }
    }

    public class LLButton : LLUICtrl
    {
        private string mUnselectedLabel = "";
        private string mSelectedLabel = "";
        private bool mToggleState;
        private bool mFlashing;

        protected internal override void Construct()
        {
            mUnselectedLabel = PS("label");
            mSelectedLabel = Provided("label_selected") ? PS("label_selected") : mUnselectedLabel;
            mToggleState = PB("toggle_state");
            ImageUnselected = PS("image_unselected");
            ImageSelected = PS("image_selected");
            ImageOverlay = PS("image_overlay");
        }

        public string ImageUnselected;
        public string ImageSelected;

        public string Label => mUnselectedLabel;
        public string LabelSelected => mSelectedLabel;
        public string CurrentLabel => mToggleState ? mSelectedLabel : mUnselectedLabel;

        public void SetLabel(string label)
        {
            mUnselectedLabel = label ?? "";
            mSelectedLabel = label ?? "";
            Touch();
        }

        public void SetLabelSelected(string label)
        {
            mSelectedLabel = label ?? "";
            Touch();
        }

        public void SetLabelUnselected(string label)
        {
            mUnselectedLabel = label ?? "";
            Touch();
        }

        public bool ToggleState
        {
            get => mToggleState;
            set
            {
                if (mToggleState != value)
                {
                    mToggleState = value;
                    Touch();
                }
            }
        }

        public bool Flashing
        {
            get => mFlashing;
            set
            {
                if (mFlashing != value)
                {
                    mFlashing = value;
                    Touch();
                }
            }
        }

        public string ImageOverlay;

        public string HAlign => PS("halign", "center");
        public int PadLeft => P("pad_left", 4);
        public int PadRight => P("pad_right", 4);
        public int PadBottom => P("pad_bottom", 0);

        protected internal override void OnPostBuild()
        {
            base.OnPostBuild();
            AutoResize();
        }

        public void AutoResize()
        {
            if (!PB("auto_resize") || Ui == null)
            {
                return;
            }
            int labelWidth = Ui.TextWidth(CurrentLabel, PS("font", "SansSerifSmall"));
            int btnWidth = Rect.Width;
            int minWidth = labelWidth + PadLeft + PadRight;
            if (!string.IsNullOrEmpty(ImageOverlay))
            {
                (int ow, int oh) = Ui.ImageSize(ImageOverlay);
                if (oh > 0)
                {
                    float scale = (Rect.Height - (P("image_bottom_pad", 0) + P("image_top_pad", 0))) / (float)oh;
                    int overlayWidth = (int)System.Math.Round(ow * scale, System.MidpointRounding.AwayFromZero);
                    switch (PS("image_overlay_alignment", "center"))
                    {
                        case "left":
                        case "right":
                            minWidth += overlayWidth + P("imgoverlay_label_space", 1);
                            break;
                        case "center":
                        case "hcenter":
                            minWidth = System.Math.Max(minWidth, overlayWidth + PadLeft + PadRight);
                            break;
                    }
                }
            }
            if (btnWidth < minWidth)
            {
                Reshape(minWidth, Rect.Height);
            }
        }
    }

    public class LLProgressBar : LLUICtrl
    {
        public string ImageBar => PS("image_bar");
        public string ImageFill => PS("image_fill");
    }

    public class LLIconCtrl : LLUICtrl
    {
        public string ImageName => PS("image_name");
    }

    public class LLViewBorder : LLView
    {
        public int BorderWidth => Node != null ? Node.GetInt("border_thickness", 0) : 0;
        public string Bevel => Node != null ? Node.Get("bevel_style", "out") : "out";
        public string Style => Node != null ? Node.Get("border_style", "line") : "line";
    }

    public sealed class LLResizeHandle : LLView
    {
        public enum Corner { LeftTop, LeftBottom, RightTop, RightBottom }

        public Corner HandleCorner;
        public int MinWidth, MinHeight;

        public void SetResizeLimits(int minWidth, int minHeight)
        {
            MinWidth = minWidth;
            MinHeight = minHeight;
        }

        internal void SetCorner(Corner corner)
        {
            HandleCorner = corner;
            Follows = corner switch
            {
                Corner.LeftTop => Follows.Left | Follows.Top,
                Corner.LeftBottom => Follows.Left | Follows.Bottom,
                Corner.RightTop => Follows.Right | Follows.Top,
                _ => Follows.Right | Follows.Bottom,
            };
        }

        public void Drag(int deltaX, int deltaY)
        {
            LLView resizingView = Parent;
            if (resizingView == null)
            {
                return;
            }
            LLRect origRect = resizingView.Rect;
            LLRect scaledRect = origRect;
            int xMultiple = 1;
            int yMultiple = 1;
            switch (HandleCorner)
            {
                case Corner.LeftTop: xMultiple = -1; yMultiple = 1; break;
                case Corner.LeftBottom: xMultiple = -1; yMultiple = -1; break;
                case Corner.RightTop: xMultiple = 1; yMultiple = 1; break;
                case Corner.RightBottom: xMultiple = 1; yMultiple = -1; break;
            }
            int newWidth = origRect.Width + xMultiple * deltaX;
            if (newWidth < MinWidth)
            {
                newWidth = MinWidth;
                deltaX = xMultiple * (MinWidth - origRect.Width);
            }
            int newHeight = origRect.Height + yMultiple * deltaY;
            if (newHeight < MinHeight)
            {
                newHeight = MinHeight;
                deltaY = yMultiple * (MinHeight - origRect.Height);
            }
            switch (HandleCorner)
            {
                case Corner.LeftTop: scaledRect.Translate(deltaX, 0); break;
                case Corner.LeftBottom: scaledRect.Translate(deltaX, deltaY); break;
                case Corner.RightBottom: scaledRect.Translate(0, deltaY); break;
            }
            scaledRect.Right = scaledRect.Left + newWidth;
            scaledRect.Top = scaledRect.Bottom + newHeight;
            resizingView.SetShape(scaledRect, true);
        }
    }

    public sealed class LLPanelObjectInventory : LLPanel
    {
        public bool ShowRootFolder => PB("show_root_folder", true);

        public LLFolderViewScrollContainer Scroller { get; private set; }
        public LLFolderView FolderView { get; private set; }

        public void Reset()
        {
            if (FolderView != null)
            {
                return;
            }
            FolderView = new LLFolderView { Ui = Ui };
            FolderView.Build("task inventory", new LLRect(0, 0, 0, 0));
            int offset = Border != null ? Math.Max(Border.BorderWidth, 1) << 1 : 0;
            var sp = new LLUIParams("scroll_container")
            {
                Name = "task inventory scroller",
                Rect = new LLRect(0, Rect.Height - offset, Rect.Width - offset, 0),
                FollowsFlags = Follows.All,
            };
            sp.Set("tab_stop", true);
            Scroller = LLUIFactory.Create<LLFolderViewScrollContainer>(sp, Ui);
            AddChild(Scroller);
            Scroller.AddChild(FolderView);
            FolderView.Scroller = Scroller;
            FolderView.Follows = Follows.Left | Follows.Right | Follows.Top;
            FolderView.ShowEmptyMessage = false;
        }

        protected internal override void OnPostBuild()
        {
            base.OnPostBuild();
            Reset();
        }

        protected internal override void DrawLayout()
        {
            if (FolderView != null && FolderView.IsInVisibleChain())
            {
                FolderView.Arrange();
            }
            base.DrawLayout();
        }
    }

    public class LLInventoryPanel : LLPanel
    {
        public LLFolderViewScrollContainer Scroller { get; private set; }

        protected internal override void Construct()
        {
            base.Construct();
            var sp = new LLUIParams("scroll_container") { Rect = LocalRect };
            if (Node != null)
            {
                foreach (KeyValuePair<string, string> kv in Node.Attrs)
                {
                    if (kv.Key.StartsWith("scroll.", StringComparison.Ordinal))
                    {
                        sp.Attrs[kv.Key.Substring("scroll.".Length)] = kv.Value;
                    }
                }
            }
            Scroller = LLUIFactory.Create<LLFolderViewScrollContainer>(sp, Ui);
            AddChild(Scroller);
            FolderView = new LLFolderView { Ui = Ui };
            FolderView.Build(Name, new LLRect(0, 0, Rect.Width, 0));
            Scroller.AddChild(FolderView);
            FolderView.Scroller = Scroller;
            FolderView.Follows = Follows.All;
        }

        public LLFolderView FolderView { get; private set; }

        protected internal override void DrawLayout()
        {
            if (FolderView != null && FolderView.IsInVisibleChain())
            {
                FolderView.Arrange();
            }
            base.DrawLayout();
        }
    }

    public sealed class LLFolderView : LLView
    {
        private const int ICON_PAD = 2;
        private const int TEXT_PAD = 1;
        private const int STATUS_TEXT_HPAD = 6;
        private const int STATUS_TEXT_VPAD = 8;

        public LLLineEditor Renamer { get; private set; }
        public LLTextBox StatusTextBox { get; private set; }
        public LLScrollContainer Scroller;

        public int RowsHeight;
        public int RowsWidth;
        public bool HasVisibleRows;
        public bool ShowEmptyMessage = true;

        internal void Build(string panelName, LLRect rect)
        {
            Name = "";
            Tag = "folder_view";
            SetRect(rect);
            Reshape(rect.Width, rect.Height);
            var rp = new LLUIParams("line_editor") { Name = "ren", Rect = rect, Visible = false };
            rp.Set("font", "SansSerif").Set("max_length_bytes", 63).Set("commit_on_focus_lost", true);
            Renamer = LLUIFactory.Create<LLLineEditor>(rp, Ui);
            AddChild(Renamer);
            int lineHeight = LLUIContext.DefaultLineHeight("SansSerif");
            var textRect = new LLRect(rect.Left + ICON_PAD, rect.Top - TEXT_PAD, rect.Right, rect.Top - TEXT_PAD - lineHeight);
            var tp = new LLUIParams("text") { Name = panelName, Rect = textRect, Visible = false };
            tp.Set("font", "SansSerif").Set("parse_urls", true).Set("wrap", true)
              .Set("h_pad", STATUS_TEXT_HPAD).Set("v_pad", STATUS_TEXT_VPAD);
            StatusTextBox = LLUIFactory.Create<LLTextBox>(tp, Ui);
            StatusTextBox.Follows = Follows.Left | Follows.Top;
            AddChild(StatusTextBox);
        }

        public void Arrange()
        {
            LLRect scroll = Scroller != null ? Scroller.GetContentWindowRect() : LLRect.Null;
            Reshape(Math.Max(scroll.Width, RowsWidth), RowsHeight);
        }

        public override void Reshape(int width, int height, bool calledFromParent = true)
        {
            LLRect scroll = LLRect.Null;
            if (Scroller != null)
            {
                base.Reshape(width, height, calledFromParent);
                scroll = Scroller.GetContentWindowRect();
            }
            width = Math.Max(RowsWidth, scroll.Width);
            height = Math.Max(RowsHeight, scroll.Height);
            base.Reshape(width, height, calledFromParent);
        }

        protected internal override void DrawLayout()
        {
            if (HasVisibleRows)
            {
                StatusTextBox.SetVisible(false);
            }
            else if (ShowEmptyMessage)
            {
                StatusTextBox.SetVisible(true);
                StatusTextBox.SetShape(LocalRect);
            }
            DrawChildren();
        }
    }

    public sealed class LLAssetFilteredInventoryPanel : LLInventoryPanel
    {
    }

    public sealed class LLInventoryRecentItemsPanel : LLInventoryPanel
    {
    }

    public sealed class LLInventoryFavoritesItemsPanel : LLInventoryPanel
    {
    }

    public sealed class LLInventoryWornItemsPanel : LLInventoryPanel
    {
    }

    public sealed class LLInventorySingleFolderPanel : LLInventoryPanel
    {
    }

    public sealed class LLMenuButton : LLButton
    {
    }

    public sealed class LLDragAndDropButton : LLButton
    {
    }

    public sealed class LLFolderViewScrollContainer : LLScrollContainer
    {
    }

    public sealed class LLGroupDropTarget : LLView
    {
    }

    public sealed class LLAvatarIconCtrl : LLIconCtrl
    {
        public string DefaultIconName => PS("default_icon_name");
    }

    public sealed class LLGroupIconCtrl : LLIconCtrl
    {
        public string DefaultIconName => PS("default_icon_name");
    }

    public sealed class LLOutputMonitorCtrl : LLView
    {
    }

    public class LLCheckBoxCtrl : LLUICtrl
    {
        private enum EWordWrap { None, Down, Up }

        private EWordWrap mWordWrap;

        public LLTextBox Label { get; private set; }
        public LLButton Button { get; private set; }

        public bool Value
        {
            get => Button != null && Button.ToggleState;
            set
            {
                if (Button != null)
                {
                    Button.ToggleState = value;
                }
            }
        }

        protected internal override void Construct()
        {
            LLUIContext ui = UiOrDefault;
            mWordWrap = PS("word_wrap", "none") switch
            {
                "down" => EWordWrap.Down,
                "up" => EWordWrap.Up,
                _ => EWordWrap.None,
            };

            // *HACK Get rid of this with SL-55508...
            // this allows blank check boxes and radio boxes for now
            string localLabel = LabelParam;
            if (string.IsNullOrEmpty(localLabel))
            {
                localLabel = " ";
            }

            var tbparams = new LLUIParams("text").Set("value", localLabel);
            if (Provided("font"))
            {
                tbparams.Set("font", Font);
            }
            tbparams.From(Node, "label_text.");
            LLRect labelBlockRect = XuiParamRect.FromParams(Node.Attrs, "label_text.");
            tbparams.Rect = labelBlockRect;
            Label = LLUIFactory.Create<LLTextBox>(tbparams, Ui);
            LLRect checkButtonRect = XuiParamRect.FromParams(Node.Attrs, "check_button.");
            if (mWordWrap != EWordWrap.None)
            {
                // Not setWordWrap(mWordWrap != WRAP_NONE) because there might be some old lurking code that sets it manually
                Label.SetWordWrap(true);
                int newWidth = Rect.Width - checkButtonRect.Width - ui.Settings.UICheckboxctrlHPad;
                LLRect lr = Label.Rect;
                lr.Right = lr.Left + newWidth;
                Label.SetRect(lr);
            }
            Label.ReshapeToFitText();

            LLRect labelRect = Label.Rect;
            if (Label.LineCount > 1)
            {
                if (mWordWrap == EWordWrap.Down)
                {
                    // reshapeToFitText uses LLView::reshape() which always reshapes
                    // from bottom to top, but we want to extend the bottom
                    int delta = LLMath.Round(ui.LineHeight(Label.Font) * Label.LineSpacingMult) - labelRect.Height;
                    labelRect.Translate(0, delta);
                    Label.SetRect(labelRect);
                }
            }

            AddChild(Label);

            // Button
            // Note: button cover the label by extending all the way to the right and down.
            LLRect btnRect = checkButtonRect;
            btnRect.SetOriginAndSize(
                btnRect.Left,
                Math.Min(btnRect.Bottom, labelRect.Bottom),
                Math.Max(btnRect.Right, labelRect.Right - btnRect.Left),
                Math.Max(labelRect.Height, btnRect.Top));
            var bp = new LLUIParams("button")
            {
                Rect = btnRect,
                FollowsFlags = Follows.Left | Follows.Bottom,
            };
            bp.Set("commit_on_return", false).Set("toggle_state", PB("initial_value", false));
            bp.From(Node, "check_button.");
            Button = LLUIFactory.Create<LLButton>(bp, Ui);
            AddChild(Button);
        }

        public override void Reshape(int width, int height, bool calledFromParent = true)
        {
            LLRect rect = Rect;
            int deltaWidth = width - rect.Width;
            int deltaHeight = height - rect.Height;

            if (deltaWidth != 0 || deltaHeight != 0)
            {
                // adjust our rectangle
                rect.Right = Rect.Left + width;
                rect.Top = Rect.Bottom + height;
                SetRect(rect);
            }
            if (Label == null)
            {
                return;
            }

            // reshapeToFitText reshapes label to minimal size according to last bounding box
            // it will work fine in case of decrease of space, but if we get more space or text
            // becomes longer, label will fail to grow so reinit label's dimentions.
            LLRect labelRect = Label.Rect;
            int newWidth = rect.Width - labelRect.Left;
            Label.Reshape(newWidth, labelRect.Height, true);

            int labelTop = labelRect.Top;
            Label.ReshapeToFitText(true);

            labelRect = Label.Rect;
            if (labelTop != labelRect.Top && mWordWrap == EWordWrap.Down)
            {
                int delta = labelTop - labelRect.Top;
                labelRect.Translate(0, delta);
                Label.SetRect(labelRect);
            }

            // Button
            // Note: button cover the label by extending all the way to the right and down.
            LLRect btnRect = Button.Rect;
            btnRect.SetOriginAndSize(
                btnRect.Left,
                Math.Min(btnRect.Bottom, labelRect.Bottom),
                Math.Max(btnRect.Width, labelRect.Right - btnRect.Left),
                Math.Max(labelRect.Top - btnRect.Bottom, btnRect.Height));
            Button.SetShape(btnRect);
        }

        public void SetLabel(string label)
        {
            Label.SetText(label);
            Reshape(Rect.Width, Rect.Height, false);
        }
    }

    public class LLLineEditor : LLUICtrl
    {
        public LLViewBorder Border { get; private set; }
        public string Text = "";
        public int TextPadLeft => P("text_pad_left", 0);
        public int TextPadRight => P("text_pad_right", 0);

        protected internal override void Construct()
        {
            Text = Provided("default_text") ? PS("default_text") : InitialValue;
            LLRect borderRect = LocalRect;
            // adjust for gl line drawing glitch
            borderRect.Top -= 1;
            borderRect.Right -= 1;
            var bp = new LLUIParams("view_border")
            {
                Rect = borderRect,
                FollowsFlags = Follows.All,
            };
            bp.Set("bevel_style", "in");
            bp.From(Node, "border.");
            Border = LLUIFactory.Create<LLViewBorder>(bp, Ui);
            AddChild(Border);
        }

        public override void SetRect(LLRect rect)
        {
            base.SetRect(rect);
            if (Border != null)
            {
                LLRect borderRect = Border.Rect;
                // Scalable UI somehow made these rectangles off-by-one.
                // I don't know why. JC
                borderRect.SetOriginAndSize(borderRect.Left, borderRect.Bottom, rect.Width - 1, rect.Height - 1);
                Border.SetRect(borderRect);
            }
        }

        protected internal override void DrawLayout()
        {
            Border.SetVisible(false);
            base.DrawLayout();
        }
    }

    public class LLSpinCtrl : LLUICtrl
    {
        public LLTextBox LabelBox { get; private set; }
        public LLButton UpButton { get; private set; }
        public LLButton DownButton { get; private set; }
        public LLLineEditor Editor { get; private set; }

        protected internal override void Construct()
        {
            LLUISettings s = UiOrDefault.Settings;
            // <FS:Ansariel> Option to calculate dynamic button height
            int spinctrlBtnHeight = PB("dynamic_button_height") ? Rect.Height / 2 : s.UISpinctrlBtnHeight;

            int centeredTop = Rect.Height;
            int centeredBottom = Rect.Height - 2 * spinctrlBtnHeight;
            int btnLeft = 0;
            // reserve space for spinner
            int labelWidth = LLMath.Clamp(P("label_width"), 0, Math.Max(0, Rect.Width - 40));

            // Label
            if (!string.IsNullOrEmpty(LabelParam))
            {
                var labelRect = new LLRect(0, centeredTop, labelWidth, centeredBottom);
                var lp = new LLUIParams("text")
                {
                    Name = "SpinCtrl Label",
                    Rect = labelRect,
                };
                lp.Set("wrap", PB("label_wrap")).Set("value", LabelParam);
                if (Provided("font"))
                {
                    lp.Set("font", Font);
                }
                LabelBox = LLUIFactory.Create<LLTextBox>(lp, Ui);
                AddChild(LabelBox);
                btnLeft += labelRect.Right + s.UISpinctrlSpacing;
            }

            int btnRight = btnLeft + s.UISpinctrlBtnWidth;

            // Spin buttons
            var up = new LLUIParams("button") { Rect = new LLRect(btnLeft, Rect.Height, btnRight, Rect.Height - spinctrlBtnHeight) };
            up.From(Node, "up_button.");
            UpButton = LLUIFactory.Create<LLButton>(up, Ui);
            AddChild(UpButton);

            var down = new LLUIParams("button")
            {
                Rect = new LLRect(btnLeft, Rect.Height - spinctrlBtnHeight, btnRight, Rect.Height - 2 * spinctrlBtnHeight),
            };
            down.From(Node, "down_button.");
            DownButton = LLUIFactory.Create<LLButton>(down, Ui);
            AddChild(DownButton);

            var ep = new LLUIParams("line_editor")
            {
                Name = "SpinCtrl Editor",
                Rect = new LLRect(btnRight + 1, centeredTop, Rect.Width, centeredBottom),
                FollowsFlags = Follows.Left | Follows.Bottom,
            };
            if (Provided("font"))
            {
                ep.Set("font", Font);
            }
            Editor = LLUIFactory.Create<LLLineEditor>(ep, Ui);
            AddChild(Editor);
        }
    }

    public class LLSearchEditor : LLUICtrl
    {
        public LLLineEditor Editor { get; private set; }
        public LLButton SearchButton { get; private set; }
        public LLButton ClearButton { get; private set; }

        protected internal override void Construct()
        {
            IntParam(Node, "search_button.top_pad", out int srchTopPad);
            RectParam(Node, "search_button.", "height", out int srchHeight);
            RectParam(Node, "search_button.", "width", out int srchWidth);
            IntParam(Node, "search_button.left_pad", out int srchLeftPad);
            int srchBtnTop = srchTopPad + srchHeight;
            int srchBtnRight = srchWidth + srchLeftPad;
            var srchBtnRect = new LLRect(srchLeftPad, srchBtnTop, srchBtnRight, srchTopPad);

            RectParam(Node, "clear_button.", "bottom", out int clrBottom);
            RectParam(Node, "clear_button.", "height", out int clrHeight);
            RectParam(Node, "clear_button.", "width", out int clrWidth);
            IntParam(Node, "clear_button.pad_right", out int clrPadRight);
            IntParam(Node, "clear_button.pad_left", out int clrPadLeft);
            int clrBtnTop = clrBottom + clrHeight;
            int clrBtnRight = Rect.Width - clrPadRight;
            int clrBtnLeft = clrBtnRight - clrWidth;
            var clearBtnRect = new LLRect(clrBtnLeft, clrBtnTop, clrBtnRight, clrBottom);

            int textPadLeft = P("text_pad_left");
            int textPadRight = P("text_pad_right");

            bool searchVisible = PB("search_button_visible");
            bool clearVisible = PB("clear_button_visible");
            if (searchVisible)
            {
                textPadLeft += srchBtnRect.Width;
            }
            if (clearVisible)
            {
                textPadRight = Rect.Width - clrBtnLeft + clrPadLeft;
            }

            // Set up line editor.
            var lp = new LLUIParams("line_editor")
            {
                Name = "filter edit box",
                Rect = LocalRect,
                FollowsFlags = Follows.All,
            };
            lp.Set("text_pad_left", textPadLeft).Set("text_pad_right", textPadRight).Set("revert_on_esc", false);
            foreach (string k in new[] { "background_image", "background_image_focused" })
            {
                if (Provided(k))
                {
                    lp.Set(k, PS(k));
                }
            }
            lp.FromAll(Node);
            lp.Attrs.Remove("visible");
            lp.Visible = Visible;
            Editor = LLUIFactory.Create<LLLineEditor>(lp, Ui);
            AddChild(Editor);

            if (searchVisible)
            {
                // Set up search button.
                var sp = new LLUIParams("button")
                {
                    Name = "search button",
                    Rect = srchBtnRect,
                    FollowsFlags = Follows.Left | Follows.Top,
                };
                sp.Set("tab_stop", false);
                sp.From(Node, "search_button.");
                SearchButton = LLUIFactory.Create<LLButton>(sp, Ui);
                Editor.AddChild(SearchButton);
            }

            if (clearVisible)
            {
                // Set up clear button.
                var cp = new LLUIParams("button")
                {
                    Name = "clear button",
                    Rect = clearBtnRect,
                    FollowsFlags = Follows.Right | Follows.Top,
                };
                cp.Set("tab_stop", false);
                cp.From(Node, "clear_button.");
                ClearButton = LLUIFactory.Create<LLButton>(cp, Ui);
                Editor.AddChild(ClearButton);
            }
        }

        protected internal override void DrawLayout()
        {
            ClearButton?.SetVisible(!string.IsNullOrEmpty(Editor.Text));
            base.DrawLayout();
        }

        public string Text
        {
            get => Editor.Text;
            set
            {
                Editor.Text = value ?? "";
                Editor.Touch();
            }
        }

        private static void IntParam(XuiNode node, string key, out int value) => value = node.GetInt(key, 0);

        private static void RectParam(XuiNode node, string block, string field, out int value)
        {
            string full = block + "rect." + field;
            value = node.Has(full) ? node.GetInt(full, 0) : node.GetInt(block + field, 0);
        }
    }

    public sealed class LLFilterEditor : LLSearchEditor
    {
    }

    public sealed class FSCopyTransInventoryDropTarget : LLLineEditor
    {
    }

    public sealed class FSEmbeddedItemDropTarget : LLTextBox
    {
    }

    public sealed class LLUICtrlLocate : LLUICtrl
    {
    }

    public sealed class LLTextureCtrl : LLUICtrl
    {
        private const int BTN_HEIGHT_SMALL = 23;

        public LLTextBox Caption { get; private set; }
        public LLTextBox TentativeLabel { get; private set; }
        public LLViewBorder Border { get; private set; }
        public int CaptionHeight { get; private set; }
        public bool Tentative;

        protected internal override void Construct()
        {
            LLUIContext ui = UiOrDefault;
            // <FS:Zi> leave some room underneath the image for the caption
            CaptionHeight = PB("show_caption", true) ? BTN_HEIGHT_SMALL : 0;

            var cp = new LLUIParams("text")
            {
                Name = LabelParam,
                // <FS:Zi> Fix label width
                Rect = new LLRect(0, BTN_HEIGHT_SMALL, P("label_width", -1) == -1 ? Rect.Width : P("label_width", -1), 0),
                FollowsFlags = Follows.Left | Follows.Right | Follows.Bottom,
            };
            cp.Set("value", LabelParam);
            cp.From(Node, "caption_text.");
            Caption = LLUIFactory.Create<LLTextBox>(cp, Ui);
            AddChild(Caption);

            int imageTop = Rect.Height;
            int imageBottom = CaptionHeight;
            int imageMiddle = (imageTop + imageBottom) / 2;
            int lineHeight = ui.LineHeight("SansSerifSmall");

            var tp = new LLUIParams("text")
            {
                Name = "Multiple",
                Rect = new LLRect(0, imageMiddle + lineHeight / 2, Rect.Width, imageMiddle - lineHeight / 2),
                FollowsFlags = Follows.All,
            };
            tp.From(Node, "multiselect_text.");
            TentativeLabel = LLUIFactory.Create<LLTextBox>(tp, Ui);
            TentativeLabel.SetText("Multiple");
            TentativeLabel.SetHAlign("center");
            AddChild(TentativeLabel);

            LLRect borderRect = LocalRect;
            borderRect.Bottom += CaptionHeight;
            var bp = new LLUIParams("view_border") { Name = "border", Rect = borderRect };
            bp.From(Node, "border.");
            Border = LLUIFactory.Create<LLViewBorder>(bp, Ui);
            AddChild(Border);
        }

        public LLRect ImageRect
        {
            get
            {
                var border = new LLRect(0, Rect.Height, Rect.Width, CaptionHeight);
                border.Stretch(-1);
                return border;
            }
        }

        protected internal override void DrawLayout()
        {
            TentativeLabel.SetVisible(Tentative);
            base.DrawLayout();
        }
    }

    public sealed class LLDragHandle : LLView
    {
        private const int LEADING_PAD = 5;
        private const int TITLE_HPAD = 8;
        private const int BORDER_PAD = 1;
        private const int LEFT_PAD = BORDER_PAD + TITLE_HPAD + LEADING_PAD;

        public LLTextBox TitleBox { get; private set; }
        public LLRect ButtonsRect;
        public int LabelVPad;
        public string TitleFont = "SansSerif";
        public string TitleFontShadow = "soft";

        public void SetTitle(string title)
        {
            string trimmed = (title ?? "").Trim();
            if (TitleBox != null)
            {
                TitleBox.SetText(trimmed);
            }
            else
            {
                var p = new LLUIParams("text")
                {
                    Name = "Drag Handle Title",
                    Rect = Rect,
                    FollowsFlags = Follows.Top | Follows.Left | Follows.Right,
                };
                p.Set("value", trimmed).Set("font", TitleFont).Set("font_shadow", TitleFontShadow)
                 .Set("use_ellipses", true).Set("parse_urls", false);
                TitleBox = LLUIFactory.Create<LLTextBox>(p, Ui);
                AddChild(TitleBox);
            }
            ReshapeTitleBox();
        }

        public string Title => TitleBox != null ? TitleBox.Text : "";

        public void SetTitleVisible(bool visible) => TitleBox?.SetVisible(visible);

        public void ReshapeTitleBox()
        {
            if (TitleBox == null)
            {
                return;
            }
            int titleWidth = Rect.Width;
            titleWidth -= LEFT_PAD + 2 * BORDER_PAD + ButtonsRect.Width;
            int titleHeight = (Ui ?? LLUIContext.Default).LineHeight("SansSerif");
            var titleRect = LLRect.FromLeftTop(LEFT_PAD, Rect.Height - LabelVPad, titleWidth, titleHeight);
            // calls reshape on mTitleBox
            TitleBox.SetShape(titleRect);
        }

        public override void Reshape(int width, int height, bool calledFromParent = true)
        {
            base.Reshape(width, height, calledFromParent);
            ReshapeTitleBox();
        }
    }

    internal static class XuiInt
    {
        public static string S(int v) => v.ToString(CultureInfo.InvariantCulture);
    }
}
