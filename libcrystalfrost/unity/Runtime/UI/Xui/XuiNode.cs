// Part of libcrystalfrost; licensed under the GNU Lesser General Public License, version 2.1.
// Firestorm's XUI layouts as data (written by tools/xui_layout/xui_layout_gen.py into Generated/).

using System;
using System.Collections.Generic;
using System.Globalization;

namespace CrystalFrost.Runtime.UI.Xui
{
    /// <summary>LLView's FOLLOWS_* flags.</summary>
    [Flags]
    public enum Follows
    {
        None = 0x00,
        Left = 0x01,
        Right = 0x02,
        Top = 0x10,
        Bottom = 0x20,
        All = 0x33,
    }

    /// <summary>
    /// A Multiple&lt;&gt; parameter element (a &lt;string&gt;, &lt;command&gt;, &lt;commit_callback&gt;, a combo &lt;item&gt;...):
    /// its tag, text and attributes, and its own such children.
    /// </summary>
    public sealed class XuiParam
    {
        public readonly string Tag;
        public readonly string Text;
        public readonly IReadOnlyDictionary<string, string> Attrs;
        public readonly XuiParam[] Children;

        public XuiParam(string tag, string text, string[] pairs, XuiParam[] children)
        {
            Tag = tag;
            Text = text;
            Attrs = XuiNode.ToMap(pairs);
            Children = children ?? Array.Empty<XuiParam>();
        }

        public string Get(string key, string fallback = "") => Attrs.TryGetValue(key, out string v) ? v : fallback;
    }

    /// <summary>
    /// One widget of an XUI file as llui builds it: its tag and name, its rectangle (llui coordinates: parent-local,
    /// origin bottom-left, y up) as applyXUILayout resolved it, its follows flags, its parameters (the widget
    /// template's under its own, flattened to "a.b" keys), its Multiple&lt;&gt; parameter elements and its child widgets.
    /// </summary>
    public sealed class XuiNode
    {
        public readonly string Tag;
        public readonly string Name;
        public readonly int Left;
        public readonly int Bottom;
        public readonly int Width;
        public readonly int Height;
        public readonly Follows Follows;
        public readonly IReadOnlyDictionary<string, string> Attrs;
        public readonly XuiParam[] Params;
        public readonly XuiNode[] Children;

        public XuiNode(string tag, string name, int left, int bottom, int width, int height, int follows, string[] pairs,
                       XuiParam[] parameters, XuiNode[] children)
        {
            Tag = tag;
            Name = name;
            Left = left;
            Bottom = bottom;
            Width = width;
            Height = height;
            Follows = (Follows)follows;
            Attrs = ToMap(pairs);
            Params = parameters ?? Array.Empty<XuiParam>();
            Children = children ?? Array.Empty<XuiNode>();
        }

        public int Right => Left + Width;
        public int Top => Bottom + Height;

        // ---- the generated code's shorthands ----

        public static XuiNode W(string tag, string name, int left, int bottom, int width, int height, int follows, string[] pairs,
                                XuiParam[] parameters, XuiNode[] children)
            => new XuiNode(tag, name, left, bottom, width, height, follows, pairs, parameters, children);

        public static XuiParam P(string tag, string text, string[] pairs, XuiParam[] children = null)
            => new XuiParam(tag, text, pairs, children);

        internal static IReadOnlyDictionary<string, string> ToMap(string[] pairs)
        {
            var map = new Dictionary<string, string>(pairs != null ? pairs.Length / 2 : 0, StringComparer.Ordinal);
            if (pairs != null)
            {
                for (int i = 0; i + 1 < pairs.Length; i += 2)
                {
                    map[pairs[i]] = pairs[i + 1];
                }
            }
            return map;
        }

        // ---- parameters ----

        public bool Has(string key) => Attrs.ContainsKey(key);

        public string Get(string key, string fallback = "") => Attrs.TryGetValue(key, out string v) ? v : fallback;

        public int GetInt(string key, int fallback = 0)
        {
            return Attrs.TryGetValue(key, out string v) && float.TryParse(v, NumberStyles.Float, CultureInfo.InvariantCulture, out float f)
                ? (int)f : fallback;
        }

        public float GetFloat(string key, float fallback = 0f)
        {
            return Attrs.TryGetValue(key, out string v) && float.TryParse(v, NumberStyles.Float, CultureInfo.InvariantCulture, out float f)
                ? f : fallback;
        }

        public bool GetBool(string key, bool fallback = false)
        {
            if (!Attrs.TryGetValue(key, out string v))
            {
                return fallback;
            }
            return v == "true" || v == "1" || v == "TRUE" || v == "True";
        }

        /// <summary>The value of a &lt;string name="..."&gt; parameter (LLPanel::getString).</summary>
        public string String(string name, string fallback = "")
        {
            foreach (XuiParam p in Params)
            {
                if (p.Tag == "string" && p.Get("name") == name)
                {
                    return p.Text;
                }
            }
            return fallback;
        }

        // ---- the tree ----

        public XuiNode Find(string name)
        {
            if (Name == name)
            {
                return this;
            }
            foreach (XuiNode c in Children)
            {
                XuiNode found = c.Find(name);
                if (found != null)
                {
                    return found;
                }
            }
            return null;
        }
    }

    /// <summary>The generated XUI files and widget templates, by file name / tag.</summary>
    public static partial class XuiFiles
    {
        private static Dictionary<string, Func<XuiNode>> _files;
        private static Dictionary<string, Func<XuiNode>> _templates;
        private static readonly Dictionary<string, XuiNode> _built = new();

        /// <summary>The layout of an XUI file ("panel_toolbar_view.xml"); null when it was not generated.</summary>
        public static XuiNode Get(string file)
        {
            if (_files == null)
            {
                _files = new Dictionary<string, Func<XuiNode>>(StringComparer.Ordinal);
                AddFiles(_files);
            }
            lock (_built)
            {
                if (_built.TryGetValue(file, out XuiNode node))
                {
                    return node;
                }
                node = _files.TryGetValue(file, out Func<XuiNode> build) ? build() : null;
                _built[file] = node;
                return node;
            }
        }

        /// <summary>A widget template (widgets/&lt;tag&gt;.xml) as a node with no rectangle; null when not generated.</summary>
        public static XuiNode Template(string tag)
        {
            if (_templates == null)
            {
                _templates = new Dictionary<string, Func<XuiNode>>(StringComparer.Ordinal);
                AddTemplates(_templates);
            }
            return _templates.TryGetValue(tag, out Func<XuiNode> build) ? build() : null;
        }
    }
}
