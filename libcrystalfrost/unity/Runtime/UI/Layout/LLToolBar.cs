// Part of libcrystalfrost; licensed under the GNU Lesser General Public License, version 2.1.
// Port of the geometry of llui's lltoolbar.cpp (LLToolBar, LLToolBarButton) with Firestorm's <FS:Zi> layout styles,
// alignment, text-only buttons and max_rows. The commands' state (enabled, running, flashing) and what a click does
// are the library's (the toolbar model); the renderer draws the buttons.

using System;
using System.Collections.Generic;
using CrystalFrost.Runtime.UI.Xui;

namespace CrystalFrost.Runtime.UI.Layout
{
    public enum ToolBarButtonType { IconsWithText = 0, IconsOnly = 1, TextOnly = 2 }
    public enum ToolBarSide { Bottom, Left, Right, Top }
    public enum ToolBarAlignment { Start, Center, End }
    public enum ToolBarLayoutStyle { None, Equalize, Fill }

    /// <summary>A command as the toolbar shows it (LLCommand's name, label, tooltip and icon; from the library).</summary>
    public sealed class ToolBarCommand
    {
        public string Name;
        public string Label;
        public string Tooltip;
        public string Icon;
    }

    /// <summary>The renderer's metrics: text widths in a Firestorm font, and skin image sizes.</summary>
    public interface IUiMetrics : ITextMeasure
    {
        /// <summary>The size of a skin image (LLUIImage::getWidth / getHeight); (0, 0) when unknown.</summary>
        (int width, int height) ImageSize(string image);
    }

    /// <summary>LLToolBarButton's geometry and look parameters.</summary>
    public sealed class LLToolBarButton : LLView
    {
        public string CommandName;
        public string Label;
        public string Tooltip;
        public string ImageOverlay;     // the command's icon (none for text-only buttons)
        public int WidthMin, WidthMax;  // mWidthRange
        public int DesiredHeight;
        public int InitialWidth;        // <FS:Zi> equalize
        public bool AutoResizeEnabled;
        public int LeftHPad, RightHPad, BottomVPad;
        public int ImageTopPad, ImageBottomPad;
        public int ImgOverlayLabelSpace;
        public string ImageOverlayAlignment;   // "left" | "right" | "center"
        public string HAlign;
        public string Font;
        /// <summary>The button parameters from the toolbar's button_* block ("a.b" keys without the prefix).</summary>
        public IReadOnlyDictionary<string, string> Params;

        internal IUiMetrics Metrics;

        public int ClampWidth(int width) => Math.Min(Math.Max(width, WidthMin), WidthMax);

        /// <summary>LLToolBarButton::reshape.</summary>
        public override void Reshape(int width, int height, bool calledFromParent = true)
        {
            base.Reshape(ClampWidth(width), height, calledFromParent);
            // <FS:Zi> Remember first width this button was set to, so we can calculate the equalized layout
            if (InitialWidth == 0)
            {
                InitialWidth = width;
            }
        }

        /// <summary>LLButton::autoResize / resize(label).</summary>
        public void AutoResize()
        {
            int labelWidth = Metrics != null ? Metrics.Width(Label ?? "", Font) : 0;
            int btnWidth = Rect.Width;
            if (!AutoResizeEnabled)
            {
                return;
            }
            int minWidth = labelWidth + LeftHPad + RightHPad;
            if (!string.IsNullOrEmpty(ImageOverlay) && Metrics != null)
            {
                (int w, int h) = Metrics.ImageSize(ImageOverlay);
                if (h > 0)
                {
                    float scaleFactor = (Rect.Height - (ImageOverlayBottomPadOrZero + ImageOverlayTopPadOrZero)) / (float)h;
                    int overlayWidth = LLMath.Round(w * scaleFactor);
                    switch (ImageOverlayAlignment)
                    {
                        case "left":
                        case "right":
                            minWidth += overlayWidth + ImgOverlayLabelSpace;
                            break;
                        case "center":
                        case "hcenter":
                            minWidth = Math.Max(minWidth, overlayWidth + LeftHPad + RightHPad);
                            break;
                    }
                }
            }
            if (btnWidth < minWidth)
            {
                Reshape(minWidth, Rect.Height);
            }
        }

        private int ImageOverlayBottomPadOrZero => ImageBottomPad;
        private int ImageOverlayTopPadOrZero => ImageTopPad;
    }

    /// <summary>LLToolBar.</summary>
    public sealed class LLToolBar : LLView
    {
        public const int RANK_NONE = -1;

        public ToolBarSide Side = ToolBarSide.Top;
        public ToolBarButtonType ButtonType;
        public bool ReadOnly;
        public bool Wrap = true;
        public int PadLeft, PadRight, PadTop, PadBottom, PadBetween, MinGirth;
        public ToolBarLayoutStyle LayoutStyle = ToolBarLayoutStyle.None;
        public ToolBarAlignment Alignment = ToolBarAlignment.Center;
        public int MaxRows;

        public LLLayoutStack CenteringStack { get; private set; }
        public LLLayoutPanel StartCenteringPanel { get; private set; }
        public LLLayoutPanel CenterPanel { get; private set; }
        public LLLayoutPanel EndCenteringPanel { get; private set; }
        public LLView ButtonPanel { get; private set; }
        public LLView CaretIcon { get; private set; }

        public readonly List<LLToolBarButton> Buttons = new();
        public readonly List<string> ButtonCommands = new();
        /// <summary>The button panel's look (the toolbar's button_panel block: bg_opaque_image, ...).</summary>
        public IReadOnlyDictionary<string, string> ButtonPanelParams { get; private set; }

        /// <summary>The command definitions (LLCommandManager): name -> label, tooltip, icon.</summary>
        public Func<string, ToolBarCommand> CommandLookup;
        /// <summary>The buttons were recreated (the renderer rebuilds its button objects).</summary>
        public event Action<LLToolBar> ButtonsChanged;

        // drag and drop insertion (getRankFromPosition)
        public bool DragAndDropTarget;
        public int DragX, DragY, DragGirth;

        private bool mNeedsLayout;
        private IUiMetrics mMetrics;
        private readonly Dictionary<ToolBarButtonType, Dictionary<string, string>> mButtonParams = new();

        public EOrientation Orientation => Side == ToolBarSide.Left || Side == ToolBarSide.Right
            ? EOrientation.Vertical : EOrientation.Horizontal;

        public static ToolBarButtonType ParseButtonType(string s) => s switch
        {
            "icons_with_text" => ToolBarButtonType.IconsWithText,
            "text_only" => ToolBarButtonType.TextOnly,
            _ => ToolBarButtonType.IconsOnly,
        };

        public static string ButtonTypeName(ToolBarButtonType t) => t switch
        {
            ToolBarButtonType.IconsWithText => "icons_with_text",
            ToolBarButtonType.TextOnly => "text_only",
            _ => "icons_only",
        };

        public static ToolBarAlignment ParseAlignment(string s) => s switch
        {
            "left" or "top" => ToolBarAlignment.Start,
            "right" or "bottom" => ToolBarAlignment.End,
            _ => ToolBarAlignment.Center,
        };

        public static ToolBarLayoutStyle ParseLayoutStyle(string s) => s switch
        {
            "equalize" => ToolBarLayoutStyle.Equalize,
            "fill" => ToolBarLayoutStyle.Fill,
            _ => ToolBarLayoutStyle.None,
        };

        /// <summary>LLToolBar::LLToolBar(params) + initFromParams.</summary>
        public void InitFromXui(XuiNode node, ITextMeasure metrics)
        {
            mMetrics = metrics as IUiMetrics;
            ReadOnly = node.GetBool("read_only", false);
            ButtonType = ParseButtonType(node.Get("button_display_mode"));
            Side = node.Get("side", "top") switch
            {
                "bottom" => ToolBarSide.Bottom,
                "left" => ToolBarSide.Left,
                "right" => ToolBarSide.Right,
                _ => ToolBarSide.Top,
            };
            Wrap = node.GetBool("wrap", true);
            PadLeft = node.GetInt("pad_left");
            PadRight = node.GetInt("pad_right");
            PadTop = node.GetInt("pad_top");
            PadBottom = node.GetInt("pad_bottom");
            PadBetween = node.GetInt("pad_between");
            MinGirth = node.GetInt("min_girth");
            LayoutStyle = ParseLayoutStyle(node.Get("layout_style", "none"));
            Alignment = node.Has("alignment") ? ParseAlignment(node.Get("alignment")) : ToolBarAlignment.Center;
            MaxRows = node.GetInt("max_rows", 0);

            mButtonParams[ToolBarButtonType.IconsWithText] = Block(node, "button_icon_and_text.");
            mButtonParams[ToolBarButtonType.IconsOnly] = Block(node, "button_icon.");
            mButtonParams[ToolBarButtonType.TextOnly] = Block(node, "button.");
            ButtonPanelParams = Block(node, "button_panel.");

            // the centering stack: [start border][center: the button panel][end border]
            EOrientation orientation = Orientation;
            CenteringStack = new LLLayoutStack { Name = "centering_stack", Tag = "layout_stack", Follows = Follows.All };
            CenteringStack.Orientation = orientation;
            CenteringStack.PanelSpacing = LLLayoutStack.DefaultResizeBarHeight;
            CenteringStack.SetRect(LocalRect);
            AddChild(CenteringStack);

            StartCenteringPanel = MakeBorderPanel("border_panel");
            CenteringStack.AddChild(StartCenteringPanel);

            CenterPanel = new LLLayoutPanel { Name = "center_panel", Tag = "layout_panel" };
            CenterPanel.SetRect(LocalRect);
            CenterPanel.mAutoResize = false;
            CenterPanel.mUserResize = false;
            CenterPanel.mMinDim = -1;
            CenterPanel.mExpandedMinDim = -1;
            CenterPanel.SetMaxDim(-1);
            CenterPanel.Follows = Follows.None;
            CenteringStack.AddChild(CenterPanel);

            ButtonPanel = new LLView { Name = "button_panel", Tag = "panel", Follows = Follows.Bottom | Follows.Left };
            ButtonPanel.SetRect(CenterPanel.LocalRect);
            CenterPanel.AddChild(ButtonPanel);

            EndCenteringPanel = MakeBorderPanel("border_panel");
            CenteringStack.AddChild(EndCenteringPanel);

            foreach (XuiParam command in node.Params)
            {
                if (command.Tag == "command")
                {
                    ButtonCommands.Add(command.Get("name"));
                }
            }
            mNeedsLayout = true;
        }

        private LLLayoutPanel MakeBorderPanel(string name)
        {
            var p = new LLLayoutPanel { Name = name, Tag = "layout_panel" };
            p.SetRect(LocalRect);
            p.mAutoResize = true;
            p.mUserResize = false;
            p.mMinDim = -1;
            p.mExpandedMinDim = -1;
            p.SetMaxDim(-1);
            p.Follows = Follows.None;
            return p;
        }

        private static Dictionary<string, string> Block(XuiNode node, string prefix)
        {
            var block = new Dictionary<string, string>(StringComparer.Ordinal);
            foreach (KeyValuePair<string, string> kv in node.Attrs)
            {
                if (kv.Key.StartsWith(prefix, StringComparison.Ordinal))
                {
                    block[kv.Key.Substring(prefix.Length)] = kv.Value;
                }
            }
            return block;
        }

        /// <summary>LLToolBar::postBuild (the caret is the XUI child "caret"); creates the buttons.</summary>
        protected internal override void OnPostBuild() => PostBuild();

        public void PostBuild()
        {
            CaretIcon = FindChild("caret", false);
            CreateButtons();
        }

        // ---- commands ---------------------------------------------------------------------------------------------

        public bool HasCommand(string name) => ButtonCommands.Contains(name);

        public LLToolBarButton FindButton(string name) => Buttons.Find(b => b.CommandName == name);

        /// <summary>LLToolBar::addCommand.</summary>
        public bool AddCommand(string name, int rank = RANK_NONE)
        {
            ToolBarCommand command = CommandLookup?.Invoke(name);
            if (command == null || HasCommand(name))
            {
                return false;
            }
            LLToolBarButton button = CreateButton(command);
            ButtonPanel.AddChild(button);
            if (rank >= ButtonCommands.Count || rank == RANK_NONE)
            {
                ButtonCommands.Add(name);
                Buttons.Add(button);
            }
            else
            {
                ButtonCommands.Insert(rank, name);
                Buttons.Insert(rank, button);
            }
            mNeedsLayout = true;
            UpdateLayoutAsNeeded();
            ButtonsChanged?.Invoke(this);
            return true;
        }

        /// <summary>LLToolBar::removeCommand: returns the rank it had (RANK_NONE if absent).</summary>
        public int RemoveCommand(string name)
        {
            int rank = ButtonCommands.IndexOf(name);
            if (rank < 0)
            {
                return RANK_NONE;
            }
            LLToolBarButton button = Buttons[rank];
            ButtonPanel.RemoveChild(button);
            ButtonCommands.RemoveAt(rank);
            Buttons.RemoveAt(rank);
            mNeedsLayout = true;
            ButtonsChanged?.Invoke(this);
            return rank;
        }

        /// <summary>LLToolBar::clearCommandsList.</summary>
        public void ClearCommandsList()
        {
            ButtonCommands.Clear();
            CreateButtons();
        }

        /// <summary>Replaces the command list (the library's toolbars.xml load).</summary>
        public void SetCommands(IReadOnlyList<string> names)
        {
            ButtonCommands.Clear();
            foreach (string name in names)
            {
                if (!ButtonCommands.Contains(name))
                {
                    ButtonCommands.Add(name);
                }
            }
            CreateButtons();
        }

        /// <summary>LLToolBar::setButtonType.</summary>
        public void SetButtonType(ToolBarButtonType buttonType)
        {
            bool regenerate = ButtonType != buttonType;
            ButtonType = buttonType;
            if (regenerate)
            {
                CreateButtons();
            }
        }

        public void SetAlignment(ToolBarAlignment alignment)
        {
            Alignment = alignment;
            mNeedsLayout = true;
        }

        public void SetLayoutStyle(ToolBarLayoutStyle style)
        {
            LayoutStyle = style;
            mNeedsLayout = true;
        }

        /// <summary>LLToolBar::createButtons.</summary>
        public void CreateButtons()
        {
            foreach (LLToolBarButton button in Buttons)
            {
                ButtonPanel.RemoveChild(button);
            }
            Buttons.Clear();
            for (int i = ButtonCommands.Count - 1; i >= 0; i--)
            {
                if (CommandLookup?.Invoke(ButtonCommands[i]) == null)
                {
                    ButtonCommands.RemoveAt(i);    // LLToolBar::addCommand refuses unknown commands
                }
            }
            foreach (string name in ButtonCommands)
            {
                LLToolBarButton button = CreateButton(CommandLookup(name));
                Buttons.Add(button);
                ButtonPanel.AddChild(button);
            }
            mNeedsLayout = true;
            ButtonsChanged?.Invoke(this);
        }

        /// <summary>LLToolBar::createButton (geometry and look).</summary>
        private LLToolBarButton CreateButton(ToolBarCommand command)
        {
            Dictionary<string, string> p = mButtonParams.TryGetValue(ButtonType, out var block) ? block : new Dictionary<string, string>();
            int Int(string key, int fallback) => p.TryGetValue(key, out string v) && int.TryParse(v, out int i) ? i : fallback;
            string Str(string key, string fallback) => p.TryGetValue(key, out string v) ? v : fallback;

            var button = new LLToolBarButton
            {
                Name = command.Name,
                Tag = "toolbar_button",
                CommandName = command.Name,
                Label = Str("label", command.Label),
                Tooltip = command.Tooltip,
                // <FS:Zi> Do not add an icon if we are using text only buttons
                ImageOverlay = ButtonType != ToolBarButtonType.TextOnly ? command.Icon : null,
                WidthMin = Int("button_width.min", 0),
                WidthMax = Int("button_width.max", int.MaxValue),
                DesiredHeight = Int("desired_height", 20),
                AutoResizeEnabled = Str("auto_resize", "false") == "true",
                LeftHPad = Int("pad_left", 4),     // LLBUTTON_H_PAD
                RightHPad = Int("pad_right", 4),
                BottomVPad = Int("pad_bottom", 0),
                ImageTopPad = Int("image_top_pad", 0),
                ImageBottomPad = Int("image_bottom_pad", 0),
                ImgOverlayLabelSpace = Int("imgoverlay_label_space", 1),
                ImageOverlayAlignment = Str("image_overlay_alignment", "center"),
                HAlign = Str("halign", "center"),
                Font = Str("font", "SansSerif"),
                Params = p,
                Follows = ParseFollows(Str("follows", "left|top")),
                Metrics = mMetrics,
            };
            if (p.ContainsKey("label") && p["label"].Length == 0)
            {
                button.Label = "";     // icons only: the template's empty label
            }
            return button;
        }

        private static Follows ParseFollows(string s)
        {
            Follows f = Follows.None;
            foreach (string token in s.Split('|'))
            {
                f |= token.Trim() switch
                {
                    "left" => Follows.Left,
                    "right" => Follows.Right,
                    "top" => Follows.Top,
                    "bottom" => Follows.Bottom,
                    "all" => Follows.All,
                    _ => Follows.None,
                };
            }
            return f;
        }

        // ---- layout -----------------------------------------------------------------------------------------------

        public override void Reshape(int width, int height, bool calledFromParent = true)
        {
            base.Reshape(width, height, calledFromParent);
            mNeedsLayout = true;
        }

        /// <summary>LLToolBar::draw's layout part: the button panel shows when there are buttons, then the layout.</summary>
        protected internal override void DrawLayout()
        {
            ButtonPanel.SetVisible(Buttons.Count > 0);
            UpdateLayoutAsNeeded();
            base.DrawLayout();
        }

        public void SetNeedsLayout() => mNeedsLayout = true;

        private void ResizeButtonsInRow(List<LLToolBarButton> buttonsInRow, int maxRowGirth)
        {
            // make buttons in current row all same girth
            foreach (LLToolBarButton button in buttonsInRow)
            {
                if (Orientation == EOrientation.Horizontal)
                {
                    button.Reshape(button.ClampWidth(button.Rect.Width), maxRowGirth);
                }
                else
                {
                    button.Reshape(maxRowGirth, button.Rect.Height);
                }
            }
        }

        /// <summary>LLToolBar::updateLayoutAsNeeded.</summary>
        public void UpdateLayoutAsNeeded()
        {
            if (!mNeedsLayout)
            {
                return;
            }

            EOrientation orientation = Orientation;

            int maxRowGirth = 0;
            int maxRowLength = 0;
            int maxLength, curStart, curRow, rowPadStart, rowPadEnd, girthPadEnd, rowRunningLength;

            if (orientation == EOrientation.Horizontal)
            {
                maxLength = Rect.Width - PadLeft - PadRight;
                rowPadStart = PadLeft;
                rowPadEnd = PadRight;
                curRow = PadTop;
                girthPadEnd = PadBottom;
            }
            else
            {
                maxLength = Rect.Height - PadTop - PadBottom;
                rowPadStart = PadTop;
                rowPadEnd = PadBottom;
                curRow = PadLeft;
                girthPadEnd = PadRight;
            }

            rowRunningLength = rowPadStart;
            curStart = rowPadStart;

            LLRect panelRect = ButtonPanel.LocalRect;
            var buttonsInRow = new List<LLToolBarButton>();

            // <FS:Zi> Add equalized and fill layout options
            int fullScreenWidth = maxLength;
            int equalizedWidth = 0;
            if (LayoutStyle == ToolBarLayoutStyle.Fill)
            {
                if (Buttons.Count > 0)
                {
                    equalizedWidth = (fullScreenWidth - PadBetween * (Buttons.Count + 1)) / Buttons.Count;
                }
            }
            else if (LayoutStyle == ToolBarLayoutStyle.Equalize)
            {
                foreach (LLToolBarButton button in Buttons)
                {
                    int width = button.InitialWidth;
                    if (width > equalizedWidth)
                    {
                        equalizedWidth = width;
                    }
                }
                int totalButtonWidth = Buttons.Count * equalizedWidth + (Buttons.Count + 1) * PadBetween;
                if (MaxRows > 0 && orientation == EOrientation.Horizontal && totalButtonWidth > fullScreenWidth)
                {
                    int buttonsPerRow = (int)MathF.Ceiling(Buttons.Count / (float)MaxRows);
                    equalizedWidth = (fullScreenWidth - PadBetween * (buttonsPerRow + 1)) / buttonsPerRow;
                }
            }
            // </FS:Zi>

            foreach (LLToolBarButton button in Buttons)
            {
                if (equalizedWidth != 0)
                {
                    if (button.WidthMin > equalizedWidth)
                    {
                        button.WidthMin = button.WidthMax = equalizedWidth;
                    }
                    else
                    {
                        button.WidthMax = equalizedWidth;
                    }
                    button.Reshape(equalizedWidth, button.DesiredHeight);
                }
                else
                {
                    button.Reshape(button.WidthMin, button.DesiredHeight);
                }
                button.AutoResize();

                int buttonClampedWidth = equalizedWidth != 0 ? equalizedWidth : button.ClampWidth(button.Rect.Width);

                int buttonLength = orientation == EOrientation.Horizontal ? buttonClampedWidth : button.Rect.Height;
                int buttonGirth = orientation == EOrientation.Horizontal ? button.Rect.Height : buttonClampedWidth;

                // wrap if needed
                if (Wrap
                    && LayoutStyle != ToolBarLayoutStyle.Fill      // <FS:Zi> Don't wrap in fill layout mode
                    && rowRunningLength + buttonLength > maxLength
                    && curStart != rowPadStart)
                {
                    if (orientation == EOrientation.Vertical)
                    {
                        // row girth (width in this case) is clamped to allowable button widths
                        maxRowGirth = button.ClampWidth(maxRowGirth);
                    }

                    // make buttons in current row all same girth
                    ResizeButtonsInRow(buttonsInRow, maxRowGirth);
                    buttonsInRow.Clear();

                    maxRowLength = Math.Max(maxRowLength, rowRunningLength);
                    rowRunningLength = rowPadStart;
                    curStart = rowPadStart;
                    curRow += maxRowGirth + PadBetween;
                    maxRowGirth = 0;
                }

                LLRect buttonRect = default;
                if (orientation == EOrientation.Horizontal)
                {
                    buttonRect.SetLeftTopAndSize(curStart, panelRect.Top - curRow, buttonClampedWidth, button.Rect.Height);
                }
                else
                {
                    buttonRect.SetLeftTopAndSize(curRow, panelRect.Top - curStart, buttonClampedWidth, button.Rect.Height);
                }
                button.SetShape(buttonRect);

                buttonsInRow.Add(button);

                rowRunningLength += buttonLength + PadBetween;
                curStart = rowRunningLength;
                maxRowGirth = Math.Max(buttonGirth, maxRowGirth);
            }

            // final resizing in "girth" direction
            int totalGirth = curRow + maxRowGirth + girthPadEnd;
            totalGirth = Math.Max(totalGirth, MinGirth);

            maxRowLength = Math.Max(maxRowLength, rowRunningLength - PadBetween + rowPadEnd);

            // <FS:Zi> Add equalized and fill layout options
            if (equalizedWidth == 0)
            {
                ResizeButtonsInRow(buttonsInRow, maxRowGirth);
            }

            // grow and optionally shift toolbar to accommodate buttons
            if (orientation == EOrientation.Horizontal)
            {
                if (Side == ToolBarSide.Top)
                {
                    // shift down to maintain top edge
                    Translate(0, Rect.Height - totalGirth);
                }
                Reshape(Rect.Width, totalGirth);
                ButtonPanel.Reshape(maxRowLength, totalGirth);
            }
            else
            {
                if (Side == ToolBarSide.Right)
                {
                    // shift left to maintain right edge
                    Translate(Rect.Width - totalGirth, 0);
                }
                Reshape(totalGirth, Rect.Height);
                ButtonPanel.Reshape(totalGirth, maxRowLength);
            }

            // make parent fit button panel
            ButtonPanel.Parent.SetShape(ButtonPanel.LocalRect);

            // re-center toolbar buttons
            CenteringStack.UpdateStackLayout();

            // <FS:Zi> Apply alignment settings
            switch (Alignment)
            {
                case ToolBarAlignment.Center:
                    StartCenteringPanel.SetVisible(true);
                    EndCenteringPanel.SetVisible(true);
                    break;
                case ToolBarAlignment.Start:
                    StartCenteringPanel.SetVisible(false);
                    EndCenteringPanel.SetVisible(true);
                    break;
                case ToolBarAlignment.End:
                    StartCenteringPanel.SetVisible(true);
                    EndCenteringPanel.SetVisible(false);
                    break;
            }

            if (Buttons.Count > 0)
            {
                ButtonPanel.SetVisible(true);
            }

            // don't clear flag until after we've resized ourselves, to avoid laying out every frame
            mNeedsLayout = false;
        }

        // ---- drag and drop ----------------------------------------------------------------------------------------

        /// <summary>
        /// LLToolBar::getRankFromPosition: where a button dropped at (x, y) (toolbar coordinates) would go; sets the
        /// caret position (DragX, DragY, DragGirth).
        /// </summary>
        public int GetRankFromPosition(int x, int y) => GetRankFromPosition(x, y, null);

        /// <summary>
        /// As <see cref="GetRankFromPosition(int, int)"/>, without one command's button: LLToolBarView::handleDropTool
        /// removes the dropped command from its toolbar first, then asks the rank among the remaining buttons (at
        /// their current places).
        /// </summary>
        public int GetRankFromPosition(int x, int y, string excludeCommand)
        {
            List<LLToolBarButton> buttons = Buttons;
            if (excludeCommand != null && Buttons.Exists(b => b.CommandName == excludeCommand))
            {
                buttons = Buttons.FindAll(b => b.CommandName != excludeCommand);
            }
            if (buttons.Count == 0)
            {
                return RANK_NONE;
            }

            int rank = 0;
            LLRect bp = ButtonPanel.RectIn(this);
            int buttonPanelX = x - bp.Left;
            int buttonPanelY = y - bp.Bottom;
            int dx = x - buttonPanelX;
            int dy = y - buttonPanelY;

            LLRect buttonRect = default;
            int i = 0;
            for (; i < buttons.Count; i++)
            {
                buttonRect = buttons[i].Rect;
                int pointX = buttonRect.Right + PadRight;
                int pointY = buttonRect.Bottom - PadBottom;
                if (buttonPanelX < pointX && buttonPanelY > pointY)
                {
                    break;
                }
                rank++;
            }
            if (i >= buttons.Count)
            {
                buttonRect = buttons[buttons.Count - 1].Rect;
            }

            if (rank < buttons.Count)
            {
                if (Orientation == EOrientation.Horizontal)
                {
                    int midPoint = (buttonRect.Right + buttonRect.Left) / 2;
                    if (buttonPanelX < midPoint)
                    {
                        DragX = buttonRect.Left - PadLeft;
                        DragY = buttonRect.Top + PadTop;
                    }
                    else
                    {
                        rank++;
                        DragX = buttonRect.Right + PadRight - 1;
                        DragY = buttonRect.Top + PadTop;
                    }
                }
                else
                {
                    int midPoint = (buttonRect.Top + buttonRect.Bottom) / 2;
                    if (buttonPanelY > midPoint)
                    {
                        DragX = buttonRect.Left - PadLeft;
                        DragY = buttonRect.Top + PadTop;
                    }
                    else
                    {
                        rank++;
                        DragX = buttonRect.Left - PadLeft;
                        DragY = buttonRect.Bottom - PadBottom + 1;
                    }
                }
            }
            else
            {
                // We hit passed the end of the list so put the insertion point at the end
                if (Orientation == EOrientation.Horizontal)
                {
                    DragX = buttonRect.Right + PadRight;
                    DragY = buttonRect.Top + PadTop;
                }
                else
                {
                    DragX = buttonRect.Left - PadLeft;
                    DragY = buttonRect.Bottom - PadBottom;
                }
            }

            DragGirth = Orientation == EOrientation.Horizontal
                ? buttonRect.Height + PadBottom + PadTop
                : buttonRect.Width + PadLeft + PadRight;

            DragX += dx;
            DragY += dy;
            return rank;
        }

        /// <summary>LLToolBar::draw's caret: its rectangle while a drag is over the toolbar (else null).</summary>
        public LLRect? CaretRect()
        {
            if (CaretIcon == null || !DragAndDropTarget || ButtonCommands.Count == 0)
            {
                return null;
            }
            LLRect caret = CaretIcon.Rect;
            return Orientation == EOrientation.Horizontal
                ? new LLRect(DragX - caret.Width / 2 + 1, DragY, DragX + caret.Width / 2 + 1, DragY - DragGirth)
                : new LLRect(DragX, DragY + caret.Height / 2, DragX + DragGirth, DragY - caret.Height / 2);
        }
    }
}
