// Part of libcrystalfrost; licensed under the GNU Lesser General Public License, version 2.1.

using System;
using CrystalFrost.Runtime.UI.Xui;

namespace CrystalFrost.Runtime.UI.Layout
{
    public sealed class LLFloater : LLPanel
    {
        private const int LLPANEL_BORDER_WIDTH = 1;
        private const int RESIZE_BAR_THICKNESS = 3;
        private const int RESIZE_HANDLE_WIDTH = 11;
        private const int RESIZE_HANDLE_HEIGHT = 11;
        private const int DRAG_HANDLE_WIDTH = 16;

        public enum EFloaterButton { Close = 0, Snooze, Restore, Minimize, TearOff, Dock, Help, Count }

        private static readonly string[] sButtonNames =
        {
            "llfloater_close_btn",      //BUTTON_CLOSE
            "llfloater_snooze_btn",     //BUTTON_SNOOZE
            "llfloater_restore_btn",    //BUTTON_RESTORE
            "llfloater_minimize_btn",   //BUTTON_MINIMIZE
            "llfloater_tear_off_btn",   //BUTTON_TEAR_OFF
            "llfloater_dock_btn",       //BUTTON_DOCK
            "llfloater_help_btn",       //BUTTON_HELP
        };

        private static readonly string[] sButtonImages =
        {
            "close_image", "snooze_image", "restore_image", "minimize_image", "tear_off_image", "dock_image", "help_image",
        };

        private readonly LLButton[] mButtons = new LLButton[(int)EFloaterButton.Count];
        private readonly bool[] mButtonsEnabled = new bool[(int)EFloaterButton.Count];
        private bool mCanTearOff, mCanMinimize, mCanClose, mCanSnooze, mCanDock, mDragOnLeft, mResizable;
        private const bool mMinimized = false;
        private float mButtonScale = 1f;
        private string mTitle = "";
        private string mHelpTopic = "";
        private bool mPositioningSpecified;

        public LLDragHandle DragHandle { get; private set; }
        public readonly LLResizeBar[] ResizeBars = new LLResizeBar[4];
        public readonly LLResizeHandle[] ResizeHandles = new LLResizeHandle[4];
        public int MinWidth { get; private set; }
        public int MinHeight { get; private set; }
        public int HeaderHeight { get; private set; }
        public int LegacyHeaderHeight { get; private set; }
        public bool CanResize => mResizable;
        public string Title => mTitle;

        public LLButton GetButton(EFloaterButton b) => mButtons[(int)b];


        internal void ConstructFloater(XuiNode defaults)
        {
            Node = defaults;
            ReadFlags(defaults);
            HeaderHeight = defaults.GetInt("header_height", 0);
            LegacyHeaderHeight = defaults.GetInt("legacy_header_height", 0);
            MinWidth = defaults.GetInt("min_width", 0);
            MinHeight = defaults.GetInt("min_height", 0);

            AddDragHandle(defaults);
            AddResizeCtrls();
            InitFloaterParams(defaults);
            InitFloater(defaults);
        }

        private void ReadFlags(XuiNode p)
        {
            mCanTearOff = p.GetBool("can_tear_off", true);
            mCanMinimize = p.GetBool("can_minimize", true);
            mCanClose = p.GetBool("can_close", true);
            mCanSnooze = p.GetBool("can_snooze", false);
            mDragOnLeft = p.GetBool("can_drag_on_left", false);
            mResizable = p.GetBool("can_resize", false);
        }

        internal void InitFloaterXml(XuiNode node, LLRect rect)
        {
            Node = node;
            SetShape(rect);
            InitFloaterParams(node);
            InitFloater(node);
        }

        internal void FinishFloaterXml()
        {
            // HACK: When we changed the header height to 25 pixels in Viewer 2, rather
            // than re-layout all the floaters we use this value in pixels to make the
            // whole floater bigger and change the top-left coordinate for widgets.
            int headerStretch = HeaderHeight - LegacyHeaderHeight;
            if (headerStretch > 0)
            {
                // Stretch the floater vertically, don't move widgets
                LLRect rect = Rect;
                rect.Top += headerStretch;

                // This will also update drag handle, title bar, close box, etc.
                SetRect(rect);
            }
            MoveResizeHandlesToFront();
        }

        private void InitFloaterParams(XuiNode p)
        {
            // override any follows flags
            mPositioningSpecified = p.Get("positioning", "relative") == "specified";
            Follows = mPositioningSpecified ? p.Follows : Follows.None;
            mHelpTopic = p.Get("help_topic");

            mTitle = p.Get("title");
            ApplyTitle();

            ReadFlags(p);
            SetCanTearOff(mCanTearOff);
            SetCanMinimize(mCanMinimize);
            SetCanClose(mCanClose);
            mCanDock = p.GetBool("can_dock", false);
            SetCanResize(mResizable);
            SetResizeLimits(p.GetInt("min_width", 0), p.GetInt("min_height", 0));

            HeaderHeight = p.GetInt("header_height", 0);
            LegacyHeaderHeight = p.GetInt("legacy_header_height", 0);

            DragHandle?.SetTitleVisible(p.GetBool("show_title", true));
        }

        private void InitFloater(XuiNode p)
        {
            LLUISettings s = UiOrDefault.Settings;
            // Close button.
            if (mCanClose)
            {
                mButtonsEnabled[(int)EFloaterButton.Close] = true;
            }
            // Help button: '?'
            mButtonsEnabled[(int)EFloaterButton.Help] = !string.IsNullOrEmpty(mHelpTopic) && !s.FSHideHelpButtons;
            // Minimize button only for top draggers
            if (!mDragOnLeft && mCanMinimize)
            {
                mButtonsEnabled[(int)EFloaterButton.Minimize] = true;
            }
            if (mCanDock)
            {
                mButtonsEnabled[(int)EFloaterButton.Dock] = true;
            }
            // <FS:Ansariel> FIRE-11724: Snooze group chat
            if (mCanSnooze)
            {
                mButtonsEnabled[(int)EFloaterButton.Snooze] = true;
            }
            BuildButtons(p);
        }

        private void AddDragHandle(XuiNode p)
        {
            if (DragHandle == null)
            {
                var dp = new LLUIParams("drag_handle")
                {
                    Name = mDragOnLeft ? "drag" : "Drag Handle",
                    FollowsFlags = Follows.All,
                    Rect = LLRect.Null,
                };
                DragHandle = LLUIFactory.Create<LLDragHandle>(dp, Ui);
                DragHandle.TitleFont = p.Get("header_font", "SansSerif");
                DragHandle.TitleFontShadow = p.Get("header_font_shadow", "none");
                DragHandle.LabelVPad = p.GetInt("header_vpad", 7);
                DragHandle.SetTitle(mTitle);
                AddChild(DragHandle);
            }
            LayoutDragHandle();
            ApplyTitle();
        }

        private void LayoutDragHandle()
        {
            int closeBoxSize = mCanClose ? UiOrDefault.Settings.UIFloaterCloseBoxSize : 0;
            LLRect rect;
            if (mDragOnLeft)
            {
                rect = LLRect.FromLeftTop(0, 0, DRAG_HANDLE_WIDTH, Rect.Height - LLPANEL_BORDER_WIDTH - closeBoxSize);
            }
            else // drag on top
            {
                rect = LocalRect;
            }
            DragHandle.SetShape(rect);
            UpdateTitleButtons();
        }

        private void ApplyTitle()
        {
            DragHandle?.SetTitle(mTitle);
        }

        public void SetTitle(string title)
        {
            mTitle = title ?? "";
            ApplyTitle();
        }

        private void AddResizeCtrls()
        {
            string[] barNames = { "resizebar_left", "resizebar_top", "resizebar_right", "resizebar_bottom" };
            LLResizeBar.Side[] sides = { LLResizeBar.Side.Left, LLResizeBar.Side.Top, LLResizeBar.Side.Right, LLResizeBar.Side.Bottom };
            for (int i = 0; i < 4; i++)
            {
                var bar = LLUIFactory.Create<LLResizeBar>(new LLUIParams("resize_bar") { Name = barNames[i] }, Ui);
                bar.ResizingView = this;
                bar.SetSide(sides[i]);
                bar.MinSize = i == 0 || i == 2 ? MinWidth : MinHeight;
                ResizeBars[i] = bar;
                AddChild(bar);
            }

            string[] handleNames = { "resizehandle_bottomright", "resizehandle_topright", "resizehandle_bottomleft", "resizehandle_topleft" };
            LLResizeHandle.Corner[] corners =
            {
                LLResizeHandle.Corner.RightBottom, LLResizeHandle.Corner.RightTop,
                LLResizeHandle.Corner.LeftBottom, LLResizeHandle.Corner.LeftTop,
            };
            for (int i = 0; i < 4; i++)
            {
                var hp = new LLUIParams("resize_handle") { Name = handleNames[i] };
                hp.Set("mouse_opaque", false);
                var handle = LLUIFactory.Create<LLResizeHandle>(hp, Ui);
                handle.SetCorner(corners[i]);
                handle.SetResizeLimits(MinWidth, MinHeight);
                ResizeHandles[i] = handle;
                AddChild(handle);
            }
            LayoutResizeCtrls();
        }

        private void LayoutResizeCtrls()
        {
            int w = Rect.Width;
            int h = Rect.Height;
            // Resize bars (sides)
            ResizeBars[0].SetRect(new LLRect(0, h, RESIZE_BAR_THICKNESS, 0));
            ResizeBars[1].SetRect(new LLRect(0, h, w, h - RESIZE_BAR_THICKNESS));
            ResizeBars[2].SetRect(new LLRect(w - RESIZE_BAR_THICKNESS, h, w, 0));
            ResizeBars[3].SetRect(new LLRect(0, RESIZE_BAR_THICKNESS, w, 0));

            // Resize handles (corners)
            ResizeHandles[0].SetRect(new LLRect(w - RESIZE_HANDLE_WIDTH, RESIZE_HANDLE_HEIGHT, w, 0));
            ResizeHandles[1].SetRect(new LLRect(w - RESIZE_HANDLE_WIDTH, h, w, h - RESIZE_HANDLE_HEIGHT));
            ResizeHandles[2].SetRect(new LLRect(0, RESIZE_HANDLE_HEIGHT, RESIZE_HANDLE_WIDTH, 0));
            ResizeHandles[3].SetRect(new LLRect(0, h, RESIZE_HANDLE_WIDTH, h - RESIZE_HANDLE_HEIGHT));
        }

        private void EnableResizeCtrls(bool enable, bool width = true, bool height = true)
        {
            mResizable = enable;
            for (int i = 0; i < 4; i++)
            {
                if (ResizeBars[i] != null)
                {
                    bool w = i == 0 || i == 2;
                    ResizeBars[i].SetVisible(enable && (w ? width : height));
                    ResizeBars[i].Enabled = enable && (w ? width : height);
                }
                if (ResizeHandles[i] != null)
                {
                    ResizeHandles[i].SetVisible(enable && width && height);
                    ResizeHandles[i].Enabled = enable && width && height;
                }
            }
        }

        public void SetCanResize(bool canResize)
        {
            mResizable = canResize;
            EnableResizeCtrls(canResize);
        }

        public void SetResizeLimits(int minWidth, int minHeight)
        {
            MinWidth = minWidth;
            MinHeight = minHeight;
            for (int i = 0; i < 4; i++)
            {
                if (ResizeBars[i] != null)
                {
                    ResizeBars[i].SetResizeLimits(i == 0 || i == 2 ? minWidth : minHeight, int.MaxValue);
                }
                ResizeHandles[i]?.SetResizeLimits(minWidth, minHeight);
            }
        }

        public void SetCanMinimize(bool canMinimize)
        {
            mCanMinimize = canMinimize;
            mButtonsEnabled[(int)EFloaterButton.Minimize] = canMinimize && !mMinimized;
            mButtonsEnabled[(int)EFloaterButton.Restore] = canMinimize && mMinimized;
            UpdateTitleButtons();
        }

        public void SetCanClose(bool canClose)
        {
            mCanClose = canClose;
            mButtonsEnabled[(int)EFloaterButton.Close] = canClose;
            UpdateTitleButtons();
        }

        public void SetCanTearOff(bool canTearOff)
        {
            mCanTearOff = canTearOff;
            mButtonsEnabled[(int)EFloaterButton.TearOff] = false;
            UpdateTitleButtons();
        }

        private void BuildButtons(XuiNode p)
        {
            LLUISettings s = UiOrDefault.Settings;
            for (int i = 0; i < (int)EFloaterButton.Count; i++)
            {
                if (mButtons[i] != null)
                {
                    RemoveChild(mButtons[i]);
                    mButtons[i] = null;
                }

                LLRect btnRect;
                int size = LLMath.Round(s.UIFloaterCloseBoxSize * mButtonScale);
                if (mDragOnLeft)
                {
                    btnRect = LLRect.FromLeftTop(LLPANEL_BORDER_WIDTH,
                                                 Rect.Height - s.UICloseBoxFromTop - (s.UIFloaterCloseBoxSize + 1) * (i + 1), size, size);
                }
                else
                {
                    btnRect = LLRect.FromLeftTop(Rect.Width - LLPANEL_BORDER_WIDTH - (s.UIFloaterCloseBoxSize + 1) * (i + 1),
                                                 Rect.Height - s.UICloseBoxFromTop, size, size);
                }

                var bp = new LLUIParams("button")
                {
                    Name = sButtonNames[i],
                    Rect = btnRect,
                    FollowsFlags = Follows.Top | Follows.Right,
                };
                string pressed = sButtonImages[i].Replace("_image", "_pressed_image");
                bp.Set("image_unselected", p.Get(sButtonImages[i])).Set("image_selected", p.Get(pressed))
                  .Set("image_hover_selected", p.Get(pressed)).Set("hover_glow_amount", "0.33").Set("tab_stop", false)
                  .Set("scale_image", true).Set("chrome", true);
                LLButton buttonp = LLUIFactory.Create<LLButton>(bp, Ui);
                AddChild(buttonp);
                mButtons[i] = buttonp;
            }
            UpdateTitleButtons();
        }

        private void UpdateTitleButtons()
        {
            LLUISettings s = UiOrDefault.Settings;
            LLRect buttonsRect = default;
            int buttonCount = 0;
            for (int i = 0; i < (int)EFloaterButton.Count; i++)
            {
                if (mButtons[i] == null)
                {
                    continue;
                }

                bool enabled = mButtonsEnabled[i];
                if (i == (int)EFloaterButton.Help)
                {
                    // don't show the help button if the floater is minimized
                    // or if it is a docked tear-off floater
                    if (mMinimized || mButtonsEnabled[(int)EFloaterButton.TearOff])
                    {
                        enabled = false;
                    }
                }

                mButtons[i].Enabled = enabled;

                if (enabled || (i == (int)EFloaterButton.Close && mButtonScale != 1f))
                {
                    buttonCount++;

                    int size = LLMath.Round(s.UIFloaterCloseBoxSize * mButtonScale);
                    LLRect btnRect;
                    if (mDragOnLeft)
                    {
                        btnRect = LLRect.FromLeftTop(LLPANEL_BORDER_WIDTH,
                                                     Rect.Height - s.UICloseBoxFromTop - (s.UIFloaterCloseBoxSize + 1) * buttonCount, size, size);
                    }
                    else
                    {
                        btnRect = LLRect.FromLeftTop(Rect.Width - LLPANEL_BORDER_WIDTH - (s.UIFloaterCloseBoxSize + 1) * buttonCount,
                                                     Rect.Height - s.UICloseBoxFromTop, size, size);
                    }

                    // first time here, init 'buttons_rect'
                    if (buttonCount == 1)
                    {
                        buttonsRect = btnRect;
                    }
                    else
                    {
                        // if mDragOnLeft=true then buttons are on top-left side vertically aligned
                        // title is not displayed in this case, calculating 'buttons_rect' for future use
                        if (mDragOnLeft)
                        {
                            buttonsRect.Bottom -= btnRect.Bottom;
                        }
                        else
                        {
                            buttonsRect.Left = btnRect.Left;
                        }
                    }
                    mButtons[i].SetRect(btnRect);
                    mButtons[i].SetVisible(true);
                    SendChildToFront(mButtons[i]);
                }
                else
                {
                    mButtons[i].SetVisible(false);
                }
            }
            if (DragHandle != null)
            {
                buttonsRect.Translate(-DragHandle.Rect.Left, -DragHandle.Rect.Bottom);
                DragHandle.ButtonsRect = buttonsRect;
            }
        }

        public override void SetRect(LLRect rect)
        {
            base.SetRect(rect);
            if (DragHandle != null && ResizeBars[0] != null)
            {
                LayoutDragHandle();
                LayoutResizeCtrls();
            }
        }

        private void MoveResizeHandlesToFront()
        {
            foreach (LLResizeBar bar in ResizeBars)
            {
                SendChildToFront(bar);
            }
            foreach (LLResizeHandle handle in ResizeHandles)
            {
                SendChildToFront(handle);
            }
        }

        public void ResizeByUser(int width, int height)
        {
            width = Math.Max(width, MinWidth);
            height = Math.Max(height, MinHeight);
            LLRect r = Rect;
            SetShape(new LLRect(r.Left, r.Top, r.Left + width, r.Top - height), true);
        }

        protected internal override void Construct()
        {
        }

        protected internal override void InitFromParams()
        {
        }
    }
}
