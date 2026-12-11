// Part of libcrystalfrost; licensed under the GNU Lesser General Public License, version 2.1.
// What llui's widgets lay out with besides their parameters: the UI settings they read (settings.xml's UI* values),
// the fonts' metrics and text line breaking (LLFontGL; the renderer measures with its own fonts), and
// LLUICtrlFactory::create for the children widgets make in code (their parameters filled from the widget templates).

using System;
using System.Collections.Generic;
using System.Globalization;
using CrystalFrost.Runtime.UI.Xui;

namespace CrystalFrost.Runtime.UI.Layout
{
    /// <summary>The fonts' line heights (LLFontGL::getLineHeight) in a Firestorm font ("SansSerifSmall", ...).</summary>
    public interface IFontMetrics
    {
        int LineHeight(string font);
    }

    /// <summary>One line of laid out text: its pixel width and height and its characters [Start, End).</summary>
    public struct LLTextLine
    {
        public int Width;
        public int Height;
        public int Start;
        public int End;
    }

    /// <summary>
    /// LLTextBase::reflow's line breaking (LLNormalTextSegment::getNumChars / LLFontGL::maxDrawableChars): the lines
    /// of <paramref name="text"/> in <paramref name="font"/>, word wrapped within <paramref name="availableWidth"/>
    /// when <paramref name="wrap"/>. An empty text is one empty line of the font's height.
    /// </summary>
    public interface ITextLayout
    {
        void LayoutLines(string text, string font, int availableWidth, bool wrap, List<LLTextLine> lines);
    }

    /// <summary>The UI settings llui's widgets read (settings.xml defaults; the host sets the user's values).</summary>
    public sealed class LLUISettings
    {
        public static readonly LLUISettings Default = new();

        public int UIScrollbarSize = 15;
        public int UICheckboxctrlSpacing = 5;
        public int UICheckboxctrlHPad = 2;
        public int UICheckboxctrlVPad = 2;
        public int UISpinctrlSpacing = 2;
        public int UISpinctrlBtnWidth = 16;
        public int UISpinctrlBtnHeight = 11;
        public int UISliderctrlSpacing = 4;
        public int UITabCntrvPad = 0;
        public int UITabCntrvArrowBtnSize = 16;
        public int UITabCntrTabHPad = 4;
        public int UITabCntrArrowBtnSize = 16;
        public int UITabCntrTabPartialWidth = 12;
        public int UITabCntrButtonPanelOverlap = 1;
        public int UITabPadding = 15;
        public int UITabCntrVertTabMinWidth = 100;
        public int UIFloaterCloseBoxSize = 16;
        public int UICloseBoxFromTop = 5;
        public int FSFontLineSpacingAdjustment = 0;
        public bool FSHideHelpButtons = false;
        /// <summary>The window's height in UI pixels (LLComboBox::showList keeps its list on screen).</summary>
        public int WindowHeight = 1061;
    }

    /// <summary>The metrics and settings a view tree lays out with.</summary>
    public sealed class LLUIContext
    {
        public ITextMeasure Text;
        public IFontMetrics Fonts;
        public ITextLayout TextLayout;
        public LLUISettings Settings = LLUISettings.Default;

        public LLUIContext()
        {
        }

        /// <summary>A context from the renderer's measure (which may also implement the font and layout interfaces).</summary>
        public LLUIContext(ITextMeasure text)
        {
            Text = text;
            Fonts = text as IFontMetrics;
            TextLayout = text as ITextLayout;
        }

        public static readonly LLUIContext Default = new();

        /// <summary>LLFontGL::getWidth.</summary>
        public int TextWidth(string text, string font) => Text != null ? Text.Width(text ?? "", font) : 0;

        /// <summary>LLFontGL::getLineHeight (Firestorm's font sizes when the renderer gives none).</summary>
        public int LineHeight(string font)
        {
            if (Fonts != null)
            {
                return Fonts.LineHeight(font);
            }
            return DefaultLineHeight(font);
        }

        /// <summary>LLUIImage::getWidth / getHeight.</summary>
        public (int width, int height) ImageSize(string image)
            => Text is IUiMetrics m && !string.IsNullOrEmpty(image) ? m.ImageSize(image) : (0, 0);

        public static int DefaultLineHeight(string font)
        {
            switch (font)
            {
                case "SansSerifHugeBold":
                case "SansSerifHuge":
                    return 27;
                case "SansSerifBig":
                case "SansSerifLarge":
                case "SansSerifBigBold":
                    return 19;
                case "Monospace":
                case "EmojiSmall":
                    return 13;
                case "OCRA":
                    return 12;
                default:
                    return 15;
            }
        }

        /// <summary>The text's lines (<see cref="ITextLayout"/>; by default split at newlines and wrapped at spaces).</summary>
        public void LayoutLines(string text, string font, int availableWidth, bool wrap, List<LLTextLine> lines)
        {
            lines.Clear();
            if (TextLayout != null)
            {
                TextLayout.LayoutLines(text ?? "", font, availableWidth, wrap, lines);
                return;
            }
            DefaultLayout(text ?? "", font, availableWidth, wrap, lines);
        }

        private void DefaultLayout(string text, string font, int availableWidth, bool wrap, List<LLTextLine> lines)
        {
            int height = LineHeight(font);
            int start = 0;
            while (true)
            {
                int nl = text.IndexOf('\n', start);
                int end = nl < 0 ? text.Length : nl;
                // one paragraph, word wrapped
                int lineStart = start;
                while (true)
                {
                    int lineEnd = end;
                    if (wrap && TextWidth(text.Substring(lineStart, end - lineStart), font) > availableWidth)
                    {
                        // the longest run of words that fits (at least one character)
                        int fit = lineStart;
                        int lastSpace = -1;
                        for (int i = lineStart; i < end; i++)
                        {
                            if (TextWidth(text.Substring(lineStart, i + 1 - lineStart), font) > availableWidth)
                            {
                                break;
                            }
                            fit = i + 1;
                            if (text[i] == ' ')
                            {
                                lastSpace = i + 1;
                            }
                        }
                        lineEnd = lastSpace > lineStart && fit < end ? lastSpace : Math.Max(fit, lineStart + 1);
                    }
                    bool last = lineEnd >= end;
                    int stored = last && nl >= 0 ? end + 1 : lineEnd;
                    lines.Add(new LLTextLine
                    {
                        Width = TextWidth(text.Substring(lineStart, lineEnd - lineStart).TrimEnd('\n'), font),
                        Height = height,
                        Start = lineStart,
                        End = stored,
                    });
                    if (last)
                    {
                        break;
                    }
                    lineStart = lineEnd;
                }
                if (nl < 0)
                {
                    break;
                }
                start = nl + 1;
            }
        }
    }

    /// <summary>
    /// A widget's parameters as code sets them before LLUICtrlFactory::create: the values set in code, then a
    /// parameter block taken from the owner's (e.g. LLCheckBoxCtrl's check_button), then the widget template's.
    /// </summary>
    public sealed class LLUIParams
    {
        public readonly string Tag;
        public string Name;
        public LLRect? Rect;
        public Follows? FollowsFlags;
        public bool? Visible;
        public bool? Enabled;
        public readonly Dictionary<string, string> Attrs = new(StringComparer.Ordinal);

        public LLUIParams(string tag) => Tag = tag;

        /// <summary>A value set in code (wins over the block's and the template's).</summary>
        public LLUIParams Set(string key, string value)
        {
            Attrs[key] = value;
            return this;
        }

        public LLUIParams Set(string key, int value) => Set(key, value.ToString(CultureInfo.InvariantCulture));
        public LLUIParams Set(string key, bool value) => Set(key, value ? "true" : "false");

        /// <summary>The values of a parameter block (keys under <paramref name="prefix"/>, e.g. "check_button.") that
        /// code did not set.</summary>
        public LLUIParams From(XuiNode node, string prefix)
        {
            if (node == null)
            {
                return this;
            }
            foreach (KeyValuePair<string, string> kv in node.Attrs)
            {
                if (prefix.Length == 0 || kv.Key.StartsWith(prefix, StringComparison.Ordinal))
                {
                    string key = kv.Key.Substring(prefix.Length);
                    if (!Attrs.ContainsKey(key))
                    {
                        Attrs[key] = kv.Value;
                    }
                }
            }
            return this;
        }

        /// <summary>All the values of another widget's parameters (e.g. LLSearchEditor's line editor takes the
        /// search editor's own), except its rect, name and follows.</summary>
        public LLUIParams FromAll(XuiNode node)
        {
            if (node == null)
            {
                return this;
            }
            foreach (KeyValuePair<string, string> kv in node.Attrs)
            {
                if (!Attrs.ContainsKey(kv.Key))
                {
                    Attrs[kv.Key] = kv.Value;
                }
            }
            return this;
        }

        public bool Has(string key) => Attrs.ContainsKey(key);
        public string Get(string key, string fallback = "") => Attrs.TryGetValue(key, out string v) ? v : fallback;
    }

    /// <summary>LLUICtrlFactory::create for widgets made in code.</summary>
    public static class LLUIFactory
    {
        private static readonly string[] RectKeys = { "left", "right", "top", "bottom", "width", "height" };

        /// <summary>
        /// Creates a widget as LLUICtrlFactory::create&lt;T&gt;(params[, parent]) does: the parameters filled from the
        /// widget template (ParamDefaults), the view constructed and initialized, added to
        /// <paramref name="parent"/> when given, then postBuild. Without a rect in code, the parameters' rect;
        /// without follows in code, the parameters' follows, else none (llui's views created in code follow nothing).
        /// </summary>
        public static T Create<T>(LLUIParams p, LLUIContext ui, LLView parent = null) where T : LLView, new()
        {
            XuiNode template = XuiFiles.Template(p.Tag);
            if (template != null)
            {
                foreach (KeyValuePair<string, string> kv in template.Attrs)
                {
                    if (!p.Attrs.ContainsKey(kv.Key))
                    {
                        p.Attrs[kv.Key] = kv.Value;
                    }
                }
            }
            string name = p.Name ?? (p.Attrs.TryGetValue("name", out string n) ? n : "unnamed");
            if (string.IsNullOrEmpty(name))
            {
                // LLView::getName
                name = "(no name)";
            }
            p.Attrs["name"] = name;
            LLRect rect = p.Rect ?? XuiParamRect.FromParams(p.Attrs);
            Follows follows = p.FollowsFlags ?? (p.Attrs.TryGetValue("follows", out string f) ? ParseFollows(f) : Follows.None);
            bool visible = p.Visible ?? !(p.Attrs.TryGetValue("visible", out string v) && IsFalse(v));
            if (p.Visible.HasValue)
            {
                p.Attrs["visible"] = visible ? "true" : "false";
            }
            if (p.Rect.HasValue)
            {
                foreach (string k in RectKeys)
                {
                    p.Attrs.Remove(k);
                }
            }

            var pairs = new string[p.Attrs.Count * 2];
            int i = 0;
            foreach (KeyValuePair<string, string> kv in p.Attrs)
            {
                pairs[i++] = kv.Key;
                pairs[i++] = kv.Value;
            }
            var node = new XuiNode(p.Tag, name, rect.Left, rect.Bottom, rect.Width, rect.Height, (int)follows, pairs,
                                   template?.Params, null);

            var view = new T
            {
                Name = name,
                Tag = p.Tag,
                Node = node,
                Ui = ui,
                Follows = follows,
            };
            view.SetRect(rect);
            view.SetVisibleDirect(visible);
            if (p.Enabled.HasValue)
            {
                view.Enabled = p.Enabled.Value;
            }
            else if (p.Attrs.TryGetValue("enabled", out string e))
            {
                view.Enabled = !IsFalse(e);
            }
            view.Construct();
            view.InitFromParams();
            parent?.AddChild(view);
            view.OnPostBuild();
            return view;
        }

        internal static bool IsFalse(string v) => v == "false" || v == "0" || v == "FALSE" || v == "False";

        /// <summary>LLView::parseFollowsFlags (the string form).</summary>
        public static Follows ParseFollows(string s)
        {
            Follows flags = Follows.None;
            foreach (string token in s.Split(new[] { '|', ',', ' ', '\t' }, StringSplitOptions.RemoveEmptyEntries))
            {
                switch (token)
                {
                    case "left": flags |= Follows.Left; break;
                    case "right": flags |= Follows.Right; break;
                    case "top": flags |= Follows.Top; break;
                    case "bottom": flags |= Follows.Bottom; break;
                    case "all": flags |= Follows.All; break;
                }
            }
            return flags;
        }
    }
}
