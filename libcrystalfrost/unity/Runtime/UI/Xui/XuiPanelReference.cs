// Part of libcrystalfrost; licensed under the GNU Lesser General Public License, version 2.1.
// A panel that a floater's class builds from another XUI file in code (LLPanel::setXMLFilename before the floater is
// built: LLPreviewLSL's / LLLiveLSLEditor's factory callback makes an LLScriptEdCore that reads panel_script_ed.xml
// into the floater's empty "script panel"). llui's LLPanel::initPanelXML then builds the referenced file's children
// at the referenced file's size, takes the floater's rect for the panel and builds the floater's own children of it.
// The generator does this for a "filename" panel (__ref_width / __ref_height / __ref_count, XuiViewBuilder.BuildPanel);
// this makes the same node for a panel whose file is chosen in code.

using System;
using System.Collections.Generic;

namespace CrystalFrost.Runtime.UI.Xui
{
    public static class XuiPanelReference
    {
        // the floater's own parameters that llui applies over the referenced file's (the panel's place in the floater)
        private static readonly HashSet<string> PlacementKeys = new HashSet<string>(StringComparer.Ordinal)
        {
            "name", "layout", "left", "right", "top", "bottom", "width", "height", "follows", "left_pad", "top_pad",
            "left_delta", "top_delta", "visible", "enabled", "tab_group", "rect.left", "rect.right", "rect.top",
            "rect.bottom", "rect.width", "rect.height",
        };

        /// <summary>
        /// The floater's tree with the panel named <paramref name="panelName"/> built from <paramref name="file"/> as
        /// LLPanel::initPanelXML builds a panel with an XML file name: the file's children first (at the file's size),
        /// then the floater node's own; the file's parameters under the floater node's placement. Returns the root
        /// unchanged when there is no such panel or no file.
        /// </summary>
        public static XuiNode WithPanelFile(XuiNode root, string panelName, XuiNode file)
        {
            if (root == null || file == null || string.IsNullOrEmpty(panelName))
            {
                return root;
            }
            return Replace(root, panelName, file, out bool done) is XuiNode r && done ? r : root;
        }

        private static XuiNode Replace(XuiNode node, string panelName, XuiNode file, out bool done)
        {
            done = false;
            if (node.Tag == "panel" && node.Name == panelName)
            {
                done = true;
                return Merge(node, file);
            }
            XuiNode[] children = null;
            for (int i = 0; i < node.Children.Length; i++)
            {
                XuiNode replaced = Replace(node.Children[i], panelName, file, out bool d);
                if (d)
                {
                    children = (XuiNode[])node.Children.Clone();
                    children[i] = replaced;
                    done = true;
                    break;
                }
            }
            if (!done)
            {
                return node;
            }
            return new XuiNode(node.Tag, node.Name, node.Left, node.Bottom, node.Width, node.Height, (int)node.Follows,
                               Pairs(node.Attrs), node.Params, children);
        }

        private static XuiNode Merge(XuiNode panel, XuiNode file)
        {
            var attrs = new Dictionary<string, string>(StringComparer.Ordinal);
            foreach (KeyValuePair<string, string> kv in file.Attrs)
            {
                attrs[kv.Key] = kv.Value;
            }
            foreach (KeyValuePair<string, string> kv in panel.Attrs)
            {
                if (PlacementKeys.Contains(kv.Key) || !attrs.ContainsKey(kv.Key))
                {
                    attrs[kv.Key] = kv.Value;
                }
            }
            attrs["__ref_width"] = file.Width.ToString(System.Globalization.CultureInfo.InvariantCulture);
            attrs["__ref_height"] = file.Height.ToString(System.Globalization.CultureInfo.InvariantCulture);
            attrs["__ref_count"] = file.Children.Length.ToString(System.Globalization.CultureInfo.InvariantCulture);
            var parameters = new List<XuiParam>(file.Params);
            parameters.AddRange(panel.Params);
            var children = new List<XuiNode>(file.Children);
            children.AddRange(panel.Children);
            return new XuiNode(panel.Tag, panel.Name, panel.Left, panel.Bottom, panel.Width, panel.Height, (int)panel.Follows,
                               Pairs(attrs), parameters.ToArray(), children.ToArray());
        }

        private static string[] Pairs(IReadOnlyDictionary<string, string> attrs)
        {
            var pairs = new string[attrs.Count * 2];
            int i = 0;
            foreach (KeyValuePair<string, string> kv in attrs)
            {
                pairs[i++] = kv.Key;
                pairs[i++] = kv.Value;
            }
            return pairs;
        }
    }
}
