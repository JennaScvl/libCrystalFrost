// Part of libcrystalfrost; licensed under the GNU Lesser General Public License, version 2.1.

using System;
using System.Collections.Generic;
using CrystalFrost.Runtime.UI.Xui;

namespace CrystalFrost.Runtime.UI.Layout
{
    public sealed class XuiViewBuilder
    {
        public Func<string, IReadOnlyList<int>> SavedSizes;

        public Func<XuiNode, LLView> Create;

        public ITextMeasure TextMeasure;

        public LLUIContext Context;

        private LLUIContext mUi;

        public LLView Build(XuiNode root)
        {
            mUi = Context ?? new LLUIContext(TextMeasure);
            if (root.Tag == "floater" || root.Tag == "multi_floater")
            {
                return BuildFloater(root);
            }
            LLView view = Make(root);
            view.SetRect(LLRect.FromLeftBottom(0, 0, root.Width, root.Height));
            InitLegacy(view, root);
            if (view is LLPanel panel)
            {
                panel.FactoryPanel = true;
            }
            view.Construct();
            view.InitFromParams();
            BuildChildren(view, root, 0, root.Children.Length);
            view.OnPostBuild();
            return view;
        }

        private LLView BuildFloater(XuiNode root)
        {
            var floater = new LLFloater
            {
                Name = root.Name,
                Tag = root.Tag,
                Node = root,
                Ui = mUi,
                FromXui = true,
            };
            floater.ConstructFloater(XuiFiles.Template("floater") ?? root);
            int createHeight = root.GetInt("__create_height", root.Height);
            floater.InitFloaterXml(root, LLRect.FromLeftBottom(0, 0, root.Width, createHeight));
            BuildChildren(floater, root, 0, root.Children.Length);
            floater.FinishFloaterXml();
            floater.OnPostBuild();
            return floater;
        }

        private LLView Make(XuiNode node)
        {
            LLView view = Create?.Invoke(node);
            if (view == null)
            {
                view = node.Tag switch
                {
                    "layout_stack" => new LLLayoutStack(),
                    "layout_panel" => new LLLayoutPanel(),
                    "toolbar" or "toolbar_vertical" => new LLToolBar(),
                    "toolbar_view" => new LLToolBarView(),
                    "chiclet_panel" => new LLChicletPanel(),
                    "fs_chiclet_im_well" or "chiclet_notification" => new LLSysWellChiclet(),
                    "panel" => new LLPanel(),
                    "button" => new LLButton(),
                    "text" => new LLTextBox(),
                    "text_editor" or "simple_text_editor" => new LLTextEditor(),
                    "script_editor" => new LLScriptEditor(),
                    "fs_lsl_preproc_viewer" => new FSLSLPreProcViewer(),
                    "loading_indicator" => new LLLoadingIndicator(),
                    "menu_bar" => new MenuViews.LLMenuBarGL(),
                    "line_editor" => new LLLineEditor(),
                    "check_box" => new LLCheckBoxCtrl(),
                    "combo_box" => new LLComboBox(),
                    "spinner" => new LLSpinCtrl(),
                    "slider" => new LLSliderCtrl(),
                    "slider_bar" => new LLSlider(),
                    "scroll_list" or "fs_scroll_list" => new LLScrollListCtrl(),
                    "name_list" => new LLNameListCtrl(),
                    "scroll_container" => new LLScrollContainer(),
                    "tab_container" => new LLTabContainer(),
                    "view_border" => new LLViewBorder(),
                    "icon" => new LLIconCtrl(),
                    "progress_bar" => new LLProgressBar(),
                    "filter_editor" => new LLFilterEditor(),
                    "search_editor" => new LLSearchEditor(),
                    "flat_list_view" => new LLFlatListView(),
                    "avatar_list" => new LLAvatarList(),
                    "avatar_icon" => new LLAvatarIconCtrl(),
                    "group_icon" => new LLGroupIconCtrl(),
                    "output_monitor" => new LLOutputMonitorCtrl(),
                    "texture_picker" => new LLTextureCtrl(),
                    "radio_group" => new LLRadioGroup(),
                    "color_swatch" => new LLColorSwatchCtrl(),
                    "flyout_button" => new LLFlyoutButton(),
                    "panel_inventory_object" => new LLPanelObjectInventory(),
                    "inventory_panel" => new LLInventoryPanel(),
                    "asset_filtered_inv_panel" => new LLAssetFilteredInventoryPanel(),
                    "recent_inventory_panel" => new LLInventoryRecentItemsPanel(),
                    "favorites_inventory_panel" => new LLInventoryFavoritesItemsPanel(),
                    "worn_inventory_panel" => new LLInventoryWornItemsPanel(),
                    "single_folder_inventory_panel" => new LLInventorySingleFolderPanel(),
                    "menu_button" => new LLMenuButton(),
                    "dnd_button" => new LLDragAndDropButton(),
                    "web_browser" => new LLMediaCtrl(),
                    "group_drop_target" => new LLGroupDropTarget(),
                    "pull_button" => new LLPullButton(),
                    "location_input" => new LLLocationInputCtrl(),
                    "search_combo_box" => new LLSearchComboBox(),
                    "favorites_bar" => new LLFavoritesBarCtrl(),
                    "fs_copytrans_inventory_drop_target" => new FSCopyTransInventoryDropTarget(),
                    "fs_embedded_item_drop_target" => new FSEmbeddedItemDropTarget(),
                    "locate" => new LLUICtrlLocate(),
                    _ => new LLView(),
                };
            }
            view.Name = string.IsNullOrEmpty(node.Name) ? "(no name)" : node.Name;
            view.Tag = node.Tag;
            view.Node = node;
            view.Ui = mUi;
            view.FromXui = true;
            view.Follows = node.Follows;
            view.SetVisible(node.GetBool("visible", true));
            if (node.Has("enabled"))
            {
                view.Enabled = node.GetBool("enabled", true);
            }
            return view;
        }

        private void InitLegacy(LLView view, XuiNode node)
        {
            switch (view)
            {
                case LLLayoutStack stack:
                    stack.InitFromXui(node, SavedSizes?.Invoke(("layout_size_" + node.Name).Replace(' ', '_')));
                    break;
                case LLToolBar toolbar:
                    toolbar.InitFromXui(node, TextMeasure ?? mUi.Text);
                    break;
                case LLChicletPanel chicletPanel:
                    chicletPanel.InitFromXui(node);
                    break;
            }
        }

        private void BuildChildren(LLView parent, XuiNode node, int from, int to)
        {
            var stack = parent as LLLayoutStack;
            if (stack != null)
            {
                stack.Building = true;
            }
            for (int i = from; i < to; i++)
            {
                XuiNode childNode = node.Children[i];
                if (childNode.Tag == "panel" && Create?.Invoke(childNode) == null)
                {
                    BuildPanel(parent, childNode);
                }
                else
                {
                    BuildWidget(parent, childNode);
                }
            }
            if (stack != null)
            {
                stack.Building = false;
                if (stack.SaveSizes && stack.SavedSizes.Count > 0)
                {
                    stack.RefreshFromSettings(stack.SavedSizes);
                }
            }
        }

        private static LLRect XuiRect(LLView parent, LLView view, XuiNode node)
        {
            LLRect rect = LLView.ApplyXuiLayout(node.Attrs, parent, out string layout);
            view.XuiLayout = layout;
            if (parent is LLLayoutStack stack && stack.SaveSizes && stack.SavedSizes.Count > 0)
            {
                return LLRect.FromLeftBottom(node.Left, node.Bottom, node.Width, node.Height);
            }
            return rect;
        }

        private void BuildWidget(LLView parent, XuiNode childNode)
        {
            LLView child = Make(childNode);
            child.SetRect(XuiRect(parent, child, childNode));
            InitLegacy(child, childNode);
            child.Construct();
            child.InitFromParams();
            parent.AddChild(child);
            if (child is MenuViews.LLMenuBarGL bar)
            {
                bar.BuildMenus(childNode);
            }
            else
            {
                BuildChildren(child, childNode, 0, childNode.Children.Length);
            }
            child.OnPostBuild();
        }

        private void BuildPanel(LLView parent, XuiNode childNode)
        {
            var panel = (LLPanel)Make(childNode);
            panel.FactoryPanel = true;
            panel.Follows = Follows.Left | Follows.Top;
            bool visible = panel.Visible;
            panel.SetVisible(true);
            panel.SetRect(LLRect.Null);
            panel.Construct();

            LLRect xuiRect = XuiRect(parent, panel, childNode);

            int refCount = 0;
            if (childNode.Has("__ref_count"))
            {
                // add children using dimensions from referenced xml for consistent layout
                refCount = childNode.GetInt("__ref_count");
                panel.SetShape(LLRect.FromLeftBottom(xuiRect.Left, xuiRect.Bottom,
                                                     childNode.GetInt("__ref_width"), childNode.GetInt("__ref_height")));
                BuildChildren(panel, childNode, 0, refCount);
            }

            panel.SetVisible(visible);
            panel.XuiShape = xuiRect;
            panel.InitFromParams();
            panel.XuiShape = null;
            panel.Follows = childNode.Follows;

            BuildChildren(panel, childNode, refCount, childNode.Children.Length);

            // Connect to parent after children are built, because tab containers
            // do a reshape() on their child panels, which requires that the children
            // be built/added. JC
            parent.AddChild(panel);
            panel.OnPostBuild();
        }
    }

    public interface ITextMeasure
    {
        int Width(string text, string font);
    }
}
