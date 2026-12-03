// Part of libcrystalfrost; licensed under the GNU Lesser General Public License, version 2.1.

using System;
using CrystalFrost.Runtime.UI.Xui;

namespace CrystalFrost.Runtime.UI.Layout
{
    public sealed class LLMediaCtrl : LLPanel
    {
        public LLWindowShade WindowShade { get; private set; }

        public string StartUrl => PS("start_url");

        public override bool HasBorder => PB("border", false);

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

    public sealed class LLWindowShade : LLUICtrl
    {
        private const int MIN_NOTIFICATION_AREA_HEIGHT = 30;
        private const int MAX_NOTIFICATION_AREA_HEIGHT = 100;

        private int mFormHeight;

        public LLLayoutPanel NotificationsArea { get; private set; }
        public LLLayoutPanel BackgroundArea { get; private set; }
        public LLTextBox NotificationsText { get; private set; }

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

        private LLLayoutStack CreateStack(LLUIParams p)
        {
            LLLayoutStack stack = LLUIFactory.Create<LLLayoutStack>(p, Ui);
            stack.InitFromXui(stack.Node, null);
            return stack;
        }

        protected internal override void DrawLayout()
        {
            LLRect messageRect = NotificationsText.GetTextBoundingRect();
            NotificationsArea.Reshape(NotificationsArea.Rect.Width,
                LLMath.Clamp(messageRect.Height + 15, Math.Max(mFormHeight, MIN_NOTIFICATION_AREA_HEIGHT),
                             MAX_NOTIFICATION_AREA_HEIGHT));
            base.DrawLayout();
            NotificationsArea.SetVisible(false);
        }
    }
}
