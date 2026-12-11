// Part of libcrystalfrost; licensed under the GNU Lesser General Public License, version 2.1.
// A menu bar inside a panel (llui/llmenugl.cpp LLMenuBarGL built from XUI, e.g. the script editor's "script_menu" in
// panel_script_ed.xml) as views, the way llui's view tree has it: the bar, and for each of its <menu> children an
// LLMenuItemBranchDownGL (LLMenuBarGL::appendMenu) with no rect until the bar's arrange. The menus themselves and
// their items are not views of the panel (llui keeps them in the menu holder); the library publishes them
// (port/cf_preview_model.h "menu"), and LLMenuGL.cs lays them out when they open.
// The classes carry llui's names (the layout check compares them); they live in their own namespace because
// LLMenuGL.cs's menu model already has an LLMenuBarGL.

using CrystalFrost.Runtime.UI.Xui;

namespace CrystalFrost.Runtime.UI.Layout.MenuViews
{
    /// <summary>LLMenuBarGL, as a view.</summary>
    public sealed class LLMenuBarGL : LLUICtrl
    {
        /// <summary>LLMenuBarGL::initFromParams -> appendMenu: a branch item per menu, its rect set by arrange.</summary>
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
                // LLMenuBarGL::appendMenu: the item's label and font are its menu's
                item.Label = menu.Get("label", menu.Name);
                item.Font = menu.Get("font", "SansSerifSmall");
                AddChild(item);
            }
        }

        /// <summary>
        /// LLMenuBarGL::draw -> arrange (llui arranges the bar when it first draws, and whenever it needs to): the
        /// visible menus' items side by side at their nominal widths, then the bar is reshaped to end at the last.
        /// </summary>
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

    /// <summary>LLMenuItemBranchDownGL: a menu's title in the bar.</summary>
    public sealed class LLMenuItemBranchDownGL : LLView
    {
        public string Label = "";
        public string Font = "SansSerifSmall";

        /// <summary>LLMenuItemBranchDownGL::getNominalWidth.</summary>
        public int NominalWidth()
        {
            return LLMenuItemGL.LEFT_PAD_PIXELS + LLMenuItemGL.LEFT_WIDTH_PIXELS + LLMenuItemGL.RIGHT_PAD_PIXELS
                   + (Ui != null ? Ui.TextWidth(Label, Font) : 0);
        }
    }
}
