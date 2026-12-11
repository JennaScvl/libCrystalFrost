// Part of libcrystalfrost; licensed under the GNU Lesser General Public License, version 2.1.
// The geometry of newview's llmediactrl.cpp (LLMediaCtrl, "web_browser") and llui's llwindowshade.cpp
// (LLWindowShade, the notification bar a media control makes over its page). Media is not ported: the renderer
// draws the control's rectangle only.

using System;
using CrystalFrost.Runtime.UI.Xui;

namespace CrystalFrost.Runtime.UI.Layout
{
    /// <summary>LLMediaCtrl: an LLPanel with its window shade ("notification_shade").</summary>
    public sealed class LLMediaCtrl : LLPanel
    {
        public LLWindowShade WindowShade { get; private set; }

        /// <summary>LLMediaCtrl::Params::start_url.</summary>
        public string StartUrl => PS("start_url");

        /// <summary>
        /// LLMediaCtrl::Params declares its own "border_visible", which replaces LLPanel's synonym of "border"
        /// (LLInitParam: the derived block's name registers last), and mBorder is never created: only "border" gives
        /// the panel a border.
        /// </summary>
        public override bool HasBorder => PB("border", false);

        /// <summary>LLMediaCtrl::LLMediaCtrl: LLPanel's, then the window shade (no media source).</summary>
        protected internal override void Construct()
        {
            base.Construct();
            var p = new LLUIParams("window_shade")
            {
                Name = "notification_shade",
                Rect = LocalRect,
                FollowsFlags = Follows.All,
            };
            p.Set("modal", true);
            WindowShade = LLUIFactory.Create<LLWindowShade>(p, Ui);
            AddChild(WindowShade);
        }
    }

    /// <summary>LLWindowShade (llwindowshade.cpp): a vertical stack with the notification area over the background.</summary>
    public sealed class LLWindowShade : LLUICtrl
    {
        private const int MIN_NOTIFICATION_AREA_HEIGHT = 30;
        private const int MAX_NOTIFICATION_AREA_HEIGHT = 100;

        private int mFormHeight;

        public LLLayoutPanel NotificationsArea { get; private set; }
        public LLLayoutPanel BackgroundArea { get; private set; }
        public LLTextBox NotificationsText { get; private set; }

        /// <summary>LLWindowShade::initFromParams.</summary>
        protected internal override void InitFromParams()
        {
            base.InitFromParams();
            LLRect paramsRect = Rect;

            var layoutP = new LLUIParams("layout_stack")
            {
                Name = "notification_stack",
                Rect = paramsRect,
                FollowsFlags = Follows.All,
            };
            layoutP.Set("mouse_opaque", false).Set("orientation", "vertical").Set("border_size", 0);
            LLLayoutStack stackp = CreateStack(layoutP);
            AddChild(stackp);

            var panelP = new LLUIParams("layout_panel")
            {
                Rect = new LLRect(0, MIN_NOTIFICATION_AREA_HEIGHT, 800, 0),
                Name = "notification_area",
                Visible = false,
            };
            panelP.Set("user_resize", false).Set("background_visible", true).Set("auto_resize", false);
            if (Provided("bg_image"))
            {
                panelP.Set("bg_alpha_image", PS("bg_image"));
            }
            NotificationsArea = LLUIFactory.Create<LLLayoutPanel>(panelP, Ui);
            stackp.AddChild(NotificationsArea);

            panelP = new LLUIParams("layout_panel") { Rect = paramsRect, Name = "background_area" };
            panelP.Set("auto_resize", true).Set("user_resize", false).Set("mouse_opaque", false)
                  .Set("background_visible", false).Set("bg_alpha_color", PS("shade_color"));
            BackgroundArea = LLUIFactory.Create<LLLayoutPanel>(panelP, Ui);
            stackp.AddChild(BackgroundArea);

            layoutP = new LLUIParams("layout_stack")
            {
                Rect = new LLRect(0, 30, 800, 0),
                FollowsFlags = Follows.All,
            };
            layoutP.Set("orientation", "horizontal");
            stackp = CreateStack(layoutP);
            NotificationsArea.AddChild(stackp);

            // panel_p.rect.height = 30 (ParamValue<LLRect>: left, bottom and width 0)
            panelP = new LLUIParams("layout_panel") { Rect = new LLRect(0, 30, 0, 0) };
            LLLayoutPanel panel = LLUIFactory.Create<LLLayoutPanel>(panelP, Ui);
            stackp.AddChild(panel);

            var iconP = new LLUIParams("icon") { Name = "notification_icon", Rect = new LLRect(5, 25, 21, 10) };
            panel.AddChild(LLUIFactory.Create<LLIconCtrl>(iconP, Ui));

            var textP = new LLUIParams("text")
            {
                Rect = new LLRect(31, 23, panel.Rect.Width - 5, 3),
                FollowsFlags = Follows.All,
                Name = "notification_text",
            };
            textP.Set("font", "SansSerifSmall").Set("font.style", "BOLD").Set("use_ellipses", true).Set("wrap", true);
            if (Provided("text_color"))
            {
                textP.Set("text_color", PS("text_color"));
            }
            NotificationsText = LLUIFactory.Create<LLTextBox>(textP, Ui);
            panel.AddChild(NotificationsText);

            panelP = new LLUIParams("layout_panel") { Name = "form_elements", Rect = new LLRect(0, MIN_NOTIFICATION_AREA_HEIGHT, 130, 0) };
            panelP.Set("auto_resize", false).Set("user_resize", false);
            stackp.AddChild(LLUIFactory.Create<LLLayoutPanel>(panelP, Ui));

            panelP = new LLUIParams("layout_panel") { Rect = new LLRect(0, MIN_NOTIFICATION_AREA_HEIGHT, 25, 0), Name = "close_panel" };
            panelP.Set("auto_resize", false).Set("user_resize", false);
            LLLayoutPanel closePanel = LLUIFactory.Create<LLLayoutPanel>(panelP, Ui);
            stackp.AddChild(closePanel);

            var buttonP = new LLUIParams("button") { Name = "close_notification", Rect = new LLRect(5, 23, 21, 7) };
            buttonP.Set("image_unselected", "Icon_Close_Foreground").Set("image_selected", "Icon_Close_Press");
            closePanel.AddChild(LLUIFactory.Create<LLButton>(buttonP, Ui));

            closePanel.SetVisible(PB("can_close", true));
        }

        /// <summary>LLUICtrlFactory::create&lt;LLLayoutStack&gt;: the stack's constructor reads its parameters.</summary>
        private LLLayoutStack CreateStack(LLUIParams p)
        {
            LLLayoutStack stack = LLUIFactory.Create<LLLayoutStack>(p, Ui);
            stack.InitFromXui(stack.Node, null);
            return stack;
        }

        /// <summary>LLWindowShade::draw: the notification area fits its message (no notifications: it stays hidden).</summary>
        protected internal override void DrawLayout()
        {
            LLRect messageRect = NotificationsText.GetTextBoundingRect();
            NotificationsArea.Reshape(NotificationsArea.Rect.Width,
                LLMath.Clamp(messageRect.Height + 15, Math.Max(mFormHeight, MIN_NOTIFICATION_AREA_HEIGHT),
                             MAX_NOTIFICATION_AREA_HEIGHT));
            base.DrawLayout();
            // no notifications: hide()
            NotificationsArea.SetVisible(false);
        }
    }
}
