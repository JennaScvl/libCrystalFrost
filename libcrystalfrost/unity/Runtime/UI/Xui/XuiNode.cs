// Part of libcrystalfrost; licensed under the GNU Lesser General Public License, version 2.1.

using System;
using System.Collections.Generic;
using System.Globalization;

namespace CrystalFrost.Runtime.UI.Xui
{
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

    public static partial class XuiFiles
    {
        private static Dictionary<string, Func<XuiNode>> _files;
        private static Dictionary<string, Func<XuiNode>> _templates;
        private static readonly Dictionary<string, XuiNode> _built = new();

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
