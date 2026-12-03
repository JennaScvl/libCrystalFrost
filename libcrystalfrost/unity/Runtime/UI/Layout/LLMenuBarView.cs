// Part of libcrystalfrost; licensed under the GNU Lesser General Public License, version 2.1.

using CrystalFrost.Runtime.UI.Xui;

namespace CrystalFrost.Runtime.UI.Layout.MenuViews
{
    public sealed class LLMenuBarGL : LLUICtrl
    {
        public void BuildMenus(XuiNode node)
        {
            foreach (XuiNode menu in node.Children)
            {
                if (menu.Tag != "menu")
                {
                    continue;
                }
                var item = new LLMenuItemBranchDownGL
                {
                    Name = string.IsNullOrEmpty(menu.Name) ? "(no name)" : menu.Name,
                    Tag = menu.Tag,
                    Node = menu,
                    Ui = Ui,
                    FromXui = false,
                    Follows = menu.Follows,
                };
                item.SetVisible(menu.GetBool("visible", true));
                item.SetRect(LLRect.Null);
                item.Label = menu.Get("label", menu.Name);
                item.Font = menu.Get("font", "SansSerifSmall");
                AddChild(item);
            }
        }

        protected internal override void DrawLayout()
        {
            int pos = 0;
            int height = Rect.Height;
            var rect = new LLRect(0, height, 0, 0);
            foreach (LLView child in Children)
            {
                if (child is LLMenuItemBranchDownGL item && item.Visible)
                {
                    rect.Left = pos;
                    pos += item.NominalWidth();
                    rect.Right = pos;
                    item.SetRect(rect);
                }
            }
            if (rect.Right != Rect.Width)
            {
                Reshape(rect.Right, height);
            }
            base.DrawLayout();
        }
    }

    public sealed class LLMenuItemBranchDownGL : LLView
    {
        public string Label = "";
        public string Font = "SansSerifSmall";

        public int NominalWidth()
        {
            return LLMenuItemGL.LEFT_PAD_PIXELS + LLMenuItemGL.LEFT_WIDTH_PIXELS + LLMenuItemGL.RIGHT_PAD_PIXELS
                   + (Ui != null ? Ui.TextWidth(Label, Font) : 0);
        }
    }
}
